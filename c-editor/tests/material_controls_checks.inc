static void toggle_material_with_menu(App *a) {
    focus_key(a,SDLK_T,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); assert(a->tools);
    for(int i=0;i<TOOLS_GROUP_COUNT && strcmp(tool_groups[a->tools_group].name,"文章");i++) focus_key(a,SDLK_TAB,0);
    assert(!strcmp(tool_groups[a->tools_group].name,"文章"));
    focus_key(a,SDLK_HOME,0);
    for(int i=0;i<tools_count(a->tools_group) && tools_action(a->tools_group,a->tools_selected)!=ACT_MATERIAL;i++)
        focus_key(a,SDLK_RIGHT,0);
    assert(tools_action(a->tools_group,a->tools_selected)==ACT_MATERIAL);
    focus_key(a,SDLK_RETURN,0); assert(!a->tools);
}
static void material_controls_checks(App *a) {
    const char *notes[]={"material-body.txt","material-other-folder.txt","material-other-tag.txt","material-other-status.txt"};
    CeArticleInfo original=a->article_info;
    a->article_info.material=false; a->article_info.pinned=true; a->article_info.status=1;
    SDL_strlcpy(a->article_info.folder,"田野资料",sizeof a->article_info.folder);
    SDL_strlcpy(a->article_info.tags,"material-control",sizeof a->article_info.tags);
    assert(manager_save_info(a));
    for(size_t i=0;i<SDL_arraysize(notes);i++) {
        CeArticleInfo info=a->article_info; info.material=i!=0; info.pinned=false;
        if(i==1) SDL_strlcpy(info.folder,"其他",sizeof info.folder);
        if(i==2) SDL_strlcpy(info.tags,"unrelated",sizeof info.tags);
        if(i==3) info.status=0;
        assert(note_store_upsert(&a->store,notes[i],"A note",6)==NOTE_OK);
        assert(ce_writing_article_set(&a->writing_store,notes[i],&info));
    }
    assert(refresh_files(a) && tool_state(a,ACT_MATERIAL)==TOOL_OFF);
    char *before=publish_prepare(a,CE_PUBLISH_HTML); assert(before);
    uint64_t rev=ce_document_revision(a->doc);
    a->edit->cursor=a->edit->highlight2=1; a->edit->highlight1=5;
    toggle_material_with_menu(a); manager_load_article(a);
    assert(a->article_info.material && tool_state(a,ACT_MATERIAL)==TOOL_ON);
    assert(a->edit->cursor==1 && a->edit->highlight1==5 && a->edit->highlight2==1 && a->edit->has_focus);
    size_t row=article_find_row(&a->files,a->visible_files,a->visible_count,a->active);
    assert(row<a->visible_count && a->visible_files[row].material);
    char detail[384]; article_row_detail(a,&a->visible_files[row],detail);
    assert(!strcmp(detail,"素材稿 · 置顶 · 待修改 · 田野资料"));
    assert(SDL_SetWindowSize(a->window,320,640)); a->sidebar=a->sidebar_manual=true; layout(a);
    a->sidebar_scroll=row*ARTICLE_ROW_HEIGHT;
    screenshot(a,a->notes_root,"material-sidebar");

    SDL_strlcpy(a->folder_filter,a->article_info.folder,sizeof a->folder_filter);
    SDL_strlcpy(a->tag_filter,a->article_info.tags,sizeof a->tag_filter);
    a->status_filter=(int)a->article_info.status+1;
    assert(manager_filter_files(a) && a->visible_count==2 && a->visible_files[0].pinned);
    manager_show(a,0); manager_layout(a);
    SDL_FRect filter=a->manager_buttons[MAN_MATERIAL_FILTER];
    assert(filter.h>=44 && filter.w>=100 && filter.y+filter.h<=a->manager_area.y+a->manager_area.h);
    focus_key(a,SDLK_M,0); assert(a->material_filter==1 && a->visible_count==1);
    assert(!strcmp(a->files.names[a->visible_files[0].file],notes[0]));
    focus_key(a,SDLK_M,SDL_KMOD_CTRL);
    SDL_Event repeat={0}; repeat.type=SDL_EVENT_KEY_DOWN; repeat.key.key=SDLK_M; repeat.key.repeat=true;
    assert(SDL_AppEvent(a,&repeat)==SDL_APP_CONTINUE && a->material_filter==1);
    focus_tap(a,filter);
    assert(a->material_filter==2 && a->visible_count==1 && a->visible_files[0].material);
    assert(!strcmp(a->files.names[a->visible_files[0].file],a->active));
    article_row_detail(a,&a->visible_files[0],detail); assert(!strcmp(detail,"素材稿 · 置顶 · 待修改"));
    focus_key(a,SDLK_ESCAPE,0);
    toggle_material_with_menu(a);
    assert(!a->article_info.material && a->visible_count==0 && !strcmp(a->active,"managed.json"));
    assert(ce_document_revision(a->doc)==rev && a->edit->cursor==1 && a->edit->highlight1==5 && a->edit->highlight2==1);
    char *after=publish_prepare(a,CE_PUBLISH_HTML); assert(after && !strcmp(before,after)); free(before); free(after);
    manager_show(a,0); manager_layout(a); focus_tap(a,a->manager_buttons[MAN_CLEAR_FILTER]);
    assert(!*a->folder_filter && !*a->tag_filter && !a->status_filter && !a->material_filter);
    assert(article_find_row(&a->files,a->visible_files,a->visible_count,a->active)<a->visible_count);
    manager_close(a);
    for(size_t i=0;i<SDL_arraysize(notes);i++) assert(note_store_delete(&a->store,notes[i])==NOTE_OK);
    assert(refresh_files(a)); a->article_info=original; assert(manager_save_info(a));
    a->edit->highlight1=a->edit->highlight2=-1;
    assert(SDL_SetWindowSize(a->window,1100,760)); layout(a);
}
