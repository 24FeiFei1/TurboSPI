// SPDX-License-Identifier: GPL-2.0-only
// Display the marker scene without displacing the desktop DRM master.
#include <string.h>
#include <time.h>
#include <SDL.h>
#include "scene.h"

static double seconds(clockid_t clock)
{
	struct timespec ts;
	clock_gettime(clock, &ts);
	return ts.tv_sec + ts.tv_nsec * 1e-9;
}

int main(int argc, char **argv)
{
	SDL_Window *win;
	SDL_GLContext ctx;
	SDL_Event event;
	const char *renderer;
	int w, h, submitted = 0;
	char *end;
	long n;

	enum quantizer mode = NATIVE;

	if (argc == 3) {
		if (!strcmp(argv[2], "bayer"))
			mode = BAYER;
		else if (!strcmp(argv[2], "nearest"))
			mode = NEAREST;
		else
			return 2;
	} else if (argc != 2)
		return 2;
	n = strtol(argv[1], &end, 10);
	if (n < 1 || n > 65535 || *end)
		return 2;
	MUST(!SDL_Init(SDL_INIT_VIDEO));
	atexit(SDL_Quit);
	MUST(!strcmp(SDL_GetCurrentVideoDriver(), "wayland"));
	MUST(!SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
				  SDL_GL_CONTEXT_PROFILE_ES));
	MUST(!SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3));
	MUST(!SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0));
	win = SDL_CreateWindow(
		"TurboSPI optical preview", SDL_WINDOWPOS_CENTERED,
		SDL_WINDOWPOS_CENTERED, 480, 320,
		SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN_DESKTOP);
	MUST(win);
	ctx = SDL_GL_CreateContext(win);
	MUST(ctx);
	MUST(!SDL_GL_SetSwapInterval(1));
	SDL_GL_GetDrawableSize(win, &w, &h);
	MUST(w == 480 && h == 320);
	renderer = (const char *)glGetString(GL_RENDERER);
	MUST(renderer && strstr(renderer, "V3D"));
	printf("renderer=%s size=%dx%d\n", renderer, w, h);
	SDL_ShowCursor(SDL_DISABLE);
	glViewport(0, 0, w, h);
	scene_init(1, mode, 0);
	double start = seconds(CLOCK_MONOTONIC);
	double cpu = seconds(CLOCK_PROCESS_CPUTIME_ID);
	for (int id = 1; id <= n; id++) {
		while (SDL_PollEvent(&event))
			if (event.type == SDL_QUIT ||
			    (event.type == SDL_KEYDOWN &&
			     event.key.keysym.sym == SDLK_ESCAPE))
				goto done;
		glUniform1ui(uniform_id, marker(id));
		glDrawArrays(GL_TRIANGLES, 0, 3);
		MUST(glGetError() == GL_NO_ERROR);
		SDL_GL_SwapWindow(win);
		submitted++;
	}
done:
	cpu = seconds(CLOCK_PROCESS_CPUTIME_ID) - cpu;
	double elapsed = seconds(CLOCK_MONOTONIC) - start;
	printf("wayland_submissions=%d seconds=%.6f task_cpu_pct=%.3f\n",
	       submitted, elapsed, 100 * cpu / elapsed);
	glDeleteProgram(program);
	SDL_GL_DeleteContext(ctx);
	SDL_DestroyWindow(win);
	return submitted == n ? 0 : 1;
}
