/* Writing commands share the same candidate/commit boundary as rich edits.
 * Formatting must not drop the selection or enter IME preedit into history. */
static const char *writing_focus_label(CeFocusScope scope) {
    static const char *const labels[]={"聚焦范围：关","聚焦范围：段落","聚焦范围：句子","聚焦范围：单行"};
    return labels[scope];
}

static void writing_cycle_focus(App *a) {
    CeWritingPrefs next=a->prefs;
    next.focus_scope=(CeFocusScope)((next.focus_scope+1)%(CE_FOCUS_SCOPE_LINE+1));
    writing_change_prefs(a,next,true);
}

static void writing_table(App *a) {
    if (a->edit->composition_length || a->edit->composition_snapshot) {
        message(a,"请先完成输入法选词"); return;
    }
    size_t start,end;
    get_selection(a,&start,&end);
    if (table_at(a,start,end)!=SIZE_MAX) { show_prompt(a,PROMPT_TABLE); return; }
    CeDocument *candidate=edit_candidate(a);
    bool ok=candidate && (start==end || ce_document_delete(candidate,start,end)) &&
            ce_document_insert_table(candidate,start,2,2);
    CeDocumentCommitHook update={writing_sync_input,a};
    if (!edit_commit_with_storage(a,candidate,ok,NULL,false,&update)) { message(a,a->edit_error); return; }
    a->stats_valid=false;
    for (size_t i=0;i<ce_document_block_count(a->doc);++i) {
        CeBlockInfo b;
        if (ce_document_block_info(a->doc,i,&b) && b.kind==CE_BLOCK_TABLE && b.start>=start) {
            a->edit->cursor=(int)b.start; break;
        }
    }
    a->edit->highlight1=a->edit->highlight2=-1;
    a->typing_mask=0;
    mark_changed(a); reveal_cursor(a);
    message(a,"已插入 2×2 表格 · 在表格处再次选择“插入表格”可编辑");
}
static void writing_accept_table(App *a,const char *value) {
    if (ce_document_revision(a->doc)!=a->table_revision) {
        message(a,"正文已更改，请重新打开表格"); return;
    }
    CeDocument *candidate=edit_candidate(a);
    bool ok=candidate && ce_document_table_apply_source(candidate,a->table_block,value);
    if (!edit_commit(a,candidate,ok,NULL,false)) { message(a,a->edit_error); return; }
    close_prompt(a);
    if (ce_document_revision(a->doc)!=a->table_revision) mark_changed(a);
    reveal_cursor(a);
}

static bool writing_set_block(App *a, CeBlockKind kind, unsigned level) {
    size_t start, end; get_selection(a, &start, &end);
    int cursor=a->edit->cursor, selection1=a->edit->highlight1, selection2=a->edit->highlight2;
    if (!edit_block(a,start,end,kind,level)) { message(a,a->edit_error); return false; }
    sync_view(a);
    a->edit->cursor=cursor; a->edit->highlight1=selection1; a->edit->highlight2=selection2;
    a->typing_mask=0;
    mark_changed(a); reveal_cursor(a);
    return true;
}

static void writing_set_alignment(App *a, const char *alignment, const char *status) {
    if (a->edit->composition_length || a->edit->composition_snapshot) {
        message(a, "请先完成输入法选词");
        return;
    }
    size_t start, end;
    get_selection(a, &start, &end);
    uint64_t revision = ce_document_revision(a->doc);
    if (!edit_alignment(a, start, end, alignment)) {
        message(a, a->edit_error);
        return;
    }
    if (ce_document_revision(a->doc) != revision) {
        mark_changed(a);
        message(a, status);
    } else message(a, "所选内容无需调整对齐方式");
    /* Only block attributes changed. The EditBox already holds the text,
     * caret and oriented selection used by the new layout. */
    reveal_cursor(a);
}

static void writing_toggle_list(App *a, CeBlockKind kind) {
    size_t start,end; get_selection(a,&start,&end);
    bool same=true, found=false;
    for (size_t i=0;i<ce_document_block_count(a->doc);++i) {
        CeBlockInfo block;
        if (!ce_document_block_info(a->doc,i,&block)) continue;
        bool selected=start==end ? start>=block.start && start<=block.end :
            block.start<end && block.end>=start;
        if (!selected) continue;
        found=true;
        if (block.kind!=kind) same=false;
    }
    writing_set_block(a,found && same ? CE_BLOCK_PARAGRAPH : kind,0);
}
static void writing_toggle_task(App *a) {
    if (a->edit->composition_length || a->edit->composition_snapshot) {
        message(a,"请先完成输入法选词"); return;
    }
    size_t start,end; get_selection(a,&start,&end);
    CeDocument *candidate=edit_candidate(a);
    bool ok=candidate && ce_document_toggle_task(candidate,start,end);
    if (!edit_commit(a,candidate,ok,NULL,false)) { message(a,a->edit_error); return; }
    a->typing_mask=0;
    mark_changed(a); reveal_cursor(a);
}

static bool writing_heading_shortcut(App *a, const SDL_Event *event) {
    if (event->type!=SDL_EVENT_KEY_DOWN || !a->active ||
        a->edit->composition_length || a->edit->composition_snapshot ||
        !(event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI)) || !(event->key.mod&SDL_KMOD_ALT) ||
        event->key.key<SDLK_0 || event->key.key>SDLK_6) return false;
    unsigned level=(unsigned)(event->key.key-SDLK_0);
    if (writing_set_block(a,level ? CE_BLOCK_HEADING : CE_BLOCK_PARAGRAPH,level)) {
        char status[128];
        if (level) SDL_snprintf(status,sizeof status,"已设置 H%u 标题",level);
        else SDL_strlcpy(status,"已设置为正文",sizeof status);
        message(a,status);
    }
    return true;
}

/* Rules are entered through trusted text/Return events, never clipboard or
 * IME preedit. Candidate commit keeps marker removal and conversion one undo. */
static bool writing_convert(App *a,CeBlockInfo block,size_t end,CeBlockKind kind,
                            unsigned level,const char *language,unsigned number) {
    CeDocument *candidate=edit_candidate(a);
    bool dash=kind==CE_BLOCK_BULLET && ce_document_text(a->doc)[block.start]=='-' &&
              ce_document_body_paragraph_at(a->doc,block.start);
    bool changed=candidate!=NULL;
    char *spelling=NULL;
    if (changed && kind==CE_BLOCK_TASK && block.kind==CE_BLOCK_BULLET) {
        /* The first space already made a bullet. Reconstruct the literal
         * paragraph for Undo before removing the whole task marker. */
        changed=ce_document_set_block(candidate,block.start,block.start,CE_BLOCK_PARAGRAPH,0) &&
                ce_document_insert(candidate,block.start,"- ") &&
                (spelling=ce_document_export_json(candidate))!=NULL;
        end+=2;
    }
    changed=changed && ce_document_replace(candidate,block.start,end,"");
    if(changed) changed=kind==CE_BLOCK_HEADING ? ce_document_set_block(candidate,block.start,block.start,kind,level) :
        ce_document_set_writing_block(candidate,block.start,kind,language,number);
    size_t caret=block.start;
    if(changed && kind==CE_BLOCK_RULE) { caret+=3; changed=ce_document_insert(candidate,caret,"\n"); caret++; }
    CeDocumentCommitHook sync={writing_sync_input,a};
    if(!edit_commit_with_storage(a,candidate,changed,NULL,false,&sync)) {
        free(spelling); message(a,a->edit_error); return true;
    }
    if(spelling) ce_document_set_input_undo(a->doc,spelling);
    editing_break(a);
    if(dash) a->typed_dash=block.start+1;
    a->edit->cursor=(int)caret; a->typing_mask=0;
    mark_changed(a); reveal_cursor(a);
    message(a,kind==CE_BLOCK_CODE?"代码块 · Ctrl/Cmd+Enter 返回正文":"已转换格式 · 撤销可还原输入标记");
    return true;
}
static bool writing_literal_event(App *a,const SDL_Event *event) {
#ifdef __EMSCRIPTEN__
    (void)a;
    return platform_web_input_is_literal(event);
#else
    /* SDL's Windows IME can send empty preedit immediately before its result.
     * A fresh keystroke or change of focus ends that pending commit. */
    switch(event->type) {
        case SDL_EVENT_TEXT_EDITING:
            if(event->edit.text && *event->edit.text) a->ime_commit_pending=false;
            else if(a->edit->has_focus && a->edit->composition_snapshot) a->ime_commit_pending=true;
            break;
        case SDL_EVENT_TEXT_INPUT: {
            bool pending=a->ime_commit_pending;
            a->ime_commit_pending=false;
            return pending;
        }
        case SDL_EVENT_KEY_DOWN: case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_FINGER_DOWN:
        case SDL_EVENT_WINDOW_FOCUS_LOST: a->ime_commit_pending=false; break;
    }
    return false;
#endif
}
static bool writing_markdown_input(App *a,const SDL_Event *event) {
    if(event->type!=SDL_EVENT_TEXT_INPUT || !event->text.text ||
       !a->active || !a->edit->has_focus || a->edit->composition_length || a->edit->composition_snapshot) return false;
    const char *input=event->text.text;
    bool space=!strcmp(input," ");
    if (!space && !a->typed_dash) return false;
    size_t start,end; get_selection(a,&start,&end); CeBlockInfo block;
    if(start!=end || !ce_document_block_at(a->doc,start,&block) || start-block.start>10) {
        a->typed_dash=0; return false;
    }
    char marker[12]; size_t n=start-block.start; memcpy(marker,ce_document_text(a->doc)+block.start,n); marker[n]=0;
    if(a->typed_dash) {
        bool bullet=block.kind==CE_BLOCK_BULLET && a->typed_dash==block.start+1;
        if(bullet && n==3 && space && (!strcmp(marker,"[ ]") || !strcmp(marker,"[x]") || !strcmp(marker,"[X]")))
            return writing_convert(a,block,start,CE_BLOCK_TASK,0,NULL,marker[1]!=' ');
        size_t more=strlen(input);
        if(bullet && n+more<=3) {
            memcpy(marker+n,input,more+1);
            if(!strncmp("[ ]",marker,n+more) || !strncmp("[x]",marker,n+more) || !strncmp("[X]",marker,n+more))
                return false;
            marker[n]=0;
        }
        a->typed_dash=0;
    }
    if(!space || !n || block.kind!=CE_BLOCK_PARAGRAPH || block.depth) return false;
    const char *box=!strncmp(marker,"- ",2)?marker+2:marker;
    if((!strcmp(box,"[ ]") || !strcmp(box,"[x]") || !strcmp(box,"[X]")) &&
       ce_document_body_paragraph_at(a->doc,start))
        return writing_convert(a,block,start,CE_BLOCK_TASK,0,NULL,box[1]!=' ');
    if(n<=6 && strspn(marker,"#")==n) return writing_convert(a,block,start,CE_BLOCK_HEADING,(unsigned)n,NULL,0);
    if(n==1 && strchr("-*+",marker[0])) return writing_convert(a,block,start,CE_BLOCK_BULLET,0,NULL,0);
    if(!strcmp(marker,">")) return writing_convert(a,block,start,CE_BLOCK_QUOTE,0,NULL,0);
    if(n>=2 && n<=10 && (marker[n-1]=='.' || marker[n-1]==')') && strspn(marker,"0123456789")==n-1) {
        unsigned number=(unsigned)strtoul(marker,NULL,10);
        return writing_convert(a,block,start,CE_BLOCK_ORDERED,0,NULL,number);
    }
    return false;
}
static bool writing_inline_rule(const CeDocument *doc,size_t caret,size_t *opening,size_t *trim,CeMark *mark) {
    CeBlockInfo block;
    if (!ce_document_block_at(doc,caret,&block) || caret<=block.start || block.kind==CE_BLOCK_CODE)
        return false;
    const char *text=ce_document_text(doc);
    char marker=text[caret-1];
    size_t close=caret;
    while (close>block.start && text[close-1]==marker) --close;
    size_t width=caret-close;
    switch (marker) {
        case '*':
            if (width>2) return false;
            *mark=width==2 ? CE_MARK_BOLD : CE_MARK_ITALIC;
            break;
        case '`': if (width!=1) return false; *mark=CE_MARK_CODE; break;
        case '~': if (width!=2) return false; *mark=CE_MARK_STRIKE; break;
        case '%': if (width!=2) return false; *mark=CE_MARK_COMMENT; break;
        default: return false;
    }
    size_t end=close;
    while (end>block.start && text[end-1]!=marker) {
        if (text[end-1]=='\n' || text[end-1]=='\r') return false;
        --end;
    }
    size_t start=end;
    while (start>block.start && text[start-1]==marker) --start;
    if (end==close || end-start!=width) return false;
    *opening=start; *trim=width;
    return true;
}

/* The candidate already contains the literal input and any pending marks.
 * Its last undo snapshot after substitution is the exact typed spelling. */
static bool writing_apply_input_rule(App *a,CeDocument *candidate,size_t caret,char last,
                                     size_t *converted_caret,CeMark *mark) {
    if(a->prefs.smart_typography && (last=='-' || last=='.')) {
        const char *literal=last=='-'?"--":"...";
        const char *replacement=last=='-'?"—":"…";
        size_t width=strlen(literal);
        CeBlockInfo block;
        if(!ce_document_block_at(candidate,caret,&block) || block.kind==CE_BLOCK_CODE ||
           caret<block.start || caret-block.start<width) return true;
        const char *text=ce_document_text(candidate);
        size_t first=caret-width;
        if(memcmp(text+first,literal,width)) return true;
        if(last=='-') {
            size_t prefix=first;
            while(prefix>block.start && text[prefix-1]=='-') --prefix;
            if(prefix==block.start) return true; /* Keep a leading rule marker literal. */
        }
        for(size_t i=first;i<caret;i++)
            if(ce_document_style_at(candidate,i).marks&CE_MARK_CODE) return true;
        /* The literal matches at first. The rich replacement keeps the first
         * punctuation mark's styling, even at a boundary with inline code. */
        return ce_document_search_replace(candidate,literal,replacement,first,false,NULL,converted_caret,
                                          a->edit_error,sizeof a->edit_error);
    }
    size_t opening,trim;
    CeMark style;
    if(a->inline_markdown_enabled && strchr("*`~%",last) &&
       writing_inline_rule(candidate,caret,&opening,&trim,&style)) {
        if(!ce_document_style_delimited(candidate,opening,caret,trim,style)) {
            SDL_strlcpy(a->edit_error,ce_document_error(candidate),sizeof a->edit_error);
            return false;
        }
        *converted_caret=caret-2*trim;
        *mark=style;
    }
    return true;
}

/* The final prepared model supplies the view, before the allocation-free
 * document/history swap. A failed view update leaves the live model intact. */
static bool writing_sync_input(void *context,CeDocument *prepared,char *error,size_t capacity) {
    App *a=context;
    /* The input target is still the same editor. Preserve queued web input. */
    if(EditBox_SetText(a->edit,ce_document_text(prepared))) return true;
    SDL_strlcpy(error,"无法更新编辑视图",capacity);
    return false;
}

static bool writing_return_event(App *a,const SDL_Event *event) {
    if(event->type!=SDL_EVENT_KEY_DOWN || (event->key.key!=SDLK_RETURN && event->key.key!=SDLK_KP_ENTER) ||
       !a->active || !a->edit->has_focus || a->edit->composition_length || a->edit->composition_snapshot ||
       (event->key.mod&(SDL_KMOD_SHIFT|SDL_KMOD_ALT))) return false;
    size_t start,end; get_selection(a,&start,&end); CeBlockInfo block;
    if(!ce_document_block_at(a->doc,start,&block)) return false;
    bool control=(event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI))!=0;
    if(!control && start==end && block.start==block.end &&
       (block.kind==CE_BLOCK_BULLET || block.kind==CE_BLOCK_ORDERED || block.kind==CE_BLOCK_TASK)) {
        /* Lifting an empty item changes structure without inserting an LF.
         * The ordinary EditBox predicts +1 and would jump into the next block. */
        size_t old_length=ce_document_length(a->doc),caret=start;
        CeDocument *candidate=edit_candidate(a);
        bool ok=candidate && ce_document_insert(candidate,start,"\n");
        if(ok && ce_document_length(candidate)>old_length) caret+=ce_document_length(candidate)-old_length;
        if(!edit_commit(a,candidate,ok,NULL,false)) { message(a,a->edit_error); return true; }
        sync_view(a); a->edit->cursor=(int)caret; a->typing_mask=0; mark_changed(a); reveal_cursor(a); return true;
    }
    if(block.kind==CE_BLOCK_CODE && !control && start==end && end==block.end) {
        const char *text=ce_document_text(a->doc); size_t line=start;
        while(line>block.start && text[line-1]!='\n') line--;
        if(start-line==3 && !memcmp(text+line,"```",3)) {
            CeDocument *candidate=edit_candidate(a); size_t caret=0;
            size_t from=line>block.start?line-1:line;
            bool ok=candidate && ce_document_replace(candidate,from,end,"") &&
                ce_document_exit_writing_block(candidate,block.start,&caret);
            if(!edit_commit(a,candidate,ok,NULL,false)) { message(a,a->edit_error); return true; }
            sync_view(a); a->edit->cursor=(int)caret; a->typing_mask=0; mark_changed(a); reveal_cursor(a); return true;
        }
    }
    if(block.kind==CE_BLOCK_CODE || (block.kind==CE_BLOCK_QUOTE &&
       (control || (start==end && block.start==block.end)))) {
        CeDocument *candidate=edit_candidate(a); size_t caret=start+1;
        bool exit=control || block.kind==CE_BLOCK_QUOTE;
        bool ok=candidate && (exit ? ce_document_exit_writing_block(candidate,start,&caret) :
            ce_document_replace(candidate,start,end,"\n"));
        if(!edit_commit(a,candidate,ok,NULL,false)) { message(a,a->edit_error); return true; }
        sync_view(a); a->edit->cursor=(int)caret; a->typing_mask=0; mark_changed(a); reveal_cursor(a); return true;
    }
    if(control || start!=end || start!=block.end || block.kind!=CE_BLOCK_PARAGRAPH || block.depth) return false;
    size_t n=start-block.start; if(n<3 || n>35) return false;
    char marker[36]; memcpy(marker,ce_document_text(a->doc)+block.start,n); marker[n]=0;
    if(!strcmp(marker,"---") || !strcmp(marker,"***") || !strcmp(marker,"___"))
        return writing_convert(a,block,start,CE_BLOCK_RULE,0,NULL,0);
    if(!strncmp(marker,"```",3)) {
        for(size_t i=3;i<n;i++) if(!((marker[i]>='a' && marker[i]<='z') || (marker[i]>='A' && marker[i]<='Z') ||
            (marker[i]>='0' && marker[i]<='9') || strchr("_+-",marker[i]))) return false;
        return writing_convert(a,block,start,CE_BLOCK_CODE,0,marker+3,0);
    }
    return false;
}
