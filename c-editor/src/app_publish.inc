#include "document_internal.h"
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
        const cJSON *json=cache?cJSON_GetObjectItemCaseSensitive(attrs,"entriesJson"):NULL;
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
    return ce_document_tree_has_image(ce_document_root(doc));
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

static bool publish_input_ready(App *a) {
    if(!a->edit->composition_length && !a->edit->composition_snapshot) return true;
    SDL_strlcpy(a->edit_error,"请先完成输入法输入，再复制或导出",sizeof a->edit_error); return false;
}
/* A newly built session already owns the freshly evaluated JSON and its
 * matching render cache. Use them together for every publication format. */
static void *publish_render(App *a,const CeDocument *source,PlatformExportKind kind,const char *title,bool zip,
                            const char *css,size_t *size) {
    a->edit_error[0]=0;
    if(publish_has_images(source) && !a->images.ready)
        a->images.ready=ce_image_store_open_existing(&a->images.store,a->notes_root);
    CeExportStyle style=(CeExportStyle)a->prefs.export_style;
    CePublishFormat format=kind==PLATFORM_EXPORT_MARKDOWN?CE_PUBLISH_MARKDOWN:CE_PUBLISH_HTML;
    CeCitationSession *session=NULL;
    CeDocument *document=NULL;
    void *result=NULL;
    if(!ce_citation_session_build(source,&a->library.library,NULL,&session,a->edit_error,sizeof a->edit_error)) goto done;
    const CeCitationPrepared *snapshot=ce_citation_session_prepared(session);
    document=ce_document_new();
    if(!document || !ce_document_import(document,ce_citation_prepared_json(snapshot),CE_FORMAT_JSON,
                                         a->edit_error,sizeof a->edit_error)) goto done;
    if(kind==PLATFORM_EXPORT_DOCX) {
        unsigned char *bytes=NULL;
        CeDocxSection section={title,document};
        CeDocxOptions options={.title=title};
        if(ce_publish_docx(&section,1,&options,publish_atom_html,(void *)snapshot,&a->images.store,
                           &bytes,size,a->edit_error,sizeof a->edit_error)) result=bytes;
    } else if(kind==PLATFORM_EXPORT_EPUB) {
        unsigned char *bytes=NULL;
        CePublishEpubChapter chapter={title,document};
        CeEpubOptions options={.title=title,.style=style,.custom_css=css};
        if(ce_publish_epub(&chapter,1,&options,publish_atom_html,(void *)snapshot,&a->images.store,
                           &bytes,size,a->edit_error,sizeof a->edit_error)) result=bytes;
    } else if(zip) {
        unsigned char *bytes=NULL;
        if(ce_image_publish_bundle_styled(document,format,publish_atom_html,(void *)snapshot,&a->images.store,
                                          title,style,css,&bytes,size,a->edit_error,sizeof a->edit_error)) result=bytes;
    } else {
        char *body=ce_document_publish_images(document,format,publish_atom_html,(void *)snapshot,ce_image_publish_url,
                                              &a->images.store,a->edit_error,sizeof a->edit_error);
        if(body && title && kind==PLATFORM_EXPORT_HTML) {
            result=ce_document_publish_html_page_styled(body,title,style,css); free(body);
        } else result=body;
        if(result && size) *size=strlen(result);
    }
done:
    ce_document_free(document); ce_citation_session_free(session);
    if(!result && !*a->edit_error) SDL_strlcpy(a->edit_error,"内存不足，未复制或导出",sizeof a->edit_error);
    return result;
}
static char *publish_prepare(App *a,CePublishFormat format) {
    if(!a->active) { SDL_strlcpy(a->edit_error,"请先打开文章",sizeof a->edit_error); return NULL; }
    if(!publish_input_ready(a)) return NULL;
    return publish_render(a,a->doc,format==CE_PUBLISH_HTML?PLATFORM_EXPORT_HTML:PLATFORM_EXPORT_MARKDOWN,NULL,false,NULL,NULL);
}
static void publish_export_message(App *a,const char *status) {
    if(*a->export_style_warning) SDL_snprintf(a->status,sizeof a->status,"%s · %s",status,a->export_style_warning);
    else message(a,status);
}
static void publish_export_poll(App *a) {
    if(!a->export_job) return;
    const char *result=NULL;
    PlatformExportStatus status=platform_export_status(a->export_job,&result);
    if(status==PLATFORM_EXPORT_PENDING) return;
    if(status==PLATFORM_EXPORT_DONE) publish_export_message(a,result);
    else message(a,result);
    *a->export_style_warning=0;
    platform_export_free(a->export_job); a->export_job=NULL;
}
static void publish_export(App *a,const CeDocument *doc,const char *title,PlatformExportKind kind) {
    if(a->export_job) { message(a,"正在导出，请先完成文件选择"); return; }
    if(!publish_input_ready(a)) { message(a,a->edit_error); return; }
    bool zip=(kind==PLATFORM_EXPORT_MARKDOWN || kind==PLATFORM_EXPORT_HTML) && publish_has_images(doc);
    char *css=NULL;
    const char *custom=a->prefs.custom_style;
    bool fallback=*custom && (kind==PLATFORM_EXPORT_HTML || kind==PLATFORM_EXPORT_EPUB) &&
        (!ce_publish_style_load(a->notes_root,custom,&css,NULL,0) || !css);
    size_t size=0;
    void *bytes=publish_render(a,doc,kind,title,zip,css,&size);
    free(css);
    if(!bytes) { message(a,a->edit_error); return; }
    PlatformExportKind output=zip?PLATFORM_EXPORT_ZIP:kind;
    const char *extension=platform_export_extension(output);
    char name[264];
    SDL_snprintf(name,sizeof name,"%s.%s",title,extension);
    if(!note_store_valid_export_name(name)) SDL_snprintf(name,sizeof name,"manuscript.%s",extension);
    a->export_job=platform_export_bytes(a->window,name,bytes,size,output);
    free(bytes);
    if(!a->export_job) { message(a,"无法准备导出文件"); return; }
    *a->export_style_warning=0;
    if(fallback) SDL_snprintf(a->export_style_warning,sizeof a->export_style_warning,
                              "已使用内置样式，无法载入自定义样式「%s」",custom);
    publish_export_message(a,zip?"请选择导出位置：ZIP 包含文章和全部图片":"请选择文章导出位置");
}
static void publish_active_export(App *a,PlatformExportKind kind) {
    if(!a->active) { message(a,"请先打开文章"); return; }
    char title[256];
    SDL_strlcpy(title,a->active,sizeof title);
    char *dot=strrchr(title,'.');
    if(dot) *dot=0;
    publish_export(a,a->doc,*title?title:"Note Lab",kind);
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
    if(!copy) {
        publish_active_export(a,format==CE_PUBLISH_HTML?PLATFORM_EXPORT_HTML:PLATFORM_EXPORT_MARKDOWN); return;
    }
    char *source=publish_prepare(a,format);
    if(!source) { message(a,a->edit_error); return; }
    /* Source editors need literal HTML/Markdown, not an implicit rich paste.
     * The browser transport copies bytes synchronously before returning and
     * owns its pending callback until completion/cancellation at shutdown. */
#ifdef __EMSCRIPTEN__
    if(!platform_web_clipboard_write(source,NULL,NULL,publish_copy_complete,a))
        message(a,"浏览器未允许复制，请点击重试或使用文件导出");
#else
    message(a,SDL_SetClipboardText(source)?"文章源码已复制，可粘贴到博客源码编辑器":"无法写入剪贴板，请使用文件导出");
#endif
    free(source);
}
