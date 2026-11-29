#ifndef CE_WRITING_INTERNAL_H
#define CE_WRITING_INTERNAL_H
#include "writing_store.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Locale-independent scalar and word classification shared by writing tools. */
uint32_t ce_writing_next_scalar(const char *text, size_t length, size_t *offset);
bool ce_writing_whitespace(uint32_t c);
bool ce_writing_visible(uint32_t c);
bool ce_writing_combining(uint32_t c);
bool ce_writing_cjk(uint32_t c);
bool ce_writing_separator(uint32_t c);

static inline int64_t writing_utc_day(int64_t seconds) {
    return seconds / 86400 - (seconds % 86400 < 0);
}
/* Fixed-width Gregorian UTC timestamp for publication metadata. */
bool ce_writing_utc_timestamp(int64_t seconds,char out[21]);

/* Validate recognized writing sidecars in a workspace bundle before committing
 * its contents. Other relative paths belong to their respective owners. */
bool ce_writing_validate_sidecar(const char *relative,const char *bytes,size_t size,char *error,size_t capacity);

/* Borrow a space-trimmed token, retaining its punctuation for the Manager's tag prompt. */
typedef struct { const char *text; size_t length; } WritingTag;
/* NoteStore lists are already in portable filename order. */
typedef struct { size_t index; int32_t order; bool pinned; } WritingArticleRow;
static inline int ce_writing_compare_rows(const void *left,const void *right) {
    const WritingArticleRow *a=left,*b=right;
    if(a->pinned!=b->pinned) return a->pinned?-1:1;
    if(a->order!=b->order) return a->order<b->order?-1:1;
    return a->index<b->index?-1:a->index>b->index;
}
bool ce_writing_next_tag(const char **cursor,WritingTag *tag);
/* Read one validated snapshot for the Manager. Pass NULL for out to validate/count only.
 * The caller frees a returned array. */
bool ce_writing_filter_list(const CeWritingStore *store,CeSmartFilter **out,size_t *count);
/* Prepare inherited metadata and the normal reorder together, then create
 * exclusively and commit one catalog. NOTE_EXISTS permits a naming retry. */
NoteResult ce_writing_create_sibling(CeWritingStore *store,NoteStore *notes,const char *name,
                                     const char *data,const CeArticleInfo *info,
                                     const char *const *order,size_t count);

#endif
