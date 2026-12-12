#include "image_publish.h"
#include "bundle_archive.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *image_uri(const cJSON *node) {
    const cJSON *a=cJSON_GetObjectItemCaseSensitive(node,"attrs"),*v=cJSON_GetObjectItemCaseSensitive(a,"src");
    return cJSON_IsString(v)?v->valuestring:NULL;
}
bool ce_image_publish_read(CeImageStore *store,const char *uri,unsigned char **bytes,size_t *size,
                           CeImageInfo *info,unsigned char **pixels,char *error,size_t capacity) {
    unsigned char *data=NULL,*decoded=NULL;
    size_t length=0;
    if(!bytes || !size) {
        if(error && capacity) snprintf(error,capacity,"缺少图片输出参数");
        return false;
    }
    if(!ce_image_store_read(store,uri,&data,&length)) {
        if(error && capacity) snprintf(error,capacity,"%s",store?store->error:"缺少图片资源库");
        return false;
    }
    CeImageInfo image;
    if(!ce_image_decode(data,length,&image,pixels?&decoded:NULL,error,capacity)) { free(data); return false; }
    if(strcmp(ce_image_asset_name(uri)+65,image.extension)) {
        free(data); free(decoded);
        if(error && capacity) snprintf(error,capacity,"图片扩展名与内容不符");
        return false;
    }
    if(info) *info=image;
    if(pixels) *pixels=decoded;
    *bytes=data; *size=length;
    return true;
}
char *ce_image_publish_url(void *context,const cJSON *node,char *error,size_t capacity) {
    CeImageStore *store=context; unsigned char *data=NULL; size_t size=0;
    if(!ce_image_publish_read(store,image_uri(node),&data,&size,NULL,NULL,error,capacity)) return NULL;
    const char *name=ce_image_asset_name(image_uri(node));
    const char *mime=!strcmp(name+65,"jpg")?"jpeg":name+65;
    size_t length=((size+2)/3)*4; char *url=malloc(length+32); if(!url) { free(data); return NULL; }
    int n=snprintf(url,length+32,"data:image/%s;base64,",mime); size_t at=(size_t)n;
    static const char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for(size_t i=0;i<size;i+=3) {
        unsigned v=(unsigned)data[i]<<16; if(i+1<size) v|=(unsigned)data[i+1]<<8; if(i+2<size) v|=data[i+2];
        url[at++]=alphabet[(v>>18)&63]; url[at++]=alphabet[(v>>12)&63];
        url[at++]=i+1<size?alphabet[(v>>6)&63]:'='; url[at++]=i+2<size?alphabet[v&63]:'=';
    }
    url[at]=0; free(data); return url;
}
typedef struct { CeImageStore *store; CeBundleEntry *entries; size_t count,total; CePublishPng to_png; } ImageBundle;
static char *bundle_url(void *context,const cJSON *node,char *error,size_t capacity) {
    ImageBundle *bundle=context; const char *name=ce_image_asset_name(image_uri(node));
    if(!name) { if(error && capacity) snprintf(error,capacity,"图片不是本地受管资源"); return NULL; }
    bool convert=bundle->to_png && !strcmp(name+65,"bmp");
    char path[80]; snprintf(path,sizeof path,"assets/%.64s.%s",name,convert?"png":name+65);
    for(size_t i=0;i<bundle->count;i++) if(!strcmp(bundle->entries[i].name,path)) { char *copy=malloc(strlen(path)+1); if(copy) strcpy(copy,path); return copy; }
    unsigned char *bytes=NULL,*rgba=NULL; size_t size=0;
    CeImageInfo info;
    if(!ce_image_publish_read(bundle->store,image_uri(node),&bytes,&size,&info,convert?&rgba:NULL,error,capacity)) return NULL;
    if(convert) {
        free(bytes); bytes=NULL;
        bool ok=bundle->to_png(&info,rgba,&bytes,&size,error,capacity);
        free(rgba);
        if(!ok) return NULL;
    }
    if(bundle->count>=9999 || size>120u*1024u*1024u-bundle->total) { free(bytes); if(error && capacity) snprintf(error,capacity,"图片打包总量过大"); return NULL; }
    size_t path_size=strlen(path)+1;
    char *owned=malloc(path_size),*url=malloc(path_size);
    CeBundleEntry *entries=realloc(bundle->entries,(bundle->count+1)*sizeof *entries);
    if(entries) bundle->entries=entries;
    if(!owned || !url || !entries) { free(bytes); free(owned); free(url); return NULL; }
    memcpy(owned,path,path_size); memcpy(url,path,path_size);
    bundle->entries[bundle->count++]=(CeBundleEntry){owned,bytes,size}; bundle->total+=size; return url;
}
char *ce_image_publish_resources(const CeDocument *doc,CePublishFormat format,CePublishAtomHtml atom,void *context,
                                 CeImageStore *store,CePublishPng to_png,CeBundle *out,char *error,size_t capacity) {
    if(!out) return NULL;
    ImageBundle bundle={.store=store,.to_png=to_png,.entries=out->entries,.count=out->count};
    for(size_t i=0;i<out->count;i++) bundle.total+=out->entries[i].size;
    char *source=ce_document_publish_images(doc,format,atom,context,bundle_url,&bundle,error,capacity);
    /* realloc may move the shared catalog. Keep earlier chapters' images on
     * failure and discard only the additions from the incomplete chapter. */
    out->entries=bundle.entries;
    if(source) out->count=bundle.count;
    else {
        for(size_t i=out->count;i<bundle.count;i++) {
            free((void *)bundle.entries[i].name);
            free((void *)bundle.entries[i].data);
        }
        if(!out->count) { free(out->entries); out->entries=NULL; }
    }
    return source;
}
bool ce_image_publish_bundle(const CeDocument *doc,CePublishFormat format,CePublishAtomHtml atom,void *context,CeImageStore *store,
                             unsigned char **out,size_t *size,char *error,size_t capacity) {
    return ce_image_publish_bundle_styled(doc,format,atom,context,store,NULL,CE_EXPORT_STYLE_BLOG,NULL,out,size,error,capacity);
}
bool ce_image_publish_bundle_styled(const CeDocument *doc,CePublishFormat format,CePublishAtomHtml atom,void *context,
                                    CeImageStore *store,const char *title,CeExportStyle style,const char *custom_css,
                                    unsigned char **out,size_t *size,char *error,size_t capacity) {
    if(format!=CE_PUBLISH_MARKDOWN && format!=CE_PUBLISH_HTML) {
        if(error && capacity) snprintf(error,capacity,"此文章包仅支持 Markdown 或 HTML");
        return false;
    }
    CeBundle assets={0};
    char *source=ce_image_publish_resources(doc,format,atom,context,store,NULL,&assets,error,capacity);
    if(!source) return false;
    if(format==CE_PUBLISH_HTML) {
        char *full=ce_document_publish_html_page_styled(source,title,style,custom_css);
        free(source); source=full;
    }
    bool ok=false;
    CeBundleEntry *entries=source?realloc(assets.entries,(assets.count+1)*sizeof *entries):NULL;
    if(entries) {
        assets.entries=entries;
        entries[assets.count]=(CeBundleEntry){format==CE_PUBLISH_HTML?"article.html":"article.md",
                                              (const unsigned char *)source,strlen(source)};
        ok=ce_bundle_write(entries,assets.count+1,out,size,error,capacity);
    }
    free(source); ce_bundle_free(&assets); return ok;
}
