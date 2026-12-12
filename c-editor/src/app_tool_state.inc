/* Only the selected blocks and text runs participate. The four alignments are
 * a separate set because a selection can include blocks which skip alignment. */
static const char tool_red[]="#c74343";
static unsigned tool_alignment(const char *alignment) {
    if(!strcmp(alignment,"center")) return 2;
    if(!strcmp(alignment,"right")) return 4;
    if(!strcmp(alignment,"justify")) return 8;
    return 1;
}
static ToolSelection *tool_selection_summary(App *a) {
    size_t start,end;
    get_selection(a,&start,&end);
    ToolSelection *s=&a->tool_selection;
    uint64_t revision=ce_document_revision(a->doc);
    if(s->session==a->citation_revision && s->revision==revision && s->start==start && s->end==end) return s;
    *s=(ToolSelection){.session=a->citation_revision,.revision=revision,
        .start=start,.end=end,.convertible=true,.caret=s->caret};
    if(start==end) {
        CeStyle style=ce_document_insertion_style(a->doc,start);
        s->any_marks=s->uniform_marks=style.marks;
        if((style.marks&CE_MARK_COLOR) && SDL_strcasecmp(style.color,tool_red))
            s->any_marks=s->uniform_marks=style.marks&~(unsigned)CE_MARK_COLOR;
        s->has_text=true; /* A caret formats subsequent typing, even in an empty block. */
    } else s->has_text=ce_document_range_marks(a->doc,start,end,tool_red,&s->any_marks,&s->uniform_marks);
    size_t count=ce_document_block_count(a->doc),low=0,high=count;
    CeBlockInfo block;
    while(low<high) {
        size_t mid=low+(high-low)/2;
        ce_document_block_info(a->doc,mid,&block);
        if(block.end<start) low=mid+1; else high=mid;
    }
    for(size_t i=low;i<count;++i) {
        ce_document_block_info(a->doc,i,&block);
        if(i!=low && block.start>=end) break;
        /* The heading command applies level 2. Keep other levels distinct. */
        CeBlockKind kind=block.kind==CE_BLOCK_HEADING && block.level!=2?CE_BLOCK_UNKNOWN:block.kind;
        s->blocks|=1u<<kind;
        if(block.depth) s->has_list=true;
        switch(block.kind) {
            case CE_BLOCK_PARAGRAPH: case CE_BLOCK_HEADING: case CE_BLOCK_QUOTE:
            case CE_BLOCK_BULLET: case CE_BLOCK_ORDERED:
                s->alignments|=tool_alignment(block.alignment);
                break;
            case CE_BLOCK_CODE: break; /* Can convert to a heading or list. */
            default: s->convertible=false; break;
        }
    }
    return s;
}
static ToolCaret *tool_caret_summary(App *a) {
    ToolCaret *c=&a->tool_selection.caret;
    uint64_t revision=ce_document_revision(a->doc);
    if(c->session==a->citation_revision && c->revision==revision && c->cursor==a->edit->cursor) return c;
    *c=(ToolCaret){.session=a->citation_revision,.revision=revision,.cursor=a->edit->cursor};
    CeBlockInfo block;
    if(ce_document_block_at(a->doc,(size_t)c->cursor,&block)) {
        c->can_move_up=block.start>0;
        c->can_move_down=block.end<ce_document_length(a->doc);
        c->image=block.kind==CE_BLOCK_IMAGE;
    }
    return c;
}
static const ToolCaret *tool_sentence(App *a) {
    ToolCaret *c=tool_caret_summary(a);
    if(c->sentence_checked) return c;
    c->sentence_checked=true;
    CeBlockInfo block;
    if(!ce_document_block_at(a->doc,(size_t)c->cursor,&block)) return c;
    switch(block.kind) {
        case CE_BLOCK_PARAGRAPH: case CE_BLOCK_HEADING: case CE_BLOCK_BULLET:
        case CE_BLOCK_ORDERED: case CE_BLOCK_QUOTE: case CE_BLOCK_CODE:
            ce_sentence_selection(ce_document_text(a->doc),block.start,block.end,
                                  (size_t)c->cursor,&c->sentence_start,&c->sentence_end);
            break;
        default: break;
    }
    return c;
}
static ToolState tool_mark_state(App *a,CeMark mark) {
    const ToolSelection *s=tool_selection_summary(a);
    if(!s->has_text) return TOOL_DISABLED;
    if(s->start==s->end && typing_current(a,s->start) && (a->typing_mask&mark)) {
        if(mark==CE_MARK_COLOR && (!a->typing_color || SDL_strcasecmp(a->typing_color,tool_red))) return TOOL_OFF;
        return (a->typing_enabled&mark)?TOOL_ON:TOOL_OFF;
    }
    if(s->uniform_marks&mark) return TOOL_ON;
    return (s->any_marks&mark)?TOOL_MIXED:TOOL_OFF;
}
static ToolState tool_choice(unsigned present,unsigned choice) {
    if(present==choice) return TOOL_ON;
    return (present&choice)?TOOL_MIXED:TOOL_OFF;
}
static ToolState tool_state(App *a,Action which) {
    if(a->recovery.busy) return TOOL_DISABLED;
    switch(which) {
        case ACT_SIDEBAR: return a->sidebar?TOOL_ON:TOOL_OFF;
        case ACT_FOCUS: return a->focus?TOOL_ON:TOOL_OFF;
        case ACT_OUTLINE: return a->outline && a->sidebar?TOOL_ON:TOOL_OFF;
        case ACT_TOOLS: return a->tools?TOOL_ON:TOOL_OFF;
        case ACT_THEME: return a->dark?TOOL_ON:TOOL_OFF;
        case ACT_SENTENCE_FOCUS: return a->sentence_focus?TOOL_ON:TOOL_OFF;
        case ACT_LINE_MARKER: return a->line_marker?TOOL_ON:TOOL_OFF;
        case ACT_TYPEWRITER: return a->typewriter?TOOL_ON:TOOL_OFF;
        case ACT_LINE_UPPER: case ACT_LINE_MIDDLE: case ACT_LINE_LOWER:
            return a->typewriter && a->typewriter_band==(int)which-ACT_LINE_MIDDLE?TOOL_ON:TOOL_OFF;
        case ACT_HISTORY_BACK: case ACT_HISTORY_FORWARD:
            return history_available(a,which==ACT_HISTORY_BACK?-1:1)?TOOL_OFF:TOOL_DISABLED;
        case ACT_EXPORT_BOOK: return a->files.count && !a->export_job && !a->book_export?TOOL_OFF:TOOL_DISABLED;
        case ACT_LIST_STATS: case ACT_SAVED_FILTERS: case ACT_NEW: case ACT_PICKER: case ACT_MANAGE: case ACT_SEARCH_ALL:
        case ACT_REFRESH: return TOOL_OFF;
        default: break;
    }
    if(!a->active || !a->doc || !a->edit) return TOOL_DISABLED;
    switch(which) {
        case ACT_SELECT_SENTENCE: {
            bool writing=a->tools?a->tools_restore_input:a->edit->has_focus;
            if(!writing || a->edit->composition_snapshot || a->edit->composition_length) return TOOL_DISABLED;
            const ToolCaret *range=tool_sentence(a);
            return range->sentence_start<range->sentence_end?TOOL_OFF:TOOL_DISABLED;
        }
        case ACT_SAVE_EXCERPT: {
            bool writing=a->tools?a->tools_restore_input:a->edit->has_focus;
            size_t start,end; get_selection(a,&start,&end);
            return writing && !a->edit->composition_snapshot && !a->edit->composition_length &&
                start<end && end<=ce_document_length(a->doc)?TOOL_OFF:TOOL_DISABLED;
        }
        case ACT_MATERIAL: return a->article_info.material?TOOL_ON:TOOL_OFF;
        case ACT_ZOOM_IN: return TTF_GetFontSize(a->writing_font)<CE_WRITING_FONT_MAX?TOOL_OFF:TOOL_DISABLED;
        case ACT_ZOOM_OUT: return TTF_GetFontSize(a->writing_font)>CE_WRITING_FONT_MIN?TOOL_OFF:TOOL_DISABLED;
        case ACT_ZOOM_RESET: return TTF_GetFontSize(a->writing_font)==CE_WRITING_FONT_DEFAULT?TOOL_ON:TOOL_OFF;
        case ACT_PREVIEW: return preview_visible(a)?TOOL_ON:TOOL_OFF;
        case ACT_UNDO: return ce_document_can_undo(a->doc)?TOOL_OFF:TOOL_DISABLED;
        case ACT_REDO: return ce_document_can_redo(a->doc)?TOOL_OFF:TOOL_DISABLED;
        case ACT_SAVE: return a->saving?TOOL_DISABLED:TOOL_OFF;
        case ACT_EXPORT_STYLED_EPUB: case ACT_EXPORT_STYLED_DOCX: case ACT_EXPORT_MD: case ACT_EXPORT_HTML: case ACT_EXPORT_EPUB: case ACT_EXPORT_DOCX: case ACT_JSON:
            return a->export_job?TOOL_DISABLED:TOOL_OFF;
        case ACT_BOLD: return tool_mark_state(a,CE_MARK_BOLD);
        case ACT_ITALIC: return tool_mark_state(a,CE_MARK_ITALIC);
        case ACT_UNDERLINE: return tool_mark_state(a,CE_MARK_UNDERLINE);
        case ACT_HIGHLIGHT: return tool_mark_state(a,CE_MARK_HIGHLIGHT);
        case ACT_RED: return tool_mark_state(a,CE_MARK_COLOR);
        case ACT_LINK: return tool_mark_state(a,CE_MARK_LINK);
        case ACT_HEADING: case ACT_PARAGRAPH: case ACT_BULLETS: case ACT_NUMBERS: {
            const ToolSelection *s=tool_selection_summary(a);
            CeBlockKind kind=which==ACT_HEADING?CE_BLOCK_HEADING:which==ACT_PARAGRAPH?
                CE_BLOCK_PARAGRAPH:which==ACT_BULLETS?CE_BLOCK_BULLET:CE_BLOCK_ORDERED;
            return s->convertible?tool_choice(s->blocks,1u<<kind):TOOL_DISABLED;
        }
        case ACT_LEFT: case ACT_CENTER: case ACT_RIGHT: case ACT_JUSTIFY: {
            unsigned values=tool_selection_summary(a)->alignments;
            unsigned choice=which==ACT_LEFT?1:which==ACT_CENTER?2:which==ACT_RIGHT?4:8;
            return values?tool_choice(values,choice):TOOL_DISABLED;
        }
        case ACT_INDENT: case ACT_OUTDENT:
            return tool_selection_summary(a)->has_list?TOOL_OFF:TOOL_DISABLED;
        case ACT_IMAGE: {
            size_t start,end; get_selection(a,&start,&end);
            return start==end && !a->images.pending && !a->edit->composition_snapshot &&
                !a->edit->composition_length?TOOL_OFF:TOOL_DISABLED;
        }
        case ACT_IMAGE_ALT: case ACT_IMAGE_CAPTION: case ACT_IMAGE_WIDTH:
        case ACT_MOVE_UP: case ACT_MOVE_DOWN: {
            const ToolCaret *c=tool_caret_summary(a);
            if(which==ACT_MOVE_UP) return c->can_move_up?TOOL_OFF:TOOL_DISABLED;
            if(which==ACT_MOVE_DOWN) return c->can_move_down?TOOL_OFF:TOOL_DISABLED;
            return c->image && !a->edit->composition_length?TOOL_OFF:TOOL_DISABLED;
        }
        default: return TOOL_OFF;
    }
}
