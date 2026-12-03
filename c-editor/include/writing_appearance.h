#ifndef CE_WRITING_APPEARANCE_H
#define CE_WRITING_APPEARANCE_H
#include "note_store.h"
#include <stdbool.h>

enum { CE_WRITING_FONT_MIN=14, CE_WRITING_FONT_DEFAULT=20, CE_WRITING_FONT_MAX=36 };
typedef struct {
    int font_points,typewriter_band; /* Band -1, 0, +1 means upper, middle, lower. */
    int column_width,line_spacing; /* Narrow/compact -1, standard 0, wide/loose +1. */
    bool typewriter,paragraph_focus,dark,line_marker,sentence_focus,sort_modified;
} CeWritingAppearance;
typedef struct {
    NoteStore sidecar;
    CeWritingAppearance value;
    bool writable;
} CeAppearanceStore;

/* Zero-initialize the store. Open the original notes root, even when restoring
 * an alternate content directory. Missing state supplies the writing defaults.
 * An unreadable, unsupported or malformed file supplies defaults and returns
 * false; the file remains protected. Reads and close do not create a file. */
bool ce_appearance_open(CeAppearanceStore *store,const char *base_notes_root);
void ce_appearance_close(CeAppearanceStore *store);
/* Call after an explicit appearance action. Unchanged settings do not write.
 * Atomic failure leaves persisted settings and store->value untouched. */
bool ce_appearance_save(CeAppearanceStore *store,const CeWritingAppearance *value);
bool ce_appearance_equal(const CeWritingAppearance *a,const CeWritingAppearance *b);
#endif
