#ifndef CE_APP_SAVED_FILTERS_PANEL_H
#define CE_APP_SAVED_FILTERS_PANEL_H

typedef enum {
    FILTER_LIST, FILTER_DETAIL, FILTER_ADD, FILTER_APPLY, FILTER_UPDATE, FILTER_DELETE,
    FILTER_CLOSE, FILTER_CANCEL, FILTER_CONFIRM, FILTER_CONTROLS
} SavedFilterControl;

typedef struct {
    CeWritingFilterList list;
    size_t selected,pressed_row,layout_selected,layout_count;
    bool return_manager,confirm_delete,confirm_update,laid_out;
    SavedFilterControl focus,pressed;
    SDL_FRect controls[FILTER_CONTROLS];
    float scroll,previous_scroll,detail_scroll,detail_height,press_scroll;
    TTF_Text *detail_text;
} SavedFiltersPanel;
#endif
