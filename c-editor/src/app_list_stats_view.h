#ifndef CE_APP_LIST_STATS_VIEW_H
#define CE_APP_LIST_STATS_VIEW_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    size_t checked,total;
    uint64_t included,skipped,characters,words,paragraphs,reading_minutes;
    const char *error,*skipped_name,*skipped_reason;
} CeListStatsView;

enum { MANAGER_LIST_STATS=4 };
typedef enum { STATS_TEXT,STATS_ALL,STATS_REFRESH,STATS_CLOSE,STATS_BUTTONS } StatsControl;
typedef struct {
    bool include_material,restore_input;
    StatsControl focus,pressed;
    SDL_FRect body,buttons[STATS_BUTTONS];
    TTF_Text *scope,*detail;
    int scope_height,detail_height;
    float content_height;
} ListStatsPanel;
#endif
