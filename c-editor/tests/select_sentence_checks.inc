static void select_sentence_via_tools(App *a,const char *sentence) {
    const char *text=ce_document_text(a->doc),*hit=strstr(text,sentence); assert(hit);
    size_t begin=(size_t)(hit-text),end=begin+strlen(sentence);
    uint64_t revision=ce_document_revision(a->doc);
    bool undo=ce_document_can_undo(a->doc),dirty=ce_document_is_modified(a->doc),focus=a->focus;
    writing_key(a,SDLK_T,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); assert(a->tools);
    for(int i=0;i<TOOLS_GROUP_COUNT && strcmp(tool_groups[a->tools_group].name,"编辑");i++) writing_key(a,SDLK_TAB,0);
    assert(!strcmp(tool_groups[a->tools_group].name,"编辑") && tool_state(a,ACT_SELECT_SENTENCE)==TOOL_OFF);
    writing_key(a,SDLK_HOME,0);
    for(int i=0;i<tools_count(a->tools_group) && tools_action(a->tools_group,a->tools_selected)!=ACT_SELECT_SENTENCE;i++)
        writing_key(a,SDLK_RIGHT,0);
    assert(tools_action(a->tools_group,a->tools_selected)==ACT_SELECT_SENTENCE);
    writing_key(a,SDLK_RETURN,0);
    size_t first,last; get_selection(a,&first,&last);
    assert(!a->tools && a->edit->has_focus && a->focus==focus && first==begin && last==end);
    assert(ce_document_revision(a->doc)==revision && ce_document_can_undo(a->doc)==undo && ce_document_is_modified(a->doc)==dirty);
}

static void test_select_sentence(App *a) {
    const char chinese[]="昨晚收工。　「潮来了！」  今晚停航。\n另一段。";
    reset_writing(a,chinese,CE_FORMAT_TEXT);
    assert(!a->focus);
    a->edit->highlight1=(int)strlen(chinese);
    a->edit->highlight2=a->edit->cursor=(int)strlen("昨晚收工。　「潮");
    char *before=ce_document_export_json(a->doc); assert(before);
    select_sentence_via_tools(a,"「潮来了！」");
    select_sentence_via_tools(a,"「潮来了！」");
    writing_input(a,"潮退了。");
    assert(!strcmp(ce_document_text(a->doc),"昨晚收工。　潮退了。  今晚停航。\n另一段。"));
    writing_key(a,SDLK_Z,SDL_KMOD_CTRL); expect_snapshot(a,before); free(before);
    /* Inter-sentence whitespace belongs to the next sentence when locating
     * the caret, and remains in the manuscript when replacing that sentence. */
    a->edit->cursor=(int)strlen("昨晚收工。　「潮来了！」");
    a->edit->highlight1=a->edit->highlight2=-1;
    select_sentence_via_tools(a,"今晚停航。");

    reset_writing(a,"<p>Before. Dr. <strong>Lin</strong> measured <em>3.14</em> cm. After.</p>",CE_FORMAT_HTML);
    const char *text=ce_document_text(a->doc),*number=strstr(text,"3.14"); assert(number);
    a->edit->cursor=(int)(number-text)+2;
    before=ce_document_export_json(a->doc); assert(before);
    writing_key(a,SDLK_F,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); assert(a->focus);
    select_sentence_via_tools(a,"Dr. Lin measured 3.14 cm.");
    writing_input(a,"Revised."); assert(!strcmp(ce_document_text(a->doc),"Before. Revised. After."));
    writing_key(a,SDLK_Z,SDL_KMOD_GUI); expect_snapshot(a,before); free(before);
    writing_key(a,SDLK_F,SDL_KMOD_CTRL|SDL_KMOD_SHIFT); assert(!a->focus);

    reset_writing(a,"Before.\n\nAfter.",CE_FORMAT_TEXT);
    a->edit->cursor=(int)strlen("Before.\n");
    uint64_t revision=ce_document_revision(a->doc);
    action(a,ACT_SELECT_SENTENCE);
    size_t first,last; get_selection(a,&first,&last);
    assert(first==last && a->edit->cursor==(int)strlen("Before.\n") && ce_document_revision(a->doc)==revision);
    char *active=a->active; a->active=NULL; a->edit->cursor=1;
    assert(tool_state(a,ACT_SELECT_SENTENCE)==TOOL_DISABLED);
    action(a,ACT_SELECT_SENTENCE); get_selection(a,&first,&last);
    assert(first==last && a->edit->cursor==1 && ce_document_revision(a->doc)==revision);
    a->active=active;
}
