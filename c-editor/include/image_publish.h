#ifndef CE_IMAGE_PUBLISH_H
#define CE_IMAGE_PUBLISH_H
#include "image_store.h"
#include "document_publish.h"
#include "bundle_archive.h"
char *ce_image_publish_url(void *store,const struct cJSON *node,char *error,size_t capacity);
/* Optional conversion of a decoded BMP to a malloc-owned PNG for readers
 * which accept only EPUB core image types. Other image bytes stay original. */
typedef bool (*CePublishPng)(const CeImageInfo *info,unsigned char *rgba,
                             unsigned char **png,size_t *size,char *error,size_t capacity);
/* Returns a malloc-owned article fragment. Initialize the shared asset set to
 * zero, then reuse it for chapters in the same publication. A failed chapter
 * preserves previous entries. The caller frees the set with ce_bundle_free. */
char *ce_image_publish_resources(const CeDocument *,CePublishFormat,CePublishAtomHtml,void *,
                                 CeImageStore *,CePublishPng,CeBundle *,char *,size_t);
bool ce_image_publish_bundle(const CeDocument *,CePublishFormat,CePublishAtomHtml,void *,CeImageStore *,unsigned char **,size_t *,char *,size_t);
bool ce_image_publish_bundle_styled(const CeDocument *,CePublishFormat,CePublishAtomHtml,void *,CeImageStore *,
                                    const char *title,CeExportStyle,const char *custom_css,unsigned char **,size_t *,char *,size_t);
/* Verify managed name, digest, extension and decoded content before packaging. */
bool ce_image_publish_read(CeImageStore *store,const char *uri,unsigned char **bytes,size_t *size,
                           CeImageInfo *info,unsigned char **pixels,char *error,size_t capacity);
#endif
