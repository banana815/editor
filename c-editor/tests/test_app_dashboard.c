#define SDL_MAIN_HANDLED 1
#include <assert.h>
#include <SDL3_ttf/SDL_ttf.h>
#include "platform_persistence.h"
static int fail_font_copy=-1;
static TTF_Font *test_copy_font(TTF_Font *source) {
    if(fail_font_copy==0) { fail_font_copy=-1; return NULL; }
    if(fail_font_copy>0) --fail_font_copy;
    return TTF_CopyFont(source);
}
/* Native writes stay real. Hold a single flush to exercise the browser's
 * completion, failure, retry and cancellation paths deterministically. */
static bool defer_save;
static PlatformPersistCallback held;
static void *held_context;
static void test_persist(PlatformPersistCallback callback,void *context) {
    if(!defer_save) { platform_persist(callback,context); return; }
    assert(!held); held=callback; held_context=context;
}
static bool test_pending(void) { return held!=NULL || platform_persist_pending(); }
static void finish_save(bool success) {
    assert(held); PlatformPersistCallback callback=held; held=NULL;
    callback(success,success?"":"fixture flush failed",held_context);
}
#define platform_persist test_persist
#define platform_persist_pending test_pending
#define TTF_CopyFont test_copy_font
#include "../src/app.c"
#undef TTF_CopyFont
#undef platform_persist
#undef platform_persist_pending
#undef main
#ifdef _MSC_VER
#include <crtdbg.h>
#endif
static const char *screenshot_dir;
static void capture(App *a,const char *name) {
    if(!screenshot_dir) return;
    char path[2048]; SDL_snprintf(path,sizeof path,"%s/%s.bmp",screenshot_dir,name);
    unsigned frames=a->frames; a->frames=2; a->screenshot=path;
    draw(a); a->screenshot=NULL; a->frames=frames;
}

static void key(App *a,SDL_Keycode keycode,SDL_Keymod mod) {
    SDL_Event e={0}; e.type=SDL_EVENT_KEY_DOWN; e.key.key=keycode; e.key.mod=mod;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}
static void input(App *a,const char *s) {
    SDL_Event e={0}; e.type=SDL_EVENT_TEXT_INPUT; e.text.text=s;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}
static void preedit(App *a,const char *s) {
    SDL_Event e={0}; e.type=SDL_EVENT_TEXT_EDITING; e.edit.text=s;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}
static void click(App *a,SDL_FRect box) {
    assert(box.w>0 && box.h>0);
    SDL_Event e={0}; e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.button=SDL_BUTTON_LEFT; e.button.clicks=1;
    assert(SDL_RenderCoordinatesToWindow(a->renderer,box.x+box.w/2,box.y+box.h/2,&e.button.x,&e.button.y));
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
    e.type=SDL_EVENT_MOUSE_BUTTON_UP; assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}
static void control(App *a,size_t index,DashboardCommand command) {
    a->dashboard.selected=index;
    DashboardPage page=dashboard_page(a,false,-1,-1);
    assert(index<page.count && page.current.command==command);
    click(a,page.selected_box);
}
static void submit(App *a,const char *s,SDL_Keymod mods) {
    assert(EditBox_SetText(a->prompt,s)); key(a,SDLK_RETURN,mods);
}
static void create_note(App *a,const char *name,const char *html) {
    char error[256]; CeDocument *d=ce_document_new(); assert(d);
    assert(ce_document_import(d,html,CE_FORMAT_HTML,error,sizeof error));
    char *json=ce_document_export_json(d); assert(json);
    assert(note_store_create(&a->store,name,json,strlen(json))==NOTE_OK);
    free(json); ce_document_free(d);
}
static const char active_note[]="A-Draft.json",other_note[]="BlueAtlas.json";
static void fixtures(App *a) {
    char html[4096]="<h1>Introduction</h1><p><span data-notelab-comment=\"1\">草<strong>稿</strong></span>"
        " and <span data-notelab-footnote=\"source 甲\">引<em>文</em></span></p>";
    for(int i=0;i<32;i++) SDL_strlcat(html,"<p>Section text for scrolling.</p>",sizeof html);
    SDL_strlcat(html,"<h6>第六章 Hidden Summit</h6>",sizeof html);
    create_note(a,active_note,html); create_note(a,other_note,"<p>Atlas body</p>");
    CeArticleInfo info={.folder="Field Research",.tags="地理, cartography, 中甲",.synopsis="月下的潮汐记录",.status=2,.material=true};
    assert(ce_writing_article_set(&a->writing_store,other_note,&info));
    assert(refresh_files(a) && open_note(a,active_note)); layout(a);
}
static void test_dock(App *a) {
    SDL_Keymod shortcut=SDL_KMOD_CTRL|SDL_KMOD_SHIFT;
    float previous=a->editor_area.w;
    key(a,SDLK_D,shortcut|SDL_KMOD_ALT); assert(!a->dashboard_open);
    preedit(a,"待"); key(a,SDLK_D,shortcut); key(a,SDLK_P,SDL_KMOD_CTRL);
    assert(!a->dashboard_open && a->prompt_mode==PROMPT_NONE); preedit(a,"");
    key(a,SDLK_D,shortcut); assert(a->dashboard_open && a->edit->has_focus);
    assert(a->editor_area.w<previous && a->editor_area.x+a->editor_area.w<=a->dashboard.area.x);
    a->edit->cursor=(int)ce_document_length(a->doc); input(a," live");
    assert(strstr(ce_document_text(a->doc),"Summit live") && a->edit->has_focus);
    action(a,ACT_PREVIEW); assert(a->preview.open && !a->dashboard_open);
    key(a,SDLK_D,SDL_KMOD_GUI|SDL_KMOD_SHIFT); assert(a->dashboard_open && !a->preview.open && a->edit->has_focus);
    key(a,SDLK_D,shortcut); assert(!a->dashboard_open); click(a,a->dashboard_button); assert(a->dashboard_open);
    action(a,ACT_FOCUS); assert(!a->dashboard.area.w); action(a,ACT_FOCUS); assert(a->dashboard.area.w);
    key(a,SDLK_F6,0); assert(a->dashboard.navigating);
    for(int i=1;i<=4;i++) { key(a,SDLK_RIGHT,0); assert((int)a->dashboard.tab==i%4); }
    key(a,SDLK_F6,0); assert(!a->dashboard.navigating && a->edit->has_focus);
}
static void test_overview(App *a) {
    control(a,0,DASH_TARGET); assert(a->prompt_mode==PROMPT_GOAL);
    submit(a,"80",0); assert(a->article_info.goal==80 && a->edit->has_focus);
    control(a,1,DASH_UNIT); control(a,2,DASH_MODE);
    control(a,4,DASH_MATERIAL); assert(a->article_info.material);
    control(a,3,DASH_DEADLINE); submit(a,"2031-02-29",0); assert(a->prompt_mode==PROMPT_DEADLINE && !a->article_info.goal_deadline);
    submit(a,"2032-02-29",0); assert(a->prompt_mode==PROMPT_NONE && a->article_info.goal_deadline);
    control(a,3,DASH_DEADLINE); assert(!strcmp(a->prompt->text->text,"2032-02-29")); submit(a,"",0);
    CeArticleInfo saved;
    assert(ce_writing_article_get(&a->writing_store,active_note,&saved) && saved.goal==80 &&
        saved.goal_unit==CE_GOAL_UNIT_WORDS && saved.goal_mode==CE_GOAL_MODE_ABOUT && saved.material && !saved.goal_deadline);
    control(a,4,DASH_MATERIAL); assert(!a->article_info.material);
    assert(save_document(a)); draw(a);
    assert(a->dashboard.history_ok && a->dashboard.history.today_chars==4 && a->dashboard.history.today_words==1);
    assert(a->dashboard.history.week_chars==4 && a->dashboard.history.week_words==1);
    assert(a->dashboard.history.current_streak==1 && a->dashboard.history.best_streak==1);
    capture(a,"dashboard-overview");
    for(unsigned i=2;i<=4;i++) {
        control(a,1,DASH_UNIT); control(a,2,DASH_MODE);
        assert(a->article_info.goal_unit==i%3 && a->article_info.goal_mode==i%3);
    }
}
static void test_outline_notes(App *a) {
    bool sidebar=a->sidebar; assert(sidebar && !a->outline);
    click(a,a->dashboard.tabs[DASH_OUTLINE]); assert(a->dashboard.tab==DASH_OUTLINE);
    control(a,0,DASH_JUMP); assert(a->edit->cursor==0 && a->scroll==0);
    control(a,1,DASH_JUMP);
    size_t h=(size_t)(strstr(ce_document_text(a->doc),"第六章")-ce_document_text(a->doc));
    assert((size_t)a->edit->cursor==h && a->scroll>0 && a->sidebar && !a->outline);
    click(a,a->dashboard.tabs[DASH_NOTES]); draw(a);
    assert(a->dashboard.mark_count==2);
    control(a,0,DASH_SYNOPSIS); assert(a->prompt_mode==PROMPT_SYNOPSIS);
    input(a,"第一行"); key(a,SDLK_RETURN,0); input(a,"第二行"); key(a,SDLK_RETURN,SDL_KMOD_CTRL);
    assert(a->prompt_mode==PROMPT_NONE && a->edit->has_focus && !strcmp(a->article_info.synopsis,"第一行\n第二行"));
    CeArticleInfo stored; assert(ce_writing_article_get(&a->writing_store,active_note,&stored) && !strcmp(stored.synopsis,a->article_info.synopsis));
    const char *text=ce_document_text(a->doc),*marked[]={"草稿","引文"};
    for(size_t i=0;i<2;i++) {
        control(a,1+i,DASH_JUMP); size_t start,end; get_selection(a,&start,&end);
        assert(start==(size_t)(strstr(text,marked[i])-text) && end-start==strlen(marked[i]));
        assert((size_t)a->edit->cursor==end && a->sidebar && a->edit->has_focus);
    }
}
static CeWritingPrefs test_typography(App *a) {
    const SDL_Color papers[]={{255,255,253,255},{248,241,227,255},{234,242,236,255},{25,30,36,255}};
    click(a,a->dashboard.tabs[DASH_TYPOGRAPHY]);
    size_t start,end; get_selection(a,&start,&end);
    for(unsigned i=0;i<4;i++) {
        control(a,i,DASH_THEME); draw(a);
        SDL_Color actual=paper(a);
        assert(a->prefs.theme==i && a->dark==(i==CE_PAPER_THEME_MIDNIGHT) && !memcmp(&actual,&papers[i],sizeof actual));
    }
    for(unsigned i=0;i<4;i++) { action(a,ACT_THEME); assert(a->prefs.theme==i && a->dark==(i==3)); }
    assert(SDL_SetWindowSize(a->window,1600,870)); layout(a);
    assert(a->editor_area.w==a->prefs.column_width);
    SDL_FRect before,after; assert(EditBox_CaretRect(a->edit,2,&before));
    control(a,5,DASH_SIZE); control(a,7,DASH_SPACING); control(a,9,DASH_WIDTH); control(a,10,DASH_MARKDOWN);
    assert(a->prefs.font_size==20 && a->prefs.line_height_pct==165 && a->prefs.column_width==760);
    assert(!a->prefs.inline_markdown && !a->inline_markdown_enabled && a->editor_area.w==760);
    assert(TTF_GetFontSize(a->edit->font)==20 && EditBox_CaretRect(a->edit,2,&after) && after.h>before.h);
    size_t s,e; get_selection(a,&s,&e); assert(s==start && e==end);
    control(a,4,DASH_SIZE); control(a,6,DASH_SPACING); control(a,8,DASH_WIDTH);
    assert(a->prefs.font_size==18 && a->prefs.line_height_pct==155 && a->prefs.column_width==720);
    control(a,5,DASH_SIZE); control(a,7,DASH_SPACING); control(a,9,DASH_WIDTH);
    CeWritingPrefs expected=a->prefs,stored;
    assert(ce_writing_prefs_get(&a->writing_store,&stored) && writing_prefs_equal(expected,stored));
    CeWritingPrefs limits=expected;
    limits.font_size=14; limits.line_height_pct=130; limits.column_width=560;
    assert(writing_change_prefs(a,limits,true));
    control(a,4,DASH_SIZE); control(a,6,DASH_SPACING); control(a,8,DASH_WIDTH);
    assert(writing_prefs_equal(limits,a->prefs));
    limits.font_size=26; limits.line_height_pct=200; limits.column_width=920;
    assert(writing_change_prefs(a,limits,true));
    control(a,5,DASH_SIZE); control(a,7,DASH_SPACING); control(a,9,DASH_WIDTH);
    assert(writing_prefs_equal(limits,a->prefs));
    assert(writing_change_prefs(a,expected,true));
    capture(a,"dashboard-type");
    CeRichLayout *previous=a->rich; TTF_Font *font=a->edit->font;
    fail_font_copy=1; control(a,5,DASH_SIZE); assert(fail_font_copy==-1);
    assert(a->rich==previous && a->edit->font==font && writing_prefs_equal(a->prefs,expected));
    assert(ce_writing_prefs_get(&a->writing_store,&stored) && writing_prefs_equal(stored,expected));
    char *bytes=NULL; size_t length;
    assert(note_store_read(&a->writing_store.catalog_store,"preferences.json",&bytes,&length)==NOTE_OK);
    /* An unreadable sidecar exercises failure after fonts and layout are prepared. */
    assert(note_store_save(&a->writing_store.catalog_store,"preferences.json","{",1)==NOTE_OK);
    control(a,5,DASH_SIZE);
    assert(a->rich==previous && a->edit->font==font && writing_prefs_equal(expected,a->prefs));
    assert(note_store_save(&a->writing_store.catalog_store,"preferences.json",bytes,length)==NOTE_OK); note_store_free(bytes);
    defer_save=true; control(a,4,DASH_SIZE); assert(a->prefs.font_size==18 && held);
    defer_save=false; fail_font_copy=0; finish_save(false);
    assert(fail_font_copy==0); fail_font_copy=-1;
    assert(writing_prefs_equal(a->prefs,expected) && a->edit->font==font);
    assert(ce_writing_prefs_get(&a->writing_store,&stored) && writing_prefs_equal(stored,expected));
    assert(save_document(a)); /* Retry the fixture flush. */
    return expected;
}
static void query(App *a,const char *text) {
    assert(a->prompt_mode==PROMPT_QUICK_OPEN && a->prompt->has_focus);
    EditBox_SelectAll(a->prompt); input(a,text);
}
static void test_quick(App *a) {
    action(a,ACT_DASHBOARD);
    key(a,SDLK_P,SDL_KMOD_ALT|SDL_KMOD_CTRL); assert(a->prompt_mode==PROMPT_NONE);
    key(a,SDLK_P,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); assert(a->prompt_mode==PROMPT_SEARCH_ALL); key(a,SDLK_ESCAPE,0);
    key(a,SDLK_P,SDL_KMOD_CTRL);
    assert(a->quick.count==4 && !a->edit->has_focus && a->prompt->has_focus);
    const char *queries[]={"blAtS","FLDRS","Crtgr","月潮记"};
    for(size_t i=0;i<SDL_arraysize(queries);i++) {
        query(a,queries[i]); assert(a->quick.count==1 && !a->quick.hits[0].heading);
        assert(!strcmp(a->files.names[a->quick.hits[0].index],other_note));
    }
    query(a,"汐下"); assert(!a->quick.count);
    query(a,"串"); assert(!a->quick.count); /* Its UTF-8 bytes occur as a subsequence of 中甲. */
    query(a,"#"); assert(a->quick.count==2 && a->quick.hits[0].heading);
    key(a,SDLK_DOWN,0); assert(a->quick.selected==1); key(a,SDLK_UP,0); assert(!a->quick.selected);
    key(a,SDLK_DOWN,0); key(a,SDLK_RETURN,0);
    assert(a->prompt_mode==PROMPT_NONE && a->edit->has_focus && a->sidebar);
    assert(!strncmp(ce_document_text(a->doc)+a->edit->cursor,"第六章",strlen("第六章")));
    key(a,SDLK_P,SDL_KMOD_GUI); query(a,"HDNsMt"); assert(a->quick.count==1 && a->quick.hits[0].heading);
    preedit(a,"候"); key(a,SDLK_RETURN,0); key(a,SDLK_ESCAPE,0);
    assert(a->prompt_mode==PROMPT_QUICK_OPEN && a->prompt->composition_snapshot);
    preedit(a,""); key(a,SDLK_ESCAPE,0); assert(a->prompt_mode==PROMPT_NONE && a->edit->has_focus);
    input(a,"未保存"); assert(ce_document_is_modified(a->doc));
    key(a,SDLK_P,SDL_KMOD_CTRL); query(a,"atlas");
    defer_save=true; key(a,SDLK_RETURN,0); assert(a->quick.pending_note && held && !strcmp(a->active,active_note));
    finish_save(false); quick_finish_pending(a);
    assert(a->prompt_mode==PROMPT_QUICK_OPEN && !a->quick.pending_note && ce_document_is_modified(a->doc));
    key(a,SDLK_RETURN,0); assert(held && a->quick.pending_note); key(a,SDLK_ESCAPE,0);
    finish_save(true); quick_finish_pending(a); assert(!strcmp(a->active,active_note) && a->edit->has_focus);
    input(a," pending"); char *expected=copy_string(ce_document_text(a->doc));
    assert(expected && strstr(expected,"未保存 pending"));
    key(a,SDLK_P,SDL_KMOD_GUI); query(a,"atlas");
    SDL_FRect row=a->quick.rows; row.h=50;
    click(a,row); assert(held && a->quick.pending_note && !strcmp(a->active,active_note));
    defer_save=false; finish_save(true); assert(SDL_AppIterate(a)==SDL_APP_CONTINUE);
    assert(!strcmp(a->active,other_note) && a->prompt_mode==PROMPT_NONE && a->edit->has_focus);
    char *saved=NULL; size_t length; assert(note_store_read(&a->store,active_note,&saved,&length)==NOTE_OK);
    CeDocument *disk=ce_document_new(); char error[256];
    assert(disk && ce_document_import(disk,saved,CE_FORMAT_JSON,error,sizeof error));
    assert(!strcmp(ce_document_text(disk),expected));
    ce_document_free(disk); free(expected); note_store_free(saved);
    assert(note_store_create(&a->store,"broken.json","{broken",7)==NOTE_OK);
    for(int i=0;i<12;i++) {
        char name[32]; SDL_snprintf(name,sizeof name,"series-%02d.json",i);
        create_note(a,name,"<p>Series</p>");
    }
    assert(refresh_files(a)); key(a,SDLK_P,SDL_KMOD_CTRL); query(a,"series");
    for(size_t i=1;i<a->quick.count;i++) key(a,SDLK_DOWN,0);
    assert(a->quick.selected==11 && a->quick.first>0 && a->quick.first+a->quick.visible==12);
    capture(a,"quick-open");
    query(a,"broken"); key(a,SDLK_RETURN,0);
    assert(a->prompt_mode==PROMPT_QUICK_OPEN && !strcmp(a->active,other_note) && !strcmp(ce_document_text(a->doc),"Atlas body"));
    key(a,SDLK_ESCAPE,0); assert(a->edit->has_focus);
}
static void test_narrow(App *a) {
    assert(SDL_SetWindowSize(a->window,390,650)); layout(a);
    float width=a->editor_area.w;
    click(a,a->dashboard_button); assert(a->dashboard_open && a->dashboard.area.w && a->editor_area.w==width);
    assert(a->dashboard.close.x+a->dashboard.close.w<=a->width);
    draw(a); capture(a,"dashboard-narrow"); click(a,a->dashboard.close); assert(!a->dashboard_open && a->edit->has_focus);
}
int main(int argc,char **argv) {
#ifdef _MSC_VER
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE); _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
#endif
    assert(argc>=3);
    screenshot_dir=argc>3?argv[3]:NULL;
    char root[2048]; SDL_snprintf(root,sizeof root,"%s/run-%llu",argv[1],(unsigned long long)SDL_GetPerformanceCounter());
    char *args[]={"dashboard-test","--notes",root,"--font",argv[2]}; void *state=NULL;
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE); App *a=state;
    fixtures(a); test_dock(a); test_overview(a); test_outline_notes(a);
    CeWritingPrefs expected=test_typography(a);
    test_quick(a); test_narrow(a); SDL_AppQuit(a,SDL_APP_SUCCESS);
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE); a=state; layout(a);
    assert(writing_prefs_equal(a->prefs,expected) && a->dark && TTF_GetFontSize(a->edit->font)==expected.font_size);
    assert(a->inline_markdown_enabled==expected.inline_markdown && a->editor_area.w==expected.column_width);
    SDL_AppQuit(a,SDL_APP_SUCCESS); return 0;
}
