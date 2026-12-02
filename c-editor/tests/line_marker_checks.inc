/* Capture the frame before presentation using the normal screenshot path.
 * Compare the full manuscript so a paragraph-wide or misplaced fill fails. */
static SDL_Surface *marker_frame(App *a,const char *name) {
    char path[2048];
    SDL_snprintf(path,sizeof path,"%s/line-marker-%s-%s.bmp",a->notes_root,a->dark?"dark":"light",name);
    a->frames=2; a->screenshot=path; draw(a); a->screenshot=NULL;
    SDL_Surface *shot=SDL_LoadBMP(path); assert(shot);
    SDL_Surface *rgba=SDL_ConvertSurface(shot,SDL_PIXELFORMAT_RGBA32); SDL_DestroySurface(shot);
    assert(rgba); return rgba;
}

static void marker_pixels(App *a,SDL_FRect line) {
    assert(a->line_marker);
    SDL_Surface *on=marker_frame(a,"on");
    action(a,ACT_LINE_MARKER);
    SDL_Surface *off=marker_frame(a,"off");
    assert(on->w==off->w && on->h==off->h);
    int changed=0;
    for(int y=(int)SDL_ceilf(a->editor_area.y);y<(int)(a->editor_area.y+a->editor_area.h);y++) {
        const Uint8 *before=(Uint8 *)off->pixels+y*off->pitch;
        const Uint8 *after=(Uint8 *)on->pixels+y*on->pitch;
        for(int x=(int)SDL_ceilf(a->editor_area.x);x<(int)(a->editor_area.x+a->editor_area.w);x++) {
            if(!memcmp(before+x*4,after+x*4,4)) continue;
            assert(y>=SDL_floorf(line.y) && y<SDL_ceilf(line.y+line.h));
            ++changed;
        }
    }
    assert(changed>line.w*line.h*.45f);
    SDL_DestroySurface(off); SDL_DestroySurface(on);
}

static void test_line_marker(App *a) {
    const char *text="One long paragraph follows the shore. A trail winds through the pines and reaches "
        "a high bank above the inlet, where the lighthouse comes into view. At low tide the path "
        "runs along the sand, past another stand of pine trees and into the next broad valley. ";
    char long_text[8192]="";
    for(int i=0;i<18;i++) SDL_strlcat(long_text,text,sizeof long_text);
    bool old_dark=a->dark,old_marker=a->line_marker,old_typewriter=a->typewriter;
    a->typewriter=false; a->line_marker=false; a->sidebar=false; a->sidebar_manual=true;
    assert(SDL_SetWindowSize(a->window,660,450));
    reset_writing(a,long_text,CE_FORMAT_TEXT);
    a->edit->cursor_trailing=false; scroll_editor_to(a,0);
    assert(rich_prepare(a,a->edit));
    SDL_FRect first,following,marked;
    size_t wrap=0;
    do {
        size_t next=ce_rich_layout_step(a->rich,wrap,1); assert(next>wrap); wrap=next;
        assert(ce_rich_layout_caret(a->rich,wrap,&following));
        assert(ce_rich_layout_caret_affinity(a->rich,wrap,true,&first));
    } while(first.y==following.y);
    a->edit->cursor=(int)wrap; a->edit->highlight1=a->edit->highlight2=-1;
    uint64_t revision=ce_document_revision(a->doc);
    assert(!writing_line_marker(a,&marked));
    for(int mode=0;mode<2;mode++) {
        a->dark=mode!=0;
        a->edit->cursor_trailing=mode!=0;
        action(a,ACT_TOOLS); tools_run_action(a,ACT_LINE_MARKER); layout(a);
        assert(!a->tools && a->edit->has_focus && a->edit->cursor==(int)wrap && !a->typewriter);
        assert(tool_state(a,ACT_LINE_MARKER)==TOOL_ON && writing_line_marker(a,&marked));
        SDL_FRect expected=mode?first:following;
        assert(marked.x==a->editor_area.x && marked.w==a->editor_area.w);
        assert(marked.y==a->edit->rect.y+expected.y && marked.h==expected.h);
        marker_pixels(a,marked);
        assert(!writing_line_marker(a,&marked) && tool_state(a,ACT_LINE_MARKER)==TOOL_OFF);
    }
    action(a,ACT_FOCUS); focus_options_set_open(a,true);
    for(int i=0;i<FOCUS_OPTION_COUNT-FOCUS_LINE_MARKER;i++) writing_key(a,SDLK_UP,0);
    assert(a->focus_options_row==FOCUS_LINE_MARKER);
    writing_key(a,SDLK_SPACE,0);
    assert(a->line_marker && !a->typewriter && !writing_line_marker(a,&marked));
    writing_key(a,SDLK_ESCAPE,0); action(a,ACT_FOCUS); layout(a);
    a->edit->cursor=(int)wrap; a->edit->cursor_trailing=false;
    a->edit->highlight1=(int)wrap+7; a->edit->highlight2=(int)wrap;
    assert(!writing_line_marker(a,&marked));
    action(a,ACT_LINE_MARKER); action(a,ACT_LINE_MARKER);
    assert(a->edit->highlight1==(int)wrap+7 && a->edit->highlight2==(int)wrap);
    a->edit->highlight1=a->edit->highlight2=-1;
    scroll_editor_to(a,following.y+4);
    assert(writing_line_marker(a,&marked) && marked.y==a->editor_area.y && marked.h<following.h);
    manual_editor_scroll(a,following.h+5);
    float reading=a->scroll; assert(!writing_line_marker(a,&marked) && a->scroll_manual);
    action(a,ACT_LINE_MARKER); action(a,ACT_LINE_MARKER);
    assert(a->scroll_manual && a->scroll==reading && !writing_line_marker(a,&marked));

    a->edit->cursor=0; reveal_cursor(a);
    SDL_Event preedit={0}; preedit.type=SDL_EVENT_TEXT_EDITING;
    preedit.edit.text="先\n第二行\n末行"; preedit.edit.start=6; preedit.edit.length=1;
    assert(SDL_AppEvent(a,&preedit)==SDL_APP_CONTINUE && a->edit->composition_snapshot);
    assert(EditBox_CaretRect(a->edit,a->edit->cursor,&first));
    int composing=a->edit->composition_start+a->edit->composition_cursor;
    assert(EditBox_CaretRect(a->edit,composing,&following) && following.y>first.y+first.h);
    assert(writing_line_marker(a,&marked) && marked.y==a->edit->rect.y+following.y && marked.h==following.h);
    assert(position_cancel_preedit(a) && ce_document_revision(a->doc)==revision);
    picker_begin(a); assert(a->prompt_mode==PROMPT_PICKER && !writing_line_marker(a,&marked));
    close_prompt(a);
    action(a,ACT_PREVIEW); assert(preview_visible(a) && !writing_line_marker(a,&marked));
    char *published_on=publish_prepare(a,CE_PUBLISH_HTML); assert(published_on);
    SDL_Surface *preview_on=marker_frame(a,"preview-on");
    action(a,ACT_LINE_MARKER); a->preview.paint_valid=false;
    SDL_Surface *preview_off=marker_frame(a,"preview-off");
    SDL_FRect pane=a->preview.viewport; assert(pane.w>0 && pane.h>0);
    for(int y=(int)SDL_ceilf(pane.y);y<(int)(pane.y+pane.h);y++) {
        int x=(int)SDL_ceilf(pane.x);
        assert(!memcmp((Uint8 *)preview_on->pixels+preview_on->pitch*y+x*4,
                       (Uint8 *)preview_off->pixels+preview_off->pitch*y+x*4,((int)(pane.x+pane.w)-x)*4));
    }
    SDL_DestroySurface(preview_on); SDL_DestroySurface(preview_off);
    char *published_off=publish_prepare(a,CE_PUBLISH_HTML);
    assert(published_off && !strcmp(published_on,published_off)); free(published_on); free(published_off);
    action(a,ACT_LINE_MARKER); action(a,ACT_PREVIEW);

    reset_writing(a,"مساء الخير\nAn editable final line",CE_FORMAT_TEXT);
    assert(!rich_prepare(a,a->edit));
    a->edit->cursor=(int)ce_document_length(a->doc); reveal_cursor(a);
    assert(EditBox_CaretRect(a->edit,a->edit->cursor,&following));
    assert(writing_line_marker(a,&marked) && marked.y==a->edit->rect.y+following.y);

    reset_writing(a,"<hr><p>Tail</p>",CE_FORMAT_HTML);
    expect_block(a,0,CE_BLOCK_RULE,0);
    assert(!writing_line_marker(a,&marked));
    a->dark=old_dark; a->typewriter=old_typewriter; a->line_marker=old_marker; appearance_save(a);
}
