/* Included after citation_export/message helpers. Publication is read-only and
 * uses a freshly evaluated private session, even when the open note has no
 * usable display session. Imported render caches never authorize output. */
static bool publish_append(char **text,size_t *size,const char *part) {
    size_t n=strlen(part);
    if(n>16u*1024u*1024u-*size) return false;
    char *next=realloc(*text,*size+n+1); if(!next) return false;
    memcpy(next+*size,part,n+1); *text=next; *size+=n; return true;
}
static bool publish_escape(char **text,size_t *size,const char *part) {
    for(;*part;part++) {
        char one[]={*part,0};
        if(!publish_append(text,size,*part=='&'?"&amp;":*part=='<'?"&lt;":
            *part=='>'?"&gt;":*part=='\"'?"&quot;":*part=='\n'?"<br/>":one)) return false;
    }
    return true;
}
static char *publish_atom_html(void *context,const cJSON *atom,char *error,size_t capacity) {
    const CeCitationPrepared *snapshot=context;
    const cJSON *attrs=cJSON_GetObjectItemCaseSensitive(atom,"attrs");
    const cJSON *type=cJSON_GetObjectItemCaseSensitive(atom,"type");
    char *result=NULL; size_t size=0; bool ok=false;
    if(cJSON_IsString(type) && !strcmp(type->valuestring,"zoteroCitationBlock")) {
        const cJSON *id=cJSON_GetObjectItemCaseSensitive(attrs,"citationId");
        const CeCitationCache *cache=cJSON_IsString(id)?ce_citation_prepared_citation(snapshot,id->valuestring):NULL;
        CeCslOutputString html={0};
        ok=cache && ce_csl_output_html(ce_citation_cache_citation_output(cache),&html,error,capacity);
        if(ok) ok=publish_append(&result,&size,"<div class=\"citation\">") &&
            publish_append(&result,&size,html.data) && publish_append(&result,&size,"</div>\n");
        ce_csl_output_string_free(&html);
        const cJSON *note=cJSON_GetObjectItemCaseSensitive(attrs,"note");
        if(ok && cJSON_IsString(note) && *note->valuestring)
            ok=publish_append(&result,&size,"<blockquote>") && publish_escape(&result,&size,note->valuestring) &&
                publish_append(&result,&size,"</blockquote>\n");
    } else {
        /* entriesJson here belongs to the newly generated snapshot, not the
         * imported node. Each entryHtml was emitted by ce_csl_bibliography_html
         * during evaluation, preserving its controlled CSL formatting. */
        const CeCitationCache *cache=ce_citation_prepared_bibliography(snapshot);
        const cJSON *json=cJSON_GetObjectItemCaseSensitive(attrs,"entriesJson");
        cJSON *entries=cJSON_IsString(json)?cJSON_Parse(json->valuestring):NULL;
        ok=cache && cJSON_IsArray(entries) && (size_t)cJSON_GetArraySize(entries)==ce_citation_cache_entry_count(cache) &&
            publish_append(&result,&size,"<section class=\"references\">\n");
        for(int i=0;ok && i<cJSON_GetArraySize(entries);i++) {
            const CeCitationCacheEntry *entry=ce_citation_cache_entry(cache,(size_t)i);
            const cJSON *html=cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(entries,i),"entryHtml");
            if(!entry || !cJSON_IsString(html)) { ok=false; break; }
            if(entry->visible) ok=publish_append(&result,&size,html->valuestring) && publish_append(&result,&size,"\n");
        }
        if(ok) ok=publish_append(&result,&size,"</section>\n");
        cJSON_Delete(entries);
    }
    if(!ok) {
        free(result);
        if(error && capacity && !*error) SDL_strlcpy(error,"无法完整发布引用内容，请检查文献来源",capacity);
        return NULL;
    }
    return result;
}
static bool publish_has_images(const CeDocument *doc) {
    CeBlockInfo b; for(size_t i=0;i<ce_document_block_count(doc);i++)
        if(ce_document_block_info(doc,i,&b) && b.kind==CE_BLOCK_IMAGE) return true;
    return false;
}
typedef struct {
    CeCitationPrepared *snapshot;
    CeDocument *document;
} PublishSource;

static void publish_source_free(PublishSource *source) {
    ce_document_free(source->document);
    ce_citation_prepared_free(source->snapshot);
}

/* All publication formats evaluate the current draft and regenerate citations
 * from authoritative sources before passing a private document to a renderer. */
static bool publish_source_document(App *a,CeDocument *document,PublishSource *source) {
    a->edit_error[0]=0;
    if(publish_has_images(document) && !images_ready(a)) {
        SDL_strlcpy(a->edit_error,a->images.store.error,sizeof a->edit_error); return false;
    }
    CeCitationSession *session=NULL;
    bool ok=ce_citation_session_build(document,&a->library.library,NULL,&session,a->edit_error,sizeof a->edit_error) &&
        ce_citation_session_snapshot(session,document,&a->library.library,&source->snapshot,a->edit_error,sizeof a->edit_error);
    ce_citation_session_free(session);
    if(ok) {
        source->document=ce_document_new();
        ok=source->document && ce_document_import(source->document,ce_citation_prepared_json(source->snapshot),
            CE_FORMAT_JSON,a->edit_error,sizeof a->edit_error);
    }
    if(!ok && !*a->edit_error) SDL_strlcpy(a->edit_error,"内存不足，无法准备待导出的文章",sizeof a->edit_error);
    return ok;
}

static bool publish_source(App *a,PublishSource *source) {
    if(!a->active || a->edit->composition_length || a->edit->composition_snapshot) {
        SDL_strlcpy(a->edit_error,"请先打开文章并完成输入法输入，再复制或导出",sizeof a->edit_error);
        return false;
    }
    return publish_source_document(a,a->doc,source);
}

static char *publish_prepare(App *a,CePublishFormat format) {
    PublishSource source={0};
    char *result=NULL;
    if(publish_source(a,&source))
        result=ce_document_publish_images(source.document,format,publish_atom_html,source.snapshot,
            ce_image_publish_url,&a->images.store,a->edit_error,sizeof a->edit_error);
    publish_source_free(&source);
    if(!result && !*a->edit_error) SDL_strlcpy(a->edit_error,"内存不足，未复制或导出",sizeof a->edit_error);
    return result;
}
static void publish_bundle_action(App *a,CePublishFormat format) {
    PublishSource source={0};
    unsigned char *bytes=NULL; size_t size=0;
    if(publish_source(a,&source) && ce_image_publish_bundle(source.document,format,publish_atom_html,source.snapshot,
            &a->images.store,&bytes,&size,a->edit_error,sizeof a->edit_error)) {
        const char *dot=strrchr(a->active,'.'); size_t stem=dot?(size_t)(dot-a->active):strlen(a->active);
        char *filename=malloc(stem+5);
        if(filename) {
            memcpy(filename,a->active,stem); strcpy(filename+stem,".zip");
            a->export_job=platform_export_bytes(a->window,filename,bytes,size,PLATFORM_EXPORT_ZIP);
            free(filename);
        }
    }
    publish_source_free(&source); free(bytes);
    if(a->export_job) message(a,"请选择导出位置：ZIP 包含文章和全部图片");
    else message(a,*a->edit_error?a->edit_error:"无法准备文章图片包");
}
#include "app_epub.inc"
#include "app_docx.inc"
#ifdef __EMSCRIPTEN__
static void publish_copy_complete(bool success,const char *plain,const char *html,const char *typed,
                                  const char *error,void *context) {
    (void)plain; (void)html; (void)typed;
    message(context,success?"文章源码已复制，可粘贴到博客源码编辑器":error?error:"浏览器拒绝复制，请使用文件导出");
}
#endif
static void publish_action(App *a,CePublishFormat format,bool copy) {
    if(!copy && a->export_job) { message(a,"正在导出，请先完成文件选择"); return; }
    if(!copy && publish_has_images(a->doc)) { publish_bundle_action(a,format); return; }
    char *source=publish_prepare(a,format);
    if(!source) { message(a,a->edit_error); return; }
    if(copy) {
        /* Source editors need literal HTML/Markdown, not an implicit rich paste.
         * The browser transport copies bytes synchronously before returning and
         * owns its pending callback until completion/cancellation at shutdown. */
#ifdef __EMSCRIPTEN__
        if(!platform_web_clipboard_write(source,NULL,NULL,publish_copy_complete,a))
            message(a,"浏览器未允许复制，请点击重试或使用文件导出");
#else
        message(a,SDL_SetClipboardText(source)?"文章源码已复制，可粘贴到博客源码编辑器":"无法写入剪贴板，请使用文件导出");
#endif
    } else {
        const char *extension=format==CE_PUBLISH_MARKDOWN?".md":".html";
        const char *dot=strrchr(a->active,'.'); size_t stem=dot?(size_t)(dot-a->active):strlen(a->active);
        char *filename=malloc(stem+strlen(extension)+1),*file=source;
        if(filename) { memcpy(filename,a->active,stem); strcpy(filename+stem,extension); }
        if(format==CE_PUBLISH_HTML) {
            file=ce_document_publish_html_page(source);
        }
        if(filename && file) a->export_job=platform_export_text(a->window,filename,file,
            format==CE_PUBLISH_MARKDOWN?PLATFORM_EXPORT_MARKDOWN:PLATFORM_EXPORT_HTML);
        message(a,a->export_job?"请选择文章导出位置":"无法准备导出文件，原文保持不变");
        free(filename); if(file!=source) free(file);
    }
    free(source);
}
