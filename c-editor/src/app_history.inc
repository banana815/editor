static bool article_switch_available(const App *a) {
    return !a->article_switch.direction && !a->recovery.busy && !a->book.open &&
        !a->picker_pending && !a->pending_note_json;
}

static bool history_available(const App *a,int step) {
    return article_switch_available(a) && ce_history_peek(&a->history,step);
}

static void history_open_target(App *a,int step) {
    const char *name;
    while((name=ce_history_peek(&a->history,step))) {
        NoteResult read=NOTE_OK;
        if(load_stored_note(a,name,step,&read)) {
            platform_web_input_request_focus();
            return;
        }
        if(read!=NOTE_NOT_FOUND) return;
        ce_history_forget(&a->history,name);
    }
    passive_message(a,step<0?"没有可返回的文章":"没有可前进的文章");
}

static void article_switch_open(App *a) {
    if(a->saving || platform_persist_pending() || !save_document(a)) {
        if(a->saving || platform_persist_pending())
            passive_message(a,"保存完成后切换文章 · Esc 取消切换");
        else a->article_switch.direction=0;
        return;
    }
    int step=a->article_switch.direction;
    a->article_switch.direction=0;
    if(*a->article_switch.target) {
        if(load_saved_note(a,a->article_switch.target)) platform_web_input_request_focus();
    } else history_open_target(a,step);
}

static void article_switch_request(App *a,int step,const char *target) {
    /* Saving can reorder the visible rows before it returns. Retain the
     * chosen filename through both synchronous saves and browser flushes. */
    SDL_strlcpy(a->article_switch.target,target?target:"",sizeof a->article_switch.target);
    a->article_switch.direction=step;
    a->article_switch.revision=ce_document_content_revision(a->doc);
    article_switch_open(a);
}

static void history_request(App *a,int step) {
    if(!history_available(a,step) || a->edit->composition_snapshot || a->edit->composition_length) return;
    if(a->preview.keyboard) preview_return_to_writer(a);
    article_switch_request(a,step,NULL);
}

static bool article_switch_blocked(const App *a) {
    return a->prompt_mode!=PROMPT_NONE || a->recovery.busy || a->picker_pending || a->pending_note_json || a->book.open || a->manager_open ||
        a->library_open || a->search_open || a->tools || a->article_nav.keyboard || a->outline_keyboard ||
        a->focus_options_open || a->preview.keyboard || a->edit->composition_snapshot || a->edit->composition_length;
}

static void article_switch_tick(App *a) {
    if(!a->article_switch.direction) return;
    if(article_switch_blocked(a) || (*a->article_switch.target && !a->edit->has_focus) ||
       ce_document_content_revision(a->doc)!=a->article_switch.revision) {
        a->article_switch.direction=0; a->redraw=true;
        return;
    }
    if(a->saving || platform_persist_pending()) return;
    if(a->persistence_error) a->article_switch.direction=0;
    else article_switch_open(a);
}
