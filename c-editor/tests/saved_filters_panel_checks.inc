static void saved_filter_tap(App *a,SavedFilterControl control) {
    saved_filters_layout(a);
    assert(saved_filters_enabled(&a->saved_filters,control));
    focus_tap(a,a->saved_filters.controls[control]);
}
static void saved_filter_name(App *a,const char *name) {
    assert(a->prompt_mode==PROMPT_SAVED_FILTER_NAME && a->prompt->has_focus);
    assert(EditBox_SetText(a->prompt,name)); focus_key(a,SDLK_RETURN,0);
}
static void saved_filter_geometry(App *a) {
    saved_filters_layout(a);
    SavedFiltersPanel *p=&a->saved_filters;
    for(int i=FILTER_ADD;i<=FILTER_CLOSE;i++) {
        SDL_FRect b=p->controls[i];
        assert(b.w>=44 && b.h>=44 && b.x>=0 && b.y>=0 && b.x+b.w<=a->width && b.y+b.h<=a->height);
        for(int j=i+1;j<=FILTER_CLOSE;j++) assert(!SDL_HasRectIntersectionFloat(&b,&p->controls[j]));
    }
    assert(p->controls[FILTER_LIST].h>=SAVED_FILTER_ROW && p->detail_text);
}
static void saved_filters_controls_checks(App *a) {
    const char *name="写作组合 · 研究";
    SavedFiltersPanel *p=&a->saved_filters;
    CeWritingFilter original=saved_filters_current(a);
    CeWritingFilter combination={.folder="田野资料",.tag="人物",.status=2,.material=2};
    saved_filters_set_current(a,&combination);
    assert(manager_filter_files(a));
    assert(SDL_SetWindowSize(a->window,320,640)); layout(a);
    a->edit->cursor=a->edit->highlight2=1; a->edit->highlight1=5;
    uint64_t revision=ce_document_content_revision(a->doc);
    action(a,ACT_SAVED_FILTERS);
    assert(a->manager_open && a->manager_mode==MANAGER_SAVED_FILTERS && !p->list.count);
    saved_filter_geometry(a);
    assert(!saved_filters_enabled(p,FILTER_APPLY) && !saved_filters_enabled(p,FILTER_DELETE));
    assert(strstr(p->detail_text->text,"田野资料") && strstr(p->detail_text->text,"人物") && strstr(p->detail_text->text,"素材"));
    saved_filter_tap(a,FILTER_ADD); saved_filter_name(a,name);
    assert(a->prompt_mode==PROMPT_NONE && p->list.count==1);
    saved_filter_tap(a,FILTER_ADD); saved_filter_name(a,name);
    assert(a->prompt_mode==PROMPT_SAVED_FILTER_NAME && p->list.count==1);
    focus_key(a,SDLK_ESCAPE,0); assert(a->prompt_mode==PROMPT_NONE && a->manager_open);
    saved_filter_tap(a,FILTER_CLOSE);
    assert(!a->manager_open && a->edit->highlight1==5 && a->edit->highlight2==1);

    CeWritingFilter draft={.status=1,.material=1};
    saved_filters_set_current(a,&draft);
    assert(manager_filter_files(a));
    manager_show(a,0);
    manager_layout(a);
    a->manager_scroll=1000; manager_layout(a);
    float previous=a->manager_scroll;
    focus_tap(a,a->manager_buttons[MAN_SAVED_FILTERS]);
    assert(a->manager_mode==MANAGER_SAVED_FILTERS && p->return_manager);
    saved_filter_tap(a,FILTER_UPDATE);
    assert(p->confirm_update && p->focus==FILTER_CANCEL);
    focus_key(a,SDLK_RETURN,0);
    assert(!p->confirm_update && p->list.entries[0].filter.material==2);
    saved_filter_tap(a,FILTER_UPDATE); saved_filter_tap(a,FILTER_CONFIRM);
    assert(!p->confirm_update && p->list.entries[0].filter.material==1);
    focus_key(a,SDLK_ESCAPE,0);
    assert(a->manager_open && !a->manager_mode && a->manager_scroll==previous);
    manager_close(a);

    /* More rows than fit on a phone; dragging the list must not select or apply
     * the row under the release. A matching current filter starts in view. */
    CeWritingFilter long_filter={.status=2,.material=2};
    for(int i=0;i<20;i++) SDL_strlcat(long_filter.tag,"长标签",sizeof long_filter.tag);
    for(int i=0;i<18;i++) {
        char n[32]; SDL_snprintf(n,sizeof n,"素材-%02d",i);
        assert(ce_writing_filter_save(&a->writing_store,n,i==17?&combination:&long_filter,false));
    }
    saved_filters_set_current(a,&combination); assert(manager_filter_files(a));
    action(a,ACT_SAVED_FILTERS);
    saved_filter_geometry(a);
    assert(p->selected==p->list.count-1 && p->scroll>0);
    focus_key(a,SDLK_END,0);
    size_t last=p->selected;
    SDL_FRect rows=p->controls[FILTER_LIST];
    assert(last==p->list.count-1 && p->scroll>0);
    float scroll=p->scroll,x=rows.x+24,y=rows.y+18;
    finger(a,SDL_EVENT_FINGER_DOWN,x,y); finger(a,SDL_EVENT_FINGER_MOTION,x,y+80); finger(a,SDL_EVENT_FINGER_UP,x,y+80);
    assert(a->manager_open && p->scroll<scroll && p->selected==last);
    focus_key(a,SDLK_HOME,0); saved_filters_layout(a);
    rows=p->controls[FILTER_LIST];
    size_t next=saved_filters_row(p,rows.x+5,rows.y+SAVED_FILTER_ROW+8);
    assert(next<p->list.count && next!=p->selected);
    focus_tap(a,(SDL_FRect){rows.x+5,rows.y+SAVED_FILTER_ROW+5,12,12});
    assert(p->selected==next && p->focus==FILTER_LIST);
    assert(p->detail_height>p->controls[FILTER_DETAIL].h);
    focus_key(a,SDLK_TAB,0); assert(p->focus==FILTER_DETAIL);
    focus_key(a,SDLK_END,0); assert(p->detail_scroll>0 && p->selected==next);
    saved_filter_tap(a,FILTER_DELETE); assert(p->confirm_delete);
    focus_key(a,SDLK_ESCAPE,0); assert(!p->confirm_delete && p->list.count==19);
    saved_filter_tap(a,FILTER_DELETE); focus_key(a,SDLK_RIGHT,0); focus_key(a,SDLK_RETURN,0);
    assert(!p->confirm_delete && p->list.count==18);
    screenshot(a,a->notes_root,"saved-filters-phone");

    assert(SDL_SetWindowSize(a->window,1100,760)); layout(a); saved_filter_geometry(a);
    assert(p->controls[FILTER_ADD].y==p->controls[FILTER_DELETE].y);
    screenshot(a,a->notes_root,"saved-filters-desktop");
    focus_key(a,SDLK_HOME,0);
    assert(!strcmp(p->list.entries[p->selected].name,name));
    focus_key(a,SDLK_RETURN,0);
    assert(!a->manager_open && a->status_filter==1 && a->material_filter==1 && !*a->folder_filter && !*a->tag_filter);
    assert(a->edit->highlight1==5 && a->edit->highlight2==1 && ce_document_content_revision(a->doc)==revision);
    CeWritingFilterList remaining={0};
    assert(ce_writing_filters_list(&a->writing_store,&remaining));
    for(size_t i=0;i<remaining.count;i++) assert(ce_writing_filter_remove(&a->writing_store,remaining.entries[i].name));
    ce_writing_filters_free(&remaining);
    saved_filters_set_current(a,&original); assert(manager_filter_files(a));
    a->edit->highlight1=a->edit->highlight2=-1;
}
