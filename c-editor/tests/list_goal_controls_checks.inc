static void goal_value(App *a,const char *number,bool words) {
    assert(a->manager_open && a->prompt_mode!=PROMPT_NONE && a->prompt->has_focus);
    focus_key(a,words?SDLK_DOWN:SDLK_UP,0);
    assert(a->prompt_goal_words==words && EditBox_SetText(a->prompt,number));
    focus_key(a,SDLK_RETURN,0); assert(a->prompt_mode==PROMPT_NONE && a->manager_open && !a->edit->has_focus);
    manager_layout(a);
}
static void use_goal_catalog(App *a,const char *source) {
    assert(note_store_upsert(&a->writing_store.catalog_store,"catalog.json",source,strlen(source))==NOTE_OK);
    ce_writing_store_close(&a->writing_store); assert(manager_ready(a));
}
static void list_goal_controls_checks(App *a) {
    const char *folder="海岸目标组";
    const char *names[]={"goal-body.txt","goal-research.txt","goal-invalid.json"};
    const char *bodies[]={"coast sunrise","海 湾 开","{bad"};
    for(size_t i=0;i<SDL_arraysize(names);i++) {
        CeArticleInfo info={.material=i==1};
        SDL_strlcpy(info.folder,folder,sizeof info.folder);
        assert(note_store_upsert(&a->store,names[i],bodies[i],strlen(bodies[i]))==NOTE_OK);
        assert(ce_writing_article_set(&a->writing_store,names[i],&info));
    }
    SDL_strlcpy(a->folder_filter,folder,sizeof a->folder_filter);
    a->edit->cursor=a->edit->highlight2=1; a->edit->highlight1=4;
    uint64_t revision=ce_document_revision(a->doc);
    assert(SDL_SetWindowSize(a->window,320,640)); layout(a);
    stats_panel_open(a); stats_panel_geometry(a);
    ListStatsPanel *p=&a->list_panel; SDL_FRect goal=p->buttons[STATS_GOAL];
    assert(list_stats_running(a) && !p->goal_editable && goal.x+goal.w<=a->manager_close.x);
    focus_tap(a,goal); assert(a->prompt_mode==PROMPT_NONE);
    stats_panel_finish(a); assert(p->goal_editable);
    for(int i=0;i<STATS_BUTTONS && p->focus!=STATS_GOAL;i++) focus_key(a,SDLK_TAB,0);
    assert(p->focus==STATS_GOAL); focus_key(a,SDLK_RETURN,0);
    assert(EditBox_SetText(a->prompt,"invalid"));
    focus_key(a,SDLK_RETURN,0); assert(a->prompt_mode!=PROMPT_NONE && *a->prompt_error);
    goal_value(a,"7",true);
    CeListStatsView view=list_stats_view(a,false);
    assert(view.goal_available && view.goal_words && view.goal_target==7 && view.goal_progress==2 && view.goal_skipped==1);
    assert(p->goal && strstr(p->goal->text,"文件夹正文目标") && strstr(p->goal->text,"已读正文 2 / 7 词") && strstr(p->goal->text,"跳过 1 篇正文"));
    focus_tap(a,p->buttons[STATS_ALL]); view=list_stats_view(a,true);
    assert(p->include_material && view.words==5 && view.goal_progress==2 && view.goal_skipped==1);
    screenshot(a,a->notes_root,"list-goal-folder-phone");
    focus_tap(a,goal); assert(a->prompt_mode!=PROMPT_NONE && !strcmp(a->prompt->text->text,"7") && a->prompt_goal_words);
    focus_tap(a,a->goal_unit_buttons[0]); assert(!a->prompt_goal_words && EditBox_SetText(a->prompt,"123"));
    focus_key(a,SDLK_ESCAPE,0); assert(a->manager_open && view.goal_target==list_stats_view(a,true).goal_target && p->include_material);
    focus_key(a,SDLK_ESCAPE,0); assert(a->edit->has_focus && a->edit->highlight1==4 && a->edit->highlight2==1);
    a->material_filter=2; stats_panel_open(a); assert(!p->buttons[STATS_GOAL].w && !p->goal);
    focus_key(a,SDLK_ESCAPE,0);
    a->material_filter=0; a->status_filter=1; stats_panel_open(a); assert(!p->buttons[STATS_GOAL].w && !p->goal);
    focus_key(a,SDLK_ESCAPE,0);
    a->status_filter=0; a->material_filter=1; stats_panel_open(a); stats_panel_finish(a);
    assert(p->goal_editable && list_stats_view(a,false).goal_target==7);
    focus_key(a,SDLK_ESCAPE,0); a->material_filter=0;

    *a->folder_filter=0;
    assert(SDL_SetWindowSize(a->window,1100,760)); layout(a);
    stats_panel_open(a); stats_panel_finish(a); stats_panel_geometry(a);
    focus_tap(a,p->buttons[STATS_GOAL]); goal_value(a,"123",false);
    view=list_stats_view(a,false);
    assert(view.goal_target==123 && !view.goal_words && view.goal_progress==view.characters);
    assert(p->goal && strstr(p->goal->text,"全库正文目标") && strstr(p->goal->text,"/ 123 字符"));
    screenshot(a,a->notes_root,"list-goal-library");
    focus_tap(a,p->buttons[STATS_GOAL]); goal_value(a,"0",false);
    assert(!list_stats_view(a,false).goal_target && p->goal && strstr(p->goal->text,"未设置"));
    focus_key(a,SDLK_ESCAPE,0);

    /* Open an actual legacy catalog whose target uses an unknown unit. The
     * editor must still show totals and preserve every byte on disk. */
    char *valid=NULL; size_t length;
    assert(note_store_read(&a->writing_store.catalog_store,"catalog.json",&valid,&length)==NOTE_OK);
    cJSON *catalog=cJSON_Parse(valid),*legacy=cJSON_Parse("{\"target\":42,\"unit\":\"pages\",\"opaque\":true}");
    cJSON *goals=cJSON_GetObjectItemCaseSensitive(catalog,"writingGoals");
    assert(catalog && legacy && cJSON_IsObject(goals) && cJSON_ReplaceItemInObjectCaseSensitive(goals,folder,legacy));
    char *old=cJSON_PrintUnformatted(catalog); cJSON_Delete(catalog); assert(old);
    use_goal_catalog(a,old);
    SDL_strlcpy(a->folder_filter,folder,sizeof a->folder_filter);
    stats_panel_open(a); stats_panel_finish(a);
    view=list_stats_view(a,false);
    assert(view.goal_available && view.goal_error && *view.goal_error && view.words==2 && view.skipped==1 && !p->goal_editable);
    assert(p->goal && strstr(p->goal->text,view.goal_error));
    focus_tap(a,p->buttons[STATS_GOAL]); assert(a->prompt_mode==PROMPT_NONE && a->manager_open);
    focus_key(a,SDLK_ESCAPE,0);
    char *untouched=NULL;
    assert(note_store_read(&a->writing_store.catalog_store,"catalog.json",&untouched,&length)==NOTE_OK && !strcmp(untouched,old));
    note_store_free(untouched); cJSON_free(old); use_goal_catalog(a,valid); note_store_free(valid);
    stats_panel_open(a); stats_panel_finish(a);
    assert(list_stats_view(a,false).goal_target==7);
    focus_tap(a,p->buttons[STATS_GOAL]); goal_value(a,"0",true);
    focus_tap(a,p->buttons[STATS_REFRESH]); NoteStore store=a->store; a->store=(NoteStore){0};
    stats_panel_finish(a); a->store=store;
    assert(*list_stats_view(a,false).error && !p->goal_editable);
    focus_tap(a,p->buttons[STATS_GOAL]); assert(a->prompt_mode==PROMPT_NONE);
    focus_key(a,SDLK_ESCAPE,0);
    *a->folder_filter=0; a->edit->highlight1=a->edit->highlight2=-1;
    for(size_t i=0;i<SDL_arraysize(names);i++) assert(note_store_delete(&a->store,names[i])==NOTE_OK);
    assert(refresh_files(a) && ce_document_revision(a->doc)==revision);
}
