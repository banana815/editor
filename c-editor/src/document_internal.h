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

#include "document.h"
#include "cJSON.h"

/* Borrowed immutable document tree. Image scans walk validated content arrays. */
const cJSON *ce_document_root(const CeDocument *doc);
const cJSON *ce_document_block_node(const CeDocument *doc, size_t index);
bool ce_document_body_paragraph_at(const CeDocument *doc,size_t offset);
/* On a completed input-rule edit, replace its undo snapshot with the prepared
 * literal spelling. Takes ownership and cannot fail after the model/view swap. */
void ce_document_set_input_undo(CeDocument *doc,char *spelling);
/* Authoring fragments keep annotations. Publishing projects them separately. */
char *ce_document_cell_html(const cJSON *cell);
bool ce_document_read_cell_html(cJSON *cell,const char *html,char *error,size_t size);
cJSON *ce_document_read_table_html(const char *html,char *error,size_t size);
char *ce_document_table_source(const CeDocument *doc,size_t index);
bool ce_document_table_apply_source(CeDocument *doc,size_t index,const char *source);
bool ce_document_tree_has_image(const cJSON *node);
CeStyle ce_document_node_style(const cJSON *node,bool *supported);
/* Parsed fragment with ordered text and element children. Caller uses cJSON_Delete. */
cJSON *ce_document_parse_html_fragment(const char *html,char *error,size_t capacity);
CeFormat ce_document_detect_format(const char *data, CeFormat fallback);
/* The caller has checked the byte limit and UTF-8. The returned tree is owned. */
cJSON *ce_document_parse_markdown(const char *data, size_t size, char *error, size_t capacity);
cJSON *ce_document_parse_table_source(const char *data,size_t size,char *error,size_t capacity);
/* At a block edge return the whole block, otherwise its indexed inline span. */
const cJSON *ce_document_cut_node(const CeDocument *doc,size_t offset,size_t *start,size_t *end);
bool ce_document_citations_unique(cJSON *root,char *error,size_t size);
bool ce_document_json_equal(const cJSON *a,const cJSON *b,size_t *work);
#endif
