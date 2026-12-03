static void heading_fixture(App *a,const char *name,const char *html) {
    CeDocument *doc=ce_document_new();
    assert(doc && ce_document_import(doc,html,CE_FORMAT_HTML,NULL,0));
    char *json=ce_document_export_json(doc); assert(json);
    fixture(a,name,json); free(json); ce_document_free(doc);
    assert(refresh_files(a)); open_note(a,name); assert(!strcmp(a->active,name));
}
static void heading_outline(App *a) {
    if(outline_is_visible(a)) outline_close(a,true);
    outline_toggle(a); assert(a->outline_keyboard && outline_is_visible(a));
}
static void fold_heading(App *a,size_t index) {
    OutlineView *v=&a->outline_view;
    for(size_t row=0;row<v->count;row++) if(v->visible[row]==index) {
        assert(!v->folded[index]); outline_toggle_fold(a,row); return;
    }
    assert(!"heading unexpectedly hidden before folding");
}
static void check_heading_picker(App *a) {
    assert(SDL_SetWindowSize(a->window,920,460)); layout(a);
    char html[3000]="<h1>内港</h1><p>岸边书稿</p><h2>东线</h2><h3>夜航 Echo.md</h3>"
        "<p>现地记录</p><h2>中线</h2><h1>外港</h1><h2>西线</h2><h3>夜航 Echo.md</h3>"
        "<h1>附录</h1><h2>索引</h2>";
    for(int i=0;i<18;i++) {
        char line[64]; SDL_snprintf(line,sizeof line,"<h1>补记 %d</h1><p>岸</p>",i+1);
        assert(SDL_strlcat(html,line,sizeof html)<sizeof html);
    }
    assert(SDL_strlcat(html,"<h1>海雾与甲板</h1><h1>海雾 甲板日志</h1>"
                            "<h1>谈海雾 甲板</h1><h1>海雾 甲板</h1><p>末段</p>",sizeof html)<sizeof html);
    heading_fixture(a,"heading-search.json",html);
    char *original=ce_document_export_json(a->doc); assert(original);
    size_t at=ce_document_length(a->doc); assert(edit_replace(a,at,at,"未保存")); sync_view(a); mark_changed(a);
    size_t first,first_end,second,second_end;
    assert(ce_document_find(a->doc,"夜航 Echo.md",0,false,&first,&first_end));
    assert(ce_document_find(a->doc,"夜航 Echo.md",first_end,false,&second,&second_end) && second>first);
    size_t start,end; assert(ce_document_find(a->doc,"岸边书稿",0,false,&start,&end));
    a->edit->highlight1=(int)start; a->edit->highlight2=a->edit->cursor=(int)end;
    uint64_t content_revision=ce_document_content_revision(a->doc);
    const char *previous=ce_history_peek(&a->history,-1); assert(previous);
    char *prior_article=copy_string(previous); assert(prior_article);
    heading_outline(a);
    OutlineView *v=&a->outline_view; assert(v->index.count==31);
    fold_heading(a,1); fold_heading(a,5); fold_heading(a,0); fold_heading(a,4); fold_heading(a,7);
    key(a,SDLK_END,0);
    size_t selected=v->selected,ordinal=v->visible[selected]; float scroll=a->sidebar_scroll;
    assert(scroll>0); key(a,SDLK_F,SDL_KMOD_CTRL);
    assert(a->prompt_mode==PROMPT_HEADING_PICKER && a->picker_count==31 && a->picker_files[a->picker_selected]==ordinal);
    picker_text(a,"夜航",true); assert(a->prompt->composition_snapshot && a->picker_count==2);
    key(a,SDLK_DOWN,0); key(a,SDLK_RETURN,0); assert(a->prompt_mode==PROMPT_HEADING_PICKER && a->prompt->composition_snapshot);
    key(a,SDLK_ESCAPE,0); assert(a->prompt_mode==PROMPT_HEADING_PICKER && !a->prompt->composition_snapshot);
    key(a,SDLK_ESCAPE,0);
    assert(a->prompt_mode==PROMPT_NONE && a->outline_keyboard && v->selected==selected && a->sidebar_scroll==scroll);
    assert(a->edit->highlight1==(int)start && a->edit->highlight2==(int)end && a->edit->cursor==(int)end);
    assert(v->folded[0] && v->folded[4] && v->folded[7]);

    key(a,SDLK_F,SDL_KMOD_GUI); picker_text(a,"岸边书稿",false);
    assert(a->prompt_mode==PROMPT_HEADING_PICKER && !a->picker_count); key(a,SDLK_RETURN,0);
    assert(a->prompt_mode==PROMPT_HEADING_PICKER);
    char too_long[300]; memset(too_long,'x',sizeof too_long-1); too_long[sizeof too_long-1]=0;
    EditBox_SelectAll(a->prompt); picker_text(a,too_long,false);
    assert(!a->picker_count && a->prompt_error[0]);
    EditBox_SelectAll(a->prompt); picker_text(a,"海雾 甲板",false);
    const size_t ranked[]={30,28,29,27};
    assert(a->picker_count==SDL_arraysize(ranked) && !memcmp(a->picker_files,ranked,sizeof ranked));
    EditBox_SelectAll(a->prompt); picker_text(a,"航 .md",false);
    assert(!a->prompt_error[0] && a->picker_count==2 && a->picker_files[0]==2 && a->picker_files[1]==6);
    assert(!a->picker_history_buttons[0].w && !a->picker_history_buttons[1].w);
    key(a,SDLK_DOWN,0); key(a,SDLK_KP_ENTER,0);
    assert(a->prompt_mode==PROMPT_NONE && !a->outline_keyboard && a->edit->has_focus && a->edit->cursor==(int)second);
    assert(a->edit->highlight1<0 && a->edit->highlight2<0);
    assert(v->folded[0] && v->folded[1] && !v->folded[4] && !v->folded[5] && v->folded[7]);
    assert(ce_document_content_revision(a->doc)==content_revision && ce_document_is_modified(a->doc));
    assert(!strcmp(a->active,"heading-search.json") && !strcmp(ce_history_peek(&a->history,-1),prior_article));
    key(a,SDLK_P,SDL_KMOD_CTRL);
    assert(a->prompt_mode==PROMPT_PICKER && a->picker_history_buttons[0].w>0);
    key(a,SDLK_ESCAPE,0);
    action(a,ACT_UNDO);
    char *after=ce_document_export_json(a->doc);
    assert(after && !strcmp(original,after)); free(after); free(original); free(prior_article);

    heading_fixture(a,"no-heading.json","<p></p>");
    heading_outline(a); key(a,SDLK_F,SDL_KMOD_CTRL);
    assert(a->prompt_mode==PROMPT_HEADING_PICKER && !a->picker_count);
    key(a,SDLK_RETURN,0); assert(a->prompt_mode==PROMPT_HEADING_PICKER);
    key(a,SDLK_ESCAPE,0); assert(a->outline_keyboard && !ce_document_is_modified(a->doc));
}
