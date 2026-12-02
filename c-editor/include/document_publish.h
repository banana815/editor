#ifndef CE_DOCUMENT_PUBLISH_H
#define CE_DOCUMENT_PUBLISH_H
#include "document.h"
struct cJSON;
typedef enum { CE_PUBLISH_MARKDOWN, CE_PUBLISH_HTML, CE_PUBLISH_XHTML } CePublishFormat;
/* Atom HTML must come from newly evaluated authoritative sources, never from
 * imported render-cache attributes. Return malloc-owned safe HTML or fail.
 * For CE_PUBLISH_XHTML the fragment must also be well-formed XML in the
 * XHTML namespace. The serializer never trusts imported render caches. */
typedef char *(*CePublishAtomHtml)(void *context, const struct cJSON *atom,
                                 char *error, size_t capacity);
/* Shared UTF-8 HTML wrapper and offline blog stylesheet; malloc-owned. */
char *ce_document_publish_html_page(const char *body);
typedef char *(*CePublishImageUrl)(void *context,const struct cJSON *image,char *error,size_t capacity);
char *ce_document_publish_images(const CeDocument *,CePublishFormat,CePublishAtomHtml,void *,CePublishImageUrl,void *,char *,size_t);
/* Read-only publication, not a lossless archive: source metadata is omitted.
 * Unknown nodes/marks, unsafe URLs/CSS and invalid structures fail explicitly.
 * Markdown uses inline HTML for marks without a faithful Markdown equivalent,
 * aligned blocks and evaluated citations. HTML is a pasteable body fragment.
 * XHTML is a body fragment for a caller-provided XHTML namespace. Headings
 * receive section-1, section-2, ... IDs in document order. XML 1.0 errors
 * in any emitted text, attribute or resolved fragment fail the whole export.
 * Input/output each bounded to 16 MiB, nesting to 64. Result uses free(). */
char *ce_document_publish(const CeDocument *document, CePublishFormat format,
                          CePublishAtomHtml atom_html, void *context,
                          char *error, size_t capacity);
#endif
