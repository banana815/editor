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
static void check_book_preparation(App *a) {
    const char *stored="Text from a saved chapter";
    assert(note_store_upsert(&a->store,"secondary.txt",stored,strlen(stored))==NOTE_OK);
    char *names[]={"secondary.txt",a->active};
    char *before=ce_document_export_json(a->doc);
    assert(!book_export_start(a,"　 ",names,2) && !a->book_export);
    assert(book_export_start(a,"手记",names,2) && !book_export_done_count(a));
    book_export_tick(a);
    assert(book_export_done_count(a)==1 && strstr(a->book_export->chapters[0].xhtml_body,stored));
    book_export_cancel(a);
    book_export_tick(a);
    assert(!a->book_export && !a->export_job);
    unchanged(a,before);
    /* The autosave callback may mark the current in-memory draft saved while
     * earlier chapters are being prepared. Its text still belongs in the book. */
    assert(ce_document_insert(a->doc,ce_document_length(a->doc),"!"));
    free(before); before=ce_document_export_json(a->doc);
    assert(book_export_start(a,"手记",names,2));
    book_export_tick(a); ce_document_mark_saved(a->doc); book_export_tick(a);
    assert(book_export_done_count(a)==2 && strstr(a->book_export->chapters[1].xhtml_body,"A draft &amp; 中文"));
    assert(!strcmp(a->book_export->chapters[0].title,"secondary"));
    assert(!strcmp(a->book_export->chapters[1].title,"文章"));
    book_export_cancel(a);
    char *missing[]={"secondary.txt","Missing.txt"};
    assert(book_export_start(a,"手记",missing,2));
    book_export_tick(a);
    assert(book_export_done_count(a)==1);
    book_export_tick(a);
    assert(!a->book_export && !a->export_job && strstr(a->edit_error,"Missing.txt"));
    unchanged(a,before); free(before);
    assert(note_store_delete(&a->store,"secondary.txt")==NOTE_OK);
}
/* Library selections can be the manuscript's only references. Run the same
 * private preparation and packaging as the Word command, including clearing
 * the explicit selection while keeping the bibliography section. */
static void check_selected_word(App *a,const CeZoteroItem *item) {
    const CeZoteroItem *items[]={item};
    assert(ce_document_import(a->doc,"无正文引用的阅读笔记",CE_FORMAT_TEXT,a->edit_error,sizeof a->edit_error));
    for(int include=1;include>=0;include--) {
        assert(ce_bibliography_select(a->doc,items,(size_t)include,a->edit_error,sizeof a->edit_error));
        sync_view(a);
        char *before=ce_document_export_json(a->doc);
        bool undo=ce_document_can_undo(a->doc);
        PublishSource source={0};
        assert(publish_source(a,&source));
        const CeCitationProcessStats *stats=ce_citation_prepared_stats(source.snapshot);
        assert(stats && !stats->citation_count && stats->selected_bibliography && stats->selected_count==(size_t)include);
        unsigned char *bytes=NULL;
        size_t size=0;
        assert(ce_docx_export(source.document,source.snapshot,"阅读笔记",&a->images.store,
            publish_encode_png,&bytes,&size,a->edit_error,sizeof a->edit_error));
        CeBundle bundle={0};
        assert(ce_bundle_read(bytes,size,&bundle,a->edit_error,sizeof a->edit_error));
        char *body=NULL;
        for(size_t i=0;i<bundle.count;i++) if(!strcmp(bundle.entries[i].name,"word/document.xml")) {
            body=SDL_strndup((const char *)bundle.entries[i].data,bundle.entries[i].size);
            break;
        }
        assert(body && strstr(body,"无正文引用的阅读笔记") && !strstr(body,"selectedItemsJson"));
        assert((strstr(body,"An authoritative book")!=NULL)==(include!=0));
        assert((strstr(body,"w:pStyle w:val=\"Bibliography\"")!=NULL)==(include!=0));
        SDL_free(body); ce_bundle_free(&bundle); free(bytes); publish_source_free(&source);
        unchanged(a,before); free(before);
        assert(ce_document_can_undo(a->doc)==undo);
    }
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
    a->edit->composition_length=1; action(a,ACT_EXPORT_STYLED_EPUB); assert(!a->export_job); a->edit->composition_length=0;
    unsigned char *bytes=export_article(a,ACT_EXPORT_STYLED_EPUB,"文章.epub",&size);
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
    bytes=export_article(a,ACT_EXPORT_STYLED_EPUB,"文章.epub",&size);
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
    a->edit->composition_length=1; action(a,ACT_EXPORT_STYLED_DOCX); assert(!a->export_job); a->edit->composition_length=0;
    /* A custom HTML stylesheet cannot prevent native Word publication. */
    bytes=export_article(a,ACT_EXPORT_STYLED_DOCX,"文章.docx",&size);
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
    size_t size=0; void *bytes=export_article(a,ACT_EXPORT_STYLED_DOCX,"文章.docx",&size);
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

    check_book_preparation(a);

    CeZoteroItem item={0}; item.id="A"; item.item_key="A"; item.title="Book";
    item.csl_json="{\"id\":\"A\",\"type\":\"book\",\"title\":\"An authoritative book\",\"author\":[{\"family\":\"Doe\",\"given\":\"Jane\"}],\"issued\":{\"date-parts\":[[2020]]},\"publisher\":\"Press\"}";
    char *id=NULL; assert(ce_citation_insert(a->doc,0,&item,"12","quoted <script>text</script>\nsecond line",&id,error,sizeof error)); free(id);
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
    unsigned char *book=NULL; size_t size=0;
    bool published=publish_epub_book(a,"引文手记","2026-12-02T16:00:00Z",&book,&size);
    if(!published) fprintf(stderr,"EPUB export: %s\n",a->edit_error);
    assert(published);
    CeBundle bundle={0}; assert(ce_bundle_read(book,size,&bundle,error,sizeof error));
    char *page=NULL;
    for(size_t i=0;i<bundle.count;i++) if(!strcmp(bundle.entries[i].name,"manuscript.xhtml"))
        page=SDL_strndup((const char *)bundle.entries[i].data,bundle.entries[i].size);
    assert(page && strstr(page,"Doe") && strstr(page,"2020") && strstr(page,"An authoritative book") &&
           strstr(page,"&lt;script&gt;text&lt;/script&gt;<br/>second line") &&
           !strstr(page,"POISON_CACHE") && !strstr(page,"cslJson"));
    SDL_free(page); ce_bundle_free(&bundle); free(book);
    article_formats(a);
    unchanged(a,before); free(before);
    assert(!ce_document_can_undo(a->doc) && !ce_document_is_modified(a->doc));
    assert(ce_document_import(a->doc,"{\"type\":\"doc\",\"content\":[{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"citationId\":\"missing\",\"cslRenderJson\":\"POISON\"}}]}",CE_FORMAT_JSON,error,sizeof error));
    before=ce_document_export_json(a->doc); assert(!publish_prepare(a,CE_PUBLISH_HTML) && *a->edit_error);
    book=NULL;
    assert(!publish_epub_book(a,"引文手记","2026-12-02T16:00:00Z",&book,&size) && !book && *a->edit_error);
    unchanged(a,before); free(before);
    publish_docx_action(a);
    assert(!a->export_job && *a->edit_error);
    size_t prior_size=0,after_size=0; void *prior=SDL_LoadFile(export_path,&prior_size); assert(prior);
    action(a,ACT_EXPORT_STYLED_DOCX); assert(!a->export_job && *a->edit_error);
    void *after=SDL_LoadFile(export_path,&after_size);
    assert(after && after_size==prior_size && !memcmp(prior,after,prior_size)); SDL_free(prior); SDL_free(after);
    check_selected_word(a,&item);
    inline_image_export(a);
    SDL_AppQuit(a,SDL_APP_SUCCESS); return 0;
}
