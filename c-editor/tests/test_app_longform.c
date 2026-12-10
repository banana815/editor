#define SDL_MAIN_HANDLED 1
#include "rich_layout.h"
static unsigned counted_layout_draws;
static bool count_layout_draw(CeRichLayout *layout,float x,float y,const SDL_FRect *view,size_t start,size_t end) {
    counted_layout_draws++;
    return ce_rich_layout_draw(layout,x,y,view,start,end);
}
static Uint64 outline_now;
static Uint64 outline_test_ticks(void) { return outline_now?outline_now:SDL_GetTicks(); }
#define SDL_GetTicks outline_test_ticks
#define ce_rich_layout_draw count_layout_draw
#include "../src/app.c"
#undef SDL_GetTicks
#undef ce_rich_layout_draw
#undef main
#include "image_fixtures.h"
#include <assert.h>
#ifdef _WIN32
#include <crtdbg.h>
#endif
static void pointer(App *a,Uint32 type,float x,float y) {
    SDL_Event event; SDL_zero(event); event.type=type;
    if(type==SDL_EVENT_MOUSE_MOTION) { event.motion.x=x; event.motion.y=y; event.motion.state=SDL_BUTTON_LMASK; }
    else { event.button.x=x; event.button.y=y; event.button.button=SDL_BUTTON_LEFT;
        event.button.clicks=1; event.button.down=type==SDL_EVENT_MOUSE_BUTTON_DOWN; }
    assert(SDL_AppEvent(a,&event)==SDL_APP_CONTINUE);
}
static void click(App *a,float x,float y) { pointer(a,SDL_EVENT_MOUSE_BUTTON_DOWN,x,y); pointer(a,SDL_EVENT_MOUSE_BUTTON_UP,x,y); }
static void screenshot(App *a,const char *root,const char *name) {
    char path[2048]; SDL_snprintf(path,sizeof path,"%s/%s.bmp",root,name);
    a->screenshot=path; a->frames=2; draw(a); a->screenshot=NULL;
    size_t size=0; void *bytes=SDL_LoadFile(path,&size); assert(bytes && size>1000); SDL_free(bytes);
}
static void outline_test_key(App *a,SDL_Keycode key,SDL_Keymod mod) {
    SDL_Event event; SDL_zero(event);
    event.type=SDL_EVENT_KEY_DOWN; event.key.key=key; event.key.mod=mod;
    event.key.windowID=SDL_GetWindowID(a->window); event.key.down=true;
    assert(SDL_AppEvent(a,&event)==SDL_APP_CONTINUE);
}
static void outline_test_finger(App *a,SDL_EventType type,float x,float y) {
    int w,h; float wx,wy;
    assert(SDL_GetWindowSize(a->window,&w,&h));
    assert(SDL_RenderCoordinatesToWindow(a->renderer,x,y,&wx,&wy));
    SDL_Event event; SDL_zero(event);
    event.type=type; event.tfinger.windowID=SDL_GetWindowID(a->window);
    event.tfinger.touchID=4; event.tfinger.fingerID=7;
    event.tfinger.x=wx/w; event.tfinger.y=wy/h;
    assert(SDL_AppEvent(a,&event)==SDL_APP_CONTINUE);
}
static SDL_Surface *outline_header_pixels(App *a) {
    draw_sidebar(a,paper(a),ink(a));
    SDL_Rect header={(int)a->sidebar_area.x,(int)a->sidebar_area.y,(int)a->sidebar_area.w,SIDEBAR_LIST_TOP};
    SDL_Surface *pixels=SDL_RenderReadPixels(a->renderer,&header);
    assert(pixels && pixels->w==header.w && pixels->h==header.h);
    return pixels;
}
static void outline_navigation_regressions(App *a,const char *root) {
    const char *opening="<h1>沿着海岸走</h1><p>序言</p>"
        "<h2>走到岬角时才听见潮汐的声音：一段故意写长的标题，用来检查手机大纲</h2>"
        "<p>远行开始</p><h3>清晨的灯塔</h3><p>记录第一束光。</p>"
        "<h2>山脊上的风</h2><p>继续写。</p>";
    char html[4096],error[256];
    SDL_strlcpy(html,opening,sizeof html);
    for(int i=1;i<=18;i++) {
        char section[96]; SDL_snprintf(section,sizeof section,"<h1>第 %d 章</h1><p>又一段旅程。</p>",i);
        assert(SDL_strlcat(html,section,sizeof html)<sizeof html);
    }
    assert(ce_document_import(a->doc,html,CE_FORMAT_HTML,error,sizeof error));
    sync_view(a); a->outline=a->sidebar=false; a->sidebar_manual=true;
    assert(SDL_SetWindowSize(a->window,390,500)); layout(a);
    size_t start,end;
    assert(ce_document_find(a->doc,"远行开始",0,false,&start,&end));
    a->edit->highlight1=(int)end; a->edit->highlight2=a->edit->cursor=(int)start;
    EditBox_SetFocus(a->edit,true); reveal_cursor(a);
    passive_message(a,"");
    uint64_t rev=ce_document_revision(a->doc);
    outline_test_key(a,SDLK_O,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    assert(outline_is_visible(a) && a->outline_keyboard && a->outline_view.selected==1);
    OutlineView *v=&a->outline_view;
    assert(v->count==22 && outline_context_row(a)==1);
    size_t root_count=v->index.entries[0].characters;
    assert(root_count==ce_writing_stats(ce_document_text(a->doc),v->index.entries[0].section_end).characters);
    outline_test_key(a,SDLK_RIGHT,0); assert(v->selected==2);
    outline_test_key(a,SDLK_LEFT,0); assert(v->selected==1 && v->count==22);
    outline_test_key(a,SDLK_LEFT,0); assert(v->selected==1 && v->count==21);
    outline_test_key(a,SDLK_RIGHT,0); assert(v->selected==1 && v->count==22);
    outline_test_key(a,SDLK_HOME,0); outline_test_key(a,SDLK_LEFT,0);
    assert(v->selected==0 && v->count==19 && outline_context_row(a)==0);
    assert(v->index.entries[v->visible[0]].characters==root_count);
    outline_test_key(a,SDLK_RIGHT,0); outline_test_key(a,SDLK_DOWN,0);
    outline_test_key(a,SDLK_DOWN,0); assert(v->selected==2 && outline_context_row(a)==1);
    screenshot(a,root,"outline-phone");
    SDL_Surface *first=outline_header_pixels(a);
    outline_test_key(a,SDLK_END,0); assert(v->selected==21 && a->sidebar_scroll>0);
    assert(a->edit->cursor==(int)start && a->edit->highlight1==(int)end && a->edit->highlight2==(int)start);
    /* Partial top rows stay inside the list's clip, including text and its active rail. */
    a->sidebar_scroll-=13;
    SDL_Surface *last=outline_header_pixels(a);
    assert(first->format==last->format && first->pitch==last->pitch);
    size_t width=(size_t)first->w*SDL_BYTESPERPIXEL(first->format);
    for(int y=0;y<first->h;y++) {
        const unsigned char *a_row=(unsigned char *)first->pixels+y*first->pitch;
        const unsigned char *b_row=(unsigned char *)last->pixels+y*last->pitch;
        assert(!memcmp(a_row,b_row,width));
    }
    SDL_DestroySurface(first); SDL_DestroySurface(last);
    outline_test_key(a,SDLK_ESCAPE,0);
    assert(!outline_is_visible(a) && !a->outline_keyboard && a->edit->cursor==(int)start && a->edit->highlight1==(int)end);
    /* Keep the reading location and reversed selection when a toolbar action
     * cancels composition. Keyboard shortcuts during preedit still belong to the IME. */
    manual_editor_scroll(a,160); assert(a->scroll_manual);
    float passage=a->scroll;
    SDL_Event ime; SDL_zero(ime);
    ime.type=SDL_EVENT_TEXT_EDITING; ime.edit.text="拼音"; ime.edit.length=2;
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && a->edit->composition_snapshot);
    outline_test_key(a,SDLK_O,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    assert(a->edit->composition_snapshot && !outline_is_visible(a));
    click(a,a->outline_button.x+12,a->outline_button.y+18);
    assert(outline_is_visible(a) && a->outline_keyboard && !a->edit->composition_snapshot);
    assert(a->edit->cursor==(int)start && a->edit->highlight1==(int)end && a->edit->highlight2==(int)start);
    assert(a->scroll_manual && SDL_fabsf(a->scroll-passage)<1);
    SDL_Event commit; SDL_zero(commit); commit.type=SDL_EVENT_TEXT_INPUT; commit.text.text="输入";
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && !a->edit->composition_snapshot);
    assert(SDL_AppEvent(a,&commit)==SDL_APP_CONTINUE && ce_document_revision(a->doc)==rev);
    outline_test_key(a,SDLK_ESCAPE,0);
    assert(!outline_is_visible(a) && a->scroll_manual && SDL_fabsf(a->scroll-passage)<1);
    reveal_cursor(a);
    outline_test_key(a,SDLK_O,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    outline_test_key(a,SDLK_HOME,0);
    SDL_FRect list=outline_list_box(a);
    float top=list.y+OUTLINE_ROW_HEIGHT/2,scroll=a->scroll;
    /* A wheel between press and release must never jump to the newly exposed row. */
    pointer(a,SDL_EVENT_MOUSE_BUTTON_DOWN,66,top);
    SDL_Event wheel; SDL_zero(wheel); wheel.type=SDL_EVENT_MOUSE_WHEEL;
    wheel.wheel.mouse_x=66; wheel.wheel.mouse_y=top; wheel.wheel.y=-2;
    assert(SDL_AppEvent(a,&wheel)==SDL_APP_CONTINUE && a->sidebar_scroll>=OUTLINE_ROW_HEIGHT);
    pointer(a,SDL_EVENT_MOUSE_BUTTON_UP,66,top);
    assert(outline_is_visible(a) && a->edit->highlight1==(int)end && a->edit->cursor==(int)start);
    outline_test_key(a,SDLK_HOME,0);
    outline_test_finger(a,SDL_EVENT_FINGER_DOWN,18,top);
    assert(v->pointer); outline_test_finger(a,SDL_EVENT_FINGER_CANCELED,18,top);
    assert(!v->pointer && v->count==22 && a->edit->cursor==(int)start && a->scroll==scroll);
    /* A swipe beginning over the H2 disclosure pans only the list. */
    outline_test_finger(a,SDL_EVENT_FINGER_DOWN,31,top+OUTLINE_ROW_HEIGHT);
    outline_test_finger(a,SDL_EVENT_FINGER_MOTION,31,top-14);
    outline_test_finger(a,SDL_EVENT_FINGER_UP,31,top-14);
    assert(v->count==22 && a->sidebar_scroll>0 && a->scroll==scroll && a->edit->cursor==(int)start);
    outline_test_key(a,SDLK_HOME,0); assert(a->sidebar_scroll==0);
    outline_test_finger(a,SDL_EVENT_FINGER_DOWN,18,top);
    outline_test_finger(a,SDL_EVENT_FINGER_UP,18,top);
    assert(v->count==19 && outline_is_visible(a));
    outline_test_key(a,SDLK_END,0);
    size_t offset=v->index.entries[v->visible[v->selected]].start;
    outline_test_key(a,SDLK_RETURN,0);
    assert(!outline_is_visible(a) && !a->outline_keyboard && a->edit->cursor==(int)offset && a->edit->highlight1<0);
    assert(ce_document_revision(a->doc)==rev);
    assert(SDL_SetWindowSize(a->window,1100,760)); layout(a);
    outline_test_key(a,SDLK_O,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    assert(outline_is_visible(a) && a->outline_keyboard);
    outline_test_key(a,SDLK_HOME,0);
    outline_test_key(a,SDLK_RIGHT,0);
    outline_test_key(a,SDLK_DOWN,0); outline_test_key(a,SDLK_DOWN,0);
    a->dark=true; screenshot(a,root,"outline-desktop"); a->dark=false;
    /* A candidate visible before a resize must remain reachable in the shorter drawer. */
    outline_test_key(a,SDLK_END,0); size_t selected=v->selected;
    assert(SDL_SetWindowSize(a->window,390,320)); layout(a); draw(a);
    list=outline_list_box(a);
    float selected_y=list.y+selected*OUTLINE_ROW_HEIGHT-a->sidebar_scroll;
    assert(v->selected==selected && selected_y>=list.y && selected_y+OUTLINE_ROW_HEIGHT<=list.y+list.h+.01f);
    float grip=list.x+list.w-17;
    pointer(a,SDL_EVENT_MOUSE_BUTTON_DOWN,grip,selected_y+18);
    pointer(a,SDL_EVENT_MOUSE_MOTION,grip,selected_y-30); assert(v->pointer && v->moved);
    assert(SDL_SetWindowSize(a->window,1100,760)); layout(a);
    pointer(a,SDL_EVENT_MOUSE_BUTTON_UP,grip,selected_y-30);
    assert(!v->pointer && ce_document_revision(a->doc)==rev);
    outline_test_key(a,SDLK_ESCAPE,0);
    assert(outline_is_visible(a) && !a->outline_keyboard && a->edit->cursor==(int)offset);
}
static void outline_drag_refresh_regressions(App *a) {
    /* The desktop list is still docked. Reopen to acquire keyboard navigation. */
    outline_test_key(a,SDLK_O,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    outline_test_key(a,SDLK_O,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    outline_test_key(a,SDLK_HOME,0);
    OutlineView *v=&a->outline_view;
    assert(v->count==22 && a->sidebar_scroll==0);
    uint64_t moved=v->index.entries[v->visible[4]].key;
    SDL_FRect list=outline_list_box(a);
    float grip=list.x+list.w-18;
    float drop_y=list.y+5.8f*OUTLINE_ROW_HEIGHT;
    pointer(a,SDL_EVENT_MOUSE_BUTTON_DOWN,grip,list.y+4.5f*OUTLINE_ROW_HEIGHT);
    pointer(a,SDL_EVENT_MOUSE_MOTION,grip,drop_y);
    assert(v->pointer && v->moved);
    SDL_Event wheel; SDL_zero(wheel); wheel.type=SDL_EVENT_MOUSE_WHEEL;
    wheel.wheel.mouse_x=grip; wheel.wheel.mouse_y=drop_y; wheel.wheel.y=-1;
    assert(SDL_AppEvent(a,&wheel)==SDL_APP_CONTINUE && a->sidebar_scroll==OUTLINE_ROW_HEIGHT);
    pointer(a,SDL_EVENT_MOUSE_BUTTON_UP,grip,drop_y);
    assert(outline_count(a)==22 && v->index.entries[v->visible[6]].key==moved);
    assert(v->selected==6 && outline_context_row(a)==6);

    /* A refreshed, shorter document cancels capture and clamps the old End candidate. */
    outline_test_key(a,SDLK_END,0);
    float bottom=list.y+v->selected*OUTLINE_ROW_HEIGHT-a->sidebar_scroll+22;
    pointer(a,SDL_EVENT_MOUSE_BUTTON_DOWN,grip,bottom); assert(v->pointer);
    char error[128];
    assert(ce_document_import(a->doc,"<h1>新章节</h1><p>正文</p>",CE_FORMAT_HTML,error,sizeof error));
    sync_view(a); layout(a);
    assert(outline_count(a)==1 && !v->pointer && v->selected==0);
    uint64_t rev=ce_document_revision(a->doc);
    pointer(a,SDL_EVENT_MOUSE_BUTTON_UP,grip,bottom);
    outline_test_key(a,SDLK_END,0); outline_test_key(a,SDLK_RETURN,0);
    assert(a->edit->cursor==0 && ce_document_revision(a->doc)==rev && !a->outline_keyboard);
}
static void preview_regressions(App *a,const char *root,const char *uri) {
    /* Link coordinates must be transformed through phone scaling and scrolling;
     * blank space on the same row is not a link hit. */
    size_t start,end; assert(ce_document_find(a->preview.document,"查看文章链接",0,false,&start,&end));
    SDL_FRect caret; assert(ce_rich_layout_caret(a->preview.layout,start,&caret));
    a->preview.scroll=SDL_max(0,caret.y-100); draw(a);
    float x=a->preview.viewport.x+(caret.x+29)*a->preview.scale;
    float y=a->preview.viewport.y+(caret.y+24-a->preview.scroll+caret.h*.5f)*a->preview.scale;
    assert(contains(a->preview.viewport,x,y)); click(a,x,y); assert(strstr(a->status,"https://example.com/article"));
    message(a,"blank preview space"); click(a,a->preview.viewport.x+a->preview.viewport.w-2,y);
    assert(!strcmp(a->status,"blank preview space"));
    SDL_Texture *texture=a->preview.texture; float scale=a->preview.scale;
    a->preview.scale=0.000001f; preview_draw(a); assert(a->preview.texture==texture); a->preview.scale=scale;
    SDL_Event right={0}; right.type=SDL_EVENT_MOUSE_BUTTON_DOWN; right.button.button=SDL_BUTTON_RIGHT;
    right.button.x=a->preview.buttons[3].x+5; right.button.y=a->preview.buttons[3].y+5;
    assert(preview_event(a,&right) && a->preview.open);

    char *node_json=ce_image_node_json(uri,"alt","caption",300); assert(node_json);
    cJSON *node=cJSON_Parse(node_json); free(node_json); char error[256];
    char *url=preview_image_url(&a->images.store,node,error,sizeof error);
    assert(url && !strncmp(url,"assets/",7) && strlen(url)<80 && !strstr(url,"base64")); free(url);
    cJSON_Delete(node);

    /* Same document identity and revision, different asset root. A previous
     * successful preview must not hide missing assets in the new workspace. */
    char *old_root=a->notes_root; char other[2200]; SDL_snprintf(other,sizeof other,"%s/preview-other-library",root);
    images_destroy(a); a->notes_root=copy_string(other); assert(a->notes_root);
    uint64_t revision=ce_document_revision(a->doc);
    assert(!preview_prepare(a) && !a->preview.valid && *a->preview.error);
    assert(ce_document_revision(a->doc)==revision);
    char added[83]; assert(ce_image_store_add(&a->images.store,image_png,sizeof image_png,added,NULL) && !strcmp(added,uri));
    assert(preview_prepare(a) && a->preview.valid); /* resource revision retries cached failure */
    images_destroy(a); free(a->notes_root); a->notes_root=old_root;
    assert(preview_prepare(a) && a->preview.valid);
    float old_size=TTF_GetFontSize(a->font); assert(TTF_SetFontSize(a->font,old_size+1));
    assert(preview_prepare(a) && a->preview.font_size==old_size+1);
    assert(TTF_SetFontSize(a->font,old_size)); assert(preview_prepare(a));
}
#include "preview_chrome_checks.inc"
#include "preview_content_checks.inc"
static void preview_reader_checks(App *a) {
    char passages[8000]="";
    for(int i=1;i<=48;i++) {
        char line[150];
        SDL_snprintf(line,sizeof line,"<p>沿岸笔记 %d. We saw the tide turn twice while we walked along the coast.</p>",i);
        assert(SDL_strlcat(passages,line,sizeof passages)<sizeof passages);
    }
    assert(ce_document_import(a->doc,passages,CE_FORMAT_HTML,NULL,0));
    sync_view(a); a->sidebar=a->outline=a->focus=false; a->sidebar_manual=true;
    assert(SDL_SetWindowSize(a->window,840,580)); layout(a);
    size_t start,end; assert(ce_document_find(a->doc,"沿岸笔记 40",0,false,&start,&end));
    a->edit->highlight1=(int)end; a->edit->highlight2=a->edit->cursor=(int)start;
    EditBox_SetFocus(a->edit,true); scroll_editor_to(a,0); manual_editor_scroll(a,480);
    float writing_y=a->scroll; assert(writing_y>200);
    char *original=ce_document_export_json(a->doc); assert(original);
    outline_test_key(a,SDLK_E,SDL_KMOD_GUI|SDL_KMOD_SHIFT);
    BlogPreview *p=&a->preview;
    assert(preview_visible(a) && p->keyboard && !a->edit->has_focus && p->area.x>0);
    preview_draw(a); assert(p->paint_valid);
    unsigned draws=counted_layout_draws;
    for(int i=0;i<100;i++) preview_draw(a);
    assert(counted_layout_draws==draws);
    outline_test_key(a,SDLK_PAGEDOWN,0); assert(p->scroll>100);
    preview_draw(a); assert(counted_layout_draws==draws+1);
    preview_draw(a); assert(counted_layout_draws==draws+1);
    SDL_Event e; SDL_zero(e); e.type=SDL_EVENT_RENDER_TARGETS_RESET;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE && !p->paint_valid);
    preview_draw(a); assert(p->paint_valid && counted_layout_draws==draws+2);
    e.type=SDL_EVENT_RENDER_DEVICE_RESET;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE && !p->texture);
    preview_draw(a); assert(p->paint_valid && counted_layout_draws==draws+3);
    float x,y;
    assert(SDL_RenderCoordinatesToWindow(a->renderer,p->viewport.x+10,p->viewport.y+10,&x,&y));
    assert(!preview_allows_image_drop(a,x,y) && p->keyboard);
    e.type=SDL_EVENT_TEXT_INPUT; e.text.text="禁止覆盖"; e.text.windowID=SDL_GetWindowID(a->window);
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
    outline_test_key(a,SDLK_BACKSPACE,0); outline_test_key(a,SDLK_A,SDL_KMOD_CTRL);
    outline_test_key(a,SDLK_B,SDL_KMOD_CTRL);
    char *after=ce_document_export_json(a->doc); assert(after && !strcmp(original,after));
    free(after); free(original);
    outline_test_key(a,SDLK_HOME,0); assert(p->scroll==0);
    outline_test_key(a,SDLK_ESCAPE,0);
    assert(!preview_visible(a) && a->edit->has_focus && SDL_fabsf(a->scroll-writing_y)<1);
    assert(a->edit->highlight1==(int)end && a->edit->highlight2==(int)start && a->edit->cursor==(int)start);
    assert(!p->texture && !p->snapshot && !p->document && !p->layout && !p->error_detail);
    assert(SDL_SetWindowSize(a->window,390,600)); layout(a);
    action(a,ACT_PREVIEW);
    draws=counted_layout_draws;
    draw(a); assert(p->paint_valid && p->area.w==a->width && counted_layout_draws==draws+1);
    draw(a); assert(counted_layout_draws==draws+1);
    action(a,ACT_PREVIEW);
}
static void duplicate_heading_folds(App *a) {
    const char *article="{\"type\":\"doc\",\"content\":["
        "{\"type\":\"heading\",\"attrs\":{\"level\":1,\"legacy\":4503599627370501},\"content\":[{\"type\":\"text\",\"text\":\"同名\"}]},"
        "{\"type\":\"heading\",\"attrs\":{\"level\":2},\"content\":[{\"type\":\"text\",\"text\":\"甲\"}]},"
        "{\"type\":\"heading\",\"attrs\":{\"level\":1,\"legacy\":4503599627370502},\"content\":[{\"type\":\"text\",\"text\":\"同名\"}]},"
        "{\"type\":\"heading\",\"attrs\":{\"level\":2},\"content\":[{\"type\":\"text\",\"text\":\"乙\"}]}]}";
    char error[256];
    assert(ce_document_import(a->doc,article,CE_FORMAT_JSON,error,sizeof error));
    sync_view(a);
    outline_clear(a); assert(outline_count(a)==4);
    OutlineView *v=&a->outline_view;
    uint64_t folded_key=v->index.entries[0].key;
    assert(folded_key!=v->index.entries[2].key);
    outline_toggle_fold(a,0);
    assert(v->count==3 && v->folded[0] && !v->folded[2]);
    assert(outline_reorder(a,0,2,true));
    assert(outline_count(a)==3 && !v->folded[0] && v->folded[2]);
    assert(v->index.entries[2].key==folded_key && !strcmp(ce_document_text(a->doc),"同名\n乙\n同名\n甲"));
    assert(ce_document_undo(a->doc)); sync_view(a);
    assert(outline_count(a)==3 && v->folded[0] && !v->folded[2] && v->index.entries[0].key==folded_key);
}
#include "outline_section_controls_checks.inc"
#include "outline_clock_checks.inc"
int main(int argc,char **argv) {
#ifdef _WIN32
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
#endif
    assert(argc>=3); char root[2048]; SDL_snprintf(root,sizeof root,"%s/run-%llu",argv[1],(unsigned long long)SDL_GetPerformanceCounter());
    void *state=NULL; char *args[]={"longform-test","--notes",root,"--font",argv[2]};
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE); App *a=state; char error[256];
    assert(ce_document_import(a->doc,"<h1>First chapter</h1><p>first body</p><h2>Detail</h2><p>detail body</p><h1>Second chapter</h1><p>second body</p>",CE_FORMAT_HTML,error,sizeof error));
    a->active=copy_string("longform.json"); sync_view(a); a->outline=a->sidebar=true; a->sidebar_manual=true; layout(a);
    assert(outline_count(a)==3); char *original=ce_document_export_json(a->doc);
    click(a,18,a->sidebar_area.y+56); assert(outline_count(a)==2);
    char *folded=ce_document_export_json(a->doc); assert(!strcmp(original,folded) && !ce_document_can_undo(a->doc)); free(folded);
    float x=a->sidebar_area.w-18,y=a->sidebar_area.y+56;
    pointer(a,SDL_EVENT_MOUSE_BUTTON_DOWN,x,y);
    pointer(a,SDL_EVENT_MOUSE_MOTION,x,y+62);
    pointer(a,SDL_EVENT_MOUSE_BUTTON_UP,x,y+62);
    assert(!strcmp(ce_document_text(a->doc),"Second chapter\nsecond body\nFirst chapter\nfirst body\nDetail\ndetail body"));
    assert(outline_count(a)==2); assert(ce_document_undo(a->doc)); sync_view(a);
    char *restored=ce_document_export_json(a->doc); assert(!strcmp(original,restored)); free(restored); free(original);
    screenshot(a,root,"outline-folded");
    /* A changed revision cancels an in-flight section drag. */
    outline_count(a); pointer(a,SDL_EVENT_MOUSE_BUTTON_DOWN,x,y);
    OutlineView *view=&a->outline_view;
    size_t *rows=view->visible;
    unsigned char *folds=view->folded;
    size_t heading_start=view->index.entries[2].start,characters=view->index.entries[0].characters;
    size_t insert,body_end;
    assert(ce_document_find(a->doc,"first body",0,false,&insert,&body_end));
    assert(ce_document_insert(a->doc,insert,"新")); sync_view(a);
    assert(outline_count(a)==2 && rows==view->visible && folds==view->folded && folds[0]);
    assert(view->index.entries[2].start==heading_start+strlen("新") && view->index.entries[0].characters==characters+1);
    assert(!view->pointer);
    pointer(a,SDL_EVENT_MOUSE_MOTION,x,y+62); pointer(a,SDL_EVENT_MOUSE_BUTTON_UP,x,y+62);
    assert(!strncmp(ce_document_text(a->doc),"First chapter",13));
    outline_count(a); pointer(a,SDL_EVENT_MOUSE_BUTTON_DOWN,x,y);
    char *old_name=a->active; a->active=copy_string("another-note.json"); assert(a->active);
    pointer(a,SDL_EVENT_MOUSE_MOTION,x,y+62); assert(!a->outline_view.pointer);
    pointer(a,SDL_EVENT_MOUSE_BUTTON_UP,x,y+62); assert(!strncmp(ce_document_text(a->doc),"First chapter",13));
    free(a->active); a->active=old_name;
    outline_navigation_regressions(a,root);
    outline_drag_refresh_regressions(a);
    duplicate_heading_folds(a);
    outline_section_controls_checks(a,root);
    outline_clock_checks(a);

    assert(images_ready(a)); char uri[83]; assert(ce_image_store_add(&a->images.store,image_png,sizeof image_png,uri,NULL));
    const char *article="<h1>给文字留出空间</h1><p>这是发布前的检查：图片、链接和代码都应该出现在最终文章里。A long article needs a readable line length and a clear hierarchy. The preview lets us inspect the same article at desktop and phone widths before export.</p><blockquote><p>先把想法写下来，再慢慢整理。</p></blockquote><pre><code>int main(void) {\n    return 0;\n}</code></pre><p><a href=\"https://example.com/article\">查看文章链接</a></p>";
    assert(ce_document_import(a->doc,article,CE_FORMAT_HTML,error,sizeof error));
    char *node=ce_image_node_json(uri,"红绿相间的色块","图片说明会随文章一起导出",300); assert(node);
    assert(ce_document_insert_node(a->doc,ce_document_length(a->doc),node)); free(node);
    ce_document_mark_saved(a->doc); citation_refresh(a); sync_view(a);
    assert(SDL_SetWindowSize(a->window,1400,900)); a->outline=false; layout(a);
    original=ce_document_export_json(a->doc); uint64_t revision=ce_document_revision(a->doc);
    action(a,ACT_PREVIEW); draw(a); assert(a->preview.open && a->preview.valid);
    assert(a->editor_area.x+a->editor_area.w<a->preview.area.x);
    assert(a->preview.images==1 && a->preview.code==1 && a->preview.links==1);
    assert(a->preview.width==720 && a->preview.texture);
    float desktop_height=ce_rich_layout_height(a->preview.layout);
    screenshot(a,root,"publish-desktop");
    click(a,a->preview.buttons[1].x+10,a->preview.buttons[1].y+10); draw(a);
    assert(a->preview.mobile && a->preview.width==390 && a->preview.valid);
    assert(a->preview.viewport.w==390 && a->preview.scale==1.0f);
    assert(ce_rich_layout_height(a->preview.layout)>desktop_height);
    /* The second pane is first painted into a target. At 2x its texture
     * must retain display pixels and continue to use the same layout units. */
    SDL_Texture *dense_target=SDL_CreateTexture(a->renderer,SDL_PIXELFORMAT_RGBA8888,
        SDL_TEXTUREACCESS_TARGET,a->width*2,a->height*2);
    assert(dense_target && SDL_SetRenderTarget(a->renderer,dense_target));
    assert(SDL_SetRenderLogicalPresentation(a->renderer,a->width,a->height,SDL_LOGICAL_PRESENTATION_STRETCH));
    size_t generation=ce_rich_layout_generation(a->preview.layout);
    preview_draw(a);
    assert(SDL_GetRenderTarget(a->renderer)==dense_target && a->preview.texture->w==780);
    assert(ce_rich_layout_generation(a->preview.layout)==generation);
    assert(SDL_SetRenderTarget(a->renderer,NULL));
    SDL_DestroyTexture(dense_target);
    preview_draw(a); assert(a->preview.texture->w==390);
    screenshot(a,root,"publish-mobile-width");
    assert(ce_document_revision(a->doc)==revision);
    restored=ce_document_export_json(a->doc); assert(!strcmp(original,restored)); free(restored); free(original);
    assert(SDL_SetWindowSize(a->window,390,844)); layout(a); draw(a);
    assert(!a->edit->has_focus && !a->sidebar_area.w && a->preview.area.x==0 && a->preview.viewport.w<=390);
    screenshot(a,root,"publish-phone");
    preview_regressions(a,root,uri);
    click(a,a->preview.buttons[3].x+10,a->preview.buttons[3].y+10); assert(!a->preview.open && a->edit->has_focus);
    preview_chrome_checks(a,root);
    preview_reader_checks(a);
    assert(ce_document_import(a->doc,"{\"type\":\"doc\",\"content\":[{\"type\":\"unsupportedForPublish\"}]}",CE_FORMAT_JSON,error,sizeof error));
    sync_view(a); action(a,ACT_PREVIEW); assert(!preview_prepare(a) && !a->preview.valid && *a->preview.error);
    preview_chrome_error_checks(a,root);
    preview_content_checks(a);
    SDL_AppQuit(a,SDL_APP_SUCCESS); return 0;
}
