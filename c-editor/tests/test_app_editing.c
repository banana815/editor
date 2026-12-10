#define SDL_MAIN_HANDLED 1
#include "document.h"
#include "rich_layout.h"
static unsigned range_mark_reads;
static unsigned rich_hit_reads;
static size_t counted_rich_hit(const CeRichLayout *layout,float x,float y) {
    ++rich_hit_reads;
    return ce_rich_layout_hit_test(layout,x,y);
}
static bool counted_range_marks(const CeDocument *doc,size_t start,size_t end,
                                const char *color,unsigned *any,unsigned *uniform) {
    ++range_mark_reads;
    return ce_document_range_marks(doc,start,end,color,any,uniform);
}
#define ce_document_range_marks counted_range_marks
#define ce_rich_layout_hit_test counted_rich_hit
#include "../src/app.c"
#undef ce_rich_layout_hit_test
#undef ce_document_range_marks
#undef main
#include <assert.h>
#ifdef _MSC_VER
#include <crtdbg.h>
#endif

static void reset_editing(App *a,const char *text,CeFormat format) {
    char error[256]; assert(ce_document_import(a->doc,text,format,error,sizeof error));
    citation_refresh(a); sync_view(a); editing_break(a); a->typing_mask=0;
    a->edit->cursor=0; EditBox_SetFocus(a->edit,true); layout(a);
}
static void input_editing(App *a,const char *text) {
    SDL_Event event; SDL_zero(event); event.type=SDL_EVENT_TEXT_INPUT; event.text.text=text;
    assert(SDL_AppEvent(a,&event)==SDL_APP_CONTINUE);
}
static void key_editing(App *a,SDL_Keycode key,SDL_Keymod mod) {
    SDL_Event event; SDL_zero(event); event.type=SDL_EVENT_KEY_DOWN; event.key.key=key; event.key.mod=mod;
    assert(SDL_AppEvent(a,&event)==SDL_APP_CONTINUE);
}
static void text_is(App *a,const char *text) { assert(!strcmp(ce_document_text(a->doc),text)); }
static void tools_select(App *a,int anchor,int focus) {
    a->edit->cursor=focus;
    a->edit->highlight1=anchor==focus?-1:anchor;
    a->edit->highlight2=anchor==focus?-1:focus;
}
static void test_tool_selection_state(App *a) {
    reset_editing(a,"<p><strong>ab</strong>cd</p>",CE_FORMAT_HTML);
    tools_select(a,4,0);
    unsigned reads=range_mark_reads;
    for(unsigned redraw=0;redraw<100;++redraw) {
        assert(tool_state(a,ACT_BOLD)==TOOL_MIXED && tool_state(a,ACT_ITALIC)==TOOL_OFF);
        assert(tool_state(a,ACT_PARAGRAPH)==TOOL_ON && tool_state(a,ACT_LEFT)==TOOL_ON);
    }
    assert(range_mark_reads==reads+1);
    assert(tool_state(a,ACT_UNDO)==TOOL_DISABLED && tool_state(a,ACT_REDO)==TOOL_DISABLED);
    action(a,ACT_BOLD);
    assert(tool_state(a,ACT_BOLD)==TOOL_ON && (ce_document_style_at(a->doc,3).marks&CE_MARK_BOLD));
    action(a,ACT_BOLD);
    assert(tool_state(a,ACT_BOLD)==TOOL_OFF && !(ce_document_style_at(a->doc,0).marks&CE_MARK_BOLD));
    action(a,ACT_UNDO);
    assert(tool_state(a,ACT_BOLD)==TOOL_ON && tool_state(a,ACT_REDO)==TOOL_OFF);

    reset_editing(a,"<p>a<br><strong>B</strong>c</p>",CE_FORMAT_HTML);
    tools_select(a,1,2); /* Hard break alone cannot receive an inline mark. */
    assert(tool_state(a,ACT_BOLD)==TOOL_DISABLED);
    tools_select(a,2,2);
    assert(tool_state(a,ACT_BOLD)==TOOL_ON); /* Immediately after the break, insertion inherits B. */
    action(a,ACT_BOLD);
    assert(tool_state(a,ACT_BOLD)==TOOL_OFF);
    input_editing(a,"x");
    assert(!(ce_document_style_at(a->doc,2).marks&CE_MARK_BOLD));
    tools_select(a,4,4); /* At the boundary between B and c, insertion inherits B on the left. */
    assert(tool_state(a,ACT_BOLD)==TOOL_ON);

    reset_editing(a,"ab",CE_FORMAT_TEXT);
    assert(ce_document_style(a->doc,0,1,CE_MARK_COLOR,"#C74343",true));
    assert(ce_document_style(a->doc,1,2,CE_MARK_COLOR,"#654321",true));
    tools_select(a,2,2);
    assert(tool_state(a,ACT_RED)==TOOL_OFF);
    action(a,ACT_RED);
    assert(tool_state(a,ACT_RED)==TOOL_ON);
    assert(!strcmp(ce_document_style_at(a->doc,1).color,"#654321")); /* Pending typing does not recolor the text. */
    tools_select(a,1,2);
    assert(tool_state(a,ACT_RED)==TOOL_OFF);
    tools_select(a,0,2);
    assert(tool_state(a,ACT_RED)==TOOL_MIXED);
    action(a,ACT_RED);
    assert(tool_state(a,ACT_RED)==TOOL_ON && !strcmp(ce_document_style_at(a->doc,1).color,"#c74343"));
    action(a,ACT_RED);
    assert(tool_state(a,ACT_RED)==TOOL_OFF);

    reset_editing(a,"{\"type\":\"doc\",\"content\":["
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"A\"}]},"
        "{\"type\":\"heading\",\"attrs\":{\"level\":2,\"textAlign\":\"center\"},\"content\":[{\"type\":\"text\",\"text\":\"B\"}]},"
        "{\"type\":\"bulletList\",\"content\":[{\"type\":\"listItem\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"C\"}]}]}]},"
        "{\"type\":\"image\",\"attrs\":{\"alt\":\"figure\"}}]}",CE_FORMAT_JSON);
    tools_select(a,0,2); /* The second block's start is excluded from a nonempty selection. */
    assert(tool_state(a,ACT_LEFT)==TOOL_ON && tool_state(a,ACT_PARAGRAPH)==TOOL_ON);
    assert(tool_state(a,ACT_INDENT)==TOOL_DISABLED && tool_state(a,ACT_IMAGE)==TOOL_DISABLED);
    tools_select(a,5,0);
    assert(tool_state(a,ACT_LEFT)==TOOL_MIXED && tool_state(a,ACT_CENTER)==TOOL_MIXED);
    assert(tool_state(a,ACT_HEADING)==TOOL_MIXED && tool_state(a,ACT_BULLETS)==TOOL_MIXED);
    assert(tool_state(a,ACT_OUTDENT)==TOOL_OFF && tool_state(a,ACT_NUMBERS)==TOOL_OFF);
    assert(tool_state(a,ACT_MOVE_UP)==TOOL_DISABLED && tool_state(a,ACT_MOVE_DOWN)==TOOL_OFF);
    tools_select(a,2,2);
    assert(tool_state(a,ACT_HEADING)==TOOL_ON && tool_state(a,ACT_CENTER)==TOOL_ON);
    tools_select(a,4,4);
    assert(tool_state(a,ACT_BULLETS)==TOOL_ON);
    action(a,ACT_BULLETS);
    assert(tool_state(a,ACT_PARAGRAPH)==TOOL_ON && tool_state(a,ACT_BULLETS)==TOOL_OFF);
    tools_select(a,6,6);
    assert(tool_state(a,ACT_IMAGE_ALT)==TOOL_OFF && tool_state(a,ACT_LEFT)==TOOL_DISABLED);
    assert(tool_state(a,ACT_MOVE_DOWN)==TOOL_DISABLED && tool_state(a,ACT_PARAGRAPH)==TOOL_DISABLED);
    tools_select(a,6,(int)ce_document_length(a->doc));
    assert(tool_state(a,ACT_BOLD)==TOOL_DISABLED);
    char *active=a->active; a->active=NULL;
    assert(tool_state(a,ACT_UNDO)==TOOL_DISABLED && tool_state(a,ACT_SAVE)==TOOL_DISABLED);
    assert(tool_state(a,ACT_NEW)==TOOL_OFF && tool_state(a,ACT_PICKER)==TOOL_OFF);
    a->active=active;
}
static void test_outline_context(App *a) {
    char html[4096]="<p>Before the first heading.</p>";
    size_t used=strlen(html);
    for(int i=0;i<20;i++) {
        int n=snprintf(html+used,sizeof html-used,
            "<h1>Section %d</h1><p>Context paragraph.</p><h2>Child %d</h2><p>Child paragraph.</p>",i,i);
        assert(n>0 && (size_t)n<sizeof html-used); used+=(size_t)n;
    }
    assert(SDL_SetWindowSize(a->window,1024,460));
    a->outline=a->sidebar=a->sidebar_manual=true;
    a->scroll_manual=a->outline_keyboard=a->focus=false;
    reset_editing(a,html,CE_FORMAT_HTML);
    tools_select(a,0,0);
    assert(outline_refresh(a) && a->outline_view.count==40);
    assert(outline_follow_context(a,true)==SIZE_MAX);
    OutlineView *v=&a->outline_view;
    int end=(int)v->index.entries[39].end;
    tools_select(a,end-1,end);
    float manuscript=a->scroll;
    assert(outline_follow_context(a,true)==39);
    assert(40*OUTLINE_ROW_HEIGHT<=a->sidebar_scroll+a->sidebar_area.h-SIDEBAR_LIST_TOP+1);
    assert(a->scroll==manuscript && a->edit->cursor==end && a->edit->highlight1==end-1);

    a->sidebar_scroll=0;
    for(int i=0;i<20;i++) assert(outline_follow_context(a,false)==39);
    tools_select(a,end-1,end-1); /* Still in the same heading. */
    assert(outline_follow_context(a,false)==39 && a->sidebar_scroll==0);
    ce_document_mark_saved(a->doc); /* Same article index rebuilt at a new revision. */
    assert(outline_follow_context(a,false)==39 && a->sidebar_scroll==0);

    SDL_FRect line;
    assert(rich_prepare(a,a->edit));
    assert(ce_rich_layout_caret(a->rich,v->index.entries[13].start,&line));
    manual_editor_scroll(a,line.y+1-a->scroll);
    assert(a->scroll_manual);
    assert(outline_follow_context(a,false)==13);
    unsigned hits=rich_hit_reads;
    a->sidebar_scroll=0;
    for(int i=0;i<20;i++) assert(outline_follow_context(a,false)==13);
    assert(rich_hit_reads==hits && a->sidebar_scroll==0 && a->edit->cursor==end-1);

    v->folded[12]=true; outline_visible(a);
    size_t row=outline_follow_context(a,false);
    assert(row!=SIZE_MAX && v->visible[row]==12);
    assert(a->sidebar_scroll>0 && rich_hit_reads==hits);
    a->sidebar_scroll=0; v->folded[2]=true; outline_visible(a);
    row=outline_follow_context(a,false);
    assert(v->visible[row]==12 && a->sidebar_scroll==0); /* Folding above does not steal the list. */

    a->scroll_manual=false;
    a->outline_keyboard=true;
    assert(outline_follow_context(a,false)!=SIZE_MAX && a->sidebar_scroll==0);
    a->outline_keyboard=false;
    char *original=a->active; a->active=copy_string("other-outline.json"); assert(a->active);
    assert(outline_follow_context(a,false)==39 && a->sidebar_scroll>0);
    free(a->active); a->active=original;
}
static void test_groups(App *a) {
    reset_editing(a,"港口\n交稿\nNext draft",CE_FORMAT_TEXT);
    int end=(int)strlen("港口\n交稿");
    a->edit->cursor=end;
    input_editing(a,"校"); input_editing(a,"🙂");
    action(a,ACT_UNDO); assert(a->edit->cursor==end);
    action(a,ACT_REDO); assert(a->edit->cursor==end+(int)strlen("校🙂"));
    action(a,ACT_UNDO); key_editing(a,SDLK_END,0); input_editing(a,"定");
    text_is(a,"港口\n交稿定\nNext draft");
    reset_editing(a,"",CE_FORMAT_TEXT);
    input_editing(a,"a"); input_editing(a,"中"); input_editing(a,"🙂");
    text_is(a,"a中🙂"); action(a,ACT_UNDO); text_is(a,""); assert(!ce_document_can_undo(a->doc));
    action(a,ACT_REDO); text_is(a,"a中🙂");
    reset_editing(a,"",CE_FORMAT_TEXT); input_editing(a,"a"); a->undo_typed_at-=501;
    input_editing(a,"b"); action(a,ACT_UNDO); text_is(a,"a");
    reset_editing(a,"",CE_FORMAT_TEXT); input_editing(a,"a");
    key_editing(a,SDLK_LEFT,0); key_editing(a,SDLK_RIGHT,0); input_editing(a,"b");
    action(a,ACT_UNDO); text_is(a,"a");
    reset_editing(a,"",CE_FORMAT_TEXT); input_editing(a,"a"); action(a,ACT_BOLD);
    input_editing(a,"b"); input_editing(a,"c"); action(a,ACT_UNDO); text_is(a,"a");
    reset_editing(a,"",CE_FORMAT_TEXT); input_editing(a,"a");
    PlatformWebClipboardData paste={"PASTE",NULL,NULL}; assert(browser_clipboard_paste(&paste,a));
    input_editing(a,"b"); input_editing(a,"c"); action(a,ACT_UNDO); text_is(a,"aPASTE");
    action(a,ACT_UNDO); text_is(a,"a"); action(a,ACT_UNDO); text_is(a,"");
    reset_editing(a,"",CE_FORMAT_TEXT); input_editing(a,"a");
    SDL_Event ime; SDL_zero(ime); ime.type=SDL_EVENT_TEXT_EDITING; ime.edit.text="拼音"; ime.edit.length=2;
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE); input_editing(a,"中"); input_editing(a,"b");
    action(a,ACT_UNDO); text_is(a,"a中"); action(a,ACT_UNDO); text_is(a,"a");
    reset_editing(a,"",CE_FORMAT_TEXT); input_editing(a,"a"); assert(save_document(a));
    input_editing(a,"b"); input_editing(a,"c"); action(a,ACT_UNDO); text_is(a,"a");
    assert(!ce_document_is_modified(a->doc));
    reset_editing(a,"",CE_FORMAT_TEXT); input_editing(a,"a");
    a->edit->highlight1=0; a->edit->highlight2=1; input_editing(a,"b"); input_editing(a,"c");
    action(a,ACT_UNDO); text_is(a,"b"); action(a,ACT_UNDO); text_is(a,"a");
}
static void test_preedit_geometry(App *a) {
    reset_editing(a,"稿",CE_FORMAT_TEXT);
    SDL_Event ime; SDL_zero(ime); ime.type=SDL_EVENT_TEXT_EDITING; ime.edit.text="ii";
    SDL_FRect narrow,wide,restored;
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && EditBox_CaretRect(a->edit,2,&narrow));
    ime.edit.text="WW";
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && EditBox_CaretRect(a->edit,2,&wide));
    assert(wide.x>narrow.x);
    text_is(a,"稿");
    size_t generation=ce_rich_layout_generation(a->rich);
    assert(rich_prepare(a,a->edit) && ce_rich_layout_generation(a->rich)==generation);
    ime.edit.text="";
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && EditBox_CaretRect(a->edit,0,&restored));
    assert(ce_rich_layout_generation(a->rich)>generation && restored.x==0);
    assert(!ce_rich_layout_caret(a->rich,4,&restored));
    text_is(a,"稿");
}
static void test_typing_styles(App *a) {
    reset_editing(a,"<p><u>左右</u></p>",CE_FORMAT_HTML);
    tools_select(a,3,3);
    action(a,ACT_BOLD); action(a,ACT_RED);
    SDL_Event ime; SDL_zero(ime); ime.type=SDL_EVENT_TEXT_EDITING; ime.edit.text="WWW";
    SDL_FRect preview,committed;
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && a->edit->composition_snapshot);
    assert(EditBox_CaretRect(a->edit,6,&preview));
    text_is(a,"左右"); assert(!ce_document_is_modified(a->doc));
    input_editing(a,"WWW");
    assert(EditBox_CaretRect(a->edit,6,&committed));
    assert(SDL_fabsf(committed.x-preview.x)<.01f);
    input_editing(a,"中"); input_editing(a,"🙂");
    text_is(a,"左WWW中🙂右");
    assert(ce_document_span_count(a->doc)==3);
    CeStyle style=ce_document_style_at(a->doc,6);
    assert(style.marks==(CE_MARK_BOLD|CE_MARK_COLOR|CE_MARK_UNDERLINE) && !strcmp(style.color,"#c74343"));
    assert(ce_document_style_at(a->doc,0).marks==CE_MARK_UNDERLINE);
    assert(ce_document_style_at(a->doc,strlen("左WWW中🙂")).marks==CE_MARK_UNDERLINE);
    action(a,ACT_BOLD); action(a,ACT_RED);
    input_editing(a,"河"); input_editing(a,"岸");
    assert(ce_document_span_count(a->doc)==4);
    assert(ce_document_style_at(a->doc,strlen("左WWW中🙂")).marks==CE_MARK_UNDERLINE);
    char *after=ce_document_export_json(a->doc);
    assert(after); action(a,ACT_UNDO); text_is(a,"左WWW中🙂右");
    assert(ce_document_span_count(a->doc)==3);
    action(a,ACT_REDO); char *redo=ce_document_export_json(a->doc);
    assert(redo && !strcmp(redo,after)); free(redo); free(after);

    reset_editing(a,"尾",CE_FORMAT_TEXT);
    action(a,ACT_ITALIC); input_editing(a,"起\n承");
    text_is(a,"起\n承尾");
    assert(ce_document_style_at(a->doc,0).marks==CE_MARK_ITALIC);
    assert(ce_document_style_at(a->doc,4).marks==CE_MARK_ITALIC);
    assert(!ce_document_style_at(a->doc,7).marks);
}
static void test_horizontal_selection(App *a) {
    const char *body="晨起听潮声。";
    for(int reverse=0;reverse<2;reverse++) for(int right=0;right<2;right++) {
        reset_editing(a,body,CE_FORMAT_TEXT);
        for(int i=0;i<(reverse?4:1);i++) key_editing(a,SDLK_RIGHT,0);
        for(int i=0;i<3;i++) key_editing(a,reverse?SDLK_LEFT:SDLK_RIGHT,SDL_KMOD_SHIFT);
        assert(a->edit->highlight1==(reverse?12:3) && a->edit->highlight2==(reverse?3:12));
        key_editing(a,right?SDLK_RIGHT:SDLK_LEFT,0);
        assert(a->edit->cursor==(right?12:3) && a->edit->highlight1==-1 && a->edit->highlight2==-1);
        input_editing(a,"校"); text_is(a,right?"晨起听潮校声。":"晨校起听潮声。");
    }
    reset_editing(a,body,CE_FORMAT_TEXT); tools_select(a,3,12);
    key_editing(a,SDLK_LEFT,SDL_KMOD_CTRL); assert(a->edit->cursor==0);
    tools_select(a,3,12);
    SDL_Event ime; SDL_zero(ime); ime.type=SDL_EVENT_TEXT_EDITING; ime.edit.text="待选";
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && a->edit->composition_snapshot);
    key_editing(a,SDLK_LEFT,0); assert(a->edit->composition_snapshot);
    key_editing(a,SDLK_ESCAPE,0);
    assert(a->edit->cursor==12 && a->edit->highlight1==3 && a->edit->highlight2==12);

    char wide[4096]=""; for(int i=0;i<100;i++) SDL_strlcat(wide,"沿河写作",sizeof wide);
    reset_editing(a,wide,CE_FORMAT_TEXT); assert(rich_prepare(a,a->edit));
    size_t wrap=0; SDL_FRect leading,trailing;
    do {
        size_t next=ce_rich_layout_step(a->rich,wrap,1); assert(next>wrap); wrap=next;
        assert(ce_rich_layout_caret(a->rich,wrap,&leading) && ce_rich_layout_caret_affinity(a->rich,wrap,true,&trailing));
    } while(leading.y==trailing.y);
    tools_select(a,(int)wrap,(int)wrap-3); key_editing(a,SDLK_RIGHT,0);
    assert(a->edit->cursor==(int)wrap && a->edit->cursor_trailing);
    tools_select(a,(int)wrap+3,(int)wrap); key_editing(a,SDLK_LEFT,0);
    assert(a->edit->cursor==(int)wrap && a->edit->cursor_trailing);
    tools_select(a,(int)wrap,(int)wrap+3); key_editing(a,SDLK_LEFT,0);
    assert(a->edit->cursor==(int)wrap && !a->edit->cursor_trailing);

    reset_editing(a,"שלום",CE_FORMAT_TEXT); assert(!rich_prepare(a,a->edit));
    assert(TTF_SetTextDirection(a->edit->text,TTF_DIRECTION_RTL));
    tools_select(a,2,6); key_editing(a,SDLK_LEFT,0); assert(a->edit->cursor==6);
    tools_select(a,6,2); key_editing(a,SDLK_RIGHT,0); assert(a->edit->cursor==2);
    assert(TTF_SetTextDirection(a->edit->text,TTF_DIRECTION_LTR));
}
static void test_vertical_navigation(App *a) {
    reset_editing(a,"<h2>题目</h2><p>bbbb</p><p>cccc</p>",CE_FORMAT_HTML);
    key_editing(a,SDLK_DOWN,0); assert(a->edit->cursor==7);
    key_editing(a,SDLK_END,0); assert(a->edit->cursor==11);
    key_editing(a,SDLK_DOWN,0); assert(a->edit->cursor==16);
    key_editing(a,SDLK_HOME,SDL_KMOD_SHIFT);
    assert(a->edit->highlight1==16 && a->edit->highlight2==12);
    input_editing(a,"tail"); text_is(a,"题目\nbbbb\ntail");
    key_editing(a,SDLK_HOME,0); key_editing(a,SDLK_UP,0); assert(a->edit->cursor==7);
    key_editing(a,SDLK_UP,0); assert(a->edit->cursor==0);
}
static void assert_line_position(App *a,int offset,float fraction) {
    SDL_FRect caret; assert(EditBox_CaretRect(a->edit,offset,&caret));
    float top=a->edit->rect.y+caret.y;
    assert(SDL_fabsf(top-(a->editor_area.y+(a->editor_area.h-caret.h)*fraction))<.01f);
}
static void assert_centered(App *a,int offset) {
    assert_line_position(a,offset,.5f);
}
static void wheel_editing(App *a,float amount) {
    SDL_Event e; SDL_zero(e); e.type=SDL_EVENT_MOUSE_WHEEL;
    e.wheel.y=amount; e.wheel.mouse_x=a->editor_area.x+12; e.wheel.mouse_y=a->editor_area.y+12;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}
static void finger_editing(App *a,SDL_EventType type,float y,Uint64 milliseconds) {
    float x_window,y_window; int width,height;
    assert(SDL_RenderCoordinatesToWindow(a->renderer,a->editor_area.x+30,y,&x_window,&y_window));
    assert(SDL_GetWindowSize(a->window,&width,&height));
    SDL_Event e; SDL_zero(e); e.type=type; e.tfinger.windowID=SDL_GetWindowID(a->window);
    e.tfinger.touchID=1; e.tfinger.fingerID=1; e.tfinger.timestamp=milliseconds*1000000;
    e.tfinger.x=x_window/width; e.tfinger.y=y_window/height;
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
}
static void test_typewriter(App *a) {
    char text[4096]="";
    for(int i=0;i<80;++i) SDL_strlcat(text,"A paragraph for a long document.\n",sizeof text);
    reset_editing(a,text,CE_FORMAT_TEXT);
    int width,height; SDL_GetWindowSize(a->window,&width,&height);
    EditBox_SetFocus(a->edit,false);
    action(a,ACT_TYPEWRITER);
    assert(a->typewriter && a->scroll<0);
    assert_centered(a,0);
    action(a,ACT_LINE_UPPER);
    assert_line_position(a,0,1.0f/3);
    wheel_editing(a,10000); assert_line_position(a,0,1.0f/3);
    assert(tool_state(a,ACT_LINE_UPPER)==TOOL_ON && tool_state(a,ACT_LINE_MIDDLE)==TOOL_OFF);
    action(a,ACT_LINE_MIDDLE); assert_centered(a,0);

    SDL_Event click; SDL_zero(click); click.type=SDL_EVENT_MOUSE_BUTTON_DOWN; click.button.button=SDL_BUTTON_LEFT;
    click.button.down=true; click.button.clicks=1;
    click.button.x=a->editor_area.x+20; click.button.y=a->editor_area.y+4;
    assert(SDL_AppEvent(a,&click)==SDL_APP_CONTINUE && a->edit->has_focus && !a->edit->cursor);
    click.type=SDL_EVENT_MOUSE_BUTTON_UP; click.button.down=false; assert(SDL_AppEvent(a,&click)==SDL_APP_CONTINUE);
    key_editing(a,SDLK_END,SDL_KMOD_CTRL);
    assert((size_t)a->edit->cursor==ce_document_length(a->doc)); assert_centered(a,a->edit->cursor);
    float bottom=a->scroll,y=a->editor_area.y+a->editor_area.h*.5f;
    Uint64 now=SDL_GetTicks();
    finger_editing(a,SDL_EVENT_FINGER_DOWN,y,now);
    finger_editing(a,SDL_EVENT_FINGER_MOTION,y+32,now+20);
    finger_editing(a,SDL_EVENT_FINGER_UP,y+32,now+40);
    assert(SDL_fabsf(a->scroll-(bottom-32))<.01f && (size_t)a->edit->cursor==ce_document_length(a->doc));
    wheel_editing(a,-1); assert_centered(a,a->edit->cursor);
    wheel_editing(a,1); assert(a->scroll==bottom-48);
    float browsing=a->scroll;
    a->edit->last_cursor_change=0; assert(SDL_AppIterate(a)==SDL_APP_CONTINUE);
    draw(a); key_editing(a,SDLK_LSHIFT,SDL_KMOD_SHIFT); key_editing(a,SDLK_S,SDL_KMOD_CTRL);
    assert(a->scroll==browsing);
    assert(SDL_SetWindowSize(a->window,width-80,height-100)); layout(a);
    assert(a->scroll==browsing);
    key_editing(a,SDLK_END,SDL_KMOD_CTRL); assert_centered(a,a->edit->cursor);
    assert(SDL_SetWindowSize(a->window,width,height)); layout(a); assert_centered(a,a->edit->cursor);
    wheel_editing(a,10000); assert_centered(a,0);
    wheel_editing(a,-10000); assert_centered(a,a->edit->cursor);

    wheel_editing(a,4); input_editing(a,"尾"); assert_centered(a,a->edit->cursor);
    key_editing(a,SDLK_HOME,SDL_KMOD_CTRL); assert_centered(a,0);
    action(a,ACT_LINE_LOWER);
    assert_line_position(a,0,2.0f/3);
    a->edit->cursor=6; a->edit->highlight1=0; a->edit->highlight2=6;
    char candidate[4096]="";
    for(int i=0;i<90;++i) SDL_strlcat(candidate,"中文候选",sizeof candidate);
    SDL_Event ime; SDL_zero(ime); ime.type=SDL_EVENT_TEXT_EDITING; ime.edit.text=candidate;
    size_t length=ce_document_length(a->doc);
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && a->edit->composition_length>0);
    assert_line_position(a,a->edit->composition_start+a->edit->composition_cursor,2.0f/3);
    assert(ce_document_length(a->doc)==length);
    key_editing(a,SDLK_ESCAPE,0);
    assert(!a->edit->composition_length && a->edit->cursor==6 && a->edit->highlight1==0 && a->edit->highlight2==6);
    assert_line_position(a,a->edit->cursor,2.0f/3);

    wheel_editing(a,-2); action(a,ACT_TYPEWRITER); assert(!a->typewriter && a->scroll==0);
    key_editing(a,SDLK_END,SDL_KMOD_CTRL);
    float normal_bottom=ce_rich_layout_height(a->rich)-a->editor_area.h+24;
    assert(a->scroll>=0 && a->scroll<=normal_bottom);
    action(a,ACT_TYPEWRITER); assert_line_position(a,a->edit->cursor,2.0f/3);
    wheel_editing(a,-10000); assert_line_position(a,a->edit->cursor,2.0f/3);
    action(a,ACT_TYPEWRITER); assert(a->scroll<=normal_bottom);
    key_editing(a,SDLK_HOME,SDL_KMOD_CTRL);
}
static void test_writing_zoom(App *a) {
    char manuscript[10000]="";
    for(int i=0;i<60;i++)
        SDL_strlcat(manuscript,"河岸散步，树影摇晃。We walk along the river and the wind moves through the willow trees. 🌿\n",sizeof manuscript);
    reset_editing(a,manuscript,CE_FORMAT_TEXT);
    Uint64 revision=ce_document_revision(a->doc);
    int end=(int)ce_document_length(a->doc);
    tools_select(a,end,end-1);
    reveal_cursor(a);
    manual_editor_scroll(a,-a->editor_area.h*2.5f);
    assert(a->scroll_manual);
    float scroll=a->scroll;
    CeWritingPosition reading={0};
    assert(position_capture_anchor(a,&reading));
    SDL_FRect before,after;
    assert(EditBox_CaretRect(a->edit,reading.anchor,&before));
    key_editing(a,SDLK_EQUALS,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    assert(TTF_GetFontSize(a->edit->font)==22 && TTF_GetFontSize(a->writing_emoji_font)==22);
    assert(EditBox_CaretRect(a->edit,reading.anchor,&after) && after.h>before.h);
    assert(a->scroll_manual && SDL_fabsf(after.y-a->scroll-(before.y-scroll))<.01f);
    assert(TTF_GetFontSize(a->font)==20 && TTF_GetFontSize(a->prompt->font)==20 && TTF_GetFontSize(a->ui_font)==16);
    for(int i=0;i<10;i++) key_editing(a,SDLK_KP_PLUS,SDL_KMOD_GUI);
    assert(TTF_GetFontSize(a->writing_font)==36 && tool_state(a,ACT_ZOOM_IN)==TOOL_DISABLED);
    for(int i=0;i<15;i++) key_editing(a,SDLK_MINUS,SDL_KMOD_CTRL);
    assert(TTF_GetFontSize(a->writing_font)==14 && tool_state(a,ACT_ZOOM_OUT)==TOOL_DISABLED);
    key_editing(a,SDLK_0,SDL_KMOD_CTRL);
    assert(tool_state(a,ACT_ZOOM_RESET)==TOOL_ON && SDL_fabsf(a->scroll-scroll)<.01f);
    assert(a->edit->cursor==end-1 && a->edit->highlight1==end && a->edit->highlight2==end-1);
    assert(ce_document_revision(a->doc)==revision);

    key_editing(a,SDLK_HOME,SDL_KMOD_CTRL);
    action(a,ACT_LINE_UPPER); action(a,ACT_ZOOM_IN);
    assert_line_position(a,0,1.0f/3);
    SDL_Event ime={0}; ime.type=SDL_EVENT_TEXT_EDITING; ime.edit.text="选词";
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && a->edit->composition_snapshot);
    key_editing(a,SDLK_KP_MINUS,SDL_KMOD_GUI);
    assert(TTF_GetFontSize(a->edit->font)==22 && a->edit->composition_snapshot);
    key_editing(a,SDLK_ESCAPE,0); action(a,ACT_TYPEWRITER);
    key_editing(a,SDLK_KP_0,SDL_KMOD_GUI);
    assert(TTF_GetFontSize(a->edit->font)==20 && ce_document_revision(a->doc)==revision);
}
static void test_links(App *a) {
    reset_editing(a,"<p>Start <a href=\"https://example.test/old\">one<strong>中文</strong>three</a> tail</p>",CE_FORMAT_HTML);
    char *before=ce_document_export_json(a->doc); assert(before);
    a->edit->cursor=12; key_editing(a,SDLK_K,SDL_KMOD_CTRL);
    assert(a->prompt_mode==PROMPT_LINK && a->selection_start==6 && a->selection_end==20);
    assert(!strcmp(a->prompt->text->text,"https://example.test/old"));
    EditBox_SetText(a->prompt,"https://example.test/new"); accept_prompt(a);
    assert(!strcmp(ce_document_style_at(a->doc,6).link,"https://example.test/new"));
    assert(!strcmp(ce_document_style_at(a->doc,19).link,"https://example.test/new"));
    assert(ce_document_style_at(a->doc,9).marks&CE_MARK_BOLD);
    action(a,ACT_UNDO); char *restored=ce_document_export_json(a->doc);
    assert(restored && !strcmp(restored,before)); free(restored); free(before);
    a->edit->cursor=12; action(a,ACT_LINK); EditBox_SetText(a->prompt,""); accept_prompt(a);
    assert(!(ce_document_style_at(a->doc,6).marks&CE_MARK_LINK) && !(ce_document_style_at(a->doc,19).marks&CE_MARK_LINK));
    assert(ce_document_style_at(a->doc,9).marks&CE_MARK_BOLD);
    text_is(a,"Start one中文three tail");
    reset_editing(a,"<p><a href=\"https://a.test\">one</a><a href=\"https://b.test\">two</a></p>",CE_FORMAT_HTML);
    a->edit->cursor=4; action(a,ACT_LINK);
    assert(a->selection_start==3 && a->selection_end==6 && !strcmp(a->prompt->text->text,"https://b.test")); close_prompt(a);
}
static void mouse_editing_at(App *a,SDL_EventType type,int offset,int clicks,float delta) {
    SDL_FRect caret; assert(EditBox_CaretRect(a->edit,offset,&caret));
    float x=a->edit->rect.x+caret.x+delta,y=a->edit->rect.y+caret.y+caret.h*.4f;
    SDL_Event event; SDL_zero(event); event.type=type;
    if(type==SDL_EVENT_MOUSE_MOTION) { event.motion.x=x; event.motion.y=y; event.motion.state=SDL_BUTTON_LMASK; }
    else { event.button.x=x; event.button.y=y; event.button.button=SDL_BUTTON_LEFT; event.button.clicks=(Uint8)clicks; event.button.down=type==SDL_EVENT_MOUSE_BUTTON_DOWN; }
    assert(SDL_AppEvent(a,&event)==SDL_APP_CONTINUE);
}
static void mouse_editing(App *a,SDL_EventType type,int offset,int clicks) { mouse_editing_at(a,type,offset,clicks,1); }
static void selected_is(App *a,size_t start,size_t end) {
    size_t actual_start,actual_end; get_selection(a,&actual_start,&actual_end);
    assert(start==actual_start && end==actual_end);
}
static void test_mouse(App *a) {
    reset_editing(a,"one two three\n中文🙂 next\nlast",CE_FORMAT_TEXT);
    mouse_editing_at(a,SDL_EVENT_MOUSE_BUTTON_DOWN,3,2,-1); selected_is(a,0,3);
    mouse_editing_at(a,SDL_EVENT_MOUSE_BUTTON_UP,3,2,-1);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_DOWN,5,2); selected_is(a,4,7);
    mouse_editing(a,SDL_EVENT_MOUSE_MOTION,10,0); selected_is(a,4,13);
    mouse_editing(a,SDL_EVENT_MOUSE_MOTION,1,0); selected_is(a,0,7);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_UP,1,2);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_DOWN,17,2); selected_is(a,14,20);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_UP,17,2);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_DOWN,20,2); selected_is(a,20,24);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_UP,20,2);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_DOWN,5,3); selected_is(a,0,14);
    mouse_editing(a,SDL_EVENT_MOUSE_MOTION,27,0); selected_is(a,0,30);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_UP,27,3);
    assert(!ce_document_can_undo(a->doc) && !ce_document_is_modified(a->doc));
    reset_editing(a,"e\xcc\x81 👩‍💻 tail",CE_FORMAT_TEXT);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_DOWN,0,2); selected_is(a,0,3);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_UP,0,2);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_DOWN,4,2); selected_is(a,4,15);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_UP,4,2);
    mouse_editing_at(a,SDL_EVENT_MOUSE_BUTTON_DOWN,15,2,-1); selected_is(a,4,15);
    mouse_editing_at(a,SDL_EVENT_MOUSE_BUTTON_UP,15,2,-1);
    char wrapped[210]; memset(wrapped,'a',200); memcpy(wrapped+200,"\ntail",6);
    reset_editing(a,wrapped,CE_FORMAT_TEXT);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_DOWN,110,3); selected_is(a,0,201);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_UP,110,3);
}
static void test_clicked_link(App *a) {
    reset_editing(a,"<p><a href=\"https://click.test\">one two</a></p>",CE_FORMAT_HTML);
    assert(edit_alignment(a,0,0,"left")); /* Dirty document: autosave may run while waiting. */
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_DOWN,1,1);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_UP,1,1);
    assert(a->link_click_pending && a->prompt_mode==PROMPT_NONE);
    assert(save_document(a) && a->link_click_pending);
    a->link_click_ready_at=SDL_GetTicks(); editing_tick(a);
    assert(a->prompt_mode==PROMPT_LINK && a->selection_start==0 && a->selection_end==7);
    assert(!strcmp(a->prompt->text->text,"https://click.test")); close_prompt(a);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_DOWN,1,1);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_UP,1,1);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_DOWN,1,2);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_UP,1,2);
    a->link_click_ready_at=SDL_GetTicks(); editing_tick(a);
    assert(a->prompt_mode==PROMPT_NONE && !a->link_click_pending); selected_is(a,0,3);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_DOWN,1,1);
    mouse_editing(a,SDL_EVENT_MOUSE_MOTION,5,0);
    mouse_editing(a,SDL_EVENT_MOUSE_BUTTON_UP,5,1);
    a->link_click_ready_at=SDL_GetTicks(); editing_tick(a);
    assert(a->prompt_mode==PROMPT_NONE && !a->link_click_pending);
}
static void *fail_json(size_t size) { (void)size; return NULL; }
static void test_failed_group(App *a) {
    reset_editing(a,"",CE_FORMAT_TEXT); input_editing(a,"a"); uint64_t revision=ce_document_revision(a->doc);
    cJSON_Hooks hooks={fail_json,free}; cJSON_InitHooks(&hooks); input_editing(a,"b"); cJSON_InitHooks(NULL);
    text_is(a,"a"); assert(ce_document_revision(a->doc)==revision);
    input_editing(a,"c"); action(a,ACT_UNDO); text_is(a,"a"); action(a,ACT_UNDO); text_is(a,"");
    assert(!ce_document_join_undo(a->doc,revision));
}
#include "save_excerpt_controls_checks.inc"
int main(int argc,char **argv) {
#ifdef _MSC_VER
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
#endif
    assert(argc>=3); void *state=NULL;
    /* Each invocation starts with fresh writing preferences and article positions. */
    char *notes=NULL;
    assert(SDL_asprintf(&notes,"%s/run-%llu",argv[1],(unsigned long long)SDL_GetPerformanceCounter())>=0);
    char *args[]={"editing-test","--notes",notes,"--font",argv[2]};
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE); App *a=state;
    free(a->active); a->active=copy_string("editing.json"); assert(a->active);
    NoteResult created=note_store_create(&a->store,a->active,"",0);
    assert(created==NOTE_OK || created==NOTE_EXISTS);
    test_groups(a); test_preedit_geometry(a); test_typing_styles(a); test_horizontal_selection(a); test_vertical_navigation(a); test_typewriter(a); test_writing_zoom(a);
    test_save_excerpt(a);
    test_links(a); test_mouse(a); test_clicked_link(a); test_failed_group(a);
    test_tool_selection_state(a); test_outline_context(a);
    SDL_AppQuit(a,SDL_APP_SUCCESS); SDL_free(notes); puts("editing history, links and mouse selections passed"); return 0;
}
