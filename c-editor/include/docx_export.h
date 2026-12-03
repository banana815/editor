#ifndef CE_DOCX_EXPORT_H
#define CE_DOCX_EXPORT_H
#include "citation_process.h"
#include "image_publish.h"

/* Export a single editable Word document. A manuscript with citation nodes
 * requires the matching freshly prepared snapshot and its private document.
 * A NULL snapshot is sufficient for prose. Images come from the managed store.
 * Success returns a malloc-owned ZIP. Failure leaves both outputs untouched. */
bool ce_docx_export(const CeDocument *document,const CeCitationPrepared *snapshot,const char *title,
                    CeImageStore *images,CePublishPng to_png,unsigned char **out,size_t *size,
                    char *error,size_t capacity);
#endif
