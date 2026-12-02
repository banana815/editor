static void stats_panel_open(App *a) {
    focus_key(a,SDLK_T,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); assert(a->tools);
    for(int i=0;i<TOOLS_GROUP_COUNT && strcmp(tool_groups[a->tools_group].name,"文章");i++) focus_key(a,SDLK_TAB,0);
    focus_key(a,SDLK_END,0);
    for(int i=0;i<tools_count(a->tools_group) && tools_action(a->tools_group,a->tools_selected)!=ACT_LIST_STATS;i++)
        focus_key(a,SDLK_LEFT,0);
    assert(tools_action(a->tools_group,a->tools_selected)==ACT_LIST_STATS);
    focus_key(a,SDLK_RETURN,0); manager_layout(a);
    assert(!a->tools && a->manager_open && a->manager_mode==MANAGER_LIST_STATS && !a->edit->has_focus);
}
static void stats_panel_finish(App *a) {
    for(int i=0;i<16 && list_stats_running(a);i++) list_stats_tick(a);
    assert(!list_stats_running(a));
    manager_layout(a);
}
static void stats_panel_geometry(App *a) {
    ListStatsPanel *p=&a->list_panel;
    for(int i=0;i<STATS_BUTTONS;i++) {
        SDL_FRect button=p->buttons[i];
        if(i==STATS_GOAL && !list_stats_view(a,p->include_material).goal_available) { assert(!button.w); continue; }
        assert(button.x>=0 && button.x+button.w<=a->width && button.y>=0 && button.y+button.h<=a->height);
        assert(button.w>=44 && button.h>=44 && !SDL_HasRectIntersectionFloat(&p->body,&button));
    }
    for(int i=STATS_TEXT;i<STATS_REFRESH;i++) assert(p->buttons[i].x+p->buttons[i].w<p->buttons[i+1].x);
}
static void list_stats_panel_checks(App *a) {
    const char *files[]={"stats-live.txt","stats-material.txt","stats-skipped.json","stats-binary.txt"};
    const char *data[]={"saved","三\n格","{broken","x\0y"};
    for(size_t i=0;i<SDL_arraysize(files);i++) {
        CeArticleInfo info={.material=i==1 || i==3};
        SDL_strlcpy(info.tags,"list-stats-check",sizeof info.tags);
        assert(note_store_upsert(&a->store,files[i],data[i],i==3?3:strlen(data[i]))==NOTE_OK);
        assert(ce_writing_article_set(&a->writing_store,files[i],&info));
    }
    SDL_strlcpy(a->tag_filter,"list-stats-check",sizeof a->tag_filter);
    assert(refresh_files(a) && a->visible_count==4);
    open_note(a,files[0]);
    char draft[128]="one two";
    memset(draft+7,'\n',80); memcpy(draft+87,"A B",4);
    assert(edit_replace(a,0,ce_document_length(a->doc),draft)); sync_view(a); mark_changed(a);
    a->edit->cursor=a->edit->highlight2=1; a->edit->highlight1=4;
    manual_editor_scroll(a,100); float reading_position=a->scroll; assert(reading_position>0 && a->scroll_manual);
    uint64_t revision=ce_document_revision(a->doc);
    stats_panel_open(a); stats_panel_geometry(a);
    ListStatsPanel *p=&a->list_panel;
    CeListStatsView view=list_stats_view(a,false);
    assert(!view.checked && view.total==4 && list_stats_running(a) && !p->include_material);
    assert(p->scope && !strcmp(p->scope->text,"标签：list-stats-check"));
    assert(list_panel_hit(a,p->buttons[STATS_REFRESH].x+1,p->buttons[STATS_REFRESH].y+1)==STATS_BUTTONS);
    focus_key(a,SDLK_TAB,0); assert(p->focus==STATS_ALL);
    focus_key(a,SDLK_TAB,0); assert(p->focus==STATS_CLOSE);
    screenshot(a,a->notes_root,"list-stats-running");
    focus_tap(a,p->buttons[STATS_CLOSE]);
    assert(!a->manager_open && a->edit->has_focus && !a->list_scan.state);
    assert(a->edit->cursor==1 && a->edit->highlight1==4 && a->edit->highlight2==1);
    assert(a->scroll==reading_position && a->scroll_manual && ce_document_revision(a->doc)==revision);

    stats_panel_open(a); stats_panel_finish(a);
    view=list_stats_view(a,false);
    assert(!*view.error && view.checked==4 && view.total==4 && view.included==1 && view.skipped==1);
    assert(view.characters==8 && view.words==4 && view.paragraphs==2 && view.reading_minutes==1);
    assert(p->detail && strstr(p->detail->text,files[2]) && strstr(p->detail->text,"文稿格式无效"));
    screenshot(a,a->notes_root,"list-stats-desktop");
    /* Changing a file after the scan distinguishes scope switching from a fresh scan. */
    assert(note_store_upsert(&a->store,files[1],"updated",7)==NOTE_OK);
    focus_key(a,SDLK_RIGHT,0); assert(p->include_material && !list_stats_running(a));
    view=list_stats_view(a,true);
    assert(view.included==2 && view.skipped==2 && view.characters==10 && view.words==6 && view.paragraphs==4 && view.reading_minutes==1);
    assert(p->detail && strstr(p->detail->text,files[3]) && strstr(p->detail->text,"含二进制内容"));
    assert(SDL_SetWindowSize(a->window,320,640)); layout(a); manager_layout(a); stats_panel_geometry(a);
    screenshot(a,a->notes_root,"list-stats-phone");
    focus_tap(a,p->buttons[STATS_REFRESH]); assert(list_stats_running(a) && p->include_material);
    stats_panel_finish(a); assert(list_stats_view(a,true).characters==15);
    focus_tap(a,p->buttons[STATS_TEXT]); assert(!p->include_material && list_stats_view(a,false).characters==8);

    /* A closed store produces a real fatal scan error. Restoring the handle
     * before retrying also proves the same panel can recover. */
    focus_tap(a,p->buttons[STATS_REFRESH]);
    NoteStore saved=a->store; a->store=(NoteStore){0}; stats_panel_finish(a); a->store=saved;
    view=list_stats_view(a,false); assert(*view.error && p->detail && !strcmp(p->detail->text,view.error));
    screenshot(a,a->notes_root,"list-stats-error");
    focus_tap(a,p->buttons[STATS_REFRESH]); stats_panel_finish(a); assert(!*list_stats_view(a,false).error);
    assert(SDL_SetWindowSize(a->window,320,230)); layout(a); manager_layout(a);
    focus_key(a,SDLK_END,0); assert(a->manager_scroll>0 && a->manager_scroll+p->body.h>=p->content_height-1);
    focus_key(a,SDLK_HOME,0); assert(!a->manager_scroll);
    float x=p->body.x+20,y=p->body.y+p->body.h-4;
    finger(a,SDL_EVENT_FINGER_DOWN,x,y); finger(a,SDL_EVENT_FINGER_MOTION,x,y-45); finger(a,SDL_EVENT_FINGER_UP,x,y-45);
    assert(a->manager_scroll>0 && !p->include_material && a->manager_open);
    focus_tap(a,p->buttons[STATS_REFRESH]); focus_key(a,SDLK_ESCAPE,0);
    assert(!a->manager_open && !a->list_scan.state && a->edit->has_focus && a->edit->highlight1==4);
    SDL_strlcpy(a->tag_filter,"list-stats-no-matches",sizeof a->tag_filter);
    assert(SDL_SetWindowSize(a->window,320,640)); layout(a);
    stats_panel_open(a); assert(!list_stats_running(a) && !list_stats_view(a,false).total);
    assert(p->detail && !strcmp(p->detail->text,"当前列表没有文章。"));
    screenshot(a,a->notes_root,"list-stats-empty");
    focus_tap(a,p->buttons[STATS_CLOSE]);
    *a->tag_filter=0; open_note(a,"managed.json");
    for(size_t i=0;i<SDL_arraysize(files);i++) assert(note_store_delete(&a->store,files[i])==NOTE_OK);
    assert(refresh_files(a)); assert(SDL_SetWindowSize(a->window,1100,760)); layout(a);
}
