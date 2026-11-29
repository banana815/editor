#define SDL_MAIN_HANDLED 1
#include "../src/app.c"
#undef main
#include <assert.h>
#ifdef _MSC_VER
#include <crtdbg.h>
#endif
#include "app_export_fixture.h"
#include "image_fixtures.h"

static void unchanged(App *a,const char *before) {
    char *after=ce_document_export_json(a->doc); assert(after && !strcmp(before,after)); free(after);
}
static void *export_article(App *a,Action command,const char *name,size_t *size) {
    export_name=name;
    SDL_snprintf(export_path,sizeof export_path,"%s/%s",a->notes_root,name);
    action(a,command);
    if(!a->export_job) fprintf(stderr,"%s\n",a->status);
    assert(a->export_job && platform_export_status(a->export_job,NULL)==PLATFORM_EXPORT_DONE);
    publish_export_poll(a); assert(!a->export_job); export_name=NULL;
    void *data=SDL_LoadFile(export_path,size); assert(data && *size); return data;
}
static void article_formats(App *a) {
    CeWritingPrefs prefs=a->prefs; prefs.export_style=CE_EXPORT_STYLE_PRINT;
    const char css[]="blockquote{color:navy}";
    assert(ce_publish_style_save(a->notes_root,"proof",css,a->edit_error,sizeof a->edit_error));
    SDL_strlcpy(prefs.custom_style,"proof",sizeof prefs.custom_style);
    assert(writing_change_prefs(a,prefs,true));
    size_t size=0;
    char *page=export_article(a,ACT_EXPORT_HTML,"文章.html",&size);
    assert(strstr(page,"<title>文章</title>") && strstr(page,"@page") && strstr(page,css) && strstr(page,"An authoritative book"));
    SDL_free(page);
    a->edit->composition_length=1; action(a,ACT_EXPORT_EPUB); assert(!a->export_job); a->edit->composition_length=0;
    unsigned char *bytes=export_article(a,ACT_EXPORT_EPUB,"文章.epub",&size);
    CeBundle book={0};
    assert(ce_bundle_read(bytes,size,&book,a->edit_error,sizeof a->edit_error));
    bool chapter=false,style=false;
    for(size_t i=0;i<book.count;i++) {
        const CeBundleEntry *e=&book.entries[i];
        char *s=SDL_strndup((const char *)e->data,e->size); assert(s);
        if(!strcmp(e->name,"OEBPS/chapter-001.xhtml"))
            chapter=strstr(s,"An authoritative book") && strstr(s,"Doe") && strstr(s,"2020") && !strstr(s,"POISON_CACHE");
        if(!strcmp(e->name,"OEBPS/style.css")) style=strstr(s,css) && strstr(s,"@page");
        SDL_free(s);
    }
    assert(chapter && style); ce_bundle_free(&book); SDL_free(bytes);
    char path[2048]; SDL_snprintf(path,sizeof path,"%s/.notelab-writing/styles/proof.css",a->notes_root);
    assert(SDL_SaveFile(path,"@import 'x.css';",16));
    bytes=export_article(a,ACT_EXPORT_EPUB,"文章.epub",&size);
    assert(strstr(a->status,"proof") && strstr(a->status,"内置样式") && !strcmp(a->prefs.custom_style,"proof"));
    assert(ce_bundle_read(bytes,size,&book,a->edit_error,sizeof a->edit_error));
    const char *preset=ce_publish_style_css(CE_EXPORT_STYLE_PRINT);
    bool fallback=false;
    for(size_t i=0;i<book.count;i++) if(!strcmp(book.entries[i].name,"OEBPS/style.css"))
        fallback=book.entries[i].size==strlen(preset) && !memcmp(book.entries[i].data,preset,strlen(preset));
    assert(fallback); ce_bundle_free(&book); SDL_free(bytes);
    assert(SDL_RemovePath(path));
    page=export_article(a,ACT_EXPORT_HTML,"文章.html",&size);
    assert(strstr(page,preset) && !strstr(page,css) && strstr(a->status,"proof") && strstr(a->status,"内置样式"));
    SDL_free(page);
    assert(ce_publish_style_save(a->notes_root,"print",css,a->edit_error,sizeof a->edit_error));
    *prefs.custom_style=0; assert(writing_change_prefs(a,prefs,true));
    page=export_article(a,ACT_EXPORT_HTML,"文章.html",&size);
    assert(strstr(page,preset) && !strstr(page,css) && !strstr(a->status,"内置样式"));
    SDL_free(page);
    SDL_strlcpy(prefs.custom_style,"missing",sizeof prefs.custom_style);
    assert(writing_change_prefs(a,prefs,true));
    a->edit->composition_length=1; action(a,ACT_EXPORT_DOCX); assert(!a->export_job); a->edit->composition_length=0;
    /* A custom HTML stylesheet cannot prevent native Word publication. */
    bytes=export_article(a,ACT_EXPORT_DOCX,"文章.docx",&size);
    assert(!strstr(a->status,"内置样式"));
    assert(ce_bundle_read(bytes,size,&book,a->edit_error,sizeof a->edit_error));
    bool body=false,metadata=false;
    for(size_t i=0;i<book.count;i++) {
        const CeBundleEntry *e=&book.entries[i];
        char *s=SDL_strndup((const char *)e->data,e->size); assert(s);
        if(!strcmp(e->name,"word/document.xml")) {
            body=strstr(s,"An authoritative book") && strstr(s,"Doe") && strstr(s,"2020") &&
                 strstr(s,"quoted &lt;script&gt;text&lt;/script&gt;") && !strstr(s,"POISON_CACHE") &&
                 !strstr(s,"cslRenderJson") && !strstr(s,"w:type=\"page\"");
        } else if(!strcmp(e->name,"docProps/core.xml")) metadata=strstr(s,"<dc:title>文章</dc:title>")!=NULL;
        SDL_free(s);
    }
    assert(body && metadata); ce_bundle_free(&book); SDL_free(bytes);
}
static void inline_image_export(App *a) {
    CeImageStore writer={0}; char uri[83],json[640];
    assert(!a->images.ready && ce_image_store_open(&writer,a->notes_root));
    assert(ce_image_store_add(&writer,image_png,sizeof image_png,uri,NULL)); ce_image_store_close(&writer);
    SDL_snprintf(json,sizeof json,"{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"content\":["
        "{\"type\":\"text\",\"text\":\"Before\"},{\"type\":\"image\",\"attrs\":{\"src\":\"%s\"}},"
        "{\"type\":\"text\",\"text\":\"After\"}]}]}",uri);
    assert(ce_document_import(a->doc,json,CE_FORMAT_JSON,a->edit_error,sizeof a->edit_error));
    size_t size=0; void *bytes=export_article(a,ACT_EXPORT_DOCX,"文章.docx",&size);
    CeBundle book={0}; assert(ce_bundle_read(bytes,size,&book,a->edit_error,sizeof a->edit_error));
    bool body=false,media=false;
    for(size_t i=0;i<book.count;i++) {
        const CeBundleEntry *e=&book.entries[i];
        if(!strcmp(e->name,"word/media/image1.png")) media=e->size==sizeof image_png && !memcmp(e->data,image_png,e->size);
        if(!strcmp(e->name,"word/document.xml")) {
            char *s=SDL_strndup((const char *)e->data,e->size); assert(s);
            const char *before=strstr(s,"Before"),*picture=strstr(s,"<wp:inline>"),*after=strstr(s,"After");
            body=before && picture && after && before<picture && picture<after;
            SDL_free(s);
        }
    }
    assert(body && media && a->images.ready); ce_bundle_free(&book); SDL_free(bytes);
}
int main(int argc,char **argv) {
#ifdef _MSC_VER
    _set_error_mode(_OUT_TO_STDERR); _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
#endif
    assert(argc>=3); void *state=NULL;
    char root[2048]; SDL_snprintf(root,sizeof root,"%s/run-%llu",argv[1],(unsigned long long)SDL_GetPerformanceCounter());
    char *args[]={"publish-test","--notes",root,"--font",argv[2]};
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE); App *a=state;
    char error[512];
    assert(ce_document_import(a->doc,"A draft & 中文",CE_FORMAT_TEXT,error,sizeof error));
    free(a->active); a->active=copy_string("文章.json"); assert(a->active); sync_view(a);
    char *before=ce_document_export_json(a->doc),*md=publish_prepare(a,CE_PUBLISH_MARKDOWN);
    assert(md && strstr(md,"A draft &amp; 中文")); free(md); unchanged(a,before); free(before);
    a->edit->composition_length=1;
    assert(!publish_prepare(a,CE_PUBLISH_HTML) && *a->edit_error); a->edit->composition_length=0;

    CeZoteroItem item={0}; item.id="A"; item.item_key="A"; item.title="Book";
    item.csl_json="{\"id\":\"A\",\"type\":\"book\",\"title\":\"An authoritative book\",\"author\":[{\"family\":\"Doe\",\"given\":\"Jane\"}],\"issued\":{\"date-parts\":[[2020]]},\"publisher\":\"Press\"}";
    char *id=NULL; assert(ce_citation_insert(a->doc,0,&item,"12","quoted <script>text</script>",&id,error,sizeof error)); free(id);
    char *json=ce_document_export_json(a->doc); cJSON *tree=cJSON_Parse(json); free(json); assert(tree);
    cJSON *node; cJSON_ArrayForEach(node,cJSON_GetObjectItemCaseSensitive(tree,"content")) {
        cJSON *type=cJSON_GetObjectItemCaseSensitive(node,"type");
        if(cJSON_IsString(type) && !strcmp(type->valuestring,"zoteroCitationBlock")) {
            cJSON *attrs=cJSON_GetObjectItemCaseSensitive(node,"attrs");
            cJSON_DeleteItemFromObjectCaseSensitive(attrs,"cslRenderJson");
            assert(cJSON_AddStringToObject(attrs,"cslRenderJson","POISON_CACHE<script>alert(1)</script>"));
        }
    }
    json=cJSON_PrintUnformatted(tree); cJSON_Delete(tree); assert(json);
    assert(ce_document_import(a->doc,json,CE_FORMAT_JSON,error,sizeof error)); free(json); sync_view(a);
    before=ce_document_export_json(a->doc);
    char *html=publish_prepare(a,CE_PUBLISH_HTML);
    if(!html) fprintf(stderr,"%s\n",a->edit_error);
    assert(html && strstr(html,"Doe") && strstr(html,"2020") && strstr(html,"An authoritative book"));
    assert(strstr(html,"quoted &lt;script&gt;text&lt;/script&gt;") && !strstr(html,"POISON_CACHE") && !strstr(html,"cslJson"));
    assert(strstr(html,"class=\"references\"")); free(html);
    article_formats(a); unchanged(a,before); free(before);
    assert(!ce_document_can_undo(a->doc) && !ce_document_is_modified(a->doc));
    assert(ce_document_import(a->doc,"{\"type\":\"doc\",\"content\":[{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"citationId\":\"missing\",\"cslRenderJson\":\"POISON\"}}]}",CE_FORMAT_JSON,error,sizeof error));
    before=ce_document_export_json(a->doc); assert(!publish_prepare(a,CE_PUBLISH_HTML) && *a->edit_error);
    size_t prior_size=0,after_size=0; void *prior=SDL_LoadFile(export_path,&prior_size); assert(prior);
    action(a,ACT_EXPORT_DOCX); assert(!a->export_job && *a->edit_error);
    void *after=SDL_LoadFile(export_path,&after_size);
    assert(after && after_size==prior_size && !memcmp(prior,after,prior_size)); SDL_free(prior); SDL_free(after);
    unchanged(a,before); free(before);
    inline_image_export(a);
    SDL_AppQuit(a,SDL_APP_SUCCESS); return 0;
}
