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
#endif
