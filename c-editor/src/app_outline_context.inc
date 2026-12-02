/* Preedit bytes exist only in the display model. The replacement starts at
 * a committed offset and the saved reading anchor also addresses committed text. */
static size_t outline_context_offset(App *a) {
    EditBox *edit=a->edit;
    if(edit->composition_snapshot) {
        if(a->scroll_manual && a->before_ime_valid && a->before_ime.manual)
            return (size_t)a->before_ime.anchor;
        return (size_t)SDL_max(0,edit->composition_start);
    }
    size_t cursor=(size_t)SDL_max(0,edit->cursor);
    if(!a->scroll_manual || edit->composition_length) return cursor;
    OutlineContext *c=&a->outline_view.context;
    bool rich=rich_prepare(a,edit);
    size_t generation=rich?ce_rich_layout_generation(a->rich):0;
    if(!c->viewport_valid || c->rich!=rich || c->generation!=generation ||
       c->scroll!=a->scroll || c->text_revision!=edit->text_revision || c->width!=edit->rect.w) {
        c->viewport_valid=true; c->rich=rich; c->generation=generation;
        c->scroll=a->scroll; c->text_revision=edit->text_revision; c->width=edit->rect.w;
        if(rich) c->viewport_offset=ce_rich_layout_hit_test(a->rich,-FLT_MAX,a->scroll);
        else {
            TTF_SubString sub;
            c->viewport_offset=TTF_GetTextSubStringForPoint(edit->text,0,(int)SDL_floorf(a->scroll),&sub) &&
                sub.offset>=0 ? (size_t)sub.offset : SIZE_MAX;
        }
    }
    return c->viewport_offset==SIZE_MAX?cursor:c->viewport_offset;
}

/* Visible headings remain in manuscript order. A folded heading therefore
 * covers its entire hidden subtree up to the next visible heading. */
static size_t outline_context_row(App *a) {
    if(!a->active || !a->edit || !outline_refresh(a) || !a->outline_view.count) return SIZE_MAX;
    OutlineView *v=&a->outline_view;
    OutlineContext *c=&v->context;
    size_t offset=outline_context_offset(a);
    if(c->lookup_valid && c->offset==offset) return c->row;
    size_t low=0,high=v->count;
    while(low<high) {
        size_t mid=low+(high-low)/2;
        if(v->index.entries[v->visible[mid]].start<=offset) low=mid+1;
        else high=mid;
    }
    c->row=low?low-1:SIZE_MAX;
    c->offset=offset; c->lookup_valid=true;
    return c->row;
}

static size_t outline_follow_context(App *a,bool force) {
    if(!outline_is_visible(a)) return SIZE_MAX;
    size_t row=outline_context_row(a);
    OutlineView *v=&a->outline_view;
    if(!v->valid || a->sidebar_area.h<=SIDEBAR_LIST_TOP) return row;
    OutlineContext *c=&v->context;
    size_t entry=row==SIZE_MAX?SIZE_MAX:v->visible[row];
    if(force || (!a->outline_keyboard && !v->pointer && (!c->followed || c->entry!=entry))) {
        if(row!=SIZE_MAX) outline_reveal_row(a,row);
        else if(force || !c->followed) a->sidebar_scroll=0;
    }
    c->followed=true; c->entry=entry;
    return row;
}
