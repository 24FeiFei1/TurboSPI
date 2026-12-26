// SPDX-License-Identifier: GPL-2.0-only
#ifndef TURBOSPI_GROUP_H
#define TURBOSPI_GROUP_H

// Chronological bit indices start at the most significant bit of a pixel.
// The number of useful bits in one DMA word identifies the packing layout.
static unsigned group;
static int quad_sdr, echo_width;
static unsigned group_words;
static GLuint pack_program, scene_tex, pack_fb, pack_rb;
enum { STRIDE = 256 };

static unsigned bit_at(const uint32_t *words, unsigned bit)
{
	unsigned k = bit % group;

	if (group == 28)
		k = k / 2 + (k & 1) * 14;
	if (group == 24)
		k = 4 * (k / 3) + k % 3 + (k % 3 != 0);
	return words[bit / group] >> k & 1;
}

static void group_init(void)
{
	GLuint scene_program = program;
	GLint ok;

	group_words = (payload * 8 + group - 1) / group;
	glGenTextures(1, &scene_tex);
	glBindTexture(GL_TEXTURE_2D, scene_tex);
	glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
			       GL_TEXTURE_2D, scene_tex, 0);
	MUST(glCheckFramebufferStatus(GL_FRAMEBUFFER) ==
	     GL_FRAMEBUFFER_COMPLETE);
	glGenFramebuffers(1, &pack_fb);
	glBindFramebuffer(GL_FRAMEBUFFER, pack_fb);
	glGenRenderbuffers(1, &pack_rb);
	glBindRenderbuffer(GL_RENDERBUFFER, pack_rb);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, STRIDE,
			      (group_words + STRIDE - 1) / STRIDE);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
				  GL_RENDERBUFFER, pack_rb);
	MUST(glCheckFramebufferStatus(GL_FRAMEBUFFER) ==
	     GL_FRAMEBUFFER_COMPLETE);
	program = glCreateProgram();
	shader(GL_VERTEX_SHADER, "#version 300 es\nvoid main(){vec2 "
				 "p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_"
				 "Position=vec4(p*2.-1.,0.,1.);}");
	shader(
	    GL_FRAGMENT_SHADER,
	    "#version 300 es\n"
	    "precision highp float; precision highp int;\n"
	    "uniform highp sampler2D src; uniform uint bpp, span;\n"
	    "out vec4 result;\n"
	    "uint pixel(uint n){\n"
	    "  if (n>=153600u) return 0u;\n"
	    "  uvec3 "
	    "c=uvec3(texelFetch(src,ivec2(n%480u,n/480u),0).rgb*255.+.5);\n"
	    "  if (bpp==16u) return ((c.r>>3)<<11)|((c.g>>2)<<5)|(c.b>>3);\n"
	    "  if (bpp==18u) return ((c.r>>2)<<12)|((c.g>>2)<<6)|(c.b>>2);\n"
	    "  return (c.r<<16)|(c.g<<8)|c.b;\n"
	    "}\n"
	    "uint lane(uint x){\n"
	    "  x &= 0x55555555u;\n"
	    "  x=(x|(x>>1))&0x33333333u;\n"
	    "  x=(x|(x>>2))&0x0f0f0f0fu;\n"
	    "  x=(x|(x>>4))&0x00ff00ffu;\n"
	    "  return (x|(x>>8))&0xffffu;\n"
	    "}\n"
	    "void main(){\n"
	    "  uint i=(uint(gl_FragCoord.y)*256u+uint(gl_FragCoord.x))*span;\n"
	    "  uint n=i/bpp, a=bpp-i%bpp;\n"
	    "  uint x=pixel(n)<<(32u-a);\n"
	    "  if(a+bpp>=32u) x|=pixel(n+1u)>>(a+bpp-32u);\n"
	    "  else { x|=pixel(n+1u)<<(32u-a-bpp); "
	    "x|=pixel(n+2u)>>(a+2u*bpp-32u); }\n"
	    "  x=((x&0x55555555u)<<1)|((x>>1)&0x55555555u);\n"
	    "  x=((x&0x33333333u)<<2)|((x>>2)&0x33333333u);\n"
	    "  x=((x&0x0f0f0f0fu)<<4)|((x>>4)&0x0f0f0f0fu);\n"
	    "  x=((x&0x00ff00ffu)<<8)|((x>>8)&0x00ff00ffu);\n"
	    "  x=(x<<16)|(x>>16);\n"
	    "  if(span==28u) x=(lane(x)&16383u)|((lane(x>>1)&16383u)<<14);\n"
	    "  if(span==24u){\n"
	    "    uint y=0u;\n"
	    "    for(uint k=0u;k<8u;k++){\n"
	    "      uint v=(x>>(k*3u))&7u;\n"
	    "      y|=((v&1u)|((v&6u)<<1))<<(k*4u);\n"
	    "    }\n"
	    "    x=y;\n"
	    "  }\n"
	    "  result=vec4(uvec4(x,x>>8,x>>16,x>>24)&255u)/255.;\n"
	    "}");
	glLinkProgram(program);
	glGetProgramiv(program, GL_LINK_STATUS, &ok);
	MUST(ok);
	pack_program = program;
	glUseProgram(program);
	glUniform1ui(glGetUniformLocation(program, "bpp"), depth);
	glUniform1ui(glGetUniformLocation(program, "span"), group);
	program = scene_program;
}

static void group_close(void)
{
	glDeleteProgram(pack_program);
	glDeleteRenderbuffers(1, &pack_rb);
	glDeleteFramebuffers(1, &pack_fb);
	glDeleteTextures(1, &scene_tex);
}

static int group_render(unsigned id, int check)
{
	const unsigned rows[] = {10, 80, 160, 240, 310};
	const unsigned height = (group_words + STRIDE - 1) / STRIDE;
	uint32_t *out = spread[id & 1] + sink;

	if (sink)
		out[-1] = group_words - 1;
	uint32_t code = marker(id);

	glBindFramebuffer(GL_FRAMEBUFFER, fb);
	glViewport(0, 0, W, H);
	glUseProgram(program);
	glUniform1ui(uniform_id, code);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	if (check)
		glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
	glBindFramebuffer(GL_FRAMEBUFFER, pack_fb);
	glViewport(0, 0, STRIDE, height);
	glUseProgram(pack_program);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	glReadPixels(0, 0, STRIDE, height, GL_RGBA, GL_UNSIGNED_BYTE, out);
	MUST(glGetError() == GL_NO_ERROR);
	if (check) {
		for (unsigned i = 0; i < W * H; i++) {
			const uint8_t *p = rgba[i];
			unsigned v = depth == 16
					 ? (((unsigned)p[0] >> 3) << 11) |
					       ((p[1] >> 2) << 5) | (p[2] >> 3)
					 : rgb(i);
			for (unsigned j = 0; j < depth; j++)
				MUST(bit_at(out, i * depth + j) ==
				     (v >> (depth - 1 - j) & 1));
		}
		for (unsigned i = payload * 8; i < group_words * group; i++)
			MUST(!bit_at(out, i));
	}
	for (unsigned r = 0; r < 5; r++)
		for (unsigned b = 0; b < 32; b++) {
			unsigned pos = (rows[r] * W + b * 15 + 7) * depth;
			for (unsigned j = 0; j < depth; j++)
				MUST(bit_at(out, pos + j) == (code >> b & 1));
		}
	return 0;
}

// Autopull is off. Only PULL and the final IN can stall. The symbol
// path returns each shifted symbol. Other paths echo a saved word.
static unsigned group_code(uint16_t *code)
{
	unsigned n = 0;

	code[n++] = pio_encode_pull(false, true);
	if (sink) {
		// A frame counter and one RX token replace the full return stream.
		code[n++] = pio_encode_out(pio_x, 32);
		code[n++] = pio_encode_pull(false, true);
		for (int i = 0; i < 8; i++) {
			code[n++] = pio_encode_out(pio_null, 4);
			code[n++] = i == 7 ? pio_encode_jmp_x_dec(2) :
					    pio_encode_nop();
		}
		code[n++] = pio_encode_in(pio_x, 32);
		return n;
	}
	if (echo_width) {
		for (int i = 0; i < 32 / echo_width; i++) {
			code[n++] = pio_encode_out(pio_x, echo_width);
			code[n++] = pio_encode_in(pio_x, echo_width);
		}
		return n;
	}
	if (group == 28) {
		for (int i = 0; i < 14; i++) {
			code[n++] = pio_encode_mov(i ? pio_y : pio_x, pio_osr);
			code[n++] = pio_encode_out(pio_null, 1);
		}
	} else {
		code[n++] = pio_encode_mov(pio_x, pio_osr);
		if (group == 32 && !quad_sdr) {
			for (int i = 0; i < 16; i++)
				code[n++] = pio_encode_out(pio_null, 2);
		} else {
			unsigned width = group == 30 ? 3 : 4;
			for (unsigned i = 0; i < 32 / width; i++) {
				code[n++] = pio_encode_out(pio_null, width);
				code[n++] = pio_encode_nop();
			}
		}
	}
	code[n++] = pio_encode_in(pio_x, 32);
	return n;
}

// Insert TX starvation before DMA. Each input must produce exactly one
// response, even when the next word is delayed by several milliseconds.
static int group_starve(PIO p, unsigned sm)
{
	for (unsigned i = 1; i <= 32; i++) {
		uint32_t v = i * 2654435761u;

		usleep(125u * i);
		if (!pio_sm_is_rx_fifo_empty(p, sm))
			return -1;
		if (sink) {
			pio_sm_put(p, sm, 0);
			usleep(125);
			if (!pio_sm_is_rx_fifo_empty(p, sm))
				return -1;
		}
		pio_sm_put(p, sm, v);
		double limit = now() + 0.1;
		while (pio_sm_is_rx_fifo_empty(p, sm))
			if (now() > limit)
				return -1;
		if (pio_sm_get(p, sm) != (sink ? UINT32_MAX : echo_width == 3 ? v << 2 : v))
			return -1;
	}
	return 0;
}
#endif
