static void article_navigation_checks(App *a) {
    enum { COUNT=43 };
    char name[64],selected[96],anchor[96];
    for(int i=0;i<COUNT;i++) {
        SDL_snprintf(name,sizeof name,"航线札记 %02d.json",i);
        const char *body=i==COUNT-1?"{\"type\":":"<p>沿着清晨的海岸继续记录。 Row text.</p>";
        assert(note_store_upsert(&a->store,name,body,strlen(body))==NOTE_OK);
    }
    *a->folder_filter=*a->tag_filter=0; a->status_filter=0;
    assert(refresh_files(a));
    assert(SDL_SetWindowSize(a->window,1100,660)); a->sidebar=a->sidebar_manual=true; layout(a);
    assert(load_saved_note(a,"航线札记 29.json")); layout(a);
    a->edit->highlight1=12; a->edit->cursor=a->edit->highlight2=3;
    int caret=a->edit->cursor;
    uint64_t revision=ce_document_revision(a->doc);
    focus_key(a,SDLK_L,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    ArticleNavigation *nav=&a->article_nav;
    assert(nav->keyboard && !a->edit->has_focus && a->sidebar_scroll>0);
    assert(!strcmp(a->files.names[a->visible_files[nav->selected].file],a->active));
    focus_key(a,SDLK_RETURN,0);
    assert(!nav->keyboard && a->edit->has_focus && a->edit->cursor==caret &&
           a->edit->highlight1==12 && a->edit->highlight2==3 && ce_document_revision(a->doc)==revision);
    focus_key(a,SDLK_L,SDL_KMOD_GUI|SDL_KMOD_SHIFT);
    focus_key(a,SDLK_DOWN,0); focus_key(a,SDLK_PAGEDOWN,0);
    SDL_strlcpy(selected,a->files.names[a->visible_files[nav->selected].file],sizeof selected);
    assert(strcmp(selected,a->active) && a->sidebar_scroll>0);
    size_t first=(size_t)(a->sidebar_scroll/ARTICLE_ROW_HEIGHT);
    SDL_strlcpy(anchor,a->files.names[a->visible_files[first].file],sizeof anchor);
    const char *ahead="001 earlier note.json";
    assert(note_store_upsert(&a->store,ahead,"One",3)==NOTE_OK && refresh_files(a));
    assert(!strcmp(a->files.names[a->visible_files[nav->selected].file],selected));
    first=(size_t)(a->sidebar_scroll/ARTICLE_ROW_HEIGHT);
    assert(!strcmp(a->files.names[a->visible_files[first].file],anchor));
    SDL_Event e={0}; e.type=SDL_EVENT_TEXT_INPUT; e.text.text="test"; e.text.windowID=SDL_GetWindowID(a->window);
    assert(SDL_AppEvent(a,&e)==SDL_APP_CONTINUE);
    focus_key(a,SDLK_BACKSPACE,0); focus_key(a,SDLK_B,SDL_KMOD_GUI);
    a->saving=true; focus_key(a,SDLK_RETURN,0); assert(nav->pending);
    focus_key(a,SDLK_UP,0); assert(!nav->pending);
    a->saving=false; article_list_tick(a);
    assert(ce_document_revision(a->doc)==revision && !strcmp(a->active,"航线札记 29.json"));
    focus_key(a,SDLK_END,0);
    assert(!strcmp(a->files.names[a->visible_files[nav->selected].file],"航线札记 42.json"));
    focus_key(a,SDLK_RETURN,0);
    assert(nav->keyboard && !a->edit->has_focus && ce_document_revision(a->doc)==revision);
    focus_key(a,SDLK_ESCAPE,0); assert(a->sidebar && a->edit->has_focus && !nav->keyboard);
    assert(a->edit->highlight1==12 && a->edit->highlight2==3);
    assert(SDL_SetWindowSize(a->window,390,650)); a->sidebar=false; layout(a);
    focus_key(a,SDLK_L,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    assert(article_list_visible(a) && !a->edit->has_focus);
    float x=a->sidebar_area.w+8,y=a->sidebar_area.y+90;
    finger(a,SDL_EVENT_FINGER_DOWN,x,y); finger(a,SDL_EVENT_FINGER_UP,x,y);
    assert(!article_list_visible(a) && !nav->keyboard && a->edit->has_focus);
    assert(a->edit->highlight1==12 && a->edit->highlight2==3);
    action(a,ACT_FOCUS);
    focus_key(a,SDLK_L,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    assert(a->focus && article_list_visible(a));
    focus_key(a,SDLK_DOWN,0);
    a->saving=true; focus_key(a,SDLK_RETURN,0); assert(nav->pending);
    a->saving=false; a->persistence_error=true; article_list_tick(a);
    assert(!nav->pending && !strcmp(a->active,"航线札记 29.json"));
    a->persistence_error=false;
    focus_key(a,SDLK_RETURN,0);
    assert(a->focus && a->edit->has_focus && !nav->keyboard && !strcmp(a->active,"航线札记 30.json"));
    action(a,ACT_FOCUS);
    assert(load_saved_note(a,"restored.json"));
    assert(note_store_delete(&a->store,ahead)==NOTE_OK);
    for(int i=0;i<COUNT;i++) {
        SDL_snprintf(name,sizeof name,"航线札记 %02d.json",i);
        assert(note_store_delete(&a->store,name)==NOTE_OK);
    }
    assert(refresh_files(a));
}
