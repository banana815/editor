static void preview_chrome_checks(App *a,const char *root) {
    BlogPreview *p=&a->preview;
    assert(!preview_visible(a) && a->active);
    int old_w,old_h; assert(SDL_GetWindowSize(a->window,&old_w,&old_h));
    bool was_sidebar=a->sidebar,was_manual=a->sidebar_manual,was_mobile=p->mobile,was_explicit=p->preset_explicit;
    bool was_dark=a->dark;
    const struct { int w,h; bool mobile,stack; } screens[]={
        {320,568,true,true},{390,844,true,true},{320,220,true,false},
        {1100,760,true,false},{1118,760,true,false},{1120,760,false,false},{1800,900,false,false}
    };
    a->sidebar=false; a->sidebar_manual=true;
    uint64_t revision=ce_document_revision(a->doc);
    for(size_t n=0;n<SDL_arraysize(screens);n++) {
        p->preset_explicit=false;
        assert(SDL_SetWindowSize(a->window,screens[n].w,screens[n].h)); layout(a);
        if(screens[n].h==220) manual_editor_scroll(a,100000);
        SDL_FRect writer=a->editor_area; float writer_scroll=a->scroll;
        action(a,ACT_PREVIEW); draw(a);
        assert(preview_visible(a) && p->valid && !p->choose_initial && !p->preset_explicit);
        assert(p->mobile==screens[n].mobile && preview_stacked(a)==screens[n].stack);
        SDL_FRect page=p->viewport;
        assert(page.x>=p->area.x && page.x+page.w<=p->area.x+p->area.w && page.y+page.h<=p->area.y+p->area.h);
        assert(SDL_fabsf(page.w-(p->mobile?390.0f:720.0f)*p->scale)<.01f);
        const char *labels[]={"桌面","手机","导出 HTML","关闭"};
        for(int i=0;i<4;i++) {
            SDL_FRect b=p->buttons[i]; int width;
            assert(TTF_GetStringSize(a->ui_font,labels[i],0,&width,NULL));
            assert(b.h>=44 && b.w>=44 && width+8<=b.w && b.y+b.h<=page.y);
            assert(b.x>=p->area.x && b.x+b.w<=p->area.x+p->area.w);
            for(int j=i+1;j<4;j++) {
                SDL_FRect other=p->buttons[j];
                /* Hit testing uses half-open boxes; adjoining segment edges are shared. */
                assert(b.x+b.w<=other.x || other.x+other.w<=b.x ||
                       b.y+b.h<=other.y || other.y+other.h<=b.y);
            }
        }
        SDL_FRect alternate=p->buttons[p->mobile?0:1],close=p->buttons[3];
        pointer(a,SDL_EVENT_MOUSE_BUTTON_DOWN,alternate.x+12,alternate.y+24);
        pointer(a,SDL_EVENT_MOUSE_BUTTON_UP,close.x+8,close.y+24);
        assert(preview_visible(a) && p->mobile==screens[n].mobile && !p->preset_explicit);
        if(screens[n].h==220) {
            assert(preview_short_reader(a) && p->area.y==0 && p->area.h==a->height-PREVIEW_SHORT_FOOTER_HEIGHT);
            assert(SDL_RectsEqualFloat(&writer,&a->editor_area) && a->scroll==writer_scroll);
            assert(!a->focus_button.w && !a->outline_button.w && !a->tools_button.w && !a->library_button.w && !a->picker_title_button.w);
            for(size_t j=0;j<SDL_arraysize(a->buttons);j++) assert(!a->buttons[j].box.w);
            CeBlockInfo body; SDL_FRect first;
            assert(ce_document_block_info(p->document,1,&body) && ce_rich_layout_caret(p->layout,body.start,&first));
            preview_scroll_by(a,(24+first.y-p->scroll)*p->scale);
            const char *bytes=ce_document_text(p->document);
            int visible_lines=0; float last_y=-FLT_MAX;
            for(size_t k=body.start;k<body.end;k++) {
                if(((unsigned char)bytes[k]&0xc0)==0x80) continue;
                SDL_FRect caret; assert(ce_rich_layout_caret(p->layout,k,&caret));
                float y=(24+caret.y-p->scroll)*p->scale;
                if(y>=-.01f && y+caret.h*p->scale<=page.h+.01f && caret.y!=last_y) {
                    last_y=caret.y; visible_lines++;
                }
            }
            assert(visible_lines>=3);
            screenshot(a,root,"preview-controls-short");
        }
        if(n==0) screenshot(a,root,"preview-controls-phone");
        if(n==6) {
            a->dark=true; screenshot(a,root,"preview-controls-desktop-dark"); a->dark=was_dark;
        }
        if(n==3) {
            /* The pane resizes mid-read, then a manual choice persists across reopening. */
            assert(SDL_SetWindowSize(a->window,1800,900)); layout(a);
            assert(p->mobile && !p->preset_explicit);
            SDL_FRect desktop=p->buttons[0];
            click(a,desktop.x+10,desktop.y+20); draw(a);
            assert(p->valid && !p->mobile && p->preset_explicit);
            action(a,ACT_PREVIEW);
            assert(SDL_SetWindowSize(a->window,320,568)); layout(a); action(a,ACT_PREVIEW); draw(a);
            assert(p->valid && !p->mobile && p->preset_explicit && p->width==720);
        }
        action(a,ACT_PREVIEW); assert(!preview_visible(a));
        if(screens[n].h==220) {
            assert(a->sidebar_area.y==98 && a->tools_button.w>0 && a->library_button.w>0);
            assert(SDL_RectsEqualFloat(&writer,&a->editor_area) && a->scroll==writer_scroll);
            for(size_t j=0;j<SDL_arraysize(a->buttons);j++) assert(a->buttons[j].box.w>0);
        }
    }
    assert(ce_document_revision(a->doc)==revision);
    a->sidebar=was_sidebar; a->sidebar_manual=was_manual;
    p->mobile=was_mobile; p->preset_explicit=was_explicit;
    assert(SDL_SetWindowSize(a->window,old_w,old_h)); layout(a);
}
static void preview_chrome_error_checks(App *a,const char *root) {
    BlogPreview *p=&a->preview;
    assert(preview_visible(a) && !preview_prepare(a));
    char original[sizeof p->error]; SDL_strlcpy(original,p->error,sizeof original);
    /* Publish diagnostics can include long source paths and URLs. Check that
     * the final line is reachable while all four controls retain their roles. */
    p->error[0]=0;
    for(int i=0;i<5;i++) SDL_strlcat(p->error,"无法读取文章中的本地图片。请检查资料库中的图片文件和原始引用记录。",sizeof p->error);
    assert(SDL_SetWindowSize(a->window,320,320)); layout(a); draw(a);
    int height=0;
    assert(p->error_detail && TTF_GetTextSize(p->error_detail,NULL,&height) && height>p->error_view.h);
    SDL_FRect error=p->error_view; SDL_Event wheel; SDL_zero(wheel);
    wheel.type=SDL_EVENT_MOUSE_WHEEL; wheel.wheel.mouse_x=error.x+4; wheel.wheel.mouse_y=error.y+4;
    wheel.wheel.y=-20;
    assert(SDL_AppEvent(a,&wheel)==SDL_APP_CONTINUE && SDL_fabsf(p->error_scroll+error.h-height)<1);
    wheel.wheel.direction=SDL_MOUSEWHEEL_FLIPPED;
    assert(SDL_AppEvent(a,&wheel)==SDL_APP_CONTINUE && p->error_scroll==0);
    SDL_FRect export=p->buttons[2];
    click(a,export.x+export.w/2,export.y+export.h/2);
    assert(!a->export_job && preview_visible(a) && !p->valid);
    screenshot(a,root,"preview-error-phone");
    SDL_strlcpy(p->error,original,sizeof p->error); draw(a);
    assert(p->error_scroll==0 && !strcmp(p->error_detail->text,original));
}
