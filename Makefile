KDIR ?= /lib/modules/$(shell uname -r)/build
CFLAGS += -Wall -Wextra -O3 -std=gnu11
.PHONY: all module clean
all: module driver/turbospi.dtbo bench/baseline bench/flip
module:
	$(MAKE) -C $(KDIR) M=$(CURDIR)/driver modules
driver/turbospi.dtbo: driver/turbospi-overlay.dts
	dtc -Wno-unique_unit_address -@ -I dts -O dtb -o $@ $<
bench/flip: bench/flip.c bench/scene.h
	$(CC) $(CFLAGS) $< -o $@ $(shell pkg-config --cflags --libs libdrm gbm egl glesv2)
clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR)/bench/clock_query clean
	$(MAKE) -C $(KDIR) M=$(CURDIR)/driver clean
	$(RM) driver/turbospi.dtbo bench/baseline bench/flip bench/pio_sink bench/pio_loop bench/preview bench/color
bench/pio_sink: bench/pio_sink.c
	$(CC) $(CFLAGS) $< -o $@ $(shell pkg-config --cflags --libs libpio)
.PHONY: clock-query
clock-query:
	$(MAKE) -C $(KDIR) M=$(CURDIR)/bench/clock_query modules
bench/pio_loop: bench/pio_loop.c bench/scene.h bench/offscreen.h bench/group.h
	$(CC) $(CFLAGS) $< -o $@ $(shell pkg-config --cflags --libs libpio egl glesv2)
bench/preview: bench/preview.c bench/scene.h
	$(CC) $(CFLAGS) $< -o $@ $(shell pkg-config --cflags --libs sdl2 glesv2)
bench/color: bench/color.c bench/scene.h bench/offscreen.h
	$(CC) $(CFLAGS) $< -o $@ $(shell pkg-config --cflags --libs egl glesv2) -lm
