#include "docx_export.h"

static void publish_docx_action(App *a) {
    if(a->export_job) { message(a,"正在导出，请先完成文件选择"); return; }
    PublishSource source={0};
    unsigned char *bytes=NULL; size_t size=0;
    char title[256];
    article_title(a->active,title);
    if(publish_source(a,&source) && ce_docx_export(source.document,source.snapshot,title,&a->images.store,
        publish_encode_png,&bytes,&size,a->edit_error,sizeof a->edit_error))
        a->export_job=publish_binary_save(a,title,bytes,size,PLATFORM_EXPORT_DOCX);
    free(bytes); publish_source_free(&source);
    if(a->export_job) message(a,"请选择 Word 文档的导出位置");
    else message(a,*a->edit_error?a->edit_error:"未能生成 Word 文档");
}
