static void preview_sidebar_checks(App *a) {
    preview_close(a);
    assert(SDL_SetWindowSize(a->window,390,844));
    a->outline=false; a->sidebar_manual=true;
    assert(note_store_create(&a->store,"preview-navigation.txt","row",3)==NOTE_OK && refresh_files(a));
    for(int shown=0;shown<=1;shown++) {
        a->sidebar=(bool)shown; layout(a);
        preview_toggle(a);
        assert(preview_visible(a) && a->preview.area.w==390 && !a->sidebar_area.w);
        SDL_FRect close=a->preview.buttons[3];
        click(a,close.x+close.w/2,close.y+close.h/2);
        assert(!preview_visible(a) && (a->sidebar_area.w>0)==(bool)shown);

        preview_toggle(a);
        SDL_FRect sidebar=a->buttons[0].box;
        assert(a->buttons[0].action==ACT_SIDEBAR && sidebar.w>0 && !a->sidebar_area.w);
        outline_test_finger(a,SDL_EVENT_FINGER_DOWN,sidebar.x+sidebar.w/2,sidebar.y+sidebar.h/2);
        outline_test_finger(a,SDL_EVENT_FINGER_UP,sidebar.x+sidebar.w/2,sidebar.y+sidebar.h/2);
        draw(a);
        assert(!preview_visible(a) && !a->outline && a->sidebar && a->sidebar_area.w>0);
        assert(article_at(a,12,a->sidebar_area.y+SIDEBAR_LIST_TOP+8)!=SIZE_MAX);
        assert(a->article_nav.keyboard);
        article_list_dismiss(a);
    }
    assert(SDL_SetWindowSize(a->window,1280,800)); a->sidebar=true; layout(a);
    preview_toggle(a);
    assert(a->preview.area.w>0 && a->preview.area.w<a->width);
    SDL_FRect sidebar=a->buttons[0].box;
    click(a,sidebar.x+sidebar.w/2,sidebar.y+sidebar.h/2);
    draw(a);
    assert(preview_visible(a) && !a->sidebar_area.w && a->preview.area.w<a->width);
}

static void preview_content_checks(App *a) {
    assert(a->active);
    CeDocument *original=a->doc;
    CeLibraryPanel library=a->library;
    bool focus=a->focus;
    preview_reset(a); a->focus=false;
    ce_library_panel_init(&a->library);
    a->doc=ce_document_new(); assert(a->doc);
    char html[23000]; size_t used=0;
    for(unsigned i=0;i<48;i++) {
        int n=snprintf(html+used,sizeof html-used,
            "<p>Passage %u. A paragraph with several visual lines at both proof widths. "
            "The river meets the stones in the same place after the lines wrap. "
            "<b>青山</b> and <a href=\"https://example.test/river\">the river</a>.</p>",i);
        assert(n>0 && (size_t)n<sizeof html-used); used+=(size_t)n;
    }
    assert(ce_document_import(a->doc,html,CE_FORMAT_HTML,NULL,0));
    uint64_t revision=ce_document_revision(a->doc);
    BlogPreview *p=&a->preview;
    p->open=true; p->mobile=false; p->viewport=(SDL_FRect){0,0,720,360}; p->scale=1;
    assert(preview_prepare(a) && p->links==48 && p->code==0 && p->images==0);
    CeDocument *validated=p->document;
    CeCitationPrepared *snapshot=p->snapshot;
    size_t generation=ce_rich_layout_generation(p->layout);
    for(int i=0;i<100;i++) assert(preview_prepare(a));
    assert(ce_rich_layout_generation(p->layout)==generation && p->document==validated && p->snapshot==snapshot);

    CeBlockInfo block; SDL_FRect line;
    assert(ce_document_block_info(p->document,26,&block));
    assert(ce_rich_layout_caret(p->layout,block.start+102,&line));
    p->scroll=24+line.y+5;
    float original_scroll=p->scroll;
    size_t anchor=ce_rich_layout_hit_test(p->layout,-FLT_MAX,p->scroll-24);
    for(int i=0;i<8;i++) {
        p->mobile=!p->mobile;
        assert(preview_prepare(a) && p->document==validated && p->snapshot==snapshot);
        assert(ce_rich_layout_generation(p->layout)==++generation);
        assert(p->anchor_valid && p->anchor_offset==anchor);
        assert(ce_rich_layout_caret(p->layout,anchor,&line));
        assert(SDL_fabsf(p->scroll-(24+line.y+p->anchor_delta))<.02f);
        if(!p->mobile) assert(SDL_fabsf(p->scroll-original_scroll)<.02f);
    }
    float size=TTF_GetFontSize(a->font);
    assert(TTF_SetFontSize(a->font,size+3) && preview_prepare(a));
    assert(p->document==validated && p->snapshot==snapshot && p->anchor_offset==anchor);
    assert(TTF_SetFontSize(a->font,size) && preview_prepare(a));
    assert(SDL_fabsf(p->scroll-original_scroll)<.02f);
    preview_scroll(a,240); assert(p->scroll>original_scroll+200);
    size_t next=ce_rich_layout_hit_test(p->layout,-FLT_MAX,p->scroll-24);
    p->mobile=true; assert(preview_prepare(a) && p->anchor_offset==next && next>anchor);
    p->viewport.h=ce_rich_layout_height(p->layout)+100;
    assert(preview_prepare(a) && p->scroll==0);
    p->viewport.h=360;
    assert(ce_document_revision(a->doc)==revision && !ce_document_is_modified(a->doc));

    uint64_t library_revision=p->library_revision;
    assert(!ce_library_panel_replace(&a->library,&a->library.library));
    assert(preview_prepare(a) && p->library_revision==library_revision && p->document==validated);
    CeZoteroLibrary replacement={0};
    assert(ce_library_panel_replace(&a->library,&replacement));
    assert(preview_prepare(a) && p->library_revision!=library_revision && p->anchor_valid && p->anchor_offset==next);
    assert(p->scroll>200);

    const char *prefix="新增段落。\nA new paragraph before the reading position.\n";
    size_t shifted=next+strlen(prefix);
    float delta=p->anchor_delta;
    assert(ce_document_insert(a->doc,0,prefix));
    assert(preview_prepare(a) && p->anchor_valid && p->anchor_offset==shifted);
    assert(ce_rich_layout_caret(p->layout,shifted,&line));
    assert(SDL_fabsf(p->scroll-(24+line.y+delta))<.02f);
    float passage=p->scroll;
    assert(ce_document_insert(a->doc,ce_document_length(a->doc)," after the passage"));
    assert(preview_prepare(a) && p->anchor_offset==shifted && SDL_fabsf(p->scroll-passage)<.02f);

    /* Two independent replacements leave neither side byte-identical. */
    assert(ce_document_insert(a->doc,0,"Start ") && ce_document_insert(a->doc,ce_document_length(a->doc)," end"));
    assert(preview_prepare(a) && !p->anchor_valid && p->scroll==passage);
    char *original_name=a->active; a->active="another-preview.json";
    assert(preview_prepare(a) && p->scroll==0 && !p->anchor_valid);
    a->active=original_name;
    assert(preview_prepare(a) && p->scroll==0);
    preview_scroll(a,300); assert(p->scroll==300);
    preview_close(a); assert(!p->document && !p->article);
    preview_toggle(a); assert(preview_prepare(a) && p->scroll==0 && !p->anchor_valid);
    preview_sidebar_checks(a);

    assert(ce_document_import(a->doc,"{\"type\":\"doc\",\"content\":[{\"type\":\"unknownAtom\"}]}",
                              CE_FORMAT_JSON,NULL,0));
    assert(!preview_prepare(a) && !p->valid && !p->document && *p->error);
    p->mobile=false; assert(!preview_prepare(a) && !p->valid && *p->error);
    preview_reset(a); assert(!p->layout && !p->document && !p->snapshot && !p->texture && !p->notes_root);
    ce_document_free(a->doc); a->doc=original;
    ce_library_panel_destroy(&a->library); a->library=library; a->focus=focus;
}
