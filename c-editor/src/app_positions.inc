/* Capture only after the user pauses, or at a document/lifecycle boundary.
 * Normal frames compare small scalar values without walking text or glyphs. */
static uint64_t position_fingerprint(App *a) {
    Uint64 revision=ce_document_revision(a->doc);
    if(!a->fingerprint_valid || a->fingerprint_revision!=revision) {
        a->fingerprint=ce_positions_fingerprint(ce_document_text(a->doc),ce_document_length(a->doc));
        a->fingerprint_revision=revision;
        a->fingerprint_valid=true;
    }
    return a->fingerprint;
}

static void position_record(App *a) {
    if(!a->active) return;
    CeWritingPosition p;
    const CeWritingPosition *before=a->before_ime_valid?&a->before_ime:NULL;
    if(position_capture_view(a,0,before,&p)) {
        p.fingerprint=position_fingerprint(a);
        ce_positions_remember(&a->positions,a->active,&p);
    }
}

static bool position_cancel_preedit(App *a) {
    bool composing=a->edit->composition_snapshot!=NULL;
    if(!EditBox_CancelComposition(a->edit)) return false;
    if(composing && (!a->before_ime_valid || !position_restore_view(a,0,&a->before_ime)))
        reveal_cursor(a);
    if(composing) a->before_ime_valid=false;
    return true;
}

static bool position_write(App *a) {
    return a->positions.dirty && ce_positions_flush(&a->positions);
}

static void position_checkpoint(App *a) {
    position_record(a);
    platform_persist_preferences(position_write(a));
    a->position_due=0;
}

static void position_show_sidebar_row(App *a) {
    if(a->outline || a->focus || !a->active) return;
    size_t row=article_find_row(&a->files,a->visible_files,a->visible_count,a->active);
    article_list_reveal(a,row);
}

static void position_enter(App *a) {
    a->fingerprint_valid=a->before_ime_valid=false;
    a->position_due=0;
    if(!a->active) return;
    layout(a);
    const CeWritingPosition *saved=ce_positions_find(&a->positions,a->active);
    if(!saved || !position_restore_view(a,position_fingerprint(a),saved)) reveal_cursor(a);
    position_show_sidebar_row(a);
    position_checkpoint(a);
}

static const char *position_listed(const App *a,const char *name) {
    for(size_t i=0;i<a->files.count;i++)
        if(!strcmp(a->files.names[i],name)) return a->files.names[i];
    return NULL;
}

static void position_open_initial(App *a) {
    if(!a->files.count) return;
    for(size_t i=0;i<a->positions.count;i++) {
        const char *name=position_listed(a,a->positions.entries[i].name);
        if(!name || !load_saved_note(a,name)) continue;
        for(size_t j=1;j<a->positions.count;j++) {
            const char *previous=position_listed(a,a->positions.entries[j].name);
            if(previous) { a->previous_article=copy_string(previous); break; }
        }
        return;
    }
    open_note(a,a->files.names[0]);
}

static void position_idle(App *a,Uint64 now) {
    if(!a->active || a->recovery.busy || a->edit->composition_snapshot) return;
    PositionObservation current={ce_document_revision(a->doc),a->edit->cursor,
        a->edit->highlight1,a->edit->highlight2,a->scroll,a->editor_area.w,a->editor_area.h,
        a->scroll_manual,a->edit->cursor_trailing};
    const PositionObservation *old=&a->position_observed;
    if(old->revision!=current.revision || old->cursor!=current.cursor ||
       old->highlight1!=current.highlight1 || old->highlight2!=current.highlight2 ||
       old->scroll!=current.scroll || old->width!=current.width || old->height!=current.height ||
       old->manual!=current.manual || old->trailing!=current.trailing) {
        a->position_observed=current;
        a->position_due=now+750;
    } else if(a->position_due && now>=a->position_due && !a->saving && !ce_document_is_modified(a->doc)) {
        position_checkpoint(a);
    }
}
