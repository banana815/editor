#ifndef CE_TEXT_RASTER_H
#define CE_TEXT_RASTER_H
#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>

/* Physical pixels per logical point on the current target, capped at 3.
 * Text geometry, including native composition and hit testing, stays in points. */
float ce_text_pixel_density(SDL_Renderer *renderer);
/* Discard device resources when the window changes pixel density or the
 * rendering device resets. Geometry and text objects stay valid. */
void ce_text_raster_reset(SDL_Renderer *renderer);
bool ce_draw_text(SDL_Renderer *renderer, TTF_Text *text, float x, float y);
/* 1 = drawn, 0 = use the caller's standard rendering path (nothing drawn),
 * -1 = SDL failed to submit a draw. */
int ce_draw_text_sharp(SDL_Renderer *renderer, TTF_Text *text, float x, float y);

#endif
