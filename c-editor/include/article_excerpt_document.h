#ifndef CE_ARTICLE_EXCERPT_DOCUMENT_H
#define CE_ARTICLE_EXCERPT_DOCUMENT_H
#include "document.h"
#include "zotero.h"

/* Prepare a new Note Lab JSON manuscript from a nonempty, scalar-aligned
 * selection. Carries its block ancestry and standard citation settings.
 * The optional library provides the same saved source fallback as normal
 * citation processing. Source and its undo history remain untouched.
 * Initialize *json to NULL or a live malloc-owned string. Success replaces it.
 * Failure preserves it. */
bool ce_article_excerpt_document(const CeDocument *source,size_t start,size_t end,
    const CeZoteroLibrary *library,char **json,char *error,size_t capacity);
#endif
