#ifndef CE_DOCUMENT_INTERNAL_H
#define CE_DOCUMENT_INTERNAL_H

#include "document.h"
#include "cJSON.h"

/* Borrowed until the next document mutation. The strict variant validates
 * the complete tree against the additional limits used by citations. */
const cJSON *ce_document_root(const CeDocument *doc);
const cJSON *ce_document_strict_root(const CeDocument *doc);
const cJSON *ce_document_block_node(const CeDocument *doc,size_t index);
/* Borrow the canonical bytes when available, including after every successful import. */
const char *ce_document_cached_json(const CeDocument *doc);
/* Style at an offset and its exclusive span boundary, or the end of the
 * unstyled gap. At or beyond the end of the text, end is the text length. */
CeStyle ce_document_style_run(const CeDocument *doc,size_t offset,size_t *end);
/* Replace a live article with a distinct freshly imported document, including
 * its savepoint. This does not allocate. Only free the candidate afterwards. */
void ce_document_take_import(CeDocument *live,CeDocument *imported);
/* Commit a distinct private candidate as one edit. On success its storage
 * may have moved into live; the caller must then only free the candidate. */
bool ce_document_commit_candidate(CeDocument *live,CeDocument *candidate);

#endif
