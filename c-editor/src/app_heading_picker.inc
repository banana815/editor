/* Heading ordinals always refer to the complete, current document outline. */
static unsigned heading_rank(const char *text,const CeOutlineEntry *entry,const TitleMatchQuery *query) {
    return title_match_rank(text+entry->start,entry->end-entry->start,query);
}

static void heading_picker_update(App *a) {
    OutlineView *v=&a->outline_view;
    uint64_t revision=ce_document_content_revision(a->doc);
    if(a->picker_revision==a->prompt->text_revision && a->picker_model==a->doc &&
       a->picker_content_revision==revision) return;
    picker_reset_query(a);
    if(!outline_refresh(a)) {
        a->picker_count=0;
        SDL_strlcpy(a->prompt_error,"无法读取本文大纲",sizeof a->prompt_error);
        return;
    }
    a->picker_model=a->doc; a->picker_content_revision=revision;
    if(!picker_reserve(a,v->index.count)) return;
    const char *input=a->prompt->text->text;
    a->picker_count=0;
    if(!input || !*input) {
        for(size_t i=0;i<v->index.count;i++) a->picker_files[i]=i;
        a->picker_count=v->index.count;
        size_t row=outline_section_row(a);
        if(row<v->count) {
            a->picker_selected=v->visible[row];
            a->picker_reveal_selection=true;
        }
        return;
    }

    TitleMatchQuery query;
    if(!title_match_prepare(&query,input)) {
        SDL_strlcpy(a->prompt_error,"搜索词过长，请截取标题中的几个词重试",sizeof a->prompt_error);
        return;
    }
    const char *text=ce_document_text(a->doc);
    size_t counts[PICKER_NO_MATCH]={0},next[PICKER_NO_MATCH];
    for(size_t i=0;i<v->index.count;i++) {
        unsigned rank=heading_rank(text,&v->index.entries[i],&query);
        if(rank<PICKER_NO_MATCH) ++counts[rank];
    }
    for(unsigned rank=0;rank<PICKER_NO_MATCH;rank++) {
        next[rank]=a->picker_count;
        a->picker_count+=counts[rank];
    }
    for(size_t i=0;i<v->index.count;i++) {
        unsigned rank=heading_rank(text,&v->index.entries[i],&query);
        if(rank<PICKER_NO_MATCH) a->picker_files[next[rank]++]=i;
    }
}

static void heading_picker_accept(App *a) {
    bool current=a->picker_model==a->doc && a->picker_content_revision==ce_document_content_revision(a->doc);
    picker_update(a);
    if(!current || a->picker_selected>=a->picker_count) return;
    size_t index=a->picker_files[a->picker_selected];
    OutlineView *v=&a->outline_view;
    if(index>=v->index.count) return;
    /* Only the accepted result needs exposing in the sidebar. Browsing and
     * cancelling a search leave the original folds and scroll position intact. */
    for(size_t parent=v->index.entries[index].parent;parent!=SIZE_MAX;parent=v->index.entries[parent].parent)
        v->folded[parent]=false;
    outline_visible(a);
    size_t row=0;
    while(row<v->count && v->visible[row]!=index) ++row;
    if(row==v->count) return;
    close_prompt(a);
    outline_jump(a,row);
}
