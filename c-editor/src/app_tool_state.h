#ifndef CE_APP_TOOL_STATE_H
#define CE_APP_TOOL_STATE_H
#include "document.h"

typedef enum { TOOL_OFF, TOOL_ON, TOOL_MIXED, TOOL_DISABLED } ToolState;

/* Workspace session revisions also change when recovery replaces the entire
 * document. Store only scalar values, never borrowed blocks, spans or strings. */
typedef struct {
    uint64_t revision,session;
    int cursor;
    bool can_move_up,can_move_down,image,sentence_checked;
    size_t sentence_start,sentence_end;
} ToolCaret;
typedef struct {
    uint64_t revision,session;
    size_t start,end;
    unsigned any_marks,uniform_marks,blocks,alignments;
    bool has_text,convertible,has_list;
    ToolCaret caret;
} ToolSelection;
#endif
