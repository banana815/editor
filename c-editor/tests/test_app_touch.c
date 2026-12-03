#define SDL_MAIN_HANDLED 1
#include <SDL3/SDL.h>
static Uint64 test_time=1000;
static Uint64 app_test_ticks(void) { return test_time; }
static int published_input_target;
static void app_test_web_input_update(int target,SDL_Window *window,const SDL_FRect *area) {
    (void)window;(void)area;published_input_target=target;
}
#define SDL_GetTicks app_test_ticks
#define platform_web_input_update app_test_web_input_update
#include "../src/app.c"
#undef platform_web_input_update
#undef SDL_GetTicks
#undef main
#include <assert.h>

static void captured_finger(App *a,SDL_EventType type,SDL_FingerID id,float x,float y,Uint64 captured) {
    int width,height; float wx,wy; SDL_GetWindowSize(a->window,&width,&height);
    assert(SDL_RenderCoordinatesToWindow(a->renderer,x,y,&wx,&wy));
    SDL_Event e; SDL_zero(e); e.type=type;e.tfinger.timestamp=captured*1000000;
    e.tfinger.windowID=SDL_GetWindowID(a->window);e.tfinger.touchID=1;e.tfinger.fingerID=id;
    e.tfinger.x=wx/width;e.tfinger.y=wy/height;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}
static void finger(App *a,SDL_EventType type,SDL_FingerID id,float x,float y,Uint64 elapsed) {
    test_time+=elapsed;
    captured_finger(a,type,id,x,y,test_time);
}

static void test_late_fingers(App *a,float x,float y) {
    /* Use the SDL clock override for delivery/frames and real finger event
     * timestamp fields for capture. No sleeping or platform timing assumptions. */
    uint64_t now=test_time+=1000;
    touch_tick(a); EditBox_SetFocus(a->edit,false);
    captured_finger(a,SDL_EVENT_FINGER_DOWN,1,x,y,now-20);
    captured_finger(a,SDL_EVENT_FINGER_UP,1,x,y,now-5);
    assert(a->edit->has_focus && a->touch_menu_visible && published_input_target==1);
    a->touch_menu_visible=false; EditBox_SetFocus(a->edit,false);
    now=test_time+=1000;
    captured_finger(a,SDL_EVENT_FINGER_DOWN,1,x,y,now);
    test_time+=70; touch_tick(a);
    captured_finger(a,SDL_EVENT_FINGER_UP,1,x,y,now+45);
    assert(a->edit->has_focus && a->touch_menu_visible && a->touch.phase==CE_TOUCH_IDLE);

    a->touch_menu_visible=false; EditBox_SetFocus(a->edit,false);
    now=test_time+=1000;
    captured_finger(a,SDL_EVENT_FINGER_DOWN,1,x,y,now-690);
    touch_tick(a); assert(a->touch.phase==CE_TOUCH_PENDING);
    captured_finger(a,SDL_EVENT_FINGER_UP,1,x,y,now-631);
    assert(a->edit->has_focus && a->touch_menu_visible);

    /* When an early swipe reaches SDL only after a timer preview, put the
     * user's cursor and reading position back before applying the displacement. */
    a->touch_menu_visible=false; EditBox_SetFocus(a->edit,false);
    a->edit->cursor=5; a->edit->highlight1=1; a->edit->highlight2=5;
    scroll_editor_to(a,100); float original=a->scroll;
    now=test_time+=1000;
    float edge=a->editor_area.y+10;
    captured_finger(a,SDL_EVENT_FINGER_DOWN,1,x,edge,now);
    test_time+=510; touch_tick(a); assert(a->touch.phase==CE_TOUCH_SELECTING);
    captured_finger(a,SDL_EVENT_FINGER_MOTION,1,x,edge-12,now+40);
    captured_finger(a,SDL_EVENT_FINGER_UP,1,x,edge-12,now+50);
    assert(a->touch.phase==CE_TOUCH_IDLE && !a->touch_menu_visible && !a->edit->has_focus);
    assert(a->edit->cursor==5 && a->edit->highlight1==1 && a->edit->highlight2==5);
    assert(SDL_fabsf(a->scroll-original-12)<.01f);
    a->scroll_manual=false; original=a->scroll; now=test_time+=1000;
    captured_finger(a,SDL_EVENT_FINGER_DOWN,1,x,edge,now);
    test_time+=510; touch_tick(a); assert(a->scroll_manual);
    captured_finger(a,SDL_EVENT_FINGER_UP,1,x+13,edge,now+35);
    assert(!a->scroll_manual && SDL_fabsf(a->scroll-original)<.01f);


    EditBox_SetFocus(a->edit,true);
    SDL_Event ime={0}; ime.type=SDL_EVENT_TEXT_EDITING; ime.edit.windowID=SDL_GetWindowID(a->window);
    ime.edit.text="拼写"; assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && a->edit->composition_snapshot);
    now=test_time+=1000;
    captured_finger(a,SDL_EVENT_FINGER_DOWN,1,x,y,now);
    test_time+=510; touch_tick(a); assert(a->touch.phase==CE_TOUCH_PENDING && a->edit->composition_snapshot);
    captured_finger(a,SDL_EVENT_FINGER_MOTION,1,x,y-15,now+30);
    captured_finger(a,SDL_EVENT_FINGER_UP,1,x,y-15,now+40);
    assert(a->edit->composition_snapshot && a->touch.phase==CE_TOUCH_IDLE);
    ime.edit.text=""; assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && !a->edit->composition_snapshot);
}

static void mouse(App *a,SDL_EventType type,SDL_MouseID which,float x,float y) {
    float wx,wy;assert(SDL_RenderCoordinatesToWindow(a->renderer,x,y,&wx,&wy));
    SDL_Event e; SDL_zero(e); e.type=type;
    if(type==SDL_EVENT_MOUSE_MOTION) { e.motion.windowID=SDL_GetWindowID(a->window);e.motion.which=which;e.motion.x=wx;e.motion.y=wy;e.motion.state=SDL_BUTTON_LMASK; }
    else { e.button.windowID=SDL_GetWindowID(a->window);e.button.which=which;e.button.button=SDL_BUTTON_LEFT;e.button.x=wx;e.button.y=wy; }
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}

static void test_tools_gestures(App *a) {
    assert(SDL_SetWindowSize(a->window,390,240));
    a->edit->highlight1=0; a->edit->highlight2=a->edit->cursor=4;
    EditBox_SetFocus(a->edit,true);
    layout(a); manual_editor_scroll(a,100); layout(a);
    float scroll=a->scroll;
    SDL_FRect manuscript=a->editor_area,button=a->tools_button;
    test_time+=1000; touch_tick(a);
    captured_finger(a,SDL_EVENT_FINGER_DOWN,1,button.x+5,button.y+5,test_time-25);
    captured_finger(a,SDL_EVENT_FINGER_UP,1,button.x+5,button.y+5,test_time-5);
    assert(a->tools && published_input_target==PLATFORM_WEB_INPUT_MENU && !a->edit->has_focus);
    assert(a->editor_area.y==manuscript.y && a->editor_area.h==manuscript.h && a->scroll==scroll);

    SDL_FRect group=tools_tab_box(a,1);
    finger(a,SDL_EVENT_FINGER_DOWN,1,group.x+5,group.y+5,20);
    finger(a,SDL_EVENT_FINGER_UP,1,group.x+5,group.y+5,20);
    assert(a->tools_group==1);
    float x=a->tools_list.x+20,y=a->tools_list.y+20;
    finger(a,SDL_EVENT_FINGER_DOWN,1,x,y,20);
    finger(a,SDL_EVENT_FINGER_MOTION,1,x,y-50,20);
    finger(a,SDL_EVENT_FINGER_UP,1,x,y-50,20);
    assert(a->tools && a->tools_scroll>0 && a->scroll==scroll);

    /* Releasing after the wheel has moved another command under the pointer
     * must not execute that command or the command originally pressed. */
    mouse(a,SDL_EVENT_MOUSE_BUTTON_DOWN,0,x,y);
    SDL_Event wheel; SDL_zero(wheel); wheel.type=SDL_EVENT_MOUSE_WHEEL; wheel.wheel.y=-1;
    wheel.wheel.windowID=SDL_GetWindowID(a->window);
    assert(SDL_RenderCoordinatesToWindow(a->renderer,x,y,&wheel.wheel.mouse_x,&wheel.wheel.mouse_y));
    assert(SDL_AppEvent(a,&wheel)==SDL_APP_CONTINUE);
    mouse(a,SDL_EVENT_MOUSE_BUTTON_UP,0,x,y);
    assert(a->tools && !a->tools_pointer);
    finger(a,SDL_EVENT_FINGER_DOWN,1,x,y,20);
    finger(a,SDL_EVENT_FINGER_DOWN,2,x+10,y,20);
    finger(a,SDL_EVENT_FINGER_UP,2,x+10,y,20);
    finger(a,SDL_EVENT_FINGER_UP,1,x,y,20);
    assert(a->tools && !a->tools_pointer && !ce_document_can_undo(a->doc));

    finger(a,SDL_EVENT_FINGER_DOWN,1,2,a->tools_panel.y+4,20);
    finger(a,SDL_EVENT_FINGER_UP,1,2,a->tools_panel.y+4,20);
    assert(!a->tools && a->edit->has_focus && published_input_target==1);
    assert(a->edit->highlight1==0 && a->edit->highlight2==4 && a->scroll==scroll);

    action(a,ACT_FOCUS);
    SDL_FRect canvas=a->editor_area,options=a->focus_options_button;
    scroll=a->scroll;
    finger(a,SDL_EVENT_FINGER_DOWN,1,options.x+5,options.y+5,20);
    finger(a,SDL_EVENT_FINGER_UP,1,options.x+5,options.y+5,20);
    assert(a->focus_options_open && published_input_target==PLATFORM_WEB_INPUT_MENU);
    SDL_FRect outline=focus_option_box(a,FOCUS_OUTLINE);
    finger(a,SDL_EVENT_FINGER_DOWN,1,outline.x+5,outline.y+5,20);
    finger(a,SDL_EVENT_FINGER_UP,1,outline.x+5,outline.y+5,20);
    assert(a->outline_keyboard && !a->focus_options_open && SDL_RectsEqualFloat(&a->editor_area,&canvas));
    assert(a->edit->highlight1==0 && a->edit->highlight2==4 && a->scroll==scroll);
    x=a->sidebar_area.w+8; y=a->sidebar_area.y+22;
    finger(a,SDL_EVENT_FINGER_DOWN,1,x,y,20);
    finger(a,SDL_EVENT_FINGER_UP,1,x,y,20);
    assert(a->focus && !a->outline_keyboard && !a->sidebar_area.w && published_input_target==1);
    assert(a->edit->highlight1==0 && a->edit->highlight2==4 && a->scroll==scroll);
}
int main(int argc,char **argv) {
    assert(argc>=3); void *state=NULL;
    char *args[]={"touch-test","--notes",argv[1],"--font",argv[2]};
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE);App *a=state;
    char contents[10000];size_t used=0;
    for(size_t i=0;i<80;i++) { int n=snprintf(contents+used,sizeof contents-used,"Line %zu 中文🙂 selectable text\n",i);assert(n>0 && (size_t)n<sizeof contents-used);used+=(size_t)n; }
    char error[256];assert(ce_document_import(a->doc,contents,CE_FORMAT_TEXT,error,sizeof error));
    free(a->active);a->active=copy_string("touch.json");assert(a->active);sync_view(a);layout(a);
    EditBox_SetFocus(a->edit,false);a->edit->cursor=5;a->scroll=100;layout(a);
    char *before=ce_document_export_json(a->doc);assert(before);
    float x=a->editor_area.x+60,y=a->editor_area.y+130;
    finger(a,SDL_EVENT_FINGER_DOWN,1,x,y,10);
    assert(a->touch.phase==CE_TOUCH_PENDING && a->edit->cursor==5 && !a->edit->has_focus);
    finger(a,SDL_EVENT_FINGER_MOTION,1,x,y-50,20);assert(SDL_fabsf(a->scroll-150.0f)<0.001f);
    finger(a,SDL_EVENT_FINGER_UP,1,x,y-50,20);
    assert(a->edit->cursor==5 && a->edit->highlight2<0 && !a->edit->has_focus && !a->touch_menu_visible);
    assert(!ce_document_can_undo(a->doc) && !ce_document_is_modified(a->doc));
    mouse(a,SDL_EVENT_MOUSE_BUTTON_DOWN,SDL_TOUCH_MOUSEID,x,y);
    mouse(a,SDL_EVENT_MOUSE_MOTION,SDL_TOUCH_MOUSEID,x+80,y+40);
    mouse(a,SDL_EVENT_MOUSE_BUTTON_UP,SDL_TOUCH_MOUSEID,x+80,y+40);
    assert(a->edit->cursor==5 && a->edit->highlight2<0 && SDL_fabsf(a->scroll-150.0f)<0.001f);
    finger(a,SDL_EVENT_FINGER_DOWN,1,x,y,20);finger(a,SDL_EVENT_FINGER_UP,1,x,y,60);
    assert(a->edit->has_focus && a->touch_menu_visible && !a->edit->highlighting);
    assert(published_input_target==1); /* Published before the tap handler returns. */
    EditBox_SetFocus(a->edit,false);a->touch_menu_visible=false;a->scroll=0;layout(a);
    finger(a,SDL_EVENT_FINGER_DOWN,1,x,y,20);test_time+=500;touch_tick(a);
    assert(a->touch.phase==CE_TOUCH_SELECTING && a->edit->highlight2>a->edit->highlight1 && !a->edit->has_focus);
    int start=a->edit->highlight1;
    finger(a,SDL_EVENT_FINGER_MOTION,1,x+120,y+40,20);
    assert(a->edit->highlight1==start && a->edit->highlight2>start);
    finger(a,SDL_EVENT_FINGER_UP,1,x+120,y+40,20);assert(a->touch_menu_visible && !a->edit->has_focus);
    layout(a);SDL_FRect long_select=a->touch_menu_buttons[CE_EDITOR_SELECT_ALL];
    finger(a,SDL_EVENT_FINGER_DOWN,1,long_select.x+5,long_select.y+5,20);
    finger(a,SDL_EVENT_FINGER_UP,1,long_select.x+5,long_select.y+5,20);
    assert(!a->edit->has_focus && a->edit->highlight1==0 && (size_t)a->edit->highlight2==ce_document_length(a->doc));
    SDL_FRect copy=a->touch_menu_buttons[CE_EDITOR_COPY];
    finger(a,SDL_EVENT_FINGER_DOWN,1,copy.x+5,copy.y+5,20);
    finger(a,SDL_EVENT_FINGER_UP,1,copy.x+5,copy.y+5,20);
    assert(!a->edit->has_focus && SDL_HasClipboardData(CE_DOCUMENT_SLICE_MIME));
    int previous=a->edit->cursor;
    finger(a,SDL_EVENT_FINGER_DOWN,1,x,y,20);finger(a,SDL_EVENT_FINGER_DOWN,2,x+30,y,20);
    assert(a->touch.phase==CE_TOUCH_BLOCKED);
    finger(a,SDL_EVENT_FINGER_UP,1,x,y,20);finger(a,SDL_EVENT_FINGER_UP,2,x+30,y,20);
    assert(a->touch.phase==CE_TOUCH_IDLE && a->edit->cursor==previous && !a->edit->has_focus);
    finger(a,SDL_EVENT_FINGER_DOWN,1,x,y,20);finger(a,SDL_EVENT_FINGER_CANCELED,1,x,y,20);
    assert(a->edit->cursor==previous && !a->edit->has_focus);
    mouse(a,SDL_EVENT_MOUSE_BUTTON_DOWN,SDL_PEN_MOUSEID,x,y);
    mouse(a,SDL_EVENT_MOUSE_MOTION,SDL_PEN_MOUSEID,x+100,y+40);
    mouse(a,SDL_EVENT_MOUSE_BUTTON_UP,SDL_PEN_MOUSEID,x+100,y+40);
    assert(a->edit->has_focus && a->edit->highlight2>=0 && !a->edit->highlighting);
    a->touch_menu_visible=true;layout(a);SDL_FRect select=a->touch_menu_buttons[CE_EDITOR_SELECT_ALL];
    previous=a->edit->cursor; int selection_start=a->edit->highlight1,selection_end=a->edit->highlight2;
    finger(a,SDL_EVENT_FINGER_DOWN,1,select.x+5,select.y+5,20);
    finger(a,SDL_EVENT_FINGER_MOTION,1,select.x+5,select.y-40,20);
    finger(a,SDL_EVENT_FINGER_UP,1,select.x+5,select.y+5,20);
    assert(a->edit->cursor==previous && a->edit->highlight1==selection_start && a->edit->highlight2==selection_end);
    finger(a,SDL_EVENT_FINGER_DOWN,1,select.x+5,select.y+5,20);
    finger(a,SDL_EVENT_FINGER_UP,1,select.x+5,select.y+5,20);
    assert(a->edit->highlight1==0 && (size_t)a->edit->highlight2==ce_document_length(a->doc));
    /* A visible menu belongs to its original note revision, even after the
     * finger has lifted. A keyboard-driven view change must cancel it too. */
    assert(a->touch_menu_visible && !a->touch.contact_count);
    ++a->citation_revision;touch_tick(a);assert(!a->touch_menu_visible);
    a->touch_menu_visible=true;a->touch_revision=a->citation_revision;
    a->prompt_mode=PROMPT_NEW;touch_tick(a);assert(!a->touch_menu_visible);a->prompt_mode=PROMPT_NONE;
    char *after=ce_document_export_json(a->doc);assert(after && !strcmp(before,after));free(before);free(after);
    test_late_fingers(a,x,y);
    test_tools_gestures(a);
    SDL_AppQuit(a,SDL_APP_SUCCESS);
    puts("app touch: scroll without selection/focus, tap, long press, cancel/multiple fingers, synthetic mouse suppression and pen passed");
    return 0;
}
