static void save_excerpt_begin(App *a) {
    show_prompt(a,PROMPT_SAVE_EXCERPT);
    if(a->prompt_mode!=PROMPT_SAVE_EXCERPT) return;
    a->excerpt_revision=ce_document_content_revision(a->doc);
    SDL_strlcpy(a->excerpt_source,a->active,sizeof a->excerpt_source);
    char title[256];
    article_title(a->active,title);
    const char suffix[]=" 摘录.json";
    size_t keep=SDL_min(strlen(title),sizeof title-sizeof suffix);
    while(keep && ((unsigned char)title[keep]&0xc0)==0x80) keep--;
    memcpy(title+keep,suffix,sizeof suffix);
    EditBox_SetText(a->prompt,title);
    a->prompt->highlight1=0;
    a->prompt->highlight2=a->prompt->cursor=(int)strlen(title);
    layout(a); platform_web_input_request_focus();
}

static void save_excerpt_submit(App *a,const char *value) {
    if(!a->active || strcmp(a->active,a->excerpt_source) ||
       ce_document_content_revision(a->doc)!=a->excerpt_revision || a->selection_start>=a->selection_end) {
        message(a,"原稿或选区已改变，请重新选择摘录"); return;
    }
    const char *dot=strrchr(value,'.');
    size_t title_bytes=dot?(size_t)(dot-value):strlen(value);
    if(!ce_writing_characters(value,title_bytes) || (dot && SDL_strcasecmp(dot,".json"))) {
        message(a,"请输入标题或以 .json 结尾的文件名"); return;
    }
    char name[256];
    int written=SDL_snprintf(name,sizeof name,"%s%s",value,dot?"":".json");
    if(written<0 || (size_t)written>=sizeof name || !note_store_valid_json_name(name)) {
        message(a,"文件名无效或过长，请换一个名称"); return;
    }
    if(!manager_ready(a)) return;
    char *json=NULL;
    if(!ce_article_excerpt_document(a->doc,a->selection_start,a->selection_end,&a->library.library,
                                    &json,a->edit_error,sizeof a->edit_error)) {
        message(a,a->edit_error); return;
    }
    bool created=ce_writing_create_excerpt(&a->writing_store,&a->store,a->active,name,json);
    free(json);
    if(!created) { message(a,a->writing_store.error); return; }
    ce_positions_forget(&a->positions,name);
    ce_history_forget(&a->history,name);
    close_prompt(a);
    if(refresh_files(a)) {
        char status[320];
        SDL_snprintf(status,sizeof status,"已另存为 %s",name);
        passive_message(a,status);
    } else message(a,"摘录已保存，文章列表未能刷新");
    platform_persist(structure_persisted,a);
    layout(a); platform_web_input_request_focus();
}
