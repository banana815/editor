#include "epub_export.h"

static bool epub_encode_png(const CeImageInfo *info,unsigned char *rgba,unsigned char **out,
                            size_t *size,char *error,size_t capacity) {
    SDL_Surface *surface=SDL_CreateSurfaceFrom((int)info->width,(int)info->height,
        SDL_PIXELFORMAT_RGBA32,rgba,(int)info->width*4);
    SDL_IOStream *stream=SDL_IOFromDynamicMem();
    unsigned char *png=NULL;
    if(surface && stream && SDL_SavePNG_IO(surface,stream,false)) {
        Sint64 length=SDL_GetIOSize(stream);
        const void *data=SDL_GetPointerProperty(SDL_GetIOProperties(stream),SDL_PROP_IOSTREAM_DYNAMIC_MEMORY_POINTER,NULL);
        if(data && length>0 && (Uint64)length<=CE_BUNDLE_MAX_BYTES) {
            png=malloc((size_t)length);
            if(png) { memcpy(png,data,(size_t)length); *out=png; *size=(size_t)length; }
        }
    }
    if(stream) SDL_CloseIO(stream);
    SDL_DestroySurface(surface);
    if(!png && error && capacity) SDL_strlcpy(error,"无法将 BMP 图片转换为 EPUB 所需的 PNG",capacity);
    return png!=NULL;
}

static bool publish_epub_book(App *a,const char *title,const char *modified,unsigned char **book,size_t *size) {
    PublishSource source={0};
    CeBundle assets={0}; char *body=NULL;
    if(publish_source(a,&source))
        body=ce_image_publish_resources(source.document,CE_PUBLISH_XHTML,publish_atom_html,source.snapshot,
            &a->images.store,epub_encode_png,&assets,a->edit_error,sizeof a->edit_error);
    bool ok=body && ce_epub_export(source.document,title,body,modified,assets.entries,assets.count,book,size,
                                  a->edit_error,sizeof a->edit_error);
    free(body); ce_bundle_free(&assets); publish_source_free(&source);
    return ok;
}

static void publish_epub_action(App *a) {
    if(a->export_job) { message(a,"正在导出，请先完成文件选择"); return; }
    SDL_Time now; SDL_DateTime utc;
    if(!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now,&utc,false)) {
        message(a,"无法读取 EPUB 出版时间"); return;
    }
    char modified[32],title[256],filename[256];
    SDL_snprintf(modified,sizeof modified,"%04d-%02d-%02dT%02d:%02d:%02dZ",utc.year,utc.month,utc.day,
                 utc.hour,utc.minute,utc.second);
    article_title(a->active,title);
    unsigned char *book=NULL; size_t size=0;
    if(publish_epub_book(a,title,modified,&book,&size)) {
        size_t stem=SDL_min(strlen(title),sizeof filename-sizeof ".epub");
        while(stem && ((unsigned char)title[stem]&0xc0)==0x80) --stem;
        SDL_snprintf(filename,sizeof filename,"%.*s.epub",(int)stem,title);
        a->export_job=platform_export_bytes(a->window,filename,book,size,PLATFORM_EXPORT_EPUB);
    }
    free(book);
    if(a->export_job) message(a,"请选择 EPUB 电子书的导出位置");
    else message(a,*a->edit_error?a->edit_error:"未能生成 EPUB 电子书");
}
