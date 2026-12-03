#ifndef APP_OUTLINE_STATE_H
#define APP_OUTLINE_STATE_H
#include <SDL3/SDL_rect.h>
#include <SDL3/SDL_mouse.h>
#include "document_outline.h"
#include "app_outline_context.h"
enum { OUTLINE_ROW_HEIGHT=44 };
/* The timer may hand focus to the writer before an earlier physical UP is
 * delivered. Keep the outline and manuscript positions for that one contact. */
typedef struct {
    int cursor,anchor,end,unit,applied_cursor,applied_anchor,applied_end;
    float scroll,sidebar_scroll;
    unsigned typing_mask;
    bool trailing,manual_scroll,editor_focus,keyboard,restore_input,sidebar,manual_sidebar,outline,focus_mode,valid;
} OutlineHoldPreview;
typedef struct {
    OutlineHoldPreview hold;
    CeOutline index;
    OutlineContext context;
    unsigned char *folded;
    size_t *visible, count, selected;
    const CeDocument *model;
    char *note;
    uint64_t revision, drag_revision, pressed_at, captured_at;
    SDL_MouseID pressed_mouse;
    bool valid, pointer, moved, handle, disclosure, after;
    bool header_pressed,hold_title,consume_release;
    size_t pressed, target;
    SDL_FRect pressed_list;
    float down_x, down_y, last_y, list_height;
} OutlineView;
#endif
