#define SDL_MAIN_HANDLED 1
#include <assert.h>
#include <SDL3_ttf/SDL_ttf.h>
#include "platform_persistence.h"
#include "writing_revision.h"
#include "fault_alloc.h"
static unsigned revision_scans;
static bool fail_revision_scan;
static bool test_revision_check(const CeDocument *doc,CeRevisionReport *out) {
    ++revision_scans;
    return !fail_revision_scan && ce_writing_revision_check(doc,out);
}
static int fail_font_copy=-1;
static TTF_Font *test_copy_font(TTF_Font *source) {
    if(fail_font_copy==0) { fail_font_copy=-1; return NULL; }
    if(fail_font_copy>0) --fail_font_copy;
    return TTF_CopyFont(source);
}
static char *copied_text;
static bool test_set_clipboard(const char *text) {
    SDL_free(copied_text); copied_text=SDL_strdup(text); return copied_text!=NULL;
}
/* Observe the group label and both rectangles emitted by the live progress bar. */
static struct {
    bool enabled;
    char label[160],pace[160];
    float widths[2];
    size_t bars;
} meter;
static TTF_Text *test_create_text(TTF_TextEngine *engine,TTF_Font *font,const char *text,size_t length) {
    if(meter.enabled && text) {
        if(!strncmp(text,"分组目标：",strlen("分组目标："))) SDL_strlcpy(meter.label,text,sizeof meter.label);
        if(strstr(text,"每日需写")) SDL_strlcpy(meter.pace,text,sizeof meter.pace);
    }
    return TTF_CreateText(engine,font,text,length);
}
static bool test_fill_rect(SDL_Renderer *renderer,const SDL_FRect *rect) {
    if(meter.enabled && rect && rect->h==4) {
        assert(meter.bars<2); meter.widths[meter.bars++]=rect->w;
    }
    return SDL_RenderFillRect(renderer,rect);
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
#define TTF_CreateText test_create_text
#define SDL_RenderFillRect test_fill_rect
#define SDL_SetClipboardText test_set_clipboard
#define ce_writing_revision_check test_revision_check
#include "../src/app.c"
#undef ce_writing_revision_check
#undef SDL_SetClipboardText
#undef TTF_CopyFont
#undef TTF_CreateText
#undef SDL_RenderFillRect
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
    SDL_Event e; SDL_zero(e); e.type=SDL_EVENT_KEY_DOWN; e.key.key=keycode; e.key.mod=mod;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}
static void input(App *a,const char *s) {
    SDL_Event e; SDL_zero(e); e.type=SDL_EVENT_TEXT_INPUT; e.text.text=s;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}
static void preedit(App *a,const char *s) {
    SDL_Event e; SDL_zero(e); e.type=SDL_EVENT_TEXT_EDITING; e.edit.text=s;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}
static void click(App *a,SDL_FRect box) {
    assert(box.w>0 && box.h>0);
    SDL_Event e; SDL_zero(e); e.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.button=SDL_BUTTON_LEFT; e.button.clicks=1;
    assert(SDL_RenderCoordinatesToWindow(a->renderer,box.x+box.w/2,box.y+box.h/2,&e.button.x,&e.button.y));
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
    e.type=SDL_EVENT_MOUSE_BUTTON_UP; assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}
static void control(App *a,size_t index,DashboardCommand command) {
    a->dashboard.selected=index;
    dashboard_reveal_selected(a);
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
    preedit(a,"待"); key(a,SDLK_D,shortcut); key(a,SDLK_P,SDL_KMOD_ALT|SDL_KMOD_CTRL);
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
    assert(DASH_TAB_COUNT==5);
    for(int i=1;i<=DASH_TAB_COUNT;i++) { key(a,SDLK_RIGHT,0); assert((int)a->dashboard.tab==i%DASH_TAB_COUNT); }
    key(a,SDLK_LEFT,0); assert(a->dashboard.tab==DASH_REVISION);
    key(a,SDLK_RIGHT,0); assert(a->dashboard.tab==DASH_OVERVIEW);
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
static void group_meter(App *a,int64_t now,const char *label,unsigned percent,const char *pace) {
    SDL_FRect body=a->dashboard.body;
    DashboardPage page={.a=a,.draw=true,.x=body.x,.y=body.y,.w=body.w};
    memset(&meter,0,sizeof meter); meter.enabled=true;
    dashboard_group_overview(&page,document_stats(a),now);
    meter.enabled=false;
    assert(!strcmp(meter.label,label) && !strcmp(meter.pace,pace));
    assert(meter.bars==2 && meter.widths[0]==body.w && SDL_fabsf(meter.widths[1]-body.w*percent/100.0f)<0.01f);
}
static void test_group_goals(App *a) {
    const char *draft="goal-draft.json",*folder="Proofs";
    create_note(a,draft,"<p>one two</p>");
    assert(refresh_files(a) && open_note(a,draft));
    if(!a->dashboard_open) dashboard_toggle(a);
    dashboard_tab(a,DASH_OVERVIEW);
    assert(dashboard_page(a,false,-1,-1).count==5);
    CeArticleInfo info={.folder="Proofs"};
    assert(writing_save_article(a,&info) && dashboard_page(a,false,-1,-1).count==9);
    control(a,5,DASH_GROUP_TARGET); assert(a->prompt_mode==PROMPT_GROUP_GOAL && !strcmp(a->prompt->text->text,"0"));
    submit(a,"10000001",0); assert(a->prompt_mode==PROMPT_GROUP_GOAL && !writing_group_goal(a).goal);
    defer_save=true; submit(a,"10",0); defer_save=false;
    assert(held==structure_persisted && a->prompt_mode==PROMPT_NONE); finish_save(true);
    control(a,5,DASH_GROUP_TARGET); assert(!strcmp(a->prompt->text->text,"10")); key(a,SDLK_ESCAPE,0);
    for(unsigned i=1;i<=4;i++) {
        control(a,6,DASH_GROUP_UNIT); control(a,7,DASH_GROUP_MODE);
        CeGroupGoal goal=writing_group_goal(a);
        assert(goal.goal_unit==i%3 && goal.goal_mode==i%3 && goal.goal==10);
    }
    control(a,8,DASH_GROUP_DEADLINE);
    assert(a->prompt_mode==PROMPT_GROUP_DEADLINE && (!a->prompt->text->text || !*a->prompt->text->text));
    submit(a,"2031-02-29",0); assert(a->prompt_mode==PROMPT_GROUP_DEADLINE && !writing_group_goal(a).goal_deadline);
    submit(a,"2032-02-29",0); assert(a->prompt_mode==PROMPT_NONE);
    int64_t now,deadline;
    assert(ce_writing_deadline_parse("2032-02-27",&now) && ce_writing_deadline_parse("2032-02-29",&deadline));
    CeWritingStore reopened={0}; CeGroupGoal saved;
    assert(ce_writing_store_open(&reopened,a->notes_root) && ce_writing_dashboard_goal_get(&reopened,folder,&saved));
    assert(saved.goal==10 && saved.goal_unit==CE_GOAL_UNIT_WORDS && saved.goal_mode==CE_GOAL_MODE_ABOUT && saved.goal_deadline==deadline);
    ce_writing_store_close(&reopened);
    group_meter(a,now,"分组目标：进行中 · 2 / 10 词",20,"剩余 2 天 · 每日需写 4 词");

    create_note(a,"goal-sibling.json","<p>three four five</p>");
    create_note(a,"goal-material.json","<p>unused reference words</p>");
    info=(CeArticleInfo){.folder="Proofs/Part"};
    assert(ce_writing_article_set(&a->writing_store,"goal-sibling.json",&info));
    info.material=true;
    assert(ce_writing_article_set(&a->writing_store,"goal-material.json",&info) && refresh_files(a));
    group_meter(a,now,"分组目标：进行中 · 5 / 10 词",50,"剩余 2 天 · 每日需写 3 词");
    a->edit->cursor=(int)ce_document_length(a->doc); input(a," six seven");
    assert(ce_document_is_modified(a->doc));
    group_meter(a,now,"分组目标：进行中 · 7 / 10 词",70,"剩余 2 天 · 每日需写 2 词");
    action(a,ACT_UNDO);
    group_meter(a,now,"分组目标：进行中 · 5 / 10 词",50,"剩余 2 天 · 每日需写 3 词");
    control(a,4,DASH_MATERIAL);
    group_meter(a,now,"分组目标：进行中 · 3 / 10 词",30,"剩余 2 天 · 每日需写 4 词");
    assert(!a->article_info.goal && !a->article_info.goal_deadline);
    control(a,8,DASH_GROUP_DEADLINE); assert(!strcmp(a->prompt->text->text,"2032-02-29")); submit(a,"",0);
    control(a,7,DASH_GROUP_MODE); control(a,5,DASH_GROUP_TARGET); submit(a,"2",0);
    group_meter(a,now,"分组目标：超出上限 · 3 / 2 词",100,"");
    control(a,5,DASH_GROUP_TARGET); submit(a,"0",0);
    assert(ce_writing_dashboard_goal_get(&a->writing_store,folder,&saved) && !saved.goal && !saved.goal_deadline);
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
    for(unsigned i=1;i<=5;i++) {
        control(a,11,DASH_EXPORT_STYLE);
        assert(a->prefs.export_style==i%4);
    }
    assert(!*a->prefs.custom_style);
    control(a,12,DASH_CUSTOM_STYLE); assert(!*a->prefs.custom_style);
    assert(ce_publish_style_save(a->notes_root,"Zine","p{}",NULL,0) && ce_publish_style_save(a->notes_root,"Atlas","h1{}",NULL,0));
    const char *cycle[]={"Atlas","Zine","","Atlas"};
    for(size_t i=0;i<SDL_arraysize(cycle);i++) {
        control(a,12,DASH_CUSTOM_STYLE);
        CeWritingPrefs saved;
        assert(a->prefs.export_style==CE_EXPORT_STYLE_BOOK && !strcmp(a->prefs.custom_style,cycle[i]));
        assert(ce_writing_prefs_get(&a->writing_store,&saved) && !strcmp(saved.custom_style,cycle[i]));
    }
    assert(a->prefs.focus_scope==CE_FOCUS_SCOPE_OFF && !a->paragraph_focus && a->prefs.smart_typography);
    control(a,13,DASH_FOCUS_SCOPE);
    assert(a->paragraph_focus && !a->sentence_focus);
    action(a,ACT_SENTENCE_FOCUS);
    CeWritingPrefs focused;
    assert(ce_writing_prefs_get(&a->writing_store,&focused) && focused.focus_scope==CE_FOCUS_SCOPE_OFF);
    assert(a->sentence_focus && !a->paragraph_focus);
    assert(a->appearance.value.sentence_focus && !a->appearance.value.paragraph_focus);
    for(int i=1;i<=6;i++) {
        control(a,13,DASH_FOCUS_SCOPE);
        assert(!a->sentence_focus && !a->appearance.value.sentence_focus);
        CeWritingPrefs saved;
        assert(ce_writing_prefs_get(&a->writing_store,&saved));
        assert(a->prefs.focus_scope==(CeFocusScope)(i%4) && saved.focus_scope==a->prefs.focus_scope);
        assert(a->paragraph_focus==(i%4!=0));
    }
    for(int i=0;i<3;i++) {
        control(a,14,DASH_SMART_TYPOGRAPHY);
        CeWritingPrefs saved;
        assert(ce_writing_prefs_get(&a->writing_store,&saved));
        assert(a->prefs.smart_typography==(i%2!=0) && saved.smart_typography==a->prefs.smart_typography);
    }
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
    control(a,12,DASH_CUSTOM_STYLE); control(a,13,DASH_FOCUS_SCOPE); control(a,14,DASH_SMART_TYPOGRAPHY);
    assert(a->rich==previous && a->edit->font==font && writing_prefs_equal(expected,a->prefs));
    assert(note_store_save(&a->writing_store.catalog_store,"preferences.json",bytes,length)==NOTE_OK); note_store_free(bytes);
    defer_save=true; control(a,4,DASH_SIZE); assert(a->prefs.font_size==18 && held);
    defer_save=false; fail_font_copy=0; finish_save(false);
    assert(fail_font_copy==0); fail_font_copy=-1;
    assert(writing_prefs_equal(a->prefs,expected) && a->edit->font==font);
    assert(ce_writing_prefs_get(&a->writing_store,&stored) && writing_prefs_equal(stored,expected));
    assert(save_document(a)); /* Retry the fixture flush. */
    defer_save=true; control(a,13,DASH_FOCUS_SCOPE); assert(held && a->prefs.focus_scope==CE_FOCUS_SCOPE_LINE);
    control(a,14,DASH_SMART_TYPOGRAPHY); assert(a->prefs.smart_typography);
    finish_save(true); /* The queued punctuation change gets its own flush. */
    assert(held && a->durable_prefs.focus_scope==CE_FOCUS_SCOPE_LINE && !a->durable_prefs.smart_typography);
    defer_save=false; finish_save(false);
    assert(a->paragraph_focus && a->prefs.focus_scope==CE_FOCUS_SCOPE_LINE && !a->prefs.smart_typography);
    assert(ce_writing_prefs_get(&a->writing_store,&stored) && writing_prefs_equal(a->prefs,stored));
    assert(save_document(a) && writing_change_prefs(a,expected,true));
    return expected;
}
static void query(App *a,const char *text) {
    assert(a->prompt_mode==PROMPT_QUICK_OPEN && a->prompt->has_focus);
    EditBox_SelectAll(a->prompt); input(a,text);
}
#if defined(_MSC_VER) && defined(_DEBUG)
static void quick_allocation_failures(App *a) {
    QuickOpen previous=a->quick;
    assert(EditBox_SetText(a->prompt,"atlas"));
    for(size_t point=1;;point++) {
        _CrtMemState before; _CrtMemCheckpoint(&before);
        crt_fault_begin(point);
        bool ok=quick_refresh(a);
        size_t calls=crt_fault_end();
        if(ok) {
            assert(point>calls && calls && !strcmp(a->quick.query,"atlas") && a->quick.count==1);
            printf("Quick Open retained the previous results at %zu allocation failures\n",calls);
            break;
        }
        assert(calls>=point && a->quick.query==previous.query && a->quick.hits==previous.hits);
        assert(a->quick.count==previous.count && a->quick.selected==previous.selected);
        crt_check_released(&before,"Quick Open",point);
    }
}
#endif
static void test_quick(App *a) {
    action(a,ACT_DASHBOARD);
    key(a,SDLK_P,SDL_KMOD_ALT); assert(a->prompt_mode==PROMPT_NONE);
    key(a,SDLK_P,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); assert(a->prompt_mode==PROMPT_SEARCH_ALL); key(a,SDLK_ESCAPE,0);
    key(a,SDLK_P,SDL_KMOD_ALT|SDL_KMOD_CTRL);
    assert(a->quick.count==4 && !a->edit->has_focus && a->prompt->has_focus);
#if defined(_MSC_VER) && defined(_DEBUG)
    quick_allocation_failures(a);
#endif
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
    key(a,SDLK_P,SDL_KMOD_ALT|SDL_KMOD_GUI); query(a,"HDNsMt"); assert(a->quick.count==1 && a->quick.hits[0].heading);
    preedit(a,"候"); key(a,SDLK_RETURN,0); key(a,SDLK_ESCAPE,0);
    assert(a->prompt_mode==PROMPT_QUICK_OPEN && a->prompt->composition_snapshot);
    preedit(a,""); key(a,SDLK_ESCAPE,0); assert(a->prompt_mode==PROMPT_NONE && a->edit->has_focus);
    input(a,"未保存"); assert(ce_document_is_modified(a->doc));
    key(a,SDLK_P,SDL_KMOD_ALT|SDL_KMOD_CTRL); query(a,"atlas");
    defer_save=true; key(a,SDLK_RETURN,0); assert(a->quick.pending_note && held && !strcmp(a->active,active_note));
    finish_save(false); quick_finish_pending(a);
    assert(a->prompt_mode==PROMPT_QUICK_OPEN && !a->quick.pending_note && ce_document_is_modified(a->doc));
    key(a,SDLK_RETURN,0); assert(held && a->quick.pending_note); key(a,SDLK_ESCAPE,0);
    finish_save(true); quick_finish_pending(a); assert(!strcmp(a->active,active_note) && a->edit->has_focus);
    input(a," pending"); char *expected=copy_string(ce_document_text(a->doc));
    assert(expected && strstr(expected,"未保存 pending"));
    key(a,SDLK_P,SDL_KMOD_ALT|SDL_KMOD_GUI); query(a,"atlas");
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
    assert(refresh_files(a)); key(a,SDLK_P,SDL_KMOD_ALT|SDL_KMOD_CTRL); query(a,"series");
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
static void revision_selection(App *a,size_t start,size_t length) {
    size_t from,to; get_selection(a,&from,&to);
    assert(from==start && to==start+length && (size_t)a->edit->cursor==to && a->edit->has_focus);
}
static void test_revision(App *a) {
    const char *name="Revision.json",*clean="Clean.json";
    create_note(a,name,"<p>🙂序 <span data-notelab-comment=\"1\">草<b>稿</b></span></p>"
                       "<p>非常非常好，中,文。</p>");
    create_note(a,clean,"<p>无需修改。</p>");
    assert(SDL_SetWindowSize(a->window,1100,720) && open_note(a,name)); layout(a);
    if(!a->dashboard_open) click(a,a->dashboard_button);
    Dashboard *d=&a->dashboard;
    click(a,d->tabs[DASH_OVERVIEW]);
    unsigned scans=revision_scans;
    draw(a); assert(revision_scans==scans && !d->revision_cached);
    int label_width=0; assert(TTF_GetStringSize(a->ui_font,"校对",0,&label_width,NULL));
    assert(d->area.w==292 && d->tabs[0].x>=d->area.x);
    for(int i=0;i<DASH_TAB_COUNT;i++) {
        SDL_FRect tab=d->tabs[i];
        assert(tab.w-10>=label_width && tab.x+tab.w<=d->area.x+d->area.w);
        if(i) assert(SDL_fabsf(tab.x-d->tabs[i-1].x-d->tabs[i-1].w)<0.01f);
    }
    click(a,d->tabs[DASH_REVISION]); draw(a);
    assert(d->tab==DASH_REVISION && revision_scans==++scans && d->report.count==3);
    assert(!strcmp(d->revision_summary,"共 3 项建议：\n1 出版项 · 2 排版/风格项"));
    assert(dashboard_page(a,false,-1,-1).count==4);
    size_t comment=strlen("🙂序 "),repeat=strlen("🙂序 草稿\n非常"),comma=strlen("🙂序 草稿\n非常非常好，中");
    uint64_t revision=ce_document_revision(a->doc);
    control(a,2,DASH_JUMP); revision_selection(a,repeat,strlen("非常"));
    control(a,0,DASH_JUMP); revision_selection(a,comma,1);
    control(a,0,DASH_JUMP); revision_selection(a,comment,strlen("草稿"));
    draw(a); capture(a,"dashboard-revision");
    assert(revision_scans==scans && ce_document_revision(a->doc)==revision && !ce_document_can_undo(a->doc));

    control(a,2,DASH_JUMP); input(a,"明确"); draw(a);
    assert(revision_scans==++scans && d->report.count==2 && ce_document_can_undo(a->doc));
    assert(strstr(ce_document_text(a->doc),"非常明确好"));
    click(a,d->close); action(a,ACT_UNDO); draw(a);
    assert(!a->dashboard_open && revision_scans==scans && strstr(ce_document_text(a->doc),"非常非常好"));
    click(a,a->dashboard_button); draw(a);
    assert(revision_scans==++scans && d->report.count==3);
    revision=ce_document_revision(a->doc);
    click(a,d->tabs[DASH_NOTES]);
    size_t length=ce_document_length(a->doc); writing_jump(a,length,length); input(a,"  末");
    assert(ce_document_revision(a->doc)!=revision);
    draw(a); assert(revision_scans==scans && d->revision_checked==revision);
    click(a,d->tabs[DASH_REVISION]); draw(a);
    assert(revision_scans==++scans && d->revision_checked==ce_document_revision(a->doc));
    assert(d->report.count==4 && d->report.items[3].kind==CE_REV_DOUBLE_SPACE);
    control(a,4,DASH_JUMP); revision_selection(a,length,2);
    action(a,ACT_UNDO); draw(a);
    assert(revision_scans==++scans && d->report.count==3 && d->next_issue==0);
    /* A failed scan never exposes the previous document's jump targets. */
    fail_revision_scan=true;
    assert(open_note(a,clean)); draw(a);
    assert(revision_scans==++scans && !d->revision_ok && dashboard_page(a,false,-1,-1).count==0);
    assert(!strcmp(d->revision_summary,"无法完成校对") && revision_scans==scans);
    fail_revision_scan=false;
    assert(open_note(a,clean)); draw(a);
    assert(revision_scans==++scans && d->revision_ok && !d->report.count && !strcmp(d->revision_summary,"未发现明显问题"));
    revision=ce_document_revision(a->doc);
    assert(open_note(a,name) && ce_document_revision(a->doc)!=revision); draw(a);
    assert(revision_scans==++scans && d->report.count==3);

    char html[4096]="";
    for(int i=0;i<64;i++) {
        char row[64]; SDL_snprintf(row,sizeof row,"<p>第%d行  正文</p>",i);
        SDL_strlcat(html,row,sizeof html);
    }
    create_note(a,"LongRevision.json",html); assert(open_note(a,"LongRevision.json"));
    draw(a); assert(revision_scans==++scans && d->report.count==64);
    click(a,d->tabs[DASH_REVISION]); key(a,SDLK_F6,0); key(a,SDLK_UP,0);
    DashboardPage page=dashboard_page(a,false,-1,-1);
    assert(d->navigating && d->selected==64 && d->scroll>0 && page.current.command==DASH_JUMP);
    assert(page.selected_box.y>=d->body.y && page.selected_box.y+page.selected_box.h<=d->body.y+d->body.h+1);
    const char *text=ce_document_text(a->doc);
    size_t last=(size_t)(strstr(text,"第63行")-text)+strlen("第63行");
    click(a,page.selected_box); revision_selection(a,last,2);
    assert(SDL_SetWindowSize(a->window,390,650)); layout(a);
    click(a,d->tabs[DASH_REVISION]); control(a,0,DASH_JUMP);
    revision_selection(a,strlen("第0行"),2);
    assert(!a->dashboard_open && revision_scans==scans && !ce_document_is_modified(a->doc));
}
static void reference_scroll(App *a) {
    SplitReference *r=&a->split_ref;
    float x,y,editor_scroll=a->scroll;
    assert(SDL_RenderCoordinatesToWindow(a->renderer,r->body.x+20,r->body.y+150,&x,&y));
    SDL_Event e; SDL_zero(e); e.type=SDL_EVENT_MOUSE_WHEEL; e.wheel.mouse_x=x; e.wheel.mouse_y=y; e.wheel.y=-2;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE && r->scroll==96 && a->scroll==editor_scroll);
    e=(SDL_Event){0}; e.type=SDL_EVENT_MOUSE_BUTTON_DOWN; e.button.button=SDL_BUTTON_LEFT; e.button.x=x; e.button.y=y;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE && r->dragging);
    e=(SDL_Event){0}; e.type=SDL_EVENT_MOUSE_MOTION; e.motion.x=x; e.motion.y=y-75;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE && r->scroll>160);
    e=(SDL_Event){0}; e.type=SDL_EVENT_MOUSE_BUTTON_UP; e.button.button=SDL_BUTTON_LEFT; e.button.x=x; e.button.y=y-75;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE && !r->dragging && a->scroll==editor_scroll);
}
static void same_file(App *a,const char *name,const char *expected) {
    char *bytes=NULL; size_t size;
    assert(note_store_read(&a->store,name,&bytes,&size)==NOTE_OK && size==strlen(expected) && !strcmp(bytes,expected));
    note_store_free(bytes);
}
static void reference_citation(App *a) {
    const char *name="Research.json"; char error[256];
    CeZoteroItem item={.id="R",.item_key="R",.title="Research",
        .csl_json="{\"id\":\"R\",\"type\":\"book\",\"title\":\"Field research\",\"author\":[{\"family\":\"Doe\"}],\"issued\":{\"date-parts\":[[2020]]}}"};
    CeDocument *doc=ce_document_new(); char *id=NULL;
    assert(doc && ce_citation_insert(doc,0,&item,"12","Field note",&id,error,sizeof error));
    free(id); char *json=ce_document_export_json(doc); ce_document_free(doc); assert(json);
    assert(note_store_create(&a->store,name,json,strlen(json))==NOTE_OK);
    CeArticleInfo info=a->article_info; info.material=true; info.order=-100;
    assert(ce_writing_article_set(&a->writing_store,name,&info) && refresh_files(a));
    action(a,ACT_SPLIT_REF); assert(a->split_ref.name && !strcmp(a->split_ref.name,name));
    click(a,a->split_ref.buttons[1]);
    assert(copied_text && strstr(copied_text,"Doe") && strstr(copied_text,"2020") && strstr(copied_text,"Field note"));
    assert(strstr(copied_text,"Field research") && !strstr(copied_text,"<div") && !strstr(copied_text,"\xEF\xBF\xBC"));
    same_file(a,name,json); free(json); action(a,ACT_SPLIT_REF);
}
static void reference_missing_asset(App *a) {
    const char *image="{\"type\":\"doc\",\"content\":[{\"type\":\"image\",\"attrs\":{\"alt\":\"Sketch\","
        "\"src\":\"notelab-asset:0000000000000000000000000000000000000000000000000000000000000000.png\"}}]}";
    const char *name="Sketch.json";
    assert(note_store_create(&a->store,name,image,strlen(image))==NOTE_OK);
    char *assets=NULL; assert(SDL_asprintf(&assets,"%s/.notelab-writing/assets",a->notes_root)>0);
    assert(!SDL_GetPathInfo(assets,NULL));
    char error[256]; assert(split_ref_load(a,name,error,sizeof error)); draw(a);
    assert(!SDL_GetPathInfo(assets,NULL));
    click(a,a->split_ref.buttons[1]); assert(copied_text && strstr(copied_text,"Sketch"));
    same_file(a,name,image); split_ref_toggle(a); SDL_free(assets);
}
static void reference_allocation_failures(App *a,const char *name) {
    char error[256];
    SplitReference previous=a->split_ref;
    uint64_t revision=ce_document_revision(a->doc);
    /* Count allocations on a fresh panel so the visible snapshot stays live
     * with its original allocator throughout the replacement attempts. */
    a->split_ref=(SplitReference){0};
    fault_install_json_hooks();
    fault_begin(0);
    assert(split_ref_load(a,name,error,sizeof error));
    size_t calls=fault_end();
    split_ref_reset(a);
    a->split_ref=previous;
    assert(calls && !fault_live && !fault_bytes);
    for(size_t point=1;point<=calls;point++) {
        fault_begin(point);
        assert(!split_ref_load(a,name,error,sizeof error));
        fault_end();
        assert(*error && !fault_live && !fault_bytes);
        assert(a->split_ref.doc==previous.doc && a->split_ref.rich==previous.rich &&
               a->split_ref.name==previous.name && a->split_ref.scroll==previous.scroll);
        assert(ce_document_revision(a->doc)==revision);
    }
    cJSON_InitHooks(NULL);
    printf("Reference view retained the previous sheet at %zu allocation failures\n",calls);
}
static void test_reference(App *a) {
    const char *draft="B-Draft.json",*source="D-Material.json",*other="C-Sheet.json",*away="A-Material.json";
    CeArticleInfo group={.folder="Novel"},material={.folder="Novel",.material=true},outside={.folder="Novel/Maps",.material=true};
    create_note(a,draft,"<p>Active draft</p>");
    assert(ce_writing_article_set(&a->writing_store,draft,&group) && refresh_files(a) && open_note(a,draft));
    assert(SDL_SetWindowSize(a->window,860,640)); layout(a);
    SDL_Keymod shortcut=SDL_KMOD_CTRL|SDL_KMOD_ALT;
    key(a,SDLK_S,shortcut); assert(!a->split_ref.name && a->edit->has_focus);
    char html[8192]="<h2>资料</h2>";
    for(int i=0;i<55;i++) SDL_strlcat(html,"<p>素材 <strong>rich text</strong> 🙂</p>",sizeof html);
    create_note(a,source,html); create_note(a,other,"<p>Regular sheet</p>"); create_note(a,away,"<p>Maps material</p>");
    assert(ce_writing_article_set(&a->writing_store,source,&material) && ce_writing_article_set(&a->writing_store,other,&group) &&
           ce_writing_article_set(&a->writing_store,away,&outside) && refresh_files(a));
    CeSmartFilter prose={.material_mode=CE_MATERIAL_EXCLUDE};
    assert(manager_apply_filter(a,&prose) && a->visible_count==2);
    char *draft_bytes=NULL,*source_bytes=NULL; size_t length;
    assert(note_store_read(&a->store,draft,&draft_bytes,&length)==NOTE_OK);
    assert(note_store_read(&a->store,source,&source_bytes,&length)==NOTE_OK);
    assert(!ce_document_is_modified(a->doc) && !ce_document_can_undo(a->doc));
    uint64_t revision=ce_document_revision(a->doc);
    preedit(a,"待"); key(a,SDLK_S,shortcut); assert(!a->split_ref.name); preedit(a,"");
    key(a,SDLK_S,shortcut|SDL_KMOD_SHIFT); assert(!a->split_ref.name);
    key(a,SDLK_S,shortcut);
    SplitReference *r=&a->split_ref;
    assert(r->name && !strcmp(r->name,source) && r->material && r->doc!=a->doc && r->rich!=a->rich);
    assert(a->width==860 && a->editor_area.x+a->editor_area.w<=r->area.x && a->edit->has_focus);
    draw(a); assert(r->rich && ce_rich_layout_generation(r->rich)>0 && r->height>r->body.h+200);
    size_t generation=ce_rich_layout_generation(r->rich); float original_height=r->height;
    CeWritingPrefs initial=a->prefs,next=initial;
    next.font_size+=2; next.line_height_pct+=10; next.theme=CE_PAPER_THEME_PARCHMENT;
    assert(writing_change_prefs(a,next,true)); draw(a);
    assert(ce_rich_layout_generation(r->rich)>generation && r->height>original_height && writing_prefs_equal(r->shaped_prefs,next));
    assert(writing_change_prefs(a,initial,true)); draw(a);
    preedit(a,"候选");
    reference_scroll(a);
    click(a,r->buttons[1]); assert(copied_text && !strcmp(copied_text,ce_document_text(r->doc)) && strstr(copied_text,"素材 rich text 🙂"));
    assert(a->edit->composition_snapshot && a->edit->has_focus); preedit(a,"");
    char *drop_path=NULL; assert(SDL_asprintf(&drop_path,"%s/drop.bmp",a->notes_root)>0);
    SDL_Surface *bmp=SDL_CreateSurface(2,2,SDL_PIXELFORMAT_RGBA32); assert(bmp && SDL_SaveBMP(bmp,drop_path)); SDL_DestroySurface(bmp);
    SDL_Event drop; SDL_zero(drop); drop.type=SDL_EVENT_DROP_FILE; drop.drop.data=drop_path;
    assert(SDL_RenderCoordinatesToWindow(a->renderer,r->body.x+10,r->body.y+10,&drop.drop.x,&drop.drop.y));
    assert(SDL_AppEvent(a,&drop)==SDL_APP_CONTINUE && ce_document_revision(a->doc)==revision); SDL_free(drop_path);
    capture(a,"split-reference");
    assert(note_store_create(&a->store,"broken.json","{broken",7)==NOTE_OK);
    char error[256]; CeDocument *snapshot=r->doc;
    assert(!split_ref_load(a,"broken.json",error,sizeof error) && r->doc==snapshot && !strcmp(r->name,source));
    reference_allocation_failures(a,other);
    click(a,r->buttons[0]); assert(!strcmp(r->name,away) && !r->scroll);
    click(a,r->buttons[0]); assert(!strcmp(r->name,other) && !r->material);
    click(a,r->buttons[0]); assert(!strcmp(r->name,source));
    assert(a->edit->has_focus && ce_document_revision(a->doc)==revision && !ce_document_can_undo(a->doc));
    action(a,ACT_DASHBOARD); assert(!r->name && a->dashboard_open);
    key(a,SDLK_S,SDL_KMOD_CTRL|SDL_KMOD_ALT);
    assert(r->name && !a->dashboard_open && a->edit->has_focus);
    action(a,ACT_PREVIEW); assert(!r->name && a->preview.open);
    key(a,SDLK_S,SDL_KMOD_GUI|SDL_KMOD_ALT); assert(r->name && !a->preview.open && a->edit->has_focus);
    assert(SDL_SetWindowSize(a->window,859,640)); layout(a);
    assert(r->area.w==859 && !a->edit->has_focus);
    input(a,"hidden"); assert(!strcmp(ce_document_text(a->doc),"Active draft"));
    assert(SDL_SetWindowSize(a->window,1000,700)); layout(a); assert(a->edit->has_focus);
    a->edit->cursor=(int)ce_document_length(a->doc); input(a," revised");
    assert(!strcmp(ce_document_text(a->doc),"Active draft revised") && ce_document_can_undo(a->doc));
    key(a,SDLK_S,shortcut|SDL_KMOD_SHIFT); assert(r->name && ce_document_is_modified(a->doc));
    click(a,r->buttons[2]); assert(!r->name && a->edit->has_focus && ce_document_is_modified(a->doc));
    same_file(a,draft,draft_bytes); same_file(a,source,source_bytes);
    action(a,ACT_UNDO); assert(!strcmp(ce_document_text(a->doc),"Active draft") && !ce_document_can_undo(a->doc));
    material.material=false; assert(ce_writing_article_set(&a->writing_store,source,&material));
    action(a,ACT_SPLIT_REF); assert(!strcmp(r->name,other) && ce_document_can_redo(a->doc));
    key(a,SDLK_S,shortcut); assert(!r->name && ce_document_can_redo(a->doc));
    material.material=true; assert(ce_writing_article_set(&a->writing_store,source,&material));
    action(a,ACT_REDO); key(a,SDLK_S,shortcut); assert(!strcmp(r->name,source));
    /* An explicit editor switch saves the draft. The reference then reads
     * that fresh snapshot and never displays a stale copy of the active sheet. */
    assert(open_note(a,source) && !strcmp(r->name,draft) && !strcmp(ce_document_text(r->doc),"Active draft revised"));
    key(a,SDLK_ESCAPE,0); assert(!r->name && a->edit->has_focus && !ce_document_is_modified(a->doc));
    same_file(a,source,source_bytes);
    reference_citation(a); reference_missing_asset(a);
    note_store_free(draft_bytes); note_store_free(source_bytes); SDL_free(copied_text); copied_text=NULL;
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
    test_quick(a); test_narrow(a); test_revision(a); SDL_AppQuit(a,SDL_APP_SUCCESS);
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE); a=state; layout(a);
    assert(writing_prefs_equal(a->prefs,expected) && a->dark && TTF_GetFontSize(a->edit->font)==expected.font_size);
    assert(a->inline_markdown_enabled==expected.inline_markdown && a->editor_area.w==expected.column_width);
    assert(a->paragraph_focus && a->prefs.focus_scope==CE_FOCUS_SCOPE_SENTENCE && !a->prefs.smart_typography);
    assert(!strcmp(a->prefs.custom_style,"Atlas"));
    test_group_goals(a);
    SDL_AppQuit(a,SDL_APP_SUCCESS);
    SDL_snprintf(root,sizeof root,"%s/ref-%llu",argv[1],(unsigned long long)SDL_GetPerformanceCounter());
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE); a=state;
    test_reference(a); SDL_AppQuit(a,SDL_APP_SUCCESS); return 0;
}
