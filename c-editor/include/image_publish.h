#ifndef CE_IMAGE_PUBLISH_H
#define CE_IMAGE_PUBLISH_H
#include "image_store.h"
#include "document_publish.h"
char *ce_image_publish_url(void *store,const struct cJSON *node,char *error,size_t capacity);
bool ce_image_publish_bundle(const CeDocument *,CePublishFormat,CePublishAtomHtml,void *,CeImageStore *,unsigned char **,size_t *,char *,size_t);
bool ce_image_publish_bundle_styled(const CeDocument *,CePublishFormat,CePublishAtomHtml,void *,CeImageStore *,
                                    const char *title,CeExportStyle,const char *custom_css,unsigned char **,size_t *,char *,size_t);
/* Verify managed name, digest, extension and decoded content before packaging. */
bool ce_image_publish_read(CeImageStore *store,const char *uri,unsigned char **bytes,size_t *size,
                           CeImageInfo *info,unsigned char **pixels,char *error,size_t capacity);
#endif
