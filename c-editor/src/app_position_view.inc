#include <float.h>

/* Stored offsets address the committed document's UTF-8 bytes. Scroll offsets
 * are relative to the top of the visual line containing the saved anchor. */
static bool position_byte(const App *a,int offset) {
    return offset>=0 && (size_t)offset<=ce_document_length(a->doc) &&
        (((unsigned char)ce_document_text(a->doc)[offset]&0xc0)!=0x80);
}

static bool position_valid(const App *a,const CeWritingPosition *p,uint64_t fingerprint) {
    return p && p->fingerprint==fingerprint && p->length==ce_document_length(a->doc) &&
        position_byte(a,p->cursor) && position_byte(a,p->anchor) &&
        ((p->highlight1==-1 && p->highlight2==-1) ||
         (position_byte(a,p->highlight1) && position_byte(a,p->highlight2))) &&
        p->anchor_delta>=-16777216.0f && p->anchor_delta<=16777216.0f;
}

/* On a width change the old rows are still available until the EditBox adopts
 * its new width. This path never reshapes the old article just to sample it. */
static bool position_capture_anchor(App *a,CeWritingPosition *p) {
    EditBox *edit=a->edit;
    if(!a->active || !edit || edit->composition_snapshot || edit->composition_length ||
       a->rich_dirty || a->rich_text_revision!=edit->text_revision ||
       a->rich_width!=edit->rect.w) return false;
    if(!a->rich_valid) {
        TTF_SubString sub;
        if(!TTF_GetTextSubStringForPoint(edit->text,0,(int)SDL_floorf(a->scroll),&sub) ||
           !position_byte(a,sub.offset)) return false;
        p->anchor=sub.offset;
        p->anchor_delta=a->scroll-sub.rect.y;
        return true;
    }
    size_t offset=ce_rich_layout_hit_test(a->rich,-FLT_MAX,a->scroll);
    SDL_FRect caret;
    if(offset>INT_MAX || !ce_rich_layout_caret(a->rich,offset,&caret)) return false;
    p->anchor=(int)offset;
    p->anchor_delta=a->scroll-caret.y;
    return true;
}

static bool position_restore_anchor(App *a,const CeWritingPosition *p) {
    EditBox *edit=a->edit;
    if(!a->active || !edit || edit->composition_snapshot || edit->composition_length ||
       !position_byte(a,p->anchor) || !(p->anchor_delta>=-16777216.0f && p->anchor_delta<=16777216.0f)) return false;
    SDL_FRect caret;
    bool rich=rich_prepare(a,edit);
    if(rich ? !ce_rich_layout_caret(a->rich,(size_t)p->anchor,&caret) :
              !EditBox_CaretRect(edit,p->anchor,&caret)) return false;
    scroll_editor_to(a,caret.y+p->anchor_delta);
    return true;
}

static bool position_capture_view(App *a,uint64_t fingerprint,const CeWritingPosition *before_ime,
                                  CeWritingPosition *out) {
    EditBox *edit=a->edit;
    if(!a->active || !edit || !out || !a->doc || ce_document_length(a->doc)>INT_MAX) return false;
    bool composing=edit->composition_snapshot!=NULL;
    if(!composing && edit->composition_length) return false;
    CeWritingPosition p={.fingerprint=fingerprint,.length=ce_document_length(a->doc),
        .cursor=composing?edit->composition_saved_cursor:edit->cursor,
        .highlight1=composing?edit->composition_saved_highlight1:edit->highlight1,
        .highlight2=composing?edit->composition_saved_highlight2:edit->highlight2,
        .trailing=composing?edit->composition_saved_trailing:edit->cursor_trailing};
    if(p.highlight1<0 || p.highlight2<0 || p.highlight1==p.highlight2) p.highlight1=p.highlight2=-1;
    if(!position_byte(a,p.cursor)) return false;
    p.anchor=p.cursor;
    p.caret_visible=true;
    if(composing) {
        /* The live offsets and glyph rows now include transient composition.
         * Use the viewport captured before it started, if still applicable. */
        if(position_valid(a,before_ime,fingerprint)) {
            p.anchor=before_ime->anchor; p.anchor_delta=before_ime->anchor_delta;
            p.manual=before_ime->manual; p.caret_visible=before_ime->caret_visible;
        }
    } else if(a->editor_area.w>0 && a->editor_area.h>0) {
        p.manual=a->scroll_manual;
        rich_prepare(a,edit);
        if(!position_capture_anchor(a,&p)) return false;
        SDL_FRect caret;
        if(!EditBox_CaretRect(edit,p.cursor,&caret)) return false;
        p.caret_visible=caret.y+caret.h>a->scroll && caret.y<a->scroll+a->editor_area.h;
    }
    if(!position_valid(a,&p,fingerprint)) return false;
    *out=p;
    return true;
}

static bool position_restore_view(App *a,uint64_t fingerprint,const CeWritingPosition *p) {
    EditBox *edit=a->edit;
    if(!a->active || !edit || edit->composition_snapshot || edit->composition_length ||
       !position_valid(a,p,fingerprint) || !position_restore_anchor(a,p)) return false;
    edit->cursor=p->cursor; edit->cursor_trailing=p->trailing;
    edit->highlight1=p->highlight1; edit->highlight2=p->highlight2;
    edit->highlighting=false; edit->selection_unit=0;
    a->scroll_manual=p->manual;
    if(!p->manual && (a->typewriter || p->caret_visible)) reveal_cursor(a);
    a->redraw=true;
    return true;
}
