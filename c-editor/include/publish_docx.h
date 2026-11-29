#ifndef CE_PUBLISH_DOCX_H
#define CE_PUBLISH_DOCX_H
#include "document_publish.h"
#include "image_store.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *title;
    const char *author;
} CeDocxOptions;
typedef struct {
    const char *title;
    const CeDocument *doc;
} CeDocxSection;

/* Caller frees the completed OOXML archive. Failure preserves both outputs.
 * Sections start on fresh pages. Optional titles label chapters in a multi-
 * section document and supply the default metadata title for a single sheet.
 * Provide freshly evaluated HTML for citation atoms. Images are local assets.
 * The ZIP, including its directory, is bounded to 128 MiB and 10,000 entries. */
bool ce_publish_docx(const CeDocxSection *sections, size_t section_count,
                     const CeDocxOptions *options, CePublishAtomHtml atom_html, void *atom_context,
                     CeImageStore *images, unsigned char **out, size_t *size,
                     char *error, size_t capacity);
#ifdef __cplusplus
}
#endif
#endif
