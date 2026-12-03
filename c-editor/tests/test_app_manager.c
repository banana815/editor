#define SDL_MAIN_HANDLED 1
#include "../src/app.c"
#undef main
#include <assert.h>
#ifdef _WIN32
#include <crtdbg.h>
#endif
static void screenshot(App *a,const char *directory,const char *name) {
    char path[1024]; SDL_snprintf(path,sizeof path,"%s/%s.bmp",directory,name);
    a->screenshot=path; a->frames=2; draw(a); a->screenshot=NULL;
    size_t length=0; void *data=SDL_LoadFile(path,&length); assert(data&&length>1000); SDL_free(data);
}
static void clear_records(NoteStore *store) {
    NoteList list={0}; assert(note_store_list(store,&list)==NOTE_OK);
    for(size_t i=0;i<list.count;i++) assert(note_store_delete(store,list.names[i])==NOTE_OK);
    note_store_list_free(&list);
}
static void finger(App *a,Uint32 type,float x,float y) {
    SDL_Event e; SDL_zero(e); e.type=type;e.tfinger.windowID=SDL_GetWindowID(a->window);
    e.tfinger.touchID=42;e.tfinger.fingerID=1;e.tfinger.x=x/a->width;e.tfinger.y=y/a->height;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}
static void focus_key(App *a,SDL_Keycode key,SDL_Keymod mod) {
    SDL_Event e; SDL_zero(e); e.type=SDL_EVENT_KEY_DOWN; e.key.key=key; e.key.mod=mod;
    e.key.windowID=SDL_GetWindowID(a->window);
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}
static void focus_tap(App *a,SDL_FRect button) {
    float x=button.x+button.w/2,y=button.y+button.h/2;
    finger(a,SDL_EVENT_FINGER_DOWN,x,y); finger(a,SDL_EVENT_FINGER_UP,x,y);
}
static void focus_controls(App *a) {
    assert(SDL_SetWindowSize(a->window,390,844)); layout(a);
    EditBox_SetFocus(a->edit,true);
    const char *text=ce_document_text(a->doc);
    int at=(int)(strstr(text,"这一段")-text);
    a->edit->cursor=at; a->edit->highlight1=at; a->edit->highlight2=at+3;
    a->paragraph_focus=false;
    Uint64 revision=ce_document_revision(a->doc);
    focus_key(a,SDLK_F,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    assert(a->focus);
    focus_tap(a,a->focus_options_button);
    assert(a->focus_options_open && !a->edit->has_focus);
    focus_tap(a,focus_option_box(a,1));
    assert(a->paragraph_focus && !a->typewriter);
    focus_key(a,SDLK_UP,0); focus_key(a,SDLK_RETURN,0);
    assert(a->typewriter && a->focus_options_open);
    focus_tap(a,focus_option_box(a,FOCUS_LINE_UPPER));
    assert(tool_state(a,ACT_LINE_UPPER)==TOOL_ON);
    focus_key(a,SDLK_DOWN,0); focus_key(a,SDLK_RETURN,0);
    assert(tool_state(a,ACT_LINE_MIDDLE)==TOOL_ON && tool_state(a,ACT_LINE_UPPER)==TOOL_OFF);
    focus_key(a,SDLK_ESCAPE,0);
    assert(a->focus && !a->focus_options_open && a->edit->has_focus);
    assert(a->edit->highlight1==at && a->edit->highlight2==at+3);

    /* Composition replaces the selection, so the displayed paragraph is
     * longer than its committed version until the IME confirms or cancels. */
    CeBlockInfo block; assert(ce_document_block_at(a->doc,(size_t)at,&block));
    SDL_Event e; SDL_zero(e); e.type=SDL_EVENT_TEXT_EDITING; e.edit.text="输入中";
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE && a->edit->composition_snapshot);
    focus_key(a,SDLK_F8,SDL_KMOD_SHIFT);
    assert(a->paragraph_focus && rich_prepare(a,a->edit));
    assert(a->preedit_block_start==block.start && a->preedit_block_end==block.end+6);
    screenshot(a,a->notes_root,"writing-focus-preedit");
    e.edit.text=""; assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE && !a->edit->composition_snapshot);
    assert(a->edit->highlight1==at && a->edit->highlight2==at+3);
    focus_key(a,SDLK_F8,SDL_KMOD_SHIFT); focus_key(a,SDLK_F8,0);
    focus_tap(a,a->focus_options_button); focus_tap(a,a->focus_button);
    assert(!a->focus && !a->focus_options_open && !a->paragraph_focus && !a->typewriter);
    assert(a->edit->has_focus && ce_document_revision(a->doc)==revision);
}
#include "article_list_view_checks.inc"
static void sidebar_touch_test(App *a) {
    char names[10][32];
    for(size_t i=0;i<SDL_arraysize(names);i++) {
        SDL_snprintf(names[i],sizeof names[i],"sidebar-%zu.json",i);
        note_store_delete(&a->store,names[i]);
        assert(note_store_create(&a->store,names[i],"<p>Text</p>",11)==NOTE_OK);
    }
    assert(refresh_files(a));
    a->sidebar=a->sidebar_manual=true;
    assert(SDL_SetWindowSize(a->window,390,400)); layout(a);
    float top=a->sidebar_area.y+SIDEBAR_LIST_TOP;
    float x=40,y=top+110;
    char *original=copy_string(a->active); assert(original);
    finger(a,SDL_EVENT_FINGER_DOWN,x,y);
    finger(a,SDL_EVENT_FINGER_MOTION,x,y-90);
    finger(a,SDL_EVENT_FINGER_UP,x,y-90);
    assert(a->sidebar && SDL_fabsf(a->sidebar_scroll-90)<0.001f && !strcmp(a->active,original));
    assert(article_at(a,x,top-1)==SIZE_MAX);
    float boundary=top+2*ARTICLE_ROW_HEIGHT-a->sidebar_scroll;
    assert(article_at(a,x,boundary-0.5f)==1);
    assert(article_at(a,x,boundary+0.5f)==2);
    screenshot(a,a->notes_root,"article-list-phone");
    size_t row=article_at(a,x,top+35);
    char *expected=copy_string(a->files.names[a->visible_files[row].file]); assert(expected);
    finger(a,SDL_EVENT_FINGER_DOWN,x,top+35);
    assert(!strcmp(a->active,original));
    finger(a,SDL_EVENT_FINGER_UP,x,top+35);
    assert(!a->sidebar && !strcmp(a->active,expected));
    free(original); free(expected);
    for(size_t i=0;i<SDL_arraysize(names);i++) assert(note_store_delete(&a->store,names[i])==NOTE_OK);
}
#include "article_navigation_checks.inc"
static void article_synopsis_checks(App *a) {
    const char *note="第一人称 / river scene 🌿";
    uint64_t revision=ce_document_revision(a->doc);
    a->edit->cursor=1; a->edit->highlight1=5; a->edit->highlight2=1;
    action(a,ACT_SYNOPSIS);
    assert(a->prompt_mode==PROMPT_SYNOPSIS && EditBox_SetText(a->prompt,note));
    accept_prompt(a);
    assert(a->prompt_mode==PROMPT_NONE && a->edit->has_focus);
    assert(a->edit->cursor==1 && a->edit->highlight1==5 && a->edit->highlight2==1);
    assert(!strcmp(ce_writing_article_synopsis(&a->writing_store,a->active),note));
    a->sidebar=a->sidebar_manual=true; layout(a);
    size_t row=article_find_row(&a->files,a->visible_files,a->visible_count,a->active);
    assert(row!=SIZE_MAX);
    a->sidebar_scroll=(float)row*ARTICLE_ROW_HEIGHT;
    article_excerpt_tick(a);
    assert(!strcmp(article_excerpt(a,row),note));
    for(int i=CE_PUBLISH_MARKDOWN;i<=CE_PUBLISH_HTML;i++) {
        char *published=ce_document_publish(a->doc,(CePublishFormat)i,NULL,NULL,NULL,0);
        assert(published && !strstr(published,note) && strstr(published,"first"));
        free(published);
    }
    action(a,ACT_SYNOPSIS);
    assert(!strcmp(a->prompt->text->text,note) && EditBox_SetText(a->prompt,"取消"));
    focus_key(a,SDLK_ESCAPE,0);
    assert(!strcmp(ce_writing_article_synopsis(&a->writing_store,a->active),note));
    action(a,ACT_SYNOPSIS);
    assert(EditBox_SetText(a->prompt,"")); accept_prompt(a); article_excerpt_tick(a);
    assert(!strcmp(article_excerpt(a,row),"first 中文") && ce_document_revision(a->doc)==revision);
    a->edit->highlight1=a->edit->highlight2=-1;
}
#include "material_controls_checks.inc"
#include "list_stats_panel_checks.inc"
#include "list_goal_controls_checks.inc"
#include "saved_filters_panel_checks.inc"
#include "article_sort_checks.inc"
int main(int argc,char **argv) {
#ifdef _WIN32
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE);_CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
#endif
    assert(argc>=3);void *state=NULL;char *args[]={"manager-test","--notes",argv[1],"--font",argv[2]};
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE);App *a=state;
    assert(manager_ready(a));clear_records(&a->writing_store.versions);clear_records(&a->writing_store.trash);
    const char *first="<p>first 中文</p>";note_store_delete(&a->store,"managed.json");note_store_delete(&a->store,"restored.json");
    assert(note_store_create(&a->store,"managed.json",first,strlen(first))==NOTE_OK);refresh_files(a);open_note(a,"managed.json");
    memset(&a->article_info,0,sizeof a->article_info);
    strcpy(a->article_info.folder,"博客");strcpy(a->article_info.tags,"草稿,写作");a->article_info.pinned=true;a->article_info.goal=100;
    assert(manager_save_info(a));manager_load_article(a);assert(a->article_info.pinned&&a->article_info.goal==100);
    article_synopsis_checks(a);
    material_controls_checks(a);
    list_stats_panel_checks(a);
    list_goal_controls_checks(a);
    saved_filters_controls_checks(a);
    manager_show(a,0);screenshot(a,argv[1],"article-management");manager_close(a);
    strcpy(a->folder_filter,"博客");manager_filter_files(a);assert(a->visible_count>=1&&!strcmp(a->files.names[a->visible_files[0].file],"managed.json"));
    strcpy(a->folder_filter,"不存在");manager_filter_files(a);assert(a->visible_count==0);*a->folder_filter=0;manager_filter_files(a);
    assert(edit_replace(a,0,ce_document_length(a->doc),"second"));sync_view(a);mark_changed(a);assert(save_document(a));
    manager_show(a,1);assert(a->manager_open&&a->manager_archives.count);manager_select_archive(a,0);
    char *before=ce_document_export_json(a->doc);assert(before&&a->manager_preview_text&&a->manager_archive_data);
    draw(a);char *after=ce_document_export_json(a->doc);assert(after&&!strcmp(before,after));free(before);free(after);
    screenshot(a,argv[1],"article-history");
    manager_restore(a,NULL);assert(!a->manager_open);assert(ce_document_can_undo(a->doc));action(a,ACT_UNDO);assert(!strcmp(ce_document_text(a->doc),"second"));assert(save_document(a));
    action(a,ACT_DELETE);accept_prompt(a);assert(!a->active);char *bytes=NULL;size_t length=0;assert(note_store_read(&a->store,"managed.json",&bytes,&length)==NOTE_NOT_FOUND);
    manager_show(a,2);assert(a->manager_archives.count);size_t selected=0;for(;selected<a->manager_archives.count;selected++)if(!strcmp(a->manager_archives.entries[selected].name,"managed.json"))break;assert(selected<a->manager_archives.count);
    manager_select_archive(a,selected);manager_restore(a,"restored.json");assert(a->active&&!strcmp(a->active,"restored.json")&&!strcmp(ce_document_text(a->doc),"second"));
    assert(a->article_info.goal==100&&a->article_info.pinned);manager_show(a,0);manager_action(a,MAN_PARAGRAPH);assert(a->paragraph_focus);
    manager_action(a,MAN_STATUS);assert(a->article_info.status==1);manager_close(a);
    char summary[512];writing_summary(a,summary,sizeof summary);assert(strstr(summary,"目标 6/100"));
    manager_show(a,0);manager_action(a,MAN_GOAL);layout(a);
    focus_key(a,SDLK_DOWN,0);assert(a->prompt_goal_words && !a->article_info.goal_words);
    EditBox_SetText(a->prompt,"invalid");accept_prompt(a);
    assert(a->prompt_mode==PROMPT_GOAL && !a->article_info.goal_words && a->article_info.goal==100);
    focus_key(a,SDLK_ESCAPE,0);manager_action(a,MAN_GOAL);layout(a);
    assert(!a->prompt_goal_words);focus_tap(a,a->goal_unit_buttons[1]);assert(a->prompt_goal_words);
    EditBox_SetText(a->prompt,"12");accept_prompt(a);manager_close(a);manager_load_article(a);
    a->edit->highlight1=0;a->edit->highlight2=1;writing_summary(a,summary,sizeof summary);
    assert(strstr(summary,"目标 1/12 词") && strstr(summary,"选中"));
    a->edit->highlight1=a->edit->highlight2=-1;
    manager_show(a,0);manager_action(a,MAN_GOAL);assert(a->prompt_goal_words);
    focus_key(a,SDLK_UP,0);EditBox_SetText(a->prompt,"100");accept_prompt(a);manager_close(a);
    writing_summary(a,summary,sizeof summary);assert(strstr(summary,"目标 6/100 字符"));
    /* Touch scrolling a compact manager must not activate the button beneath
     * the initial contact; a tap after scrolling still activates its row. */
    assert(SDL_SetWindowSize(a->window,390,400));layout(a);manager_show(a,0);manager_layout(a);
    SDL_FRect goal=a->manager_buttons[MAN_GOAL];
    finger(a,SDL_EVENT_FINGER_DOWN,goal.x+15,goal.y+20);
    finger(a,SDL_EVENT_FINGER_MOTION,goal.x+15,goal.y-90);
    finger(a,SDL_EVENT_FINGER_UP,goal.x+15,goal.y-90);
    assert(a->manager_scroll>50&&a->prompt_mode==PROMPT_NONE&&a->article_info.goal==100);
    manager_layout(a);SDL_FRect para=a->manager_buttons[MAN_PARAGRAPH];
    finger(a,SDL_EVENT_FINGER_DOWN,para.x+15,para.y+20);finger(a,SDL_EVENT_FINGER_UP,para.x+15,para.y+20);
    assert(!a->paragraph_focus);manager_close(a);
    assert(SDL_SetWindowSize(a->window,390,844));layout(a);manager_show(a,0);screenshot(a,argv[1],"article-management-phone");manager_close(a);
    assert(SDL_SetWindowSize(a->window,1100,760));layout(a);
    char error[256];const char *focus="<h1>把想法写成文章</h1><p>写作从一个简单的想法开始。</p><p>这一段是现在的焦点。把注意力放在文字上，其他段落会稍稍淡出。</p><p>留一点空间，让下一句话慢慢生长。</p>";
    assert(ce_document_import(a->doc,focus,CE_FORMAT_HTML,error,sizeof error));sync_view(a);
    a->edit->cursor=(int)(strstr(ce_document_text(a->doc),"这一段")-ce_document_text(a->doc));
    a->paragraph_focus=true;screenshot(a,argv[1],"article-paragraph-focus");
    focus_controls(a);
    article_list_view_checks(a);
    sidebar_touch_test(a);
    article_navigation_checks(a);
    article_sort_checks(a);
    SDL_AppQuit(a,SDL_APP_SUCCESS);puts("Article metadata, filters, history preview/undo, trash restore and goals passed");return 0;
}
