#define SDL_MAIN_HANDLED 1
#include "../src/app.c"
#undef main
#include <assert.h>
#include "image_fixtures.h"
#include "app_export_fixture.h"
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
    CeWritingPrefs unfocused=a->prefs; unfocused.focus_scope=CE_FOCUS_SCOPE_OFF;
    assert(writing_change_prefs(a,unfocused,true) && !a->paragraph_focus);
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
static void tap_manager(App *a,float x,float y) {
    finger(a,SDL_EVENT_FINGER_DOWN,x,y); finger(a,SDL_EVENT_FINGER_UP,x,y);
}
static void tap_manager_action(App *a,ManagerAction action) {
    assert(a->manager_open && !a->manager_mode);
    manager_layout(a);
    /* Scroll the actual button into the Manager viewport, including the last row. */
    SDL_FRect box=a->manager_buttons[action];
    a->manager_scroll+=box.y-90;
    manager_layout(a); box=a->manager_buttons[action];
    assert(box.y+20>=76 && box.y+20<a->manager_area.y+a->manager_area.h);
    tap_manager(a,box.x+18,box.y+20);
}
static void enter_filter_text(App *a,ManagerAction action,Prompt prompt,const char *value) {
    tap_manager_action(a,action);
    assert(a->prompt_mode==prompt && EditBox_SetText(a->prompt,value));
    accept_prompt(a); assert(a->prompt_mode==PROMPT_NONE);
}
static void assert_visible(App *a,const char *const *names,size_t count) {
    assert(a->visible_count==count);
    for(size_t i=0;i<count;i++) assert(!strcmp(a->files.names[a->visible_files[i].file],names[i]));
}
static void test_manager_organization(App *a,const char *proof_dir) {
    const struct { const char *name,*folder,*tags,*synopsis; bool pinned,material; int order; } sheets[]={
        {"pin-A.md","书稿","#Scene,研究","Lighthouse",true,false,9},
        {"pin-B.md","书稿/第一部","#Scene,研究","Lighthouse",true,false,-4},
        {"alpha.md","书稿/第一部/第一章","#Scene,研究","Lighthouse",false,false,0},
        {"beta.md","书稿/第一部/第一章","#Scene,研究","Lighthouse",false,false,0},
        {"zeta.md","书稿/第二部","研究、#Scene","Lighthouse",false,false,-7},
        {"cut.md","书稿/第一部","Scene,研究；HOLD","Lighthouse",false,false,-75},
        {"outside.md","书稿外","Scene,研究","Lighthouse",false,false,-88},
        {"source.md","书稿/第一部","Scene,研究","Lighthouse",false,true,-60},
        {"weather.md","书稿","Scene,研究","Weather",false,false,-50},
        {"scenery.md","书稿","Scenery,研究","Lighthouse",false,false,0}
    };
    for(size_t i=0;i<SDL_arraysize(sheets);i++) {
        assert(note_store_create(&a->store,sheets[i].name,"<p>seed</p>",11)==NOTE_OK);
        CeArticleInfo info={.status=1,.pinned=sheets[i].pinned,.material=sheets[i].material,.order=sheets[i].order};
        SDL_strlcpy(info.folder,sheets[i].folder,sizeof info.folder);
        SDL_strlcpy(info.tags,sheets[i].tags,sizeof info.tags);
        SDL_strlcpy(info.synopsis,sheets[i].synopsis,sizeof info.synopsis);
        assert(ce_writing_article_set(&a->writing_store,sheets[i].name,&info));
    }
    assert(refresh_files(a)); open_note(a,"beta.md");
    assert(SDL_SetWindowSize(a->window,390,844)); layout(a); manager_show(a,0);
    const char *deep="书稿/第一部/第一章/人物与线索/编辑备忘/待核事实/采访记录/终章";
    enter_filter_text(a,MAN_NEW_FOLDER,PROMPT_NEW_FOLDER,deep);
    tap_manager_action(a,MAN_FOLDERS); assert(a->manager_mode==3);
    size_t folder=0,groups=ce_writing_folder_count(&a->writing_store);
    while(folder<groups && strcmp(ce_writing_folder_at(&a->writing_store,folder),"书稿")) ++folder;
    size_t leaf=folder;
    while(leaf<groups && strcmp(ce_writing_folder_at(&a->writing_store,leaf),deep)) ++leaf;
    assert(folder<groups && leaf<groups); manager_layout(a);
    a->manager_scroll=SDL_max(0,(leaf+2)*64.0f-a->manager_rows.h);
    screenshot(a,proof_dir,"article-nested-groups-phone"); a->manager_scroll=0; manager_layout(a);
    tap_manager(a,a->manager_rows.x+16,a->manager_rows.y+(folder+1)*64+20);
    assert(!a->manager_open && a->sidebar && !a->outline && !strcmp(a->sidebar_filter.folder,"书稿") && a->visible_count==9);
    manager_show(a,0);
    enter_filter_text(a,MAN_TAG_FILTER,PROMPT_TAG_FILTER," #sCeNe，研究、-hold； -旁注 ");
    assert(a->visible_count==7);
    tap_manager_action(a,MAN_STATUS_FILTER); assert(!a->visible_count);
    tap_manager_action(a,MAN_STATUS_FILTER);
    tap_manager_action(a,MAN_MATERIAL_FILTER);
    enter_filter_text(a,MAN_KEYWORD_FILTER,PROMPT_FILTER_KEYWORD,"LiGhT");
    const char *before[]={"pin-B.md","pin-A.md","zeta.md","alpha.md","beta.md"};
    const char *after[]={"pin-B.md","pin-A.md","zeta.md","beta.md","alpha.md"};
    assert_visible(a,before,5);
    tap_manager_action(a,MAN_MOVE_UP); assert_visible(a,after,5);
    assert(a->article_info.order==4 && refresh_files(a)); assert_visible(a,after,5);
    CeArticleInfo read;
    assert(ce_writing_article_get(&a->writing_store,"cut.md",&read) && read.order==-75);
    assert(ce_writing_article_get(&a->writing_store,"outside.md",&read) && read.order==-88);
    tap_manager_action(a,MAN_MOVE_DOWN); assert_visible(a,before,5);
    assert(a->article_info.order==5 && !manager_move_article(a,1));
    manager_close(a); open_note(a,"zeta.md"); assert(!manager_move_article(a,-1)); assert_visible(a,before,5);
    open_note(a,"outside.md"); assert(!manager_move_article(a,-1)); assert_visible(a,before,5);
    manager_show(a,0); enter_filter_text(a,MAN_SAVE_FILTER,PROMPT_SAVE_FILTER,"修订资料");
    CeSmartFilter f;
    assert(ce_writing_filter_count(&a->writing_store)==1 && ce_writing_filter_get(&a->writing_store,0,&f));
    assert(!strcmp(f.name,"修订资料") && !strcmp(f.folder,"书稿") && !strcmp(f.include_tags,"#sCeNe,研究") &&
           !strcmp(f.exclude_tags,"hold,旁注") && f.status==2 && f.material_mode==1 && !strcmp(f.keyword,"LiGhT"));
    tap_manager_action(a,MAN_CLEAR_FILTER); assert(a->visible_count==a->files.count && !*a->sidebar_filter.name);
    tap_manager_action(a,MAN_FILTERS); assert(a->manager_mode==4 && a->manager_filter_count==1); manager_layout(a);
    screenshot(a,proof_dir,"article-smart-filters-phone");
    tap_manager(a,a->manager_rows.x+20,a->manager_rows.y+20);
    assert(!a->manager_open && a->sidebar && !a->outline && !strcmp(a->sidebar_filter.name,"修订资料"));
    assert(strstr(a->status,"5 篇") && strstr(a->status,"修订资料") && strstr(a->status,"LiGhT")); assert_visible(a,before,5);

    /* An edit to a field used by a smart filter updates the live sidebar. */
    open_note(a,"beta.md"); read=a->article_info; SDL_strlcpy(read.synopsis,"night",sizeof read.synopsis);
    assert(writing_save_article(a,&read) && a->visible_count==4);
    SDL_strlcpy(read.synopsis,"Lighthouse",sizeof read.synopsis); assert(writing_save_article(a,&read)); assert_visible(a,before,5);
    manager_show(a,0); tap_manager_action(a,MAN_FILTERS); manager_layout(a);
    SDL_FRect del=manager_delete_box(a,0); tap_manager(a,del.x+20,del.y+20);
    assert(a->manager_open && a->manager_mode==4 && !a->manager_filter_count && !ce_writing_filter_count(&a->writing_store));
    assert(!*a->sidebar_filter.name); assert_visible(a,before,5); manager_close(a);

    /* Restore while filtered. The restored library chooses its first sheet by
     * stored pin/order, and retains saved definitions independently of the view. */
    assert(ce_writing_smart_filter_save(&a->writing_store,&f) && ce_writing_article_get(&a->writing_store,"pin-B.md",&read));
    read.order=-999999; assert(ce_writing_article_set(&a->writing_store,"pin-B.md",&read));
    char error[256],*relative=NULL,*root=NULL; unsigned char *zip=NULL; size_t size=0;
    assert(ce_workspace_backup(a->notes_root,&zip,&size,error,sizeof error));
    assert(ce_workspace_restore_stage(a->base_notes_root,zip,size,&relative,&root,error,sizeof error));
    char path[2300]; SDL_snprintf(path,sizeof path,"%s/.notelab-writing",root);
    NoteStore staged={0}; char *valid=NULL; size_t bytes=0;
    assert(note_store_init(&staged,path)==NOTE_OK && note_store_read(&staged,"filters.json",&valid,&bytes)==NOTE_OK);
    assert(note_store_save(&staged,"filters.json","{bad",4)==NOTE_OK && !recovery_activate(a,relative,root));
    assert(strcmp(a->notes_root,root) && !strcmp(a->sidebar_filter.folder,"书稿"));
    assert(note_store_save(&staged,"filters.json",valid,bytes)==NOTE_OK); free(valid); note_store_destroy(&staged);
    assert(recovery_activate(a,relative,root) && !strcmp(a->notes_root,root));
    assert(!strcmp(a->active,"pin-B.md") && !strcmp(a->files.names[a->visible_files[0].file],a->active));
    assert(!*a->sidebar_filter.folder && !*a->sidebar_filter.keyword && a->visible_count==a->files.count);
    assert(ce_writing_filter_get(&a->writing_store,0,&f) && !strcmp(f.name,"修订资料"));
    free(relative); free(root); free(zip);
}
static void manuscript_fixture(App *a,const char *name,const char *text,const char *folder,bool material) {
    assert(note_store_create(&a->store,name,text,strlen(text))==NOTE_OK);
    CeArticleInfo info={.material=material};
    SDL_strlcpy(info.folder,folder,sizeof info.folder);
    assert(ce_writing_article_set(&a->writing_store,name,&info));
}
static char *stored_note(NoteStore *notes,const char *name) {
    char *data=NULL; size_t length=0;
    assert(note_store_read(notes,name,&data,&length)==NOTE_OK && strlen(data)==length); return data;
}
static void check_archive(App *a,bool trash,const char *name,const char *original) {
    CeArchiveList versions={0};
    assert(ce_writing_archive_list(&a->writing_store,trash,name,&versions) && versions.count);
    char *owner=NULL,*bytes=NULL;
    assert(ce_writing_archive_read(&a->writing_store,trash,versions.entries[0].id,&owner,&bytes));
    assert(!strcmp(owner,name) && !strcmp(bytes,original)); free(owner); free(bytes);
    ce_writing_archive_list_free(&versions);
}
static void *group_export(App *a,ManagerAction action,const char *name,const char *dir,size_t *length) {
    export_name=name; SDL_snprintf(export_path,sizeof export_path,"%s/%s",dir,name);
    tap_manager_action(a,action);
    if(!a->export_job) fprintf(stderr,"group export: %s\n",a->status);
    assert(a->export_job && platform_export_status(a->export_job,NULL)==PLATFORM_EXPORT_DONE);
    platform_export_free(a->export_job); a->export_job=NULL; export_name=NULL;
    void *file=SDL_LoadFile(export_path,length); assert(file && *length); return file;
}
static void test_manuscript_actions(App *a,const char *dir) {
    const char *folder="Manuscript/Volume";
    manuscript_fixture(a,"chapter.json","First",folder,false);
    manuscript_fixture(a,"chapter-part2.json","reserved","Elsewhere",false);
    manuscript_fixture(a,"ending.md","Closing line","Manuscript/Volume/End",false);
    manuscript_fixture(a,"research.txt","MATERIAL ONLY",folder,true);
    assert(refresh_files(a) && open_note(a,"chapter.json"));
    CeArticleInfo info=a->article_info;
    strcpy(info.tags,"scene"); info.status=1; info.pinned=true; info.material=true;
    assert(writing_save_article(a,&info));
    CeSmartFilter filter={0}; strcpy(filter.folder,folder); assert(manager_apply_filter(a,&filter));
    append_text_to_note(a,"Second");
    a->edit->cursor=5; manager_show(a,0);
    a->edit->composition_length=1; manager_action(a,MAN_SPLIT); a->edit->composition_length=0;
    a->edit->cursor=0; manager_action(a,MAN_SPLIT);
    assert(a->manager_open && !strcmp(ce_document_text(a->doc),"FirstSecond"));
    a->edit->cursor=5;
    char *original=ce_document_export_json(a->doc);
    tap_manager_action(a,MAN_SPLIT);
    assert(!a->manager_open && !strcmp(a->active,"chapter.json") && !strcmp(ce_document_text(a->doc),"First"));
    assert(strstr(a->status,"chapter-part3.json") && !strcmp(a->edit->text->text,"First"));
    const char *ordered[]={"chapter.json","chapter-part3.json","ending.md","research.txt"};
    assert_visible(a,ordered,4);
    char *second=stored_note(&a->store,"chapter-part3.json"),*occupied=stored_note(&a->store,"chapter-part2.json");
    assert(strstr(second,"Second") && !strcmp(occupied,"reserved")); free(occupied);
    char *saved=stored_note(&a->store,a->active); check_archive(a,false,a->active,saved);
    CeDocument *version=ce_document_new();
    assert(version && ce_document_import(version,saved,CE_FORMAT_AUTO,a->edit_error,sizeof a->edit_error) &&
           !strcmp(ce_document_text(version),"FirstSecond"));
    ce_document_free(version); free(saved);
    CeArticleInfo sibling;
    assert(ce_writing_article_get(&a->writing_store,"chapter-part3.json",&sibling) && sibling.material && sibling.pinned &&
           sibling.status==1 && !strcmp(sibling.tags,"scene") && !strcmp(sibling.folder,folder) &&
           sibling.order==a->article_info.order+1);
    action(a,ACT_UNDO);
    char *undo=ce_document_export_json(a->doc); assert(!strcmp(original,undo)); free(undo); free(original);
    action(a,ACT_REDO); assert(!strcmp(ce_document_text(a->doc),"First") && save_document(a));
    saved=stored_note(&a->store,a->active);

    /* A catalog failure occurs after exclusive creation; the draft, row
     * ordering, prior undo history and existing filename all survive. */
    char *catalog=stored_note(&a->writing_store.catalog_store,"catalog.json");
    NoteStore real=a->writing_store.catalog_store; a->writing_store.catalog_store=(NoteStore){0};
    a->edit->cursor=2; manager_show(a,0); tap_manager_action(a,MAN_SPLIT);
    a->writing_store.catalog_store=real;
    char *missing=NULL; size_t length=0;
    assert(note_store_read(&a->store,"chapter-part4.json",&missing,&length)==NOTE_NOT_FOUND && !missing);
    char *current=stored_note(&a->writing_store.catalog_store,"catalog.json");
    assert(!strcmp(current,catalog)); free(current); free(catalog);
    assert(a->manager_open && !strcmp(ce_document_text(a->doc),"First")); assert_visible(a,ordered,4);

    real=a->writing_store.trash; a->writing_store.trash=(NoteStore){0};
    tap_manager_action(a,MAN_MERGE_NEXT); a->writing_store.trash=real;
    assert(!strcmp(ce_document_text(a->doc),"First") && a->manager_open); assert_visible(a,ordered,4);
    current=stored_note(&a->store,"chapter-part3.json"); assert(!strcmp(second,current)); free(current);
    tap_manager_action(a,MAN_MERGE_NEXT);
    assert(!a->manager_open && !strcmp(ce_document_text(a->doc),"First\nSecond"));
    assert(note_store_read(&a->store,"chapter-part3.json",&missing,&length)==NOTE_NOT_FOUND);
    check_archive(a,true,"chapter-part3.json",second); check_archive(a,false,"chapter.json",saved);
    free(second); free(saved);
    action(a,ACT_UNDO); assert(!strcmp(ce_document_text(a->doc),"First")); action(a,ACT_REDO);
    info=a->article_info; info.material=false; assert(writing_save_article(a,&info));
    assert(save_document(a)); append_text_to_note(a," LIVE");
    char *disk=stored_note(&a->store,a->active);
    manager_show(a,0);
    CeWritingPrefs style=a->prefs; style.export_style=CE_EXPORT_STYLE_BOOK;
    const char custom_css[]="h1{letter-spacing:.11em}";
    assert(ce_publish_style_save(a->notes_root,"chapters",custom_css,a->edit_error,sizeof a->edit_error));
    SDL_strlcpy(style.custom_style,"chapters",sizeof style.custom_style);
    assert(writing_change_prefs(a,style,true));
    for(int html=0;html<=1;html++) {
        char *file=group_export(a,html?MAN_COMPILE_HTML:MAN_COMPILE_MD,html?"Volume.html":"Volume.md",dir,&length);
        char *first=strstr(file,"First"),*live=strstr(file,"Second LIVE"),*last=strstr(file,"Closing line");
        assert(first && live && last && first<live && live<last && !strstr(file,"MATERIAL ONLY") && !strstr(file,"reserved"));
        assert(html?strstr(file,"<hr") && strstr(file,ce_publish_style_css(CE_EXPORT_STYLE_BOOK)) && strstr(file,custom_css):
                    strstr(file,"---") && !strstr(file,custom_css)); SDL_free(file);
    }
    current=stored_note(&a->store,a->active); assert(!strcmp(disk,current) && !strstr(current,"LIVE"));
    assert(ce_document_is_modified(a->doc)); free(current); free(disk);
    manager_close(a);
    CeGroupGoal target={.goal=10,.goal_unit=CE_GOAL_UNIT_WORDS};
    assert(ce_writing_dashboard_goal_set(&a->writing_store,folder,&target));
    dashboard_toggle(a); a->dashboard.tab=DASH_OVERVIEW; draw(a);
    assert(a->dashboard.group_loaded && a->dashboard.group_ok && a->dashboard.group_sheets==2 &&
           a->dashboard.group_materials==1 && a->dashboard.sibling_stats.words==2 && document_stats(a).words==3);
    dashboard_toggle(a);

    /* Only a sibling carries an image. Check the chosen output format and
     * referenced bytes inside the ZIP delivered by the actual exporter. */
    assert(images_ready(a)); char uri[83];
    assert(ce_image_store_add(&a->images.store,image_png,sizeof image_png,uri,NULL));
    char image_json[512];
    SDL_snprintf(image_json,sizeof image_json,"{\"type\":\"doc\",\"content\":[{\"type\":\"horizontalRule\"},"
                 "{\"type\":\"image\",\"attrs\":{\"src\":\"%s\",\"alt\":\"map\"}}]}",uri);
    manuscript_fixture(a,"map.json",image_json,folder,false); assert(refresh_files(a));
    manager_show(a,0);
    for(int html=0;html<=1;html++) {
        void *bytes=group_export(a,html?MAN_COMPILE_HTML:MAN_COMPILE_MD,"Volume.zip",dir,&length);
        CeBundle zip={0}; assert(ce_bundle_read(bytes,length,&zip,a->edit_error,sizeof a->edit_error) && zip.count==2);
        unsigned found=0;
        for(size_t i=0;i<zip.count;i++) {
            const CeBundleEntry *entry=&zip.entries[i];
            if(!strcmp(entry->name,html?"article.html":"article.md")) {
                char *text=SDL_strndup((const char *)entry->data,entry->size);
                assert(text && strstr(text,"assets/") && strstr(text,"Second LIVE"));
                assert(!html || (strstr(text,ce_publish_style_css(CE_EXPORT_STYLE_BOOK)) && strstr(text,custom_css)));
                SDL_free(text); found|=1;
            } else if(!strncmp(entry->name,"assets/",7)) {
                assert(!strcmp(entry->name+7,ce_image_asset_name(uri)) && entry->size==sizeof image_png &&
                       !memcmp(entry->data,image_png,entry->size)); found|=2;
            }
        }
        assert(found==3); ce_bundle_free(&zip); SDL_free(bytes);
    }
    void *bytes=group_export(a,MAN_COMPILE_EPUB,"Volume.epub",dir,&length);
    CeBundle book={0}; assert(ce_bundle_read(bytes,length,&book,a->edit_error,sizeof a->edit_error));
    unsigned found=0;
    for(size_t i=0;i<book.count;i++) {
        const CeBundleEntry *e=&book.entries[i];
        if(!strcmp(e->name,"OEBPS/chapter-001.xhtml")) {
            char *s=SDL_strndup((const char *)e->data,e->size);
            assert(s && strstr(s,"<title>Volume</title>") && strstr(s,"Second LIVE") && strstr(s,"Closing line"));
            assert(strstr(s,"Second LIVE")<strstr(s,"Closing line") && !strstr(s,"MATERIAL ONLY") && !strstr(s,"reserved"));
            assert(strstr(s,ce_image_asset_name(uri))); SDL_free(s); found|=1;
        } else if(!strcmp(e->name,"OEBPS/style.css")) {
            const char *css=ce_publish_style_css(CE_EXPORT_STYLE_BOOK);
            assert(e->size==strlen(css)+1+strlen(custom_css) && !memcmp(e->data,css,strlen(css)) &&
                   e->data[strlen(css)]=='\n' && !memcmp(e->data+strlen(css)+1,custom_css,strlen(custom_css))); found|=2;
        } else if(!strncmp(e->name,"OEBPS/assets/",13)) {
            assert(e->size==sizeof image_png && !memcmp(e->data,image_png,e->size)); found|=4;
        }
    }
    assert(found==7 && ce_document_is_modified(a->doc)); ce_bundle_free(&book); SDL_free(bytes);
    bytes=group_export(a,MAN_COMPILE_DOCX,"Volume.docx",dir,&length);
    assert(ce_bundle_read(bytes,length,&book,a->edit_error,sizeof a->edit_error));
    found=0;
    for(size_t i=0;i<book.count;i++) {
        const CeBundleEntry *e=&book.entries[i];
        if(!strcmp(e->name,"word/media/image1.png")) {
            assert(e->size==sizeof image_png && !memcmp(e->data,image_png,e->size)); found|=1;
        } else if(!strcmp(e->name,"word/document.xml")) {
            char *s=SDL_strndup((const char *)e->data,e->size); assert(s);
            const char *page="<w:p><w:r><w:br w:type=\"page\"/></w:r></w:p>";
            char *one=strstr(s,page),*two=one?strstr(one+strlen(page),page):NULL;
            assert(one && two && !strstr(two+strlen(page),page) && !strstr(s,"MATERIAL ONLY") && !strstr(s,"reserved"));
            *one=*two=0;
            char *middle=one+strlen(page),*last=two+strlen(page);
            const char *second_text=strstr(s,"Second"),*live=strstr(s," LIVE");
            assert(second_text && live && second_text<live && !strstr(s,"Closing line") && !strstr(s,"<wp:inline>"));
            char *map=strstr(middle,"<wp:inline>")?middle:last;
            assert(strstr(map,"<wp:inline>") && strstr(map,"<w:pBdr>") && !strstr(map,"Closing line"));
            assert(strstr(map==middle?last:middle,"Closing line"));
            SDL_free(s); found|=2;
        }
    }
    assert(found==3 && ce_document_is_modified(a->doc)); ce_bundle_free(&book); SDL_free(bytes);
    manager_close(a);
}
static void test_group_docx_citations(App *a,const char *dir) {
    const char *names[]={"cited-a.json","cited-b.json"},*titles[]={"Alpha group book","Beta group book"};
    for(unsigned i=0;i<2;i++) {
        char json[1536],id=(char)('A'+i);
        SDL_snprintf(json,sizeof json,"{\"type\":\"doc\",\"content\":[{\"type\":\"zoteroCitationBlock\",\"attrs\":{"
            "\"citationId\":\"group-%c\",\"sourceId\":\"%c\",\"itemKey\":\"%c\",\"cslRenderJson\":\"POISON\","
            "\"cslJson\":\"{\\\"id\\\":\\\"%c\\\",\\\"type\\\":\\\"book\\\",\\\"title\\\":\\\"%s\\\","
            "\\\"author\\\":[{\\\"family\\\":\\\"Doe\\\",\\\"given\\\":\\\"Jane\\\"}],"
            "\\\"issued\\\":{\\\"date-parts\\\":[[2020]]},\\\"publisher\\\":\\\"Press\\\"}\"}},"
            "{\"type\":\"zoteroEndnoteSection\",\"attrs\":{\"bibliographyMode\":\"citations\",\"entriesJson\":\"[]\"}}]}",
            id,id,id,id,titles[i]);
        manuscript_fixture(a,names[i],json,"Cited",false);
    }
    assert(refresh_files(a));
    CeSmartFilter filter={0}; SDL_strlcpy(filter.folder,"Cited",sizeof filter.folder);
    assert(manager_apply_filter(a,&filter)); manager_show(a,0);
    size_t length=0; void *bytes=group_export(a,MAN_COMPILE_DOCX,"Cited.docx",dir,&length);
    CeBundle book={0}; assert(ce_bundle_read(bytes,length,&book,a->edit_error,sizeof a->edit_error));
    bool checked=false;
    for(size_t i=0;i<book.count;i++) {
        const CeBundleEntry *e=&book.entries[i];
        if(strcmp(e->name,"word/document.xml")) continue;
        char *s=SDL_strndup((const char *)e->data,e->size); assert(s && !strstr(s,"POISON"));
        char *boundary=strstr(s,"<w:br w:type=\"page\"/>"); assert(boundary);
        *boundary++=0;
        assert(strstr(s,"Doe") && !strstr(s,titles[0]) && !strstr(s,titles[1]));
        assert(strstr(boundary,"Doe") && strstr(boundary,titles[0]) && strstr(boundary,titles[1]));
        assert(!strstr(strstr(boundary,titles[0])+1,titles[0]) && !strstr(strstr(boundary,titles[1])+1,titles[1]));
        SDL_free(s); checked=true;
    }
    assert(checked); ce_bundle_free(&book); SDL_free(bytes); manager_close(a);
}
static void test_filtered_merge(App *a) {
    const char *folder="Filtered merge";
    const char *custom="{\"type\":\"doc\",\"attrs\":{\"future\":true},\"content\":[{\"type\":\"paragraph\"}]}";
    manuscript_fixture(a,"one.md","First legacy sheet",folder,false);
    manuscript_fixture(a,"two.json",custom,folder,false);
    manuscript_fixture(a,"skip.txt","intervening material",folder,true);
    const char *order[]={"one.md","skip.txt","two.json"};
    assert(ce_writing_article_reorder(&a->writing_store,order,3) && refresh_files(a) && open_note(a,"one.md"));
    CeSmartFilter filter={.material_mode=CE_MATERIAL_EXCLUDE};
    SDL_strlcpy(filter.folder,folder,sizeof filter.folder); assert(manager_apply_filter(a,&filter));
    const char *visible[]={"one.md","two.json"}; assert_visible(a,visible,2);
    manager_show(a,0); tap_manager_action(a,MAN_MERGE_NEXT);
    assert(a->manager_open && !strcmp(ce_document_text(a->doc),"First legacy sheet") && !ce_document_can_undo(a->doc));
    char *data=stored_note(&a->store,"two.json"); assert(!strcmp(custom,data)); free(data);
    CeArchiveList trash={0};
    assert(ce_writing_archive_list(&a->writing_store,true,"two.json",&trash) && !trash.count); ce_writing_archive_list_free(&trash);
    const char *second="<h2>Second legacy sheet</h2>";
    assert(note_store_save(&a->store,"two.json",second,strlen(second))==NOTE_OK);
    tap_manager_action(a,MAN_MERGE_NEXT);
    assert(!a->manager_open && !strcmp(ce_document_text(a->doc),"First legacy sheet\nSecond legacy sheet") && save_document(a));
    check_archive(a,true,"two.json",second);
    data=stored_note(&a->store,"skip.txt"); assert(!strcmp(data,"intervening material")); free(data);
    data=stored_note(&a->store,"one.md"); assert(strstr(data,second)); free(data);
    manager_show(a,0); tap_manager_action(a,MAN_MERGE_NEXT); assert(a->manager_open && a->visible_count==1);
    manager_close(a);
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
    article_synopsis_checks(a);
    material_controls_checks(a);
    list_stats_panel_checks(a);
    list_goal_controls_checks(a);
    saved_filters_controls_checks(a);
    /* The list statistics fixture saves three additional characters and words. */
    check_history(a,15,7,5);
    manager_show(a,0);screenshot(a,argv[1],"article-management");manager_close(a);
    strcpy(a->folder_filter,"博客");manager_filter_files(a);assert(a->visible_count>=1&&!strcmp(a->files.names[a->visible_files[0].file],"managed.json"));
    strcpy(a->folder_filter,"不存在");manager_filter_files(a);assert(a->visible_count==0);*a->folder_filter=0;manager_filter_files(a);
    strcpy(a->sidebar_filter.folder,"博客");manager_filter_files(a);assert(a->visible_count>=1&&!strcmp(a->files.names[a->visible_files[0].file],"managed.json"));
    strcpy(a->sidebar_filter.folder,"不存在");manager_filter_files(a);assert(a->visible_count==0);*a->sidebar_filter.folder=0;manager_filter_files(a);
    assert(edit_replace(a,0,ce_document_length(a->doc),"second"));sync_view(a);mark_changed(a);assert(save_document(a));
    manager_show(a,1);assert(a->manager_open&&a->manager_archives.count);manager_select_archive(a,0);
    char *before=ce_document_export_json(a->doc);assert(before&&a->manager_preview_text&&a->manager_archive_data);
    draw(a);char *after=ce_document_export_json(a->doc);assert(after&&!strcmp(before,after));free(before);free(after);
    screenshot(a,argv[1],"article-history");
    manager_restore(a,NULL);assert(!a->manager_open);
    assert(a->session_baseline_chars==7 && a->session_baseline_words==3);
    assert(save_document(a)); check_history(a,15,7,5);
    assert(ce_document_can_undo(a->doc));action(a,ACT_UNDO);assert(!strcmp(ce_document_text(a->doc),"second"));assert(save_document(a));
    action(a,ACT_DELETE);accept_prompt(a);assert(!a->active);char *bytes=NULL;size_t length=0;assert(note_store_read(&a->store,"managed.json",&bytes,&length)==NOTE_NOT_FOUND);
    manager_show(a,2);assert(a->manager_archives.count);size_t selected=0;for(;selected<a->manager_archives.count;selected++)if(!strcmp(a->manager_archives.entries[selected].name,"managed.json"))break;assert(selected<a->manager_archives.count);
    manager_select_archive(a,selected);manager_restore(a,"restored.json");assert(a->active&&!strcmp(a->active,"restored.json")&&!strcmp(ce_document_text(a->doc),"second"));
    assert(a->session_baseline_chars==6 && a->session_baseline_words==1); check_history(a,15,7,5);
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
    assert(a->paragraph_focus && a->prefs.focus_scope==CE_FOCUS_SCOPE_SENTENCE);
    manager_action(a,MAN_PARAGRAPH); assert(a->prefs.focus_scope==CE_FOCUS_SCOPE_LINE);
    manager_action(a,MAN_PARAGRAPH); assert(!a->paragraph_focus && a->prefs.focus_scope==CE_FOCUS_SCOPE_OFF);
    manager_close(a);
    assert(SDL_SetWindowSize(a->window,390,844));layout(a);manager_show(a,0);screenshot(a,argv[1],"article-management-phone");manager_close(a);
    assert(SDL_SetWindowSize(a->window,1100,760));layout(a);
    char error[256];const char *focus="<h1>把想法写成文章</h1><p>写作从一个简单的想法开始。</p><p>这一段是现在的焦点。把注意力放在文字上，其他段落会稍稍淡出。</p><p>留一点空间，让下一句话慢慢生长。</p>";
    assert(ce_document_import(a->doc,focus,CE_FORMAT_HTML,error,sizeof error));sync_view(a);
    a->edit->cursor=(int)(strstr(ce_document_text(a->doc),"这一段")-ce_document_text(a->doc));
    manager_action(a,MAN_PARAGRAPH); assert(a->prefs.focus_scope==CE_FOCUS_SCOPE_PARAGRAPH);
    screenshot(a,argv[1],"article-paragraph-focus");
    focus_controls(a);
    article_list_view_checks(a);
    sidebar_touch_test(a);
    article_navigation_checks(a);
    article_sort_checks(a);
    test_manager_organization(a,argv[1]);
    test_manuscript_actions(a,argv[1]);
    test_group_docx_citations(a,argv[1]);
    test_filtered_merge(a);
    SDL_AppQuit(a,SDL_APP_SUCCESS);puts("Article metadata, filters, history preview/undo, trash restore and goals passed");return 0;
}
