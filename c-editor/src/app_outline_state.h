#ifndef APP_OUTLINE_STATE_H
#define APP_OUTLINE_STATE_H
#include <SDL3/SDL_rect.h>
#include "document_outline.h"
#include "app_outline_context.h"
enum { OUTLINE_ROW_HEIGHT=44 };
typedef struct {
    CeOutline index;
    OutlineContext context;
    unsigned char *folded;
    size_t *visible, count, selected;
    const CeDocument *model;
    char *note;
    uint64_t revision, drag_revision, pressed_at;
    bool valid, pointer, moved, handle, disclosure, after;
    bool header_pressed,hold_title,consume_release;
    size_t pressed, target;
    SDL_FRect pressed_list;
    float down_x, down_y, last_y, list_height;
} OutlineView;
#endif
