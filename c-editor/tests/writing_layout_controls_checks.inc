static void layout_tool(App *a,Action command) {
    writing_key(a,SDLK_T,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); assert(a->tools);
    for(int i=0;i<TOOLS_GROUP_COUNT && a->tools_group;i++) writing_key(a,SDLK_TAB,0);
    assert(!a->tools_group);
    writing_key(a,SDLK_END,0);
    if(command==ACT_COLUMN_WIDTH) writing_key(a,SDLK_LEFT,0);
    assert(tools_action(a->tools_group,a->tools_selected)==command);
    writing_key(a,SDLK_RETURN,0); assert(!a->tools);
}
static void layout_tap(App *a,SDL_FRect box) {
    float x=(box.x+box.w/2)/a->width,y=(box.y+box.h/2)/a->height;
    const Uint32 steps[]={SDL_EVENT_FINGER_DOWN,SDL_EVENT_FINGER_UP};
    for(size_t i=0;i<SDL_arraysize(steps);i++) {
        SDL_Event e; SDL_zero(e); e.type=steps[i]; e.tfinger.windowID=SDL_GetWindowID(a->window);
        e.tfinger.timestamp=SDL_GetTicksNS();
        e.tfinger.touchID=11; e.tfinger.fingerID=1; e.tfinger.x=x; e.tfinger.y=y;
        assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
    }
}
static float wrapped_line_pitch(App *a) {
    assert(rich_prepare(a,a->edit));
    SDL_FRect first; assert(ce_rich_layout_caret(a->rich,0,&first));
    float y=ce_rich_layout_adjacent_line_y(a->rich,first.y,1);
    assert(y>first.y);
    size_t next=ce_rich_layout_hit_test(a->rich,0,y);
    SDL_FRect following; assert(ce_rich_layout_caret(a->rich,next,&following));
    assert(next>0 && following.y>first.y);
    return following.y-first.y;
}
static void check_layout_anchor(App *a,const CeWritingPosition *anchor) {
    SDL_FRect line; assert(rich_prepare(a,a->edit) && ce_rich_layout_caret(a->rich,(size_t)anchor->anchor,&line));
    assert(a->scroll_manual && SDL_fabsf(a->scroll-line.y-anchor->anchor_delta)<1);
    assert(a->edit->cursor==1 && a->edit->highlight1==7 && a->edit->highlight2==1);
}
static void test_writing_layout_controls(App *a) {
    assert(!a->column_width && !a->line_spacing);
    assert(SDL_SetWindowSize(a->window,1100,760));
    a->sidebar=false; a->sidebar_manual=true;
    char text[15000]="";
    const char *sentence="Along the coast, the path follows the water. 海岸的路随潮起落。 ";
    for(int i=0;i<150;i++) SDL_strlcat(text,sentence,sizeof text);
    reset_writing(a,text,CE_FORMAT_TEXT);
    a->edit->cursor=a->edit->highlight2=1; a->edit->highlight1=7;
    uint64_t revision=ce_document_revision(a->doc);
    char *published=publish_prepare(a,CE_PUBLISH_HTML); assert(published);
    const int levels[]={1,-1,0};
    const char *width_names[]={"栏宽：宽","栏宽：窄","栏宽：标准"};
    const char *spacing_names[]={"行距：宽松","行距：紧凑","行距：标准"};
    for(int viewport=0;viewport<2;viewport++) {
        if(viewport) { assert(SDL_SetWindowSize(a->window,320,640)); layout(a); }
        manual_editor_scroll(a,250);
        CeWritingPosition anchor={0}; assert(position_capture_anchor(a,&anchor) && anchor.anchor>0);
        float normal_width=a->editor_area.w,normal_pitch=wrapped_line_pitch(a);
        for(int i=0;i<3;i++) {
            layout_tool(a,ACT_COLUMN_WIDTH); assert(a->column_width==levels[i] && a->edit->has_focus);
            assert(!strcmp(writing_layout_label(a,ACT_COLUMN_WIDTH),width_names[i]));
            float w=a->editor_area.w;
            assert((i==0 && w>normal_width) || (i==1 && w<normal_width) || (i==2 && w==normal_width));
            assert(SDL_fabsf(2*a->editor_area.x+w-a->width)<1);
            check_layout_anchor(a,&anchor);
        }
        for(int i=0;i<3;i++) {
            layout_tool(a,ACT_LINE_SPACING); assert(a->line_spacing==levels[i]);
            assert(!strcmp(writing_layout_label(a,ACT_LINE_SPACING),spacing_names[i]));
            float pitch=wrapped_line_pitch(a);
            assert((i==0 && pitch>normal_pitch) || (i==1 && pitch<normal_pitch) || (i==2 && pitch==normal_pitch));
            check_layout_anchor(a,&anchor);
        }
    }

    /* A short phone uses two columns. Both settings fit full touch rows
     * and the menu stays open so the author can review each new value. */
    writing_key(a,SDLK_F,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    assert(a->focus); assert(SDL_SetWindowSize(a->window,320,320)); layout(a);
    layout_tap(a,a->focus_options_button); assert(a->focus_options_open);
    SDL_FRect width=focus_option_box(a,FOCUS_COLUMN_WIDTH),spacing=focus_option_box(a,FOCUS_LINE_SPACING);
    assert(width.w>=130 && width.h==44 && width.x>focus_option_box(a,0).x);
    assert(spacing.y+spacing.h<=a->height && spacing.x+spacing.w<=a->width);
    float focus_width=a->editor_area.w;
    layout_tap(a,width); assert(a->focus_options_open && a->column_width==1 && a->editor_area.w>focus_width);
    layout_tap(a,spacing); assert(a->focus_options_open && a->line_spacing==1);
    writing_key(a,SDLK_SPACE,0); assert(a->line_spacing==-1 && a->focus_options_open);
    writing_key(a,SDLK_RETURN,0); assert(!a->line_spacing);
    writing_key(a,SDLK_ESCAPE,0); assert(a->edit->has_focus && !a->focus_options_open);
    writing_key(a,SDLK_F,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); assert(!a->focus);
    layout_tool(a,ACT_COLUMN_WIDTH); layout_tool(a,ACT_COLUMN_WIDTH);

    /* A side-by-side preview keeps its own page and typography while the
     * manuscript rewraps. The HTML export and document bytes stay intact. */
    assert(SDL_SetWindowSize(a->window,1440,760)); layout(a);
    action(a,ACT_PREVIEW); assert(preview_visible(a) && preview_prepare(a));
    preview_return_to_writer(a); assert(a->edit->has_focus);
    SDL_FRect preview=a->preview.viewport; float height=ce_rich_layout_height(a->preview.layout),normal=a->editor_area.w;
    layout_tool(a,ACT_COLUMN_WIDTH); layout_tool(a,ACT_LINE_SPACING);
    assert(a->editor_area.w>normal && SDL_RectsEqualFloat(&preview,&a->preview.viewport));
    assert(preview_prepare(a) && ce_rich_layout_height(a->preview.layout)==height);
    char *after=publish_prepare(a,CE_PUBLISH_HTML); assert(after && !strcmp(after,published));
    free(published); free(after);
    assert(ce_document_revision(a->doc)==revision && !strcmp(ce_document_text(a->doc),text));
    action(a,ACT_PREVIEW);
    layout_tool(a,ACT_COLUMN_WIDTH); layout_tool(a,ACT_COLUMN_WIDTH);
    layout_tool(a,ACT_LINE_SPACING); layout_tool(a,ACT_LINE_SPACING);

    const char *bidi="مساء الخير\nA second line";
    reset_writing(a,bidi,CE_FORMAT_TEXT);
    assert(!rich_prepare(a,a->edit));
    int start=(int)(strchr(bidi,'\n')+1-bidi);
    SDL_FRect first,second;
    assert(EditBox_CaretRect(a->edit,0,&first) && EditBox_CaretRect(a->edit,start,&second));
    float bidi_pitch=second.y-first.y; assert(bidi_pitch>0);
    for(int i=0;i<3;i++) {
        layout_tool(a,ACT_LINE_SPACING); assert(!rich_prepare(a,a->edit));
        assert(EditBox_CaretRect(a->edit,0,&first) && EditBox_CaretRect(a->edit,start,&second));
        float pitch=second.y-first.y;
        assert((i==0 && pitch>bidi_pitch) || (i==1 && pitch<bidi_pitch) || (i==2 && pitch==bidi_pitch));
    }
}
