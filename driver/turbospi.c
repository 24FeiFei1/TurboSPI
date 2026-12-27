// SPDX-License-Identifier: GPL-2.0-only
// TurboSPI, Raspberry Pi 5, MHS35-compatible 16-bit SPI bridge.
// Based on Linux drivers/gpu/drm/tiny/ili9486.c (GPL-2.0+).
// Copyright 2020 Kamlesh Gurudasani
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/module.h>
#include <linux/property.h>
#include <linux/spi/spi.h>
#include <drm/clients/drm_client_setup.h>
#include <drm/drm_atomic.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_damage_helper.h>
#include <drm/drm_drv.h>
#include <drm/drm_fbdev_dma.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_framebuffer.h>
#include <drm/drm_gem_atomic_helper.h>
#include <drm/drm_gem_dma_helper.h>
#include <drm/drm_managed.h>
#include <drm/drm_mipi_dbi.h>
#include <drm/drm_modeset_helper.h>

#define FRAME_BYTES (480 * 320 * 2)
#define RP1_SYS_HZ 200000000U

struct turbo {
	struct mipi_dbi_dev panel;
	struct mutex lock;
	u16 *words;
	bool ready, window_valid;
	struct drm_rect window;
	u32 hz;
	u64 full, partial, bytes, errors, copy_ns, pixel_ns, total_ns;
};

static struct turbo *from_pipe(struct drm_simple_display_pipe *pipe)
{
	return container_of(pipe, struct turbo, panel.pipe);
}

static ssize_t metrics_show(struct device *dev, struct device_attribute *attr,
			    char *buf)
{
	struct turbo *t = dev_get_drvdata(dev);
	ssize_t n;

	mutex_lock(&t->lock);
	n = sysfs_emit(
		buf,
		"full=%llu partial=%llu bytes=%llu errors=%llu effective_hz=%u copy_ns=%llu pixel_ns=%llu total_ns=%llu\n",
		t->full, t->partial, t->bytes, t->errors, t->hz, t->copy_ns,
		t->pixel_ns, t->total_ns);
	mutex_unlock(&t->lock);
	return n;
}
static DEVICE_ATTR_RO(metrics);
static struct attribute *turbo_attrs[] = { &dev_attr_metrics.attr, NULL };
ATTRIBUTE_GROUPS(turbo);

static int transfer(struct turbo *t, void *buf, size_t count, bool pixels)
{
	struct spi_device *spi = t->panel.dbi.spi;
	struct spi_transfer x = {
		.tx_buf = buf,
		.len = count,
		.bits_per_word = 16,
		.speed_hz = pixels ? spi->max_speed_hz :
				     min(spi->max_speed_hz, 8000000U),
	};
	struct spi_message m;
	int ret;

	spi_message_init_with_transfers(&m, &x, 1);
	ret = spi_sync(spi, &m);
	if (ret)
		return ret;
	if (m.actual_length != count)
		return -EIO;
	if (pixels)
		t->hz = x.effective_speed_hz;
	return 0;
}

/*
 * Only commands and their parameters are padded. Even a one-pixel
 * dirty region is a native RGB565 word. Never DMA from the stack.
 */
static int command(struct turbo *t, u16 op, unsigned int n, u16 args[])
{
	struct gpio_desc *dc = t->panel.dbi.dc;
	int ret;

	t->words[0] = op;
	gpiod_set_value_cansleep(dc, 0);
	ret = transfer(t, t->words, 2, false);
	gpiod_set_value_cansleep(dc, 1);
	if (ret || !n)
		return ret;
	if (n > 4)
		return -EINVAL;
	memcpy(t->words, args, n * 2);
	return transfer(t, t->words, n * 2, false);
}

static int init_panel(struct turbo *t)
{
	struct gpio_desc *reset = t->panel.dbi.reset;
	u16 madctl;
	int ret;

	switch (t->panel.rotation) {
	case 90:
		madctl = 0x48;
		break;
	case 180:
		madctl = 0xe8;
		break;
	case 270:
		madctl = 0x88;
		break;
	default:
		madctl = 0x28;
	}
	gpiod_set_value_cansleep(reset, 1); /* active low in DT */
	msleep(20);
	gpiod_set_value_cansleep(reset, 0);
	msleep(150);
	ret = command(t, 0x11, 0, NULL);
	if (ret)
		return ret;
	msleep(150);
	ret = command(t, 0x3a, 1, (u16[]){ 0x55 });
	if (!ret)
		ret = command(t, 0x36, 1, &madctl);
	if (!ret)
		ret = command(t, 0x29, 0, NULL);
	msleep(20);
	return ret;
}

static int axis(struct turbo *t, u16 op, int first, int end)
{
	int last = end - 1;

	return command(t, op, 4,
		       (u16[]){ first >> 8, first & 255, last >> 8,
				last & 255 });
}

/*
 * Keep the mapping valid until spi_sync
 * has returned. A failed transaction forces reset and full repaint next time.
 */
static void flush(struct drm_simple_display_pipe *pipe,
		  struct drm_plane_state *state, struct drm_plane_state *old)
{
	struct turbo *t = from_pipe(pipe);
	struct drm_shadow_plane_state *shadow =
		to_drm_shadow_plane_state(state);
	struct drm_framebuffer *fb = state->fb;
	struct drm_rect r;
	u64 start, copied, pixels, done;
	int idx, ret;
	size_t len;

	if (!fb || !drm_dev_enter(&t->panel.drm, &idx))
		return;
	mutex_lock(&t->lock);
	if (!t->ready) {
		ret = init_panel(t);
		if (ret)
			goto fail;
		t->ready = true;
		old = NULL;
	}
	if (!old) {
		t->window_valid = false;
		r = (struct drm_rect)DRM_RECT_INIT(0, 0, fb->width, fb->height);
	} else if (!drm_atomic_helper_damage_merged(old, state, &r)) {
		goto out;
	}
	len = 2 * drm_rect_width(&r) * drm_rect_height(&r);
	if (!len || len > FRAME_BYTES) {
		ret = -EINVAL;
		goto fail;
	}
	start = ktime_get_ns();
	ret = mipi_dbi_buf_copy(t->panel.tx_buf, &shadow->data[0], fb, &r,
				false, &shadow->fmtcnv_state);
	copied = ktime_get_ns();
	/*
	 * RAMWR rewinds to the current window origin. Reissue both
	 * ranges whenever the window changes or the panel is reset.
	 */
	if (!ret && (!t->window_valid || !drm_rect_equals(&r, &t->window))) {
		ret = axis(t, 0x2a, r.x1, r.x2);
		if (!ret)
			ret = axis(t, 0x2b, r.y1, r.y2);
	}
	if (!ret)
		ret = command(t, 0x2c, 0, NULL);
	if (ret)
		goto fail;
	pixels = ktime_get_ns();
	ret = transfer(t, t->panel.tx_buf, len, true);
	done = ktime_get_ns();
	if (ret)
		goto fail;
	t->window = r;
	t->window_valid = true;
	t->copy_ns += copied - start;
	t->pixel_ns += done - pixels;
	t->total_ns += done - start;
	t->bytes += len;
	if (len == FRAME_BYTES)
		t->full++;
	else
		t->partial++;
	goto out;
fail:
	t->ready = false;
	t->errors++;
	dev_err_ratelimited(&t->panel.dbi.spi->dev, "update failed: %d\n", ret);
out:
	mutex_unlock(&t->lock);
	drm_dev_exit(idx);
}

static void enable(struct drm_simple_display_pipe *pipe,
		   struct drm_crtc_state *cs, struct drm_plane_state *ps)
{
	flush(pipe, ps, NULL);
}

static void update(struct drm_simple_display_pipe *pipe,
		   struct drm_plane_state *old)
{
	struct drm_crtc_state *cs = pipe->crtc.state;

	if (cs->active && !drm_atomic_crtc_needs_modeset(cs))
		flush(pipe, pipe->plane.state, old);
}

static void disable(struct drm_simple_display_pipe *pipe)
{
	struct turbo *t = from_pipe(pipe);
	int idx;

	if (!drm_dev_enter(&t->panel.drm, &idx))
		return;
	mutex_lock(&t->lock);
	/* Clear private content on DPMS off without power-cycling the panel. */
	if (t->ready) {
		struct drm_display_mode *m = &t->panel.mode;

		memset(t->panel.tx_buf, 0, FRAME_BYTES);
		t->window_valid = false;
		if (axis(t, 0x2a, 0, m->hdisplay) ||
		    axis(t, 0x2b, 0, m->vdisplay) ||
		    command(t, 0x2c, 0, NULL) ||
		    transfer(t, t->panel.tx_buf, FRAME_BYTES, true)) {
			command(t, 0x28, 0, NULL);
			t->ready = false;
			t->errors++;
		}
	}
	mutex_unlock(&t->lock);
	drm_dev_exit(idx);
}

static const struct drm_simple_display_pipe_funcs funcs = {
	.mode_valid = mipi_dbi_pipe_mode_valid,
	.enable = enable,
	.disable = disable,
	.update = update,
	.begin_fb_access = mipi_dbi_pipe_begin_fb_access,
	.end_fb_access = mipi_dbi_pipe_end_fb_access,
	.reset_plane = mipi_dbi_pipe_reset_plane,
	.duplicate_plane_state = mipi_dbi_pipe_duplicate_plane_state,
	.destroy_plane_state = mipi_dbi_pipe_destroy_plane_state,
};

DEFINE_DRM_GEM_DMA_FOPS(turbo_fops);
static const struct drm_driver turbo_driver = {
	.driver_features = DRIVER_GEM | DRIVER_MODESET | DRIVER_ATOMIC,
	.fops = &turbo_fops,
	DRM_GEM_DMA_DRIVER_OPS_VMAP,
	DRM_FBDEV_DMA_DRIVER_OPS,
	.name = "turbospi",
	.desc = "TurboSPI MHS35",
	.major = 0,
	.minor = 2,
};
static const struct drm_display_mode mode = { DRM_SIMPLE_MODE(480, 320, 73,
							      49) };

static int probe(struct spi_device *spi)
{
	struct device *dev = &spi->dev;
	struct turbo *t;
	struct drm_display_mode paced = mode;
	u32 divider;
	struct mipi_dbi *dbi;
	struct gpio_desc *dc;
	u32 rotation = 0;
	int ret;

	if (!spi_is_bpw_supported(spi, 16) || spi->max_speed_hz > 100000000 ||
	    spi->max_speed_hz < 10000000)
		return -EINVAL;
	t = devm_drm_dev_alloc(dev, &turbo_driver, struct turbo, panel.drm);
	if (IS_ERR(t))
		return PTR_ERR(t);
	mutex_init(&t->lock);
	t->words = devm_kmalloc(dev, 4 * sizeof(u16), GFP_KERNEL);
	if (!t->words)
		return -ENOMEM;
	dbi = &t->panel.dbi;
	dbi->reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(dbi->reset))
		return PTR_ERR(dbi->reset);
	dc = devm_gpiod_get(dev, "dc", GPIOD_OUT_LOW);
	if (IS_ERR(dc))
		return PTR_ERR(dc);
	ret = mipi_dbi_spi_init(spi, dbi, dc);
	if (ret)
		return ret;
	dbi->read_commands = NULL;
	device_property_read_u32(dev, "rotation", &rotation);
	/* Nominal compositor pacing, not panel scanout or hardware vblank. */
	divider = ALIGN(DIV_ROUND_UP(RP1_SYS_HZ, spi->max_speed_hz), 2);
	paced.clock = DIV_ROUND_CLOSEST(RP1_SYS_HZ / divider, 16000);
	ret = mipi_dbi_dev_init(&t->panel, &funcs, &paced, rotation);
	if (ret)
		return ret;
	drm_mode_config_reset(&t->panel.drm);
	spi_set_drvdata(spi, t);
	ret = drm_dev_register(&t->panel.drm, 0);
	if (ret)
		return ret;
	drm_client_setup_with_fourcc(&t->panel.drm, DRM_FORMAT_RGB565);
	return 0;
}

static void shutdown(struct spi_device *spi)
{
	struct turbo *t = spi_get_drvdata(spi);

	drm_atomic_helper_shutdown(&t->panel.drm);
	mutex_lock(&t->lock);
	if (t->ready && command(t, 0x28, 0, NULL))
		t->errors++;
	t->ready = false;
	mutex_unlock(&t->lock);
}

static void remove_panel(struct spi_device *spi)
{
	struct turbo *t = spi_get_drvdata(spi);

	drm_dev_unplug(&t->panel.drm);
	shutdown(spi);
}

static const struct of_device_id matches[] = { { .compatible =
							 "turbospi,mhs35" },
					       {} };
MODULE_DEVICE_TABLE(of, matches);
static const struct spi_device_id ids[] = { { "mhs35", 0 }, {} };
MODULE_DEVICE_TABLE(spi, ids);
static struct spi_driver turbo_spi = {
	.driver = {
		.name = "turbospi",
		.of_match_table = matches,
		.dev_groups = turbo_groups,
	},
	.id_table = ids,
	.probe = probe,
	.remove = remove_panel,
	.shutdown = shutdown,
};
module_spi_driver(turbo_spi);
MODULE_DESCRIPTION("TurboSPI RGB565 SPI bridge display");
MODULE_LICENSE("GPL");
