// SPDX-License-Identifier: GPL-2.0-only
#ifndef TURBOSPI_SCENE_H
#define TURBOSPI_SCENE_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <GLES3/gl3.h>

#define MUST(x)                                                                \
	do {                                                                   \
		if (!(x)) {                                                    \
			fprintf(stderr, "failed line %d: %s\n", __LINE__, #x); \
			perror("system");                                      \
			exit(1);                                               \
		}                                                              \
	} while (0)

static uint32_t marker(unsigned id)
{
	unsigned crc = 0;

	for (int i = 15; i >= 0; i--) {
		unsigned bit = ((crc >> 7) ^ (id >> i)) & 1;
		crc = ((crc << 1) & 255) ^ (bit ? 7 : 0);
	}
	return 0x2000000bU | ((id & 65535) << 4) | (crc << 20);
}

static GLuint program;
static GLint uniform_id;
static void shader(GLenum type, const char *source)
{
	GLuint s = glCreateShader(type);
	glShaderSource(s, 1, &source, NULL);
	glCompileShader(s);
	GLint ok;
	glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
	if (!ok) {
		char log[2048];
		glGetShaderInfoLog(s, sizeof log, NULL, log);
		fprintf(stderr, "%s\n", log);
	}
	MUST(ok);
	glAttachShader(program, s);
	glDeleteShader(s);
}
static void scene_init(int optical)
{
	glDisable(GL_DITHER);
	program = glCreateProgram();
	shader(GL_VERTEX_SHADER,
	       "#version 300 es\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.-1.,0.,1.);}");
	shader(GL_FRAGMENT_SHADER,
	       "#version 300 es\n"
	       "precision highp float; precision highp int;\n"
	       "uniform uint frame; uniform bool optical; out vec4 color;\n"
	       "void main() {\n"
	       "  vec2 p = gl_FragCoord.xy;\n"
	       "  uint id = optical ? ((frame >> 4u) & 65535u) : frame % 4096u;\n"
	       "  float t = float(id) * .041;\n"
	       "  vec2 q = (p - vec2(240.,160.)) / 160.;\n"
	       "  float r = length(q - .35 * vec2(sin(t),cos(t)));\n"
	       "  vec3 rgb = .5 + .5*cos(vec3(1.,3.,5.) + r*18. - 3.*t + sin(q.x*7.+t)*2.);\n"
	       "  float y = abs(p.y - 160.);\n"
	       "  bool band = optical ? min(y,min(abs(y-80.),abs(y-150.))) < 7. : y > 144.;\n"
	       "  if (band) rgb = vec3(float((frame >> uint(p.x/(optical ? 15. : 20.))) & 1u));\n"
	       "  color = vec4(rgb,1.);\n"
	       "}");
	glLinkProgram(program);
	GLint ok;
	glGetProgramiv(program, GL_LINK_STATUS, &ok);
	MUST(ok);
	glUseProgram(program);
	glUniform1i(glGetUniformLocation(program, "optical"), optical);
	uniform_id = glGetUniformLocation(program, "frame");
	MUST(uniform_id >= 0);
}

#endif
