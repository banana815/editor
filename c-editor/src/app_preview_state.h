#ifndef APP_PREVIEW_STATE_H
#define APP_PREVIEW_STATE_H
#include "rich_layout.h"
#include "citation_session.h"
typedef struct {
    bool open,mobile,valid,pointer,moved;
    bool choose_initial,preset_explicit,keyboard,restore_input,focus_visible,paint_valid;
    int pressed_control,keyboard_control,paint_height;
    float paint_scroll;
    CeRichLayout *layout;
    CeDocument *document;
    CeCitationPrepared *snapshot;
    SDL_Texture *texture;
    SDL_FRect area,viewport,buttons[4];
    float width,scroll,scale,last_y,down_x,down_y,font_size;
    int texture_width,texture_height;
    uint64_t revision,citation_revision,images_revision;
    char *notes_root,*article;
    const CeDocument *model;
    size_t images,links,code;
    char error[512];
    uint64_t library_revision;
    TTF_Font *base_font,*fallback_font;
    Uint32 base_generation,fallback_generation;
    size_t anchor_offset;
    float anchor_delta,anchor_scroll;
    bool anchor_valid;
    TTF_Text *error_detail;
    SDL_FRect error_view;
    float error_scroll;
} BlogPreview;
#endif
