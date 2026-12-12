#define SDL_MAIN_HANDLED 1
#include "document.h"
struct EditBox;
extern bool EditBox_SetText(struct EditBox *edit,const char *text);
static const char *unavailable_text;
static bool set_test_text(struct EditBox *edit,const char *text);
#define EditBox_SetText set_test_text
#include "../src/app.c"
#undef EditBox_SetText
#undef main
#include <assert.h>
static bool set_test_text(EditBox *edit,const char *text) {
    if(unavailable_text && !strcmp(text,unavailable_text)) return false;
    return EditBox_SetText(edit,text);
}
#ifdef _MSC_VER
#include <crtdbg.h>
#endif
#ifdef _WIN32
#include <process.h>
#define test_process_id _getpid
#else
#include <unistd.h>
#define test_process_id getpid
#endif

static void fixture(App *a,const char *name,const char *text) {
    NoteResult result=note_store_create(&a->store,name,text,strlen(text));
    if(result==NOTE_EXISTS) result=note_store_save(&a->store,name,text,strlen(text));
    if(result!=NOTE_OK) fprintf(stderr,"Search fixture %s failed (%d): %s\n",name,(int)result,a->store.error);
    assert(result==NOTE_OK);
}
static void prompt(App *a,const char *text) { EditBox_SetText(a->prompt,text); accept_prompt(a); }
static void key(App *a,SDL_Keycode code, SDL_Keymod mods) {
    SDL_Event event; SDL_zero(event);
    event.type=SDL_EVENT_KEY_DOWN; event.key.key=code; event.key.mod=mods;
    assert(SDL_AppEvent(a,&event)==SDL_APP_CONTINUE);
}
static void finger(App *a,SDL_EventType type,float x,float y) {
    int width,height; float wx,wy; SDL_GetWindowSize(a->window,&width,&height);
    assert(SDL_RenderCoordinatesToWindow(a->renderer,x,y,&wx,&wy));
    SDL_Event event; SDL_zero(event); event.type=type; event.tfinger.windowID=SDL_GetWindowID(a->window);
    event.tfinger.touchID=1; event.tfinger.fingerID=1; event.tfinger.x=wx/width; event.tfinger.y=wy/height;
    assert(SDL_AppEvent(a,&event)==SDL_APP_CONTINUE);
}
static void picker_text(App *a,const char *value,bool composing) {
    SDL_Event e; SDL_zero(e);
    if(composing) {
        e.type=SDL_EVENT_TEXT_EDITING; e.edit.text=value;
        e.edit.length=(int)SDL_utf8strlen(value);
    } else { e.type=SDL_EVENT_TEXT_INPUT; e.text.text=value; }
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
    layout(a);
}
static const char *picker_name(App *a) {
    assert(a->picker_selected<a->picker_count);
    return a->files.names[a->picker_files[a->picker_selected]];
}
static void check_picker(App *a) {
    fixture(a,"旅途.md","旅行记录");
    fixture(a,"旅途札记.txt","另一篇文章");
    assert(refresh_files(a));
    open_note(a,"active.json");
    open_note(a,"other.json");
    assert(!strcmp(a->previous_article,"active.json"));
    a->edit->cursor=6; a->edit->highlight1=12; a->edit->highlight2=6;
    Uint64 revision=ce_document_revision(a->doc);
    key(a,SDLK_P,SDL_KMOD_GUI);
    assert(a->prompt_mode==PROMPT_PICKER && !strcmp(picker_name(a),"active.json"));
    picker_text(a,"旅",true);
    assert(a->picker_count==2 && a->prompt->composition_snapshot);
    key(a,SDLK_DOWN,0); key(a,SDLK_RETURN,0);
    assert(a->prompt_mode==PROMPT_PICKER && !a->picker_selected && a->prompt->composition_snapshot);
    key(a,SDLK_ESCAPE,0);
    assert(a->prompt_mode==PROMPT_PICKER && !a->prompt->composition_snapshot);
    key(a,SDLK_ESCAPE,0);
    assert(a->prompt_mode==PROMPT_NONE && a->edit->has_focus && SDL_TextInputActive(a->window));
    assert(a->edit->cursor==6 && a->edit->highlight1==12 && a->edit->highlight2==6);
    assert(ce_document_revision(a->doc)==revision);
    key(a,SDLK_P,SDL_KMOD_CTRL);
    assert(EditBox_SetText(a->prompt,"旅\r\n途\n札"));
    a->prompt->cursor=5; a->prompt->highlight1=0; a->prompt->highlight2=5;
    layout(a);
    assert(!strcmp(a->prompt->text->text,"旅 途 札") && a->prompt->cursor==4 &&
           a->prompt->highlight1==0 && a->prompt->highlight2==4);
    key(a,SDLK_ESCAPE,0);

    SDL_strlcpy(a->tag_filter,"missing-tag",sizeof a->tag_filter);
    assert(manager_filter_files(a) && !a->visible_count);
    key(a,SDLK_P,SDL_KMOD_CTRL);
    picker_text(a,"旅途",false);
    assert(a->picker_count==2 && !strcmp(picker_name(a),"旅途.md"));
    key(a,SDLK_DOWN,0); key(a,SDLK_KP_ENTER,0);
    assert(!strcmp(a->active,"旅途札记.txt") && !a->visible_count && a->edit->has_focus && SDL_TextInputActive(a->window));
    assert(!strcmp(a->previous_article,"other.json"));
    key(a,SDLK_P,SDL_KMOD_CTRL); key(a,SDLK_RETURN,0);
    assert(!strcmp(a->active,"other.json"));

    key(a,SDLK_P,SDL_KMOD_CTRL);
    picker_text(a,"broken",false); key(a,SDLK_RETURN,0);
    assert(a->prompt_mode==PROMPT_PICKER && *a->prompt_error && a->prompt->has_focus);
    assert(!strcmp(a->active,"other.json") && !strcmp(a->previous_article,"旅途札记.txt"));
    EditBox_SelectAll(a->prompt); picker_text(a,"unlisted",false); key(a,SDLK_RETURN,0);
    assert(a->prompt_mode==PROMPT_PICKER && !a->picker_count && !*a->prompt_error);
    key(a,SDLK_ESCAPE,0);

    /* A switch requested during a flush can be canceled or retargeted. */
    a->saving=true;
    key(a,SDLK_P,SDL_KMOD_CTRL); key(a,SDLK_RETURN,0);
    assert(a->picker_pending);
    key(a,SDLK_DOWN,0); assert(!a->picker_pending);
    key(a,SDLK_RETURN,0); assert(a->picker_pending);
    picker_text(a,"旅途",false); assert(!a->picker_pending);
    key(a,SDLK_RETURN,0); assert(a->picker_pending);
    key(a,SDLK_ESCAPE,0);
    a->saving=false; SDL_AppIterate(a);
    assert(!strcmp(a->active,"other.json") && !a->picker_pending);
    a->saving=true;
    key(a,SDLK_P,SDL_KMOD_CTRL); key(a,SDLK_RETURN,0);
    a->saving=false; SDL_AppIterate(a);
    assert(a->prompt_mode==PROMPT_NONE && !strcmp(a->active,"旅途札记.txt"));

    assert(SDL_SetWindowSize(a->window,390,235)); layout(a);
    SDL_FRect open={0};
    for(size_t i=0;i<SDL_arraysize(a->buttons);i++)
        if(a->buttons[i].action==ACT_PICKER) open=a->buttons[i].box;
    assert(open.w>0);
    finger(a,SDL_EVENT_FINGER_DOWN,open.x+16,open.y+16); finger(a,SDL_EVENT_FINGER_UP,open.x+16,open.y+16);
    assert(a->prompt_mode==PROMPT_PICKER);
    float x=a->picker_list.x+30,y=a->picker_list.y+50;
    a->saving=true; key(a,SDLK_RETURN,0); assert(a->picker_pending);
    finger(a,SDL_EVENT_FINGER_DOWN,x,y);
    a->saving=false; SDL_AppIterate(a);
    assert(a->prompt_mode==PROMPT_PICKER && !a->picker_pending);
    finger(a,SDL_EVENT_FINGER_MOTION,x,y-35); finger(a,SDL_EVENT_FINGER_UP,x,y-35);
    assert(a->prompt_mode==PROMPT_PICKER && a->picker_scroll>0);
    picker_text(a,"旅途",false);
    x=a->picker_list.x+20; y=a->picker_list.y+20;
    finger(a,SDL_EVENT_FINGER_DOWN,x,y); finger(a,SDL_EVENT_FINGER_UP,x,y);
    assert(a->prompt_mode==PROMPT_NONE && !strcmp(a->active,"旅途.md") && a->edit->has_focus);
}
static void finish_search(App *a) {
    size_t remaining=a->search_scan?a->search_scan->files.count+1:0;
    while(a->search_scan && remaining) { search_tick(a); --remaining; }
    assert(!a->search_scan && a->search_open);
}
static void check_long_picker(App *a) {
    for(int i=1;i<=21;i++) {
        char name[64];
        SDL_snprintf(name,sizeof name,"田野札记 %02d.md",i);
        fixture(a,name,"draft");
    }
    assert(refresh_files(a));
    key(a,SDLK_P,SDL_KMOD_CTRL); picker_text(a,"田野札记",false);
    assert(a->picker_count==21 && a->picker_list.h<=PICKER_VISIBLE_ROWS*PICKER_ROW_HEIGHT);
    for(int i=0;i<21;i++) key(a,SDLK_PAGEDOWN,0);
    assert(a->picker_selected==20 && a->picker_scroll>0 && !strcmp(picker_name(a),"田野札记 21.md"));
    key(a,SDLK_RETURN,0); assert(!strcmp(a->active,"田野札记 21.md"));
}
static void check_history_recovery(App *a) {
    char *names[]={"history-first.txt","history-middle.txt","history-last.txt"};
    for(size_t i=0;i<SDL_arraysize(names);i++)
        assert(note_store_upsert(&a->store,names[i],names[i],strlen(names[i]))==NOTE_OK);
    open_note(a,names[0]);
    a->edit->highlight1=2; a->edit->highlight2=a->edit->cursor=6;
    open_note(a,names[1]); open_note(a,names[2]);
    assert(!strcmp(a->active,names[2]) && !strcmp(ce_history_peek(&a->history,-1),names[1]));

    const char invalid[]={'a',0,'b'};
    assert(note_store_save(&a->store,names[1],invalid,sizeof invalid)==NOTE_OK);
    history_request(a,-1);
    assert(!strcmp(a->active,names[2]) && !strcmp(ce_history_peek(&a->history,-1),names[1]));
    assert(note_store_delete(&a->store,names[1])==NOTE_OK);
    history_request(a,-1);
    assert(!strcmp(a->active,names[0]) && a->edit->highlight1==2 && a->edit->highlight2==6);
    history_request(a,1);
    assert(!strcmp(a->active,names[2]));
    a->saving=true;
    history_request(a,-1);
    assert(a->article_switch.direction==-1 && !strcmp(a->active,names[2]));
    key(a,SDLK_ESCAPE,0);
    assert(!a->article_switch.direction && a->saving);
    a->saving=false; article_switch_tick(a);
    assert(!strcmp(a->active,names[2]));

    a->saving=true; history_request(a,-1);
    assert(a->article_switch.direction==-1);
    a->saving=false; a->persistence_error=true; article_switch_tick(a);
    assert(!a->article_switch.direction && !strcmp(a->active,names[2]));
    a->persistence_error=false;
    history_request(a,-1);
    assert(!strcmp(a->active,names[0]));
}
static void check_switch_view_failure(App *a) {
    const char *name="destination.json",*body="目的地";
    fixture(a,name,"{\"type\":\"doc\",\"attrs\":{\"legacy\":\"preserve\"},\"content\":[{\"type\":\"paragraph\","
        "\"content\":[{\"type\":\"text\",\"text\":\"目的地\"}]}]}");
    assert(load_saved_note(a,"active.json"));
    assert(edit_replace(a,0,0,"甲") && edit_replace(a,0,0,"乙") && ce_document_undo(a->doc));
    assert(ce_document_can_undo(a->doc) && ce_document_can_redo(a->doc) && sync_view(a));
    a->edit->highlight1=3; a->edit->highlight2=a->edit->cursor=0;
    CeDocument *live=a->doc;
    CeCitationSession *session=a->citation_session;
    Uint64 revision=ce_document_revision(live);
    CeArticleHistory history=a->history;
    char *previous=ce_document_export_json(live); assert(previous);
    unavailable_text=body;
    assert(!load_saved_note(a,name));
    unavailable_text=NULL;
    assert(!strcmp(a->active,"active.json") && a->doc==live && a->citation_session==session);
    assert(ce_document_revision(live)==revision && ce_document_is_modified(live));
    assert(ce_document_can_undo(live) && ce_document_can_redo(live));
    char *after=ce_document_export_json(live); assert(after && !strcmp(previous,after));
    free(previous); free(after);
    assert(!strcmp(a->edit->text->text,ce_document_text(live)) && a->edit->cursor==0);
    assert(a->edit->highlight1==3 && a->edit->highlight2==0);
    assert(history.count==a->history.count && history.cursor==a->history.cursor &&
        !memcmp(history.names,a->history.names,sizeof history.names));
    assert(load_saved_note(a,name) && a->doc==live && ce_document_content_revision(live)>revision);
    assert(!strcmp(ce_document_text(live),body) && !strcmp(a->edit->text->text,body));
    assert(!ce_document_is_modified(live) && !ce_document_can_undo(live) && !ce_document_can_redo(live));
    after=ce_document_export_json(live); assert(after && strstr(after,"\"legacy\":\"preserve\"")); free(after);
    assert(edit_replace(a,0,0,"新") && ce_document_undo(live) && !ce_document_is_modified(live));
}
#include "history_controls_checks.inc"
#include "heading_picker_checks.inc"
static size_t hit_index(App *a,const char *name) {
    for(size_t i=0;i<a->search_count;i++) if(!strcmp(a->search_hits[i].name,name)) return i;
    return SIZE_MAX;
}
static size_t hit_matches(App *a,const char *name) {
    size_t i=hit_index(a,name); assert(i<a->search_count);
    return a->search_hits[i].matches;
}
static void tap_option(App *a,size_t index) {
    search_layout(a);
    SDL_FRect r=a->search_toggles[index];
    finger(a,SDL_EVENT_FINGER_DOWN,r.x+r.w/2,r.y+r.h/2);
    finger(a,SDL_EVENT_FINGER_UP,r.x+r.w/2,r.y+r.h/2);
    finish_search(a);
}
static void writing_search(App *a) {
    const char *names[]={"B3-active.txt","B3-child.txt","B3-neighbor.txt"};
    const char *folders[]={"Book","Book/Part","Bookish"};
    const char *saved[]={"Earlier draft","Quill/Quill","Quill Quill Quill"};
    for(size_t i=0;i<3;i++) {
        fixture(a,names[i],saved[i]);
        CeArticleInfo info={0}; SDL_strlcpy(info.folder,folders[i],sizeof info.folder);
        assert(ce_writing_article_set(&a->writing_store,names[i],&info));
    }
    assert(refresh_files(a) && open_note(a,names[0]));
    const char *draft="Quill quill Quills 中Quill🙂 _Quill Quill\nQuill";
    assert(edit_replace(a,0,ce_document_length(a->doc),draft)); sync_view(a); mark_changed(a);
    search_begin_all(a); prompt(a,"Quill"); finish_search(a);
    assert(a->search_count==3 && hit_matches(a,names[0])==7);
    tap_option(a,0); assert(a->search_flags==CE_SEARCH_CASE_SENSITIVE);
    assert(hit_matches(a,names[0])==6);
    tap_option(a,1); assert(a->search_flags==(CE_SEARCH_CASE_SENSITIVE|CE_SEARCH_WHOLE_WORD));
    assert(hit_matches(a,names[0])==4);
    tap_option(a,2); assert(a->search_scope_folder && a->search_count==2 && a->search_skipped==0);
    assert(hit_matches(a,names[1])==2 && hit_index(a,names[2])==SIZE_MAX);
    draw(a);
    CeSmartFilter child={.folder="Book/Part"};
    assert(manager_apply_filter(a,&child) && search_collect(a,a->all_search_query)); finish_search(a);
    assert(a->search_count==1 && !strcmp(a->search_hits[0].name,names[1]));
    tap_option(a,2); assert(!a->search_scope_folder && a->search_count==3);
    search_open_hit(a,hit_index(a,names[0]));
    assert(!strcmp(a->status,"第 1 / 4 处") && a->edit->has_focus);
    action(a,ACT_FIND_NEXT); assert(!strcmp(a->status,"第 2 / 4 处"));
    action(a,ACT_FIND_PREVIOUS); action(a,ACT_FIND_PREVIOUS);
    assert(!strcmp(a->status,"第 4 / 4 处") && (size_t)a->edit->cursor==strlen(draft));
    action(a,ACT_FIND); prompt(a,"Quill"); assert(!strcmp(a->status,"第 1 / 4 处"));
    search_begin_replace(a,false); prompt(a,"Quill"); prompt(a,"Pen");
    assert(!strncmp(ce_document_text(a->doc),"Pen quill Quills",strlen("Pen quill Quills")));
    action(a,ACT_UNDO); assert(!strcmp(ce_document_text(a->doc),draft));
    search_begin_replace(a,true); prompt(a,"Quill"); prompt(a,"Pen");
    assert(!strcmp(ce_document_text(a->doc),"Pen quill Quills 中Pen🙂 _Quill Pen\nPen"));
    action(a,ACT_UNDO); assert(!strcmp(ce_document_text(a->doc),draft));
    assert(edit_replace(a,0,ce_document_length(a->doc),"猫猫猫")); sync_view(a);
    a->edit->cursor=0; a->edit->highlight1=a->edit->highlight2=-1;
    action(a,ACT_FIND); prompt(a,"猫猫");
    assert(!strcmp(a->status,"第 1 / 2 处"));
    action(a,ACT_FIND_NEXT); assert(!strcmp(a->status,"第 2 / 2 处") && a->edit->highlight1==(int)strlen("猫"));
    action(a,ACT_FIND_NEXT); assert(!strcmp(a->status,"第 1 / 2 处"));
}
int main(int argc,char **argv) {
#ifdef _MSC_VER
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
#endif
    assert(argc>=3); void *state=NULL;
    /* Never reopen another invocation's fixtures or recovery sidecars. Keep
     * each run under the caller's isolated, ignored test root for diagnosis. */
    char *notes=NULL;
    assert(SDL_asprintf(&notes,"%s/run-%ld-%llu",argv[1],(long)test_process_id(),
        (unsigned long long)SDL_GetPerformanceCounter())>0);
    char *args[]={"search-test","--notes",notes,"--font",argv[2]};
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE); App *a=state;
    fixture(a,"active.json","{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"saved text\"}]}]}");
    fixture(a,"other.json","{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"Other needle 中文\"}]}]}");
    fixture(a,"broken.json","{broken");
    open_note(a,"active.json"); assert(a->active && !strcmp(a->active,"active.json"));
    assert(edit_replace(a,0,ce_document_length(a->doc),"Unsaved needle needle 中文")); sync_view(a); mark_changed(a);
    a->edit->cursor=8; a->edit->highlight1=14; a->edit->highlight2=8;
    uint64_t revision=ce_document_revision(a->doc);
    key(a,SDLK_F,SDL_KMOD_CTRL);
    assert(a->prompt_mode==PROMPT_FIND && !strcmp(a->prompt->text->text,"needle"));
    assert(a->prompt->highlight1==0 && a->prompt->highlight2==6);
    prompt(a,"no such words");
    assert(a->prompt_mode==PROMPT_FIND && !a->search_keyword);
    key(a,SDLK_ESCAPE,0);
    assert(a->edit->cursor==8 && a->edit->highlight1==14 && a->edit->highlight2==8);
    key(a,SDLK_F,SDL_KMOD_GUI); key(a,SDLK_RETURN,0);
    assert(a->edit->highlight1==15 && a->edit->highlight2==21);
    key(a,SDLK_G,SDL_KMOD_GUI); assert(a->edit->highlight1==8);
    key(a,SDLK_G,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); assert(a->edit->highlight1==15);
    key(a,SDLK_F3,0); assert(a->edit->highlight1==8);
    assert(ce_document_revision(a->doc)==revision);

    char *before=ce_document_export_json(a->doc); assert(before);
    char *saved=NULL; size_t length; assert(note_store_read(&a->store,"active.json",&saved,&length)==NOTE_OK);
    search_begin_all(a); prompt(a,"needle"); finish_search(a);
    assert(a->search_open && a->prompt_mode==PROMPT_NONE && a->search_count==2 && a->search_skipped==1);
    assert(strstr(a->search_hits[0].snippet,"Unsaved"));
    char *after=ce_document_export_json(a->doc); assert(after && !strcmp(before,after)); free(after);
    char *still_saved=NULL; size_t still_length;
    assert(note_store_read(&a->store,"active.json",&still_saved,&still_length)==NOTE_OK && !strcmp(saved,still_saved));
    note_store_free(saved); note_store_free(still_saved); free(before);
    search_open_hit(a,0); assert(!a->search_open && a->edit->highlight2>a->edit->highlight1);
    assert((size_t)(a->edit->highlight2-a->edit->highlight1)==strlen("needle"));
    search_begin_replace(a,false); prompt(a,"needle");
    assert(a->prompt_mode==PROMPT_REPLACE_VALUE); prompt(a,"found");
    assert(a->prompt_mode==PROMPT_NONE && !strcmp(ce_document_text(a->doc),"Unsaved found needle 中文"));
    action(a,ACT_UNDO); assert(!strcmp(ce_document_text(a->doc),"Unsaved needle needle 中文"));
    search_begin_replace(a,true); prompt(a,"needle"); prompt(a,"needle needle");
    assert(!strcmp(ce_document_text(a->doc),"Unsaved needle needle needle needle 中文"));
    action(a,ACT_UNDO); assert(!strcmp(ce_document_text(a->doc),"Unsaved needle needle 中文"));
    assert(search_collect(a,"needle")); finish_search(a); search_open_hit(a,1);
    assert(!a->search_open && !strcmp(a->active,"other.json"));
    assert(a->edit->highlight1==6 && a->edit->highlight2==12 && a->edit->has_focus);
    /* Empty queries stay in the prompt; cancellation never mutates text. */
    before=ce_document_export_json(a->doc);
    search_begin_replace(a,true); prompt(a,""); assert(a->prompt_mode==PROMPT_REPLACE_QUERY);
    close_prompt(a); after=ce_document_export_json(a->doc); assert(!strcmp(before,after)); free(before); free(after);
    /* A touch drag scrolls results without opening the row pressed initially;
     * a subsequent tap opens a result and highlights its current match. */
    for(unsigned i=0;i<20;i++) { char name[64]; SDL_snprintf(name,sizeof name,"result-%02u.txt",i); fixture(a,name,"needle result"); }
    assert(search_collect(a,"needle")); search_tick(a);
    assert(a->search_scan && a->search_scan->next>0 && a->search_scan->next<=8 && a->search_count==2);
    search_begin_all(a); prompt(a,"no match"); search_tick(a);
    assert(a->search_scan && !strcmp(a->search_scan->query,"no match"));
    key(a,SDLK_ESCAPE,0);
    assert(!a->search_scan && !a->search_open && a->search_count==2 && !strcmp(a->all_search_query,"needle"));
    assert(search_collect(a,"needle")); finish_search(a);
    assert(a->search_count==22); search_layout(a);
    key(a,SDLK_END,0);
    assert(a->search_selected==21 && a->search_scroll>0);
    key(a,SDLK_PAGEUP,0); assert(a->search_selected>0 && a->search_selected<21);
    key(a,SDLK_HOME,0); assert(a->search_selected==0 && a->search_scroll==0);
    key(a,SDLK_DOWN,0); key(a,SDLK_RETURN,0);
    assert(!a->search_open && !strcmp(a->active,"other.json") && a->edit->highlight1==6);
    assert(search_collect(a,"needle")); finish_search(a); search_layout(a);
    float x=a->search_area.x+40,y=a->search_area.y+300;
    finger(a,SDL_EVENT_FINGER_DOWN,x,y); finger(a,SDL_EVENT_FINGER_MOTION,x,y-120); finger(a,SDL_EVENT_FINGER_UP,x,y-120);
    assert(a->search_open && a->search_scroll>100 && !strcmp(a->active,"other.json"));
    y=a->search_rows.y+12;
    finger(a,SDL_EVENT_FINGER_DOWN,x,y); finger(a,SDL_EVENT_FINGER_UP,x,y);
    assert(!a->search_open && a->edit->highlight2>a->edit->highlight1 && a->edit->has_focus);
    check_picker(a);
    /* Quit before the idle deadline. The selection and the scrolled sidebar
     * must be usable immediately on the next startup. */
    open_note(a,"result-19.txt");
    a->edit->cursor=1; a->edit->highlight1=5; a->edit->highlight2=1;
    SDL_AppQuit(a,SDL_APP_SUCCESS); state=NULL;
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE); a=state;
    assert(!strcmp(a->active,"result-19.txt") && !ce_document_is_modified(a->doc));
    assert(a->edit->highlight1==5 && a->edit->highlight2==1 && a->edit->cursor==1);
    assert(a->sidebar_scroll>0 && !strcmp(a->previous_article,"旅途.md"));
    /* A newer sidecar belongs to the newer writer. Current articles and
     * in-session navigation remain available even when it cannot be updated. */
    const char future[]="{\"version\":19,\"custom\":true}";
    assert(note_store_upsert(&a->positions.sidecar,"positions.json",future,strlen(future))==NOTE_OK);
    SDL_AppQuit(a,SDL_APP_SUCCESS); state=NULL;
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE); a=state;
    assert(!a->positions.writable);
    open_note(a,"旅途.md"); open_note(a,"result-19.txt"); a->edit->cursor=7;
    open_note(a,"旅途.md"); open_note(a,"result-19.txt");
    assert(a->edit->cursor==7 && !ce_document_is_modified(a->doc));
    char *raw=NULL; size_t size;
    assert(note_store_read(&a->positions.sidecar,"positions.json",&raw,&size)==NOTE_OK && !strcmp(raw,future));
    note_store_free(raw);
    check_long_picker(a);
    check_history_controls(a);
    check_history_recovery(a);
    check_heading_picker(a);
    check_switch_view_failure(a);
    writing_search(a);
    SDL_AppQuit(a,SDL_APP_SUCCESS); SDL_free(notes); return 0;
}
