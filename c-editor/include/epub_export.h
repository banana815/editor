#ifndef CE_EPUB_EXPORT_H
#define CE_EPUB_EXPORT_H
#include "bundle_archive.h"
#include "document.h"

/* Build an EPUB 3 publication from the current document's trusted
 * CE_PUBLISH_XHTML fragment. Heading IDs are section-1, section-2, ...
 * in document order. Assets are the validated PNG/JPEG files referenced by
 * this body, named assets/<managed filename>. modified_utc is an ISO 8601
 * UTC timestamp of the form YYYY-MM-DDTHH:MM:SSZ. Caller owns successful
 * output via free(). No filesystem access; outputs are untouched on failure. */
bool ce_epub_export(const CeDocument *doc,const char *title,const char *xhtml_body,
                    const char *modified_utc,const CeBundleEntry *assets,size_t asset_count,
                    unsigned char **out,size_t *size,char *error,size_t capacity);
typedef struct {
    const char *title;
    const char *xhtml_body;
} CeEpubChapter;

/* Package trusted CE_PUBLISH_XHTML fragments in the supplied reading order.
 * Section IDs are chapter-local and image URLs are assets/<managed filename>.
 * Navigation is read from each fragment, so source documents may be released.
 * Every chapter gets its own file and TOC entry, even if titles are identical.
 * Identical resources in the shared list are stored once. Conflicting bytes
 * under one name fail the export. The input data stays owned by the caller. */
bool ce_epub_export_book(const char *title,const CeEpubChapter *chapters,size_t chapter_count,
                         const char *modified_utc,const CeBundleEntry *assets,size_t asset_count,
                         unsigned char **out,size_t *size,char *error,size_t capacity);
#endif
