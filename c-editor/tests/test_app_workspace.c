#define SDL_MAIN_HANDLED 1
#include "note_store.h"
#include "platform_export.h"
#include <assert.h>
#include <string.h>
/* Drive the real polling path without opening a native file chooser. */
static bool book_test_dialog;
static PlatformExport *book_test_job;
static PlatformExportStatus book_test_status;
static PlatformExport *book_test_export_bytes(SDL_Window *window,const char *filename,const void *bytes,
                                              size_t length,PlatformExportKind kind) {
    if(!book_test_dialog) return platform_export_bytes(window,filename,bytes,length,kind);
    assert(kind==PLATFORM_EXPORT_EPUB && !book_test_job && length>=4 && !memcmp(bytes,"PK",2));
    book_test_status=PLATFORM_EXPORT_PENDING;
    return book_test_job=SDL_malloc(1);
}
static PlatformExportStatus book_test_export_status(PlatformExport *job,const char **detail) {
    if(!book_test_job || job!=book_test_job) return platform_export_status(job,detail);
    if(detail) *detail=book_test_status==PLATFORM_EXPORT_FAILED?"Fixture write failure":"Fixture save dialog";
    return book_test_status;
}
static void book_test_export_free(PlatformExport *job) {
    if(book_test_job && job==book_test_job) {
        assert(book_test_status!=PLATFORM_EXPORT_PENDING);
        SDL_free(book_test_job); book_test_job=NULL;
    } else platform_export_free(job);
}
#define platform_export_bytes book_test_export_bytes
#define platform_export_status book_test_export_status
#define platform_export_free book_test_export_free
static unsigned excerpt_read_calls;
static size_t excerpt_read_bytes;
static NoteResult counted_excerpt_read(NoteStore *s,const char *name,size_t cap,char **data,size_t *size,int *truncated) {
    NoteResult result=note_store_read_prefix(s,name,cap,data,size,truncated);
    ++excerpt_read_calls;
    if(result==NOTE_OK) excerpt_read_bytes+=*size+(size_t)*truncated;
    return result;
}
#define note_store_read_prefix counted_excerpt_read
#include "../src/app.c"
#undef note_store_read_prefix
#undef platform_export_free
#undef platform_export_status
#undef platform_export_bytes
#undef main
#include <assert.h>

static void check_writing_viewport(void) {
    const struct {
        int window_w,window_h,pixel_w,pixel_h;
        float scale;
        SDL_Rect safe,logical,expected_safe;
    } cases[]={
        /* Windows supplies physical window coordinates, macOS supplies points. */
        {2200,1520,2200,1520,2,{20,40,2160,1440},{0,0,1100,760},{10,20,1080,720}},
        {1100,760,2200,1520,2,{10,20,1080,720},{0,0,1100,760},{10,20,1080,720}},
        {1760,1200,1760,1200,1.25f,{15,10,1720,1160},{0,0,1408,960},{12,8,1376,928}},
        /* Rounded window dimensions must still keep both safe-area edges inside. */
        {1759,1199,1759,1199,1.25f,{3,7,1752,1188},{0,0,1407,959},{3,6,1400,949}},
        {1100,760,2200,1520,0,{0,0,1100,760},{0,0,1100,760},{0,0,1100,760}},
        {1100,760,1100,760,0,{8,12,1074,742},{0,0,1100,760},{8,12,1074,742}}
    };
    for(size_t i=0;i<SDL_arraysize(cases);i++) {
        SDL_Rect logical;
        SDL_Rect safe=writing_viewport(cases[i].window_w,cases[i].window_h,
            cases[i].pixel_w,cases[i].pixel_h,cases[i].scale,cases[i].safe,&logical);
        assert(SDL_RectsEqual(&logical,&cases[i].logical));
        assert(SDL_RectsEqual(&safe,&cases[i].expected_safe));
    }
}

static void press(App *a,SDL_Keycode key,SDL_Keymod mod) {
    SDL_Event event; SDL_zero(event); event.type=SDL_EVENT_KEY_DOWN;
    event.key.key=key; event.key.mod=mod;
    assert(SDL_AppEvent(a,&event)==SDL_APP_CONTINUE);
}
static void check_toolbar(App *a,int width,int height) {
    assert(SDL_SetWindowSize(a->window,width,height));
    layout(a);
    size_t count=0;
    for(size_t i=0;i<SDL_arraysize(a->buttons);i++) {
        Button button=a->buttons[i];
        if(!button.box.w) continue;
        assert(button.action==ACT_SIDEBAR || button.action==ACT_NEW || button.action==ACT_SEARCH_ALL ||
               (width<700 && button.action==ACT_PICKER));
        assert(button.box.y+button.box.h<=a->sidebar_area.y);
        assert(button.box.x>=0 && button.box.x+button.box.w<=a->width);
        assert(!SDL_HasRectIntersectionFloat(&button.box,&a->focus_button));
        count++;
    }
    assert(count==(width>=700?3:4) && a->sidebar_area.y==(width>=700?52:98));
    assert((a->picker_title_button.w>0)==(width>=700));
    SDL_FRect editor=a->editor_area,sidebar=a->sidebar_area;
    SDL_FRect primary[SDL_arraysize(a->buttons)];
    for(size_t i=0;i<SDL_arraysize(a->buttons);i++) primary[i]=a->buttons[i].box;
    action(a,ACT_TOOLS);
    bool seen[ACT_PICKER+1]={false};
    assert(a->tools && SDL_RectsEqualFloat(&editor,&a->editor_area) && SDL_RectsEqualFloat(&sidebar,&a->sidebar_area));
    for(size_t i=0;i<SDL_arraysize(a->buttons);i++) assert(SDL_RectsEqualFloat(&primary[i],&a->buttons[i].box));
    for(int g=0;g<TOOLS_GROUP_COUNT;g++) {
        a->tools_group=g; a->tools_selected=0; a->tools_scroll=0; tools_layout(a);
        SDL_FRect panel=a->tools_panel,tab=tools_tab_box(a,g),list=a->tools_list;
        assert(panel.x>=0 && panel.x+panel.w<=width && panel.y>=0 && panel.y+panel.h<=height);
        assert(panel.y>=a->sidebar_area.y || height<220);
        assert(tab.y>=panel.y && tab.y+tab.h<=list.y && list.y+list.h<=panel.y+panel.h);
        assert(tools_hit_tab(a,tab.x+tab.w/2,tab.y+tab.h/2)==g);
        assert(tools_hit_item(a,list.x+3,list.y-1)==-1);
        for(int i=0;i<tools_count(g);i++) {
            Action command=tools_action(g,i);
            assert(command>=0 && command<=ACT_PICKER && !seen[command]);
            seen[command]=true;
            a->tools_selected=i; tools_reveal(a);
            SDL_FRect cell=tools_item_box(a,i);
            assert(cell.x>=list.x && cell.x+cell.w<=list.x+list.w && cell.y>=list.y && cell.y+cell.h<=list.y+list.h+.01f);
            assert(tools_hit_item(a,cell.x+cell.w/2,cell.y+cell.h/2)==i);
            int name_width=0;
            assert(TTF_GetStringSize(a->ui_font,tools_command_label(a,&tool_groups[g].commands[i]),0,&name_width,NULL));
            assert(name_width+25<=cell.w);
        }
        if(tools_count(g)%2) {
            SDL_FRect blank=tools_item_box(a,tools_count(g));
            assert(tools_hit_item(a,blank.x+blank.w/2,blank.y+blank.h/2)==-1);
        }
        tools_scroll_to(a,10000); assert(a->tools_scroll==SDL_max(0,tools_content_height(a)-list.h));
        if(a->tools_scroll>0) assert(tools_hit_item(a,list.x+3,list.y+list.h)==-1);
        tools_scroll_to(a,-10000); assert(a->tools_scroll==0);
    }
    for(int i=0;i<=ACT_PICKER;i++)
        assert(seen[i]==(i!=ACT_FOCUS && i!=ACT_OUTLINE && i!=ACT_TOOLS));
    action(a,ACT_TOOLS); assert(!a->tools && a->tools_panel.w==0);
}
static void screenshot(App *a,const char *directory,const char *name) {
    char path[1024]; SDL_snprintf(path,sizeof path,"%s/%s.bmp",directory,name);
    a->screenshot=path; a->frames=2; draw(a); a->screenshot=NULL;
    size_t length=0; void *data=SDL_LoadFile(path,&length); assert(data && length>1000); SDL_free(data);
}
static void tap(App *a,SDL_FRect box) {
    float wx,wy;
    int w,h;
    assert(SDL_GetWindowSize(a->window,&w,&h));
    assert(SDL_RenderCoordinatesToWindow(a->renderer,box.x+box.w/2,box.y+box.h/2,&wx,&wy));
    const SDL_EventType types[]={SDL_EVENT_FINGER_DOWN,SDL_EVENT_FINGER_UP};
    for(size_t i=0;i<SDL_arraysize(types);i++) {
        SDL_Event e; SDL_zero(e);
        e.type=types[i]; e.tfinger.touchID=13; e.tfinger.fingerID=2;
        e.tfinger.windowID=SDL_GetWindowID(a->window);
        e.tfinger.x=wx/w; e.tfinger.y=wy/h;
        assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
    }
}
static void type_text(App *a,const char *text) {
    SDL_Event event; SDL_zero(event);
    event.type=SDL_EVENT_TEXT_INPUT; event.text.windowID=SDL_GetWindowID(a->window);
    event.text.text=text;
    assert(SDL_AppEvent(a,&event)==SDL_APP_CONTINUE);
}
static void check_sheet(App *a,int width,int height) {
    assert(SDL_SetWindowSize(a->window,width,height)); layout(a);
    SDL_FRect sheet=a->prompt_area;
    assert(sheet.x>=0 && sheet.y>=0 && sheet.w>0 && sheet.h>0);
    assert(SDL_fabsf(2*sheet.x+sheet.w-a->width)<2.01f);
    assert(SDL_fabsf(2*sheet.y+sheet.h-a->height)<2.01f);
    if(width>=1000) assert(sheet.w<width*0.8f);
    assert(!SDL_HasRectIntersectionFloat(&a->prompt_accept,&a->prompt_cancel));
    const SDL_FRect controls[]={a->prompt_cancel,a->prompt_accept,a->prompt_input_area};
    size_t count=a->prompt_mode==PROMPT_DELETE?2:3;
    for(size_t i=0;i<count;i++) {
        SDL_FRect r=controls[i];
        assert(r.w>0 && r.h>0 && r.x>=sheet.x && r.y>=sheet.y);
        assert(r.x+r.w<=sheet.x+sheet.w && r.y+r.h<=sheet.y+sheet.h);
    }
    SDL_FRect detail=a->prompt_detail_area;
    assert(detail.x>=sheet.x && detail.x+detail.w<=sheet.x+sheet.w);
    assert(detail.y>=sheet.y && detail.y+detail.h<=a->prompt_cancel.y);
    if(count==3) {
        assert(a->prompt_input_area.y+a->prompt_input_area.h<=a->prompt_accept.y);
        assert(a->prompt_input_area.y+a->prompt_input_area.h<=a->prompt_cancel.y);
    } else assert(a->prompt_input_area.w==0 && !a->prompt->has_focus);
}
static void check_focus_view(App *a,const char *directory) {
    assert(!a->focus && a->active);
    action(a,ACT_PREVIEW);
    assert(a->preview.open && a->preview.area.w>0);
    message(a,"保存失败，请检查笔记文件夹");
    action(a,ACT_FOCUS);
    assert(focus_has_notice(a) && strstr(a->status,"保存失败"));
    assert(a->preview.open && !a->preview.area.w && a->edit->has_focus);
    passive_message(a,"已保存到持久存储");
    assert(!focus_has_notice(a) && workspace_footer_height(a)<16);
    assert(a->editor_area.w<=680 && a->editor_area.y>85);
    assert(SDL_fabsf(a->editor_area.x*2+a->editor_area.w-a->width)<1);
    assert(!SDL_HasRectIntersectionFloat(&a->focus_options_button,&a->editor_area));
    screenshot(a,directory,"writing-focus");
    SDL_FRect canvas=a->editor_area;
    press(a,SDLK_T,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    assert(a->focus && a->tools && a->tools_panel.y>=44 && a->tools_panel.x+a->tools_panel.w<a->width);
    assert(SDL_RectsEqualFloat(&canvas,&a->editor_area));
    press(a,SDLK_ESCAPE,0); assert(a->focus && !a->tools);
    bool saved_sidebar=a->sidebar,saved_outline=a->outline;
    tap(a,a->focus_options_button);
    tap(a,focus_option_box(a,FOCUS_OUTLINE));
    assert(a->outline_keyboard && a->focus && !a->focus_options_open && a->sidebar_area.w>0);
    assert(SDL_RectsEqualFloat(&canvas,&a->editor_area));
    press(a,SDLK_ESCAPE,0);
    assert(a->focus && !a->outline_keyboard && a->sidebar_area.w==0);
    assert(a->sidebar==saved_sidebar && a->outline==saved_outline && a->edit->has_focus);

    assert(SDL_SetWindowSize(a->window,320,568)); layout(a);
    assert(a->focus_options_button.h>=44 && a->focus_button.h>=44);
    assert(!SDL_HasRectIntersectionFloat(&a->focus_options_button,&a->focus_button));
    assert(a->editor_area.w>=280 && a->editor_area.y<65);
    a->article_info.goal=500;
    screenshot(a,directory,"writing-focus-phone");
    assert(a->article_stats.characters>0 && workspace_footer_height(a)>=30);
    a->article_info.goal=0;
    message(a,"本次保存失败，请检查笔记文件夹是否有可用空间或写入权限，修正后再重试保存。");
    a->persistence_error=true;
    layout(a);
    assert(workspace_footer_height(a)>32 && a->focus_feedback);
    assert(!strcmp(a->focus_feedback->text,a->status));
    screenshot(a,directory,"writing-focus-error");
    a->persistence_error=false;

    tap(a,a->focus_button);
    assert(!a->focus && a->preview.open && !a->focus_options_button.w);
    assert(a->preview.area.w>0 && strstr(a->status,"本次保存失败"));
    action(a,ACT_PREVIEW);
    assert(!a->preview.open);
}

static void check_prompt_sheets(App *a,const char *directory) {
    const char *name="湖岸随笔.json";
    NoteResult cleaned=note_store_delete(&a->store,name);
    assert(cleaned==NOTE_OK || cleaned==NOTE_NOT_FOUND);
    action(a,ACT_NEW); check_sheet(a,320,568);
    tap(a,a->prompt_accept); layout(a);
    assert(a->prompt_mode==PROMPT_NEW && *a->prompt_error);
    screenshot(a,directory,"prompt-narrow-error");
    type_text(a,name);
    assert(!*a->prompt_error);
    check_sheet(a,390,844);
    screenshot(a,directory,"prompt-phone");
    check_sheet(a,1100,760);
    screenshot(a,directory,"prompt-desktop");
    tap(a,a->prompt_accept);
    assert(a->prompt_mode==PROMPT_NONE && a->active && !strcmp(a->active,name));

    library_show(a); library_action(a,LIB_NOTE); check_sheet(a,640,220);
    assert(a->prompt_mode==PROMPT_CITATION_NOTE && a->prompt->has_focus);
    char excerpt[4096]="";
    for(int i=0;i<12;i++) {
        if(i) SDL_strlcat(excerpt,"\n",sizeof excerpt);
        SDL_strlcat(excerpt,"沿岸的小径穿过芦苇，天色渐暗的时候，远处的鸟群才回到水面。",sizeof excerpt);
    }
    type_text(a,excerpt); press(a,SDLK_RETURN,0);
    assert(a->prompt_mode==PROMPT_CITATION_NOTE);
    type_text(a,"最后一段摘录"); layout(a);
    SDL_strlcat(excerpt,"\n最后一段摘录",sizeof excerpt);
    assert(a->prompt_scroll>0);
    SDL_FRect caret;
    assert(EditBox_CaretRect(a->prompt,a->prompt->cursor,&caret));
    assert(caret.y>=a->prompt_scroll-1 && caret.y+caret.h<=a->prompt_scroll+a->prompt_input_area.h+1);
    screenshot(a,directory,"prompt-landscape-citation");
    tap(a,a->prompt_accept);
    assert(a->prompt_mode==PROMPT_NONE && a->insert_note && !strcmp(a->insert_note,excerpt));
    library_action(a,LIB_NOTE); type_text(a,"未保存的修改"); layout(a);
    tap(a,a->prompt_cancel);
    assert(a->prompt_mode==PROMPT_NONE && !strcmp(a->insert_note,excerpt));
    library_close(a);

    action(a,ACT_THEME);
    action(a,ACT_DELETE); check_sheet(a,390,844); screenshot(a,directory,"prompt-delete-dark");
    tap(a,a->prompt_cancel); assert(a->active && !strcmp(a->active,name));
    action(a,ACT_DELETE); layout(a); tap(a,a->prompt_accept);
    assert(!a->active && a->prompt_mode==PROMPT_NONE);
    char *removed=NULL; size_t length=0;
    assert(note_store_read(&a->store,name,&removed,&length)==NOTE_NOT_FOUND);
}
static void check_position_geometry(App *a) {
    char text[16384]="",error[256];
    const char *paragraph="潮汐退去以后，水面的光落在石堤上。沿着河岸慢慢走，直到看到远处的灯塔。 "
        "The path follows the bend in the river until the first houses come into view.";
    for(int i=0;i<24;i++) {
        if(i) SDL_strlcat(text,"\n",sizeof text);
        SDL_strlcat(text,paragraph,sizeof text);
    }
    assert(!a->active);
    a->active=copy_string("view-test.json"); assert(a->active);
    a->sidebar_manual=true; a->sidebar=false;
    assert(ce_document_import(a->doc,text,CE_FORMAT_TEXT,error,sizeof error));
    sync_view(a); EditBox_SetFocus(a->edit,true);
    assert(SDL_SetWindowSize(a->window,700,420)); layout(a);
    assert(rich_prepare(a,a->edit));
    const char *plain=ce_document_text(a->doc);
    uint64_t hash=ce_positions_fingerprint(plain,ce_document_length(a->doc));
    uint64_t revision=ce_document_revision(a->doc);

    /* Opposite sides of one UTF-8 offset are on different soft-wrapped rows. */
    SDL_FRect leading,trailing;
    size_t wrap=0;
    do {
        size_t next=ce_rich_layout_step(a->rich,wrap,1); assert(next>wrap);
        wrap=next;
        assert(ce_rich_layout_caret(a->rich,wrap,&leading));
        assert(ce_rich_layout_caret_affinity(a->rich,wrap,true,&trailing));
    } while(leading.y<=trailing.y);
    a->edit->cursor=a->edit->highlight2=(int)wrap;
    a->edit->highlight1=(int)ce_rich_layout_step(a->rich,wrap,1);
    a->edit->cursor_trailing=true;
    SDL_FRect passage;
    assert(ce_rich_layout_caret(a->rich,(strlen(paragraph)+1)*10+9,&passage));
    manual_editor_scroll(a,passage.y+7-a->scroll);
    CeWritingPosition saved;
    assert(position_capture_view(a,hash,NULL,&saved));
    assert(saved.manual && !saved.caret_visible && saved.trailing && saved.anchor_delta==7);
    assert(saved.cursor==(int)wrap && saved.highlight1>saved.highlight2 && saved.highlight2==saved.cursor);

    /* Toggle between two wrap widths while the caret is offscreen. Reusing
     * the first byte of each newly wrapped line instead of the original byte
     * gradually drifts back within a long paragraph. */
    size_t middle=(strlen(paragraph)+1)*10+(size_t)(strstr(paragraph,"first houses")-paragraph);
    assert(ce_rich_layout_caret(a->rich,middle,&passage));
    manual_editor_scroll(a,passage.y+5-a->scroll);
    CeWritingPosition reading={0};
    assert(position_capture_anchor(a,&reading));
    float original_scroll=a->scroll,original_width=a->editor_area.w;
    for(int i=0;i<12;i++) {
        action(a,ACT_OUTLINE);
        assert(a->outline_keyboard && a->editor_area.w<original_width && a->scroll_manual);
        assert(ce_rich_layout_caret(a->rich,(size_t)reading.anchor,&passage));
        assert(SDL_fabsf(a->scroll-passage.y-reading.anchor_delta)<.01f);
        action(a,ACT_OUTLINE);
        assert(!a->outline && !a->sidebar && a->editor_area.w==original_width && a->scroll_manual);
        assert(SDL_fabsf(a->scroll-original_scroll)<.01f);
        assert(a->edit->cursor==saved.cursor && a->edit->cursor_trailing);
        assert(a->edit->highlight1==saved.highlight1 && a->edit->highlight2==saved.highlight2);
    }
    assert(position_restore_view(a,hash,&saved));

    assert(SDL_SetWindowSize(a->window,390,420)); layout(a);
    assert(rich_prepare(a,a->edit) && ce_rich_layout_caret(a->rich,(size_t)saved.anchor,&passage));
    /* The live reflow and a later restoration use the same document passage. */
    assert(SDL_fabsf(a->scroll-passage.y-saved.anchor_delta)<.01f);
    a->scroll_manual=false; scroll_editor_to(a,0);
    a->edit->cursor=0; a->edit->highlight1=a->edit->highlight2=-1; a->edit->cursor_trailing=false;
    assert(position_restore_view(a,hash,&saved));
    assert(a->scroll_manual && SDL_fabsf(a->scroll-passage.y-saved.anchor_delta)<.01f);
    assert(a->edit->cursor==saved.cursor && a->edit->cursor_trailing);
    assert(a->edit->highlight1==saved.highlight1 && a->edit->highlight2==saved.highlight2);
    float scroll=a->scroll;
    CeWritingPosition invalid=saved; invalid.cursor=1; /* Inside 潮. */
    assert(!position_restore_view(a,hash,&invalid));
    invalid=saved; invalid.anchor=(int)saved.length+1;
    assert(!position_restore_view(a,hash,&invalid));
    assert(!position_restore_view(a,hash+1,&saved));
    assert(a->scroll==scroll && a->edit->cursor==saved.cursor);

    /* Preedit temporarily replaces the reverse selection and reflows its text. */
    SDL_Event preedit; SDL_zero(preedit); preedit.type=SDL_EVENT_TEXT_EDITING;
    preedit.edit.text="这是输入法尚未确认的一段文字"; preedit.edit.length=5;
    EditBox_HandleEvent(a->edit,&preedit);
    assert(a->edit->composition_snapshot);
    assert(rich_prepare(a,a->edit)); reveal_cursor(a);
    CeWritingPosition during;
    assert(position_capture_view(a,hash,&saved,&during));
    assert(during.cursor==saved.cursor && during.trailing==saved.trailing &&
        during.highlight1==saved.highlight1 && during.highlight2==saved.highlight2);
    assert(during.anchor==saved.anchor && during.anchor_delta==saved.anchor_delta && during.manual);
    assert(!position_restore_view(a,hash,&saved));
    assert(EditBox_CancelComposition(a->edit));
    assert(ce_document_revision(a->doc)==revision);

    /* A tap on the switcher while composing ends preedit before opening
     * the picker. The reading position belongs to the committed article. */
    assert(position_restore_view(a,hash,&saved));
    scroll=a->scroll;
    assert(SDL_AppEvent(a,&preedit)==SDL_APP_CONTINUE && a->edit->composition_snapshot);
    assert(a->before_ime_valid && a->before_ime.manual && !a->scroll_manual);
    SDL_FRect button={0};
    for(size_t i=0;i<SDL_arraysize(a->buttons);i++)
        if(a->buttons[i].action==ACT_PICKER) button=a->buttons[i].box;
    assert(button.w>0);
    SDL_Event click; SDL_zero(click); click.type=SDL_EVENT_MOUSE_BUTTON_DOWN; click.button.button=SDL_BUTTON_LEFT;
    click.button.clicks=1; click.button.down=true;
    assert(SDL_RenderCoordinatesToWindow(a->renderer,button.x+5,button.y+5,&click.button.x,&click.button.y));
    assert(SDL_AppEvent(a,&click)==SDL_APP_CONTINUE && a->prompt_mode==PROMPT_PICKER);
    assert(!a->edit->composition_snapshot && a->scroll_manual && SDL_fabsf(a->scroll-scroll)<.01f);
    close_prompt(a);

    /* A tap inside the body acts on the passage currently on screen. */
    assert(SDL_AppEvent(a,&preedit)==SDL_APP_CONTINUE && a->edit->composition_snapshot);
    assert(rich_prepare(a,a->edit));
    float px=a->editor_area.x+45,py=a->editor_area.y+a->editor_area.h*.6f;
    int seen=rich_hit(a,px-a->edit->rect.x,py-a->edit->rect.y);
    assert(seen>a->edit->composition_start+a->edit->composition_length);
    seen+=a->edit->composition_removed_length-a->edit->composition_length;
    CeBlockInfo visible,clicked;
    assert(ce_document_block_at(a->doc,(size_t)seen,&visible));
    assert(SDL_RenderCoordinatesToWindow(a->renderer,px,py,&click.button.x,&click.button.y));
    assert(SDL_AppEvent(a,&click)==SDL_APP_CONTINUE && !a->edit->composition_snapshot);
    assert(ce_document_block_at(a->doc,(size_t)a->edit->cursor,&clicked) && clicked.start==visible.start);
    click.type=SDL_EVENT_MOUSE_BUTTON_UP; click.button.down=false;
    SDL_AppEvent(a,&click);

    a->edit->cursor=saved.anchor; a->edit->highlight1=a->edit->highlight2=-1;
    reveal_cursor(a);
    assert(position_capture_view(a,hash,NULL,&saved) && !saved.manual && saved.caret_visible);
    assert(SDL_SetWindowSize(a->window,320,235)); layout(a);
    assert(position_restore_view(a,hash,&saved));
    assert(EditBox_CaretRect(a->edit,saved.cursor,&passage));
    assert(passage.y>=a->scroll-.01f && passage.y+passage.h<=a->scroll+a->editor_area.h+.01f);
    a->typewriter=true; a->edit->cursor=0; reveal_cursor(a);
    assert(position_capture_view(a,hash,NULL,&saved) && !saved.anchor && saved.anchor_delta<0);
    assert(position_restore_view(a,hash,&saved) && SDL_fabsf(a->scroll-saved.anchor_delta)<.01f);

    a->typewriter=false;
    assert(ce_document_import(a->doc,"مساء الخير\nA final line",CE_FORMAT_TEXT,error,sizeof error));
    sync_view(a); layout(a); scroll_editor_to(a,0);
    assert(!rich_prepare(a,a->edit));
    hash=ce_positions_fingerprint(ce_document_text(a->doc),ce_document_length(a->doc));
    a->edit->cursor=(int)ce_document_length(a->doc); reveal_cursor(a);
    assert(position_capture_view(a,hash,NULL,&saved));
    a->edit->cursor=0; assert(position_restore_view(a,hash,&saved));
    assert(a->edit->cursor==(int)ce_document_length(a->doc));
    free(a->active); a->active=NULL;
}

#include "article_excerpt_checks.inc"
#include "book_picker_checks.inc"
int main(int argc,char **argv) {
    assert(argc>=3); void *state=NULL;
    check_writing_viewport();
    /* Each invocation starts with fresh writing preferences and article positions. */
    char *notes=NULL;
    assert(SDL_asprintf(&notes,"%s/run-%llu",argv[1],(unsigned long long)SDL_GetPerformanceCounter())>=0);
    char *args[]={"workspace-test","--notes",notes,"--font",argv[2]};
    assert(SDL_AppInit(&state,5,args)==SDL_APP_CONTINUE); App *a=state;
    check_toolbar(a,320,568); check_toolbar(a,390,844); check_toolbar(a,320,220);
    check_toolbar(a,640,168); check_toolbar(a,699,760); check_toolbar(a,700,760); check_toolbar(a,1100,760);
    if(!a->active) {
        /* Empty canvas starts a real draft prompt. An idle iteration can then
         * skip presentation, while an asynchronous status change repaints. */
        SDL_FRect create=empty_action(a,false);
        SDL_Event click; SDL_zero(click);
        click.type=SDL_EVENT_MOUSE_BUTTON_DOWN; click.button.button=SDL_BUTTON_LEFT;
        assert(SDL_RenderCoordinatesToWindow(a->renderer,create.x+4,create.y+4,&click.button.x,&click.button.y));
        assert(SDL_AppEvent(a,&click)==SDL_APP_CONTINUE && a->prompt_mode==PROMPT_NEW);
        press(a,SDLK_ESCAPE,0);
        assert(SDL_AppIterate(a)==SDL_APP_CONTINUE);
        unsigned idle=a->frames;
        assert(SDL_AppIterate(a)==SDL_APP_CONTINUE && a->frames==idle);
        message(a,"就绪");
        assert(SDL_AppIterate(a)==SDL_APP_CONTINUE && a->frames==idle+1);
    }
    char error[256];
    const char *article="{\"type\":\"doc\",\"content\":["
        "{\"type\":\"heading\",\"attrs\":{\"level\":1},\"content\":[{\"type\":\"text\",\"text\":\"把想法写成文章\"}]},"
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"留一页安静的空间，让文字慢慢生长。Note Lab keeps your words at the center of the page.\"}]},"
        "{\"type\":\"heading\",\"attrs\":{\"level\":2},\"content\":[{\"type\":\"text\",\"text\":\"从一个想法开始\"}]},"
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"先写下来，再整理结构。标题会出现在左侧大纲中，随时可以跳回正在思考的段落。\"}]},"
        "{\"type\":\"heading\",\"attrs\":{\"level\":3},\"content\":[{\"type\":\"text\",\"text\":\"保持写作的节奏\"}]},"
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"进入专注模式，继续完成这一页。草稿会自动保存，格式工具在需要时展开。\"}]}]}";
    assert(ce_document_import(a->doc,article,CE_FORMAT_JSON,error,sizeof error));
    free(a->active); a->active=copy_string("写作练习.json"); assert(a->active);
    sync_view(a); layout(a);
    assert(!a->tools && !a->focus && a->editor_area.w<=760);
    char *before=ce_document_export_json(a->doc); assert(before);
    a->edit->cursor=9; a->edit->highlight1=0; a->edit->highlight2=9;
    char summary[256]; writing_summary(a,summary,sizeof summary);
    assert(a->writing_stats.characters==3 && strstr(summary,"选中"));
    press(a,SDLK_F,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); layout(a);
    assert(a->focus && !a->library_button.w && !a->sidebar_area.w);
    assert(a->edit->cursor==9 && a->edit->highlight2==9);
    for(size_t i=0;i<SDL_arraysize(a->buttons);i++) assert(!a->buttons[i].box.w);
    press(a,SDLK_ESCAPE,0); layout(a); assert(!a->focus && a->sidebar);
    press(a,SDLK_T,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); layout(a); assert(a->tools);
    press(a,SDLK_T,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); layout(a); assert(!a->tools);
    action(a,ACT_OUTLINE); assert(outline_count(a)==3);
    outline_jump(a,1); CeBlockInfo block;
    assert(ce_document_block_at(a->doc,(size_t)a->edit->cursor,&block) && block.level==2);
    assert(a->edit->highlight1<0 && a->edit->has_focus);
    char *after=ce_document_export_json(a->doc); assert(after && !strcmp(before,after));
    assert(!ce_document_can_undo(a->doc) && !ce_document_is_modified(a->doc));
    free(before); free(after);
    screenshot(a,argv[1],"writing-workspace");
    assert(a->outline && a->sidebar && a->edit->has_focus && !a->outline_keyboard);
    int drafting_cursor=a->edit->cursor;
    assert(SDL_SetWindowSize(a->window,390,600)); layout(a);
    assert(!a->outline && !a->sidebar && a->edit->has_focus && a->edit->cursor==drafting_cursor);
    assert(SDL_SetWindowSize(a->window,1100,760)); layout(a);
    action(a,ACT_THEME); action(a,ACT_TOOLS);
    a->tools_group=1; a->tools_selected=1; tools_layout(a);
    screenshot(a,argv[1],"writing-tools-dark");
    action(a,ACT_TOOLS); action(a,ACT_THEME);
    assert(SDL_SetWindowSize(a->window,320,568)); layout(a);
    action(a,ACT_TOOLS); a->tools_group=4; a->tools_selected=0; tools_layout(a);
    screenshot(a,argv[1],"writing-tools-phone"); action(a,ACT_TOOLS);
    assert(SDL_SetWindowSize(a->window,1100,760)); layout(a);
    check_focus_view(a,argv[1]);
    assert(SDL_SetWindowSize(a->window,390,844)); layout(a);
    assert(a->focus_button.x>=0 && a->tools_button.x+a->tools_button.w<=a->width);
    outline_jump(a,2); assert(!a->sidebar); layout(a);
    assert(a->editor_area.x>=0 && a->editor_area.x+a->editor_area.w<=a->width);
    screenshot(a,argv[1],"writing-phone");
    action(a,ACT_OUTLINE); assert(a->outline && a->sidebar);
    action(a,ACT_OUTLINE); assert(!a->outline && !a->sidebar);
    layout(a);
    action(a,ACT_FOCUS); press(a,SDLK_ESCAPE,0); assert(!a->focus && !a->sidebar);
    check_prompt_sheets(a,argv[1]);
    check_position_geometry(a);
    article_excerpt_checks(a);
    book_picker_checks(a);
    SDL_AppQuit(a,SDL_APP_SUCCESS); SDL_free(notes);
    return 0;
}
