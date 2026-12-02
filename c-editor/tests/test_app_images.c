#define SDL_MAIN_HANDLED 1
#include "../src/app.c"
#undef main
#include "image_fixtures.h"
#include <assert.h>
static size_t image_index(App *a) {
    CeBlockInfo b;
    for(size_t i=0;i<ce_document_block_count(a->doc);i++) if(ce_document_block_info(a->doc,i,&b) && b.kind==CE_BLOCK_IMAGE) { a->edit->cursor=(int)b.start;return i; }
    assert(!"Expected image block"); return 0;
}
static void unchanged(App *a,const char *expected) {
    char *actual=ce_document_export_json(a->doc);assert(actual && !strcmp(actual,expected));free(actual);
}
static void check_epub_bmp(App *a) {
    char uri[83],error[256],title[]="岸边与颜色";
    CeImageInfo info;
    assert(ce_image_store_add(&a->images.store,image_bmp,sizeof image_bmp,uri,&info));
    char *node=ce_image_node_json(uri,"红绿","插图",0),*json=NULL;
    assert(node && SDL_asprintf(&json,"{\"type\":\"doc\",\"content\":[%s,%s]}",node,node)>0);
    assert(ce_document_import(a->doc,json,CE_FORMAT_JSON,error,sizeof error));
    sync_view(a);
    free(node); SDL_free(json);
    char *before=ce_document_export_json(a->doc);
    unsigned char *book=NULL; size_t size=0;
    assert(publish_epub_book(a,title,"2026-12-02T09:12:07Z",&book,&size));
    CeBundle bundle={0};
    assert(ce_bundle_read(book,size,&bundle,error,sizeof error));
    int resources=0;
    for(size_t i=0;i<bundle.count;i++) {
        const CeBundleEntry *e=&bundle.entries[i];
        if(strncmp(e->name,"assets/",7)) continue;
        ++resources;
        assert(!strcmp(strrchr(e->name,'.'),".png"));
        unsigned char *rgba=NULL;
        assert(ce_image_decode(e->data,e->size,&info,&rgba,error,sizeof error));
        const unsigned char colors[]={255,0,0,255,0,255,0,255};
        assert(info.width==2 && info.height==1 && !strcmp(info.extension,"png") &&
               !memcmp(rgba,colors,sizeof colors));
        free(rgba);
    }
    assert(resources==1);
    unchanged(a,before);
    ce_bundle_free(&bundle); free(book); free(before);
}
int main(int argc,char **argv) {
    assert(argc>=3);void *state=NULL;char *args[]={"image-test","--notes",argv[1],"--font",argv[2]};
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE);App *a=state;char error[256];
    assert(ce_document_import(a->doc,"Draft",CE_FORMAT_TEXT,error,sizeof error));
    free(a->active);a->active=copy_string("images.json");sync_view(a);a->edit->cursor=5;EditBox_SetFocus(a->edit,true);
    /* A pure-text render/export must not require writable image storage. */
    assert(!a->images.ready);char unavailable_root[2048];snprintf(unavailable_root,sizeof unavailable_root,"%s/no-assets.txt",argv[1]);
    assert(SDL_SaveFile(unavailable_root,"fixture",7));char *real_root=a->notes_root;a->notes_root=unavailable_root;
    images_attach(a,a->rich);char *plain_html=publish_prepare(a,CE_PUBLISH_HTML);assert(plain_html && !a->images.ready);free(plain_html);
    a->preview.open=true;assert(preview_prepare(a) && a->preview.valid && !a->images.ready);preview_reset(a);a->notes_root=real_root;
    char *before=ce_document_export_json(a->doc);assert(images_begin(a));ce_document_mark_saved(a->doc);
    assert(images_receive(a,image_png,sizeof image_png));size_t index=image_index(a);
    assert(ce_document_can_undo(a->doc));action(a,ACT_UNDO);unchanged(a,before);action(a,ACT_REDO);free(before);
    index=image_index(a);images_property_prompt(a,0);assert(a->prompt_mode==PROMPT_IMAGE_ALT);ce_document_mark_saved(a->doc);
    assert(images_prompt_accept(a,"中文 <alt>"));
    image_index(a);images_property_prompt(a,1);assert(images_prompt_accept(a,"A caption"));
    image_index(a);images_property_prompt(a,2);assert(images_prompt_accept(a,"320"));
    char *node=ce_document_block_json(a->doc,index);assert(node && strstr(node,"中文 <alt>") && strstr(node,"A caption") && strstr(node,"320"));free(node);
    char *html=publish_prepare(a,CE_PUBLISH_HTML);assert(html && strstr(html,"data:image/png;base64,") && strstr(html,"&lt;alt&gt;"));free(html);
    images_attach(a,a->rich);CeRichTheme theme=ce_rich_theme_default(false);
    assert(ce_rich_layout_update(a->rich,a->doc,400,&theme));assert(a->images.cache_bytes>0);
    before=ce_document_export_json(a->doc);assert(images_begin(a));
    assert(!images_receive(a,"broken",6));unchanged(a,before);free(before);
    assert(images_begin(a));assert(ce_document_insert(a->doc,0,"Changed "));
    before=ce_document_export_json(a->doc);assert(!images_receive(a,image_jpeg,sizeof image_jpeg));unchanged(a,before);free(before);
    image_index(a);images_property_prompt(a,2);before=ce_document_export_json(a->doc);
    assert(images_prompt_accept(a,"99999"));unchanged(a,before);free(before);a->prompt_mode=PROMPT_NONE;
    check_epub_bmp(a);
    free(a->active);a->active=NULL;SDL_AppQuit(a,SDL_APP_SUCCESS);
    puts("Image insertion undo, metadata editing, actual rendering, snapshot guards and safe publication passed");return 0;
}
