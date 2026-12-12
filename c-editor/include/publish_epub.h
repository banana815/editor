#ifndef CE_PUBLISH_EPUB_H
#define CE_PUBLISH_EPUB_H
#include "document_publish.h"
#include "image_store.h"

typedef struct {
    const char *title, *author, *language; /* Defaults: Note Lab, no author, zh-CN. */
    CeExportStyle style;
    const char *custom_css;
} CeEpubOptions;
typedef struct {
    const char *title;
    const CeDocument *doc;
} CePublishEpubChapter;

/* Caller frees the returned ZIP STORE archive (128 MiB / 10,000 entries).
 * Failure preserves both outputs. Chapter order is spine order. The TOC
 * includes visible H1/H2 headings. Images are shared by content digest, BMPs
 * are published as PNGs and the first illustration is the EPUB cover image.
 * Supply the same fresh citation resolver used by ce_document_publish. */
bool ce_publish_epub(const CePublishEpubChapter *chapters, size_t chapter_count,
                     const CeEpubOptions *options, CePublishAtomHtml atom_html, void *atom_context,
                     CeImageStore *images, unsigned char **out, size_t *size, char *error, size_t capacity);
#endif
