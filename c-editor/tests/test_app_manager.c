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
    SDL_Event e={0};e.type=type;e.tfinger.windowID=SDL_GetWindowID(a->window);
    e.tfinger.touchID=42;e.tfinger.fingerID=1;e.tfinger.x=x/a->width;e.tfinger.y=y/a->height;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}
static void check_history(App *a,size_t chars,size_t words,unsigned sessions) {
    CeWritingHistorySummary h;
    assert(ce_writing_session_summary(&a->writing_store,(int64_t)time(NULL),&h));
    unsigned count=0;
    for(size_t i=0;i<h.recent_count;i++) count+=h.recent[i].sessions;
    assert(h.week_chars==chars && h.week_words==words && count==sessions);
}
static void append_text_to_note(App *a,const char *text) {
    size_t end=ce_document_length(a->doc);
    assert(edit_replace(a,end,end,text)); sync_view(a); mark_changed(a);
}
static void test_save_deltas(App *a) {
    assert(note_store_create(&a->store,"habits.json","<p>seed text</p>",16)==NOTE_OK);
    open_note(a,"habits.json");
    assert(a->session_baseline_chars==8 && a->session_baseline_words==2);
    assert(save_document(a)); check_history(a,0,0,0);
    append_text_to_note(a," more words"); assert(save_document(a)); check_history(a,9,2,1);
    assert(save_document(a)); check_history(a,9,2,1);
    size_t end=ce_document_length(a->doc);
    assert(edit_replace(a,end-6,end,"")); sync_view(a); mark_changed(a);
    assert(save_document(a) && a->session_baseline_chars==12 && a->session_baseline_words==3);
    check_history(a,9,2,1);
    append_text_to_note(a," a"); assert(save_document(a)); check_history(a,10,3,2);

    a->article_info.material=true; strcpy(a->article_info.synopsis,"private sheet note");
    a->article_info.goal=3; a->article_info.goal_unit=CE_GOAL_UNIT_WORDS; a->article_info.goal_mode=CE_GOAL_MODE_AT_MOST;
    assert(manager_save_info(a));
    append_text_to_note(a," reference"); assert(save_document(a)); check_history(a,10,3,2);
    a->edit->highlight1=0; a->edit->highlight2=4;
    char text[512]; CeGoalProgress goal=writing_summary(a,text,sizeof text);
    assert(goal.current==5 && goal.state==CE_GOAL_STATE_OVER_LIMIT && strstr(text,"素材") && strstr(text,"5/3 词") &&
           strstr(text,"最多") && strstr(text,"选中"));
    char *body=NULL; size_t size=0;
    assert(note_store_read(&a->store,a->active,&body,&size)==NOTE_OK && !strstr(body,"private sheet note")); free(body);
    a->article_info.material=false; a->article_info.goal_unit=CE_GOAL_UNIT_MINUTES; a->article_info.goal_mode=CE_GOAL_MODE_ABOUT;
    a->article_info.goal=2; assert(manager_save_info(a));
    goal=writing_summary(a,text,sizeof text);
    assert(goal.current==1 && goal.state==CE_GOAL_STATE_MET && strstr(text,"1/2 分钟") && !strstr(text,"素材"));
    append_text_to_note(a,"!"); assert(save_document(a)); check_history(a,11,3,3);

    /* A history failure still flushes the article. A retry records its
     * outstanding increment once after the damaged sidecar is repaired. */
    char *history=NULL; size_t bytes=0;
    assert(note_store_read(&a->writing_store.catalog_store,"sessions.json",&history,&bytes)==NOTE_OK);
    assert(note_store_save(&a->writing_store.catalog_store,"sessions.json","{broken",7)==NOTE_OK);
    append_text_to_note(a," 好"); assert(!save_document(a) && a->persistence_error);
    assert(note_store_read(&a->store,a->active,&body,&size)==NOTE_OK && strstr(body,"好")); free(body);
    assert(note_store_save(&a->writing_store.catalog_store,"sessions.json",history,bytes)==NOTE_OK); free(history);
    assert(save_document(a)); assert(save_document(a)); check_history(a,12,4,4);

    show_prompt(a,PROMPT_NEW); assert(EditBox_SetText(a->prompt,"new-sheet.json")); accept_prompt(a);
    assert(!strcmp(a->active,"new-sheet.json") && !a->session_baseline_chars && !a->session_baseline_words);
    unsigned char imported[]="previously written";
    PlatformImportFile file={.kind=PLATFORM_IMPORT_DOCUMENT,.filename="earlier.txt",.data=imported,.size=sizeof imported-1};
    assert(document_import_prepare(a,&file)); document_import_finish(a);
    assert(!strcmp(a->active,"earlier.json") && a->session_baseline_chars==17 && a->session_baseline_words==2);
    assert(save_document(a)); check_history(a,12,4,4);
}
int main(int argc,char **argv) {
#ifdef _MSC_VER
    _set_error_mode(_OUT_TO_STDERR); _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
#endif
#ifdef _WIN32
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE);_CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
#endif
    assert(argc>=3);char root[2048];
    SDL_snprintf(root,sizeof root,"%s/run-%llu",argv[1],(unsigned long long)SDL_GetPerformanceCounter());
    CeWritingStore seed={0}; CeWritingPrefs prefs=ce_writing_prefs_default();
    prefs.inline_markdown=false; prefs.font_size=22; prefs.theme=CE_PAPER_THEME_SAGE;
    assert(ce_writing_store_open(&seed,root) && ce_writing_prefs_set(&seed,&prefs)); ce_writing_store_close(&seed);
    void *state=NULL;char *args[]={"manager-test","--notes",root,"--font",argv[2]};
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE);App *a=state;
    assert(manager_ready(a));clear_records(&a->writing_store.versions);clear_records(&a->writing_store.trash);
    assert(a->prefs.theme==CE_PAPER_THEME_SAGE && a->prefs.font_size==22 && !a->inline_markdown_enabled);
    test_save_deltas(a);
    const char *first="<p>first 中文</p>";note_store_delete(&a->store,"managed.json");note_store_delete(&a->store,"restored.json");
    assert(note_store_create(&a->store,"managed.json",first,strlen(first))==NOTE_OK);refresh_files(a);open_note(a,"managed.json");
    memset(&a->article_info,0,sizeof a->article_info);
    strcpy(a->article_info.folder,"博客");strcpy(a->article_info.tags,"草稿,写作");a->article_info.pinned=true;a->article_info.goal=100;
    assert(manager_save_info(a));manager_load_article(a);assert(a->article_info.pinned&&a->article_info.goal==100);
    manager_show(a,0);screenshot(a,argv[1],"article-management");manager_close(a);
    strcpy(a->folder_filter,"博客");manager_filter_files(a);assert(a->visible_count>=1&&!strcmp(a->files.names[a->visible_files[0]],"managed.json"));
    strcpy(a->folder_filter,"不存在");manager_filter_files(a);assert(a->visible_count==0);*a->folder_filter=0;manager_filter_files(a);
    assert(edit_replace(a,0,ce_document_length(a->doc),"second"));sync_view(a);mark_changed(a);assert(save_document(a));
    manager_show(a,1);assert(a->manager_open&&a->manager_archives.count);manager_select_archive(a,0);
    char *before=ce_document_export_json(a->doc);assert(before&&a->manager_preview_text&&a->manager_archive_data);
    draw(a);char *after=ce_document_export_json(a->doc);assert(after&&!strcmp(before,after));free(before);free(after);
    screenshot(a,argv[1],"article-history");
    manager_restore(a,NULL);assert(!a->manager_open);
    assert(a->session_baseline_chars==7 && a->session_baseline_words==3);
    assert(save_document(a)); check_history(a,12,4,4);
    assert(ce_document_can_undo(a->doc));action(a,ACT_UNDO);assert(!strcmp(ce_document_text(a->doc),"second"));assert(save_document(a));
    action(a,ACT_DELETE);accept_prompt(a);assert(!a->active);char *bytes=NULL;size_t length=0;assert(note_store_read(&a->store,"managed.json",&bytes,&length)==NOTE_NOT_FOUND);
    manager_show(a,2);assert(a->manager_archives.count);size_t selected=0;for(;selected<a->manager_archives.count;selected++)if(!strcmp(a->manager_archives.entries[selected].name,"managed.json"))break;assert(selected<a->manager_archives.count);
    manager_select_archive(a,selected);manager_restore(a,"restored.json");assert(a->active&&!strcmp(a->active,"restored.json")&&!strcmp(ce_document_text(a->doc),"second"));
    assert(a->session_baseline_chars==6 && a->session_baseline_words==1); check_history(a,12,4,4);
    assert(a->article_info.goal==100&&a->article_info.pinned);manager_show(a,0);manager_action(a,MAN_PARAGRAPH);assert(a->paragraph_focus);
    manager_action(a,MAN_STATUS);assert(a->article_info.status==1);manager_close(a);
    char summary[512];writing_summary(a,summary,sizeof summary);assert(strstr(summary,"目标 6/100"));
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
    SDL_AppQuit(a,SDL_APP_SUCCESS);puts("Article metadata, filters, history preview/undo, trash restore and goals passed");return 0;
}
