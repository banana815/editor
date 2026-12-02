static void excerpt_prompt_from_menu(App *a) {
    key_editing(a,SDLK_T,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); assert(a->tools);
    for(int i=0;i<TOOLS_GROUP_COUNT && strcmp(tool_groups[a->tools_group].name,"文章");i++)
        key_editing(a,SDLK_TAB,0);
    assert(tool_state(a,ACT_SAVE_EXCERPT)==TOOL_OFF && !a->edit->has_focus);
    key_editing(a,SDLK_END,0);
    for(int i=0;i<tools_count(a->tools_group) && tools_action(a->tools_group,a->tools_selected)!=ACT_SAVE_EXCERPT;i++)
        key_editing(a,SDLK_LEFT,0);
    assert(tools_action(a->tools_group,a->tools_selected)==ACT_SAVE_EXCERPT);
    key_editing(a,SDLK_RETURN,0); assert(!a->tools && a->prompt_mode==PROMPT_SAVE_EXCERPT && a->prompt->has_focus);
}
static char *excerpt_read(NoteStore *s,const char *name) {
    char *bytes=NULL; size_t size;
    assert(note_store_read(s,name,&bytes,&size)==NOTE_OK);
    return bytes;
}
static void excerpt_submit(App *a,const char *name) {
    assert(a->prompt_mode==PROMPT_SAVE_EXCERPT && EditBox_SetText(a->prompt,name));
    key_editing(a,SDLK_RETURN,0);
}
static void test_save_excerpt(App *a) {
    const char *duplicate="截取重名.json",*target="海岸摘录.json";
    const char *collision="Existing, independent article";
    assert(note_store_create(&a->store,duplicate,collision,strlen(collision))==NOTE_OK);
    char html[8192]="<h2>原文开头 海岸 🌊</h2><p><strong>风起</strong> <em>tide</em> 海边还有风</p>";
    for(int i=0;i<46;i++) SDL_strlcat(html,"<p>天色已晚。沿着最后一班船的方向，山脊被阳光照亮。</p>",sizeof html);
    reset_editing(a,html,CE_FORMAT_HTML);
    char *saved=ce_document_export_json(a->doc); assert(saved);
    assert(note_store_upsert(&a->store,a->active,saved,strlen(saved))==NOTE_OK);
    CeArticleInfo original=a->article_info;
    a->article_info=(CeArticleInfo){.material=true,.goal=480,.goal_words=true,.pinned=true,.status=2};
    SDL_strlcpy(a->article_info.folder,"海湾",sizeof a->article_info.folder);
    SDL_strlcpy(a->article_info.tags,"素材,田野",sizeof a->article_info.tags);
    assert(manager_save_info(a) && ce_writing_article_set_synopsis(&a->writing_store,a->active,"私有提要"));
    const char *text=ce_document_text(a->doc);
    int split=(int)(strstr(text,"tide")-text)+4;
    assert(edit_replace(a,(size_t)split,(size_t)split,"s")); sync_view(a); mark_changed(a);
    text=ce_document_text(a->doc);
    int start=(int)(strstr(text,"海岸")-text),end=(int)(strstr(text," 海边")-text);
    char *live=ce_document_export_json(a->doc); assert(live && strcmp(live,saved));
    uint64_t revision=ce_document_revision(a->doc); assert(ce_document_is_modified(a->doc) && ce_document_can_undo(a->doc));
    tools_select(a,start,start); assert(tool_state(a,ACT_SAVE_EXCERPT)==TOOL_DISABLED);
    action(a,ACT_SAVE_EXCERPT); assert(a->prompt_mode==PROMPT_NONE);
    tools_select(a,end,start); assert(tool_state(a,ACT_SAVE_EXCERPT)==TOOL_OFF);
    SDL_Event ime; SDL_zero(ime); ime.type=SDL_EVENT_TEXT_EDITING; ime.edit.text="选词";
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && a->edit->composition_snapshot && tool_state(a,ACT_SAVE_EXCERPT)==TOOL_DISABLED);
    action(a,ACT_SAVE_EXCERPT); assert(a->prompt_mode==PROMPT_NONE && a->edit->composition_snapshot);
    assert(position_cancel_preedit(a) && a->edit->highlight1==end && a->edit->highlight2==start);
    EditBox_SetFocus(a->edit,false); action(a,ACT_TOOLS);
    assert(a->tools && tool_state(a,ACT_SAVE_EXCERPT)==TOOL_DISABLED); tools_set_open(a,false);
    EditBox_SetFocus(a->edit,true);
    assert(SDL_SetWindowSize(a->window,320,640)); layout(a);
    manual_editor_scroll(a,215); float reading=a->scroll; assert(a->scroll_manual && reading>0);
    size_t history_count=a->history.count;
    /* The dummy driver's clipboard is private to this test invocation. */
    bool private_clipboard=!strcmp(SDL_GetCurrentVideoDriver(),"dummy");
    if(private_clipboard) assert(SDL_SetClipboardText("Private clipboard sentinel"));
    excerpt_prompt_from_menu(a); assert(EditBox_SetText(a->prompt,"取消的摘录")); key_editing(a,SDLK_ESCAPE,0);
    char *missing=NULL; size_t length;
    assert(note_store_read(&a->store,"取消的摘录.json",&missing,&length)==NOTE_NOT_FOUND && a->edit->has_focus);
    assert(a->edit->cursor==start && a->edit->highlight1==end && a->edit->highlight2==start && a->scroll==reading);

    excerpt_prompt_from_menu(a);
    const char *blank_names[]={"　 ","　 .json"};
    for(size_t i=0;i<SDL_arraysize(blank_names);i++) {
        excerpt_submit(a,blank_names[i]);
        assert(a->prompt_mode==PROMPT_SAVE_EXCERPT && *a->prompt_error && a->prompt->has_focus);
        assert(note_store_read(&a->store,"　 .json",&missing,&length)==NOTE_NOT_FOUND);
    }
    excerpt_submit(a,"wrong.txt"); assert(a->prompt_mode!=PROMPT_NONE && *a->prompt_error);
    assert(note_store_read(&a->store,"wrong.txt",&missing,&length)==NOTE_NOT_FOUND);
    excerpt_submit(a,duplicate); assert(a->prompt_mode!=PROMPT_NONE && *a->prompt_error);
    char *bytes=excerpt_read(&a->store,duplicate); assert(!strcmp(bytes,collision)); note_store_free(bytes);
    /* A catalog write failure must roll back the new manuscript. */
    NoteStore catalog=a->writing_store.catalog_store;
    a->writing_store.catalog_store=(NoteStore){0};
    excerpt_submit(a,"海岸摘录"); a->writing_store.catalog_store=catalog;
    assert(a->prompt_mode!=PROMPT_NONE && *a->prompt_error);
    assert(note_store_read(&a->store,target,&missing,&length)==NOTE_NOT_FOUND);
    excerpt_submit(a,"海岸摘录"); assert(a->prompt_mode==PROMPT_NONE && a->edit->has_focus);
    assert(a->history.count==history_count && !strcmp(a->active,"editing.json") && a->scroll==reading && a->scroll_manual);
    assert(a->edit->cursor==start && a->edit->highlight1==end && a->edit->highlight2==start);
    assert(ce_document_revision(a->doc)==revision && ce_document_is_modified(a->doc));
    bytes=excerpt_read(&a->store,a->active); assert(!strcmp(bytes,saved)); note_store_free(bytes);
    char *current=ce_document_export_json(a->doc); assert(current && !strcmp(current,live)); free(current);
    bytes=excerpt_read(&a->store,target);
    CeDocument *clip=ce_document_new(); char error[256];
    assert(clip && ce_document_import(clip,bytes,CE_FORMAT_JSON,error,sizeof error)); note_store_free(bytes);
    assert(!strcmp(ce_document_text(clip),"海岸 🌊\n风起 tides") && ce_document_block_count(clip)==2);
    CeBlockInfo block; assert(ce_document_block_info(clip,0,&block) && block.kind==CE_BLOCK_HEADING && block.level==2);
    assert(ce_document_style_at(clip,strlen("海岸 🌊\n")).marks&CE_MARK_BOLD);
    assert(ce_document_style_at(clip,strlen("海岸 🌊\n风起 ")).marks&CE_MARK_ITALIC);
    ce_document_free(clip);
    CeArticleInfo info; assert(ce_writing_article_get(&a->writing_store,target,&info));
    assert(info.material && !strcmp(info.folder,"海湾") && !strcmp(info.tags,"素材,田野"));
    assert(!info.pinned && !info.status && !info.goal && !info.goal_words && !*ce_writing_article_synopsis(&a->writing_store,target));
    assert(!strcmp(ce_writing_article_synopsis(&a->writing_store,a->active),"私有提要") && a->article_info.goal==480);
    assert(article_find_row(&a->files,a->visible_files,a->visible_count,target)<a->visible_count);
    excerpt_prompt_from_menu(a); excerpt_submit(a,"Explicit copy.json"); assert(a->prompt_mode==PROMPT_NONE);
    bytes=excerpt_read(&a->store,"Explicit copy.json"); note_store_free(bytes);
    if(private_clipboard) {
        char *value=SDL_GetClipboardText(); assert(value && !strcmp(value,"Private clipboard sentinel")); SDL_free(value);
    }
    action(a,ACT_UNDO); current=ce_document_export_json(a->doc); assert(current && !strcmp(current,saved)); free(current);
    assert(!ce_document_can_undo(a->doc) && ce_document_can_redo(a->doc));
    action(a,ACT_REDO); current=ce_document_export_json(a->doc); assert(current && !strcmp(current,live)); free(current);
    free(saved); free(live);
    a->article_info=original; assert(manager_save_info(a));
    assert(ce_writing_article_set_synopsis(&a->writing_store,a->active,""));
    assert(SDL_SetWindowSize(a->window,1100,760)); layout(a);
}
