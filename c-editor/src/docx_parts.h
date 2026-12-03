#ifndef CE_DOCX_PARTS_H
#define CE_DOCX_PARTS_H
#include "bundle_archive.h"
#include "citation_process.h"
#include "publish_buffer.h"
#include "image_codec.h"

/* The exporter owns this working state for a single conversion. Relations
 * and number definitions contain XML children, body contains block nodes. */
typedef struct {
    PublishBuffer body, abstract_nums, nums, relationships;
    const CeCitationPrepared *snapshot;
    const CeBundleEntry *assets;
    size_t asset_count, link_count, drawing_count;
    CeImageInfo *image_info;
    char *error;
    size_t capacity;
} DocxParts;

bool docx_fail(DocxParts *parts,const char *reason);
bool docx_xml(PublishBuffer *out,const char *text,size_t length);
bool docx_external_link(DocxParts *parts,const char *url,size_t *id);
bool docx_picture_run(DocxParts *parts,const char *src,const char *alt,unsigned width);
bool docx_csl(DocxParts *parts,const char *citation_id);
bool docx_convert_xhtml(DocxParts *parts,const char *xhtml);
const char *docx_styles_xml(void);
#endif
