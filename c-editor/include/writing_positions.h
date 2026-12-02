#ifndef CE_WRITING_POSITIONS_H
#define CE_WRITING_POSITIONS_H

#include "note_store.h"
#include <stdbool.h>
#include <stdint.h>

#define CE_POSITION_COUNT 16

typedef struct CeWritingPosition {
    uint64_t fingerprint;
    size_t length;
    int cursor,highlight1,highlight2,anchor;
    float anchor_delta;
    bool trailing,manual,caret_visible;
} CeWritingPosition;

typedef struct {
    char name[256];
    CeWritingPosition position;
} CeWritingPositionEntry;

typedef struct CeWritingPositions {
    CeWritingPositionEntry entries[CE_POSITION_COUNT];
    size_t count;
    NoteStore sidecar;
    bool dirty,writable;
} CeWritingPositions;

/* Zero-init before first use. Opening any root replaces the previous in-memory
 * state. Missing state succeeds with an empty session. Corrupt/unreadable files
 * return false with an empty usable session. An unknown version or read error
 * blocks on-disk replacement. Close releases resources without an implicit write. */
bool ce_positions_open(CeWritingPositions *state,const char *notes_root);
void ce_positions_close(CeWritingPositions *state);

/* Hash the exact committed UTF-8 bytes, independent of platform byte order.
 * The result is a change detector, not a security or integrity signature. */
uint64_t ce_positions_fingerprint(const char *text,size_t length);
/* Borrowed results remain valid until the next mutation or close. NULL means
 * there is no corresponding entry. The first MRU entry is the active note. */
const char *ce_positions_active(const CeWritingPositions *state);
const CeWritingPosition *ce_positions_find(const CeWritingPositions *state,const char *name);
/* Offsets are UTF-8 byte offsets into text of length <= INT_MAX. No selection
 * uses two -1 highlights. The caller checks unchanged text and UTF-8 boundaries
 * before moving its caret. Return true only if content or MRU order changed. */
bool ce_positions_remember(CeWritingPositions *state,const char *name,const CeWritingPosition *position);
void ce_positions_forget(CeWritingPositions *state,const char *name);
/* Write only dirty state to .notelab-recovery/positions.json. Failure leaves
 * the in-memory entries and dirty flag intact for later use or retry. */
bool ce_positions_flush(CeWritingPositions *state);
#endif
