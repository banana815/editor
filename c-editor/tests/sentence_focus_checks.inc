typedef struct {
    App *app;
    SDL_Surface *plain,*focused;
    size_t ink,changed;
} SentencePixels;

static void sentence_pixels_rect(const SDL_FRect *r,void *userdata) {
    SentencePixels *p=userdata;
    App *a=p->app; SDL_Color bg=paper(a);
    SDL_FRect area={r->x+a->edit->rect.x,r->y+a->edit->rect.y,r->w,r->h},visible;
    if(!SDL_GetRectIntersectionFloat(&area,&a->editor_area,&visible)) return;
    for(int y=(int)SDL_ceilf(visible.y);y<(int)(visible.y+visible.h);y++) {
        for(int x=(int)SDL_ceilf(visible.x);x<(int)(visible.x+visible.w);x++) {
            const Uint8 *left=(Uint8 *)p->plain->pixels+y*p->plain->pitch+x*4;
            const Uint8 *right=(Uint8 *)p->focused->pixels+y*p->focused->pitch+x*4;
            if(abs(left[0]-bg.r)+abs(left[1]-bg.g)+abs(left[2]-bg.b)<90) continue;
            p->ink++;
            if(abs(left[0]-right[0])+abs(left[1]-right[1])+abs(left[2]-right[2])>24) p->changed++;
        }
    }
}

static void sentence_pixels_text(SentencePixels *p,const char *part,bool dim) {
    App *a=p->app; const char *text=a->edit->text->text,*hit=strstr(text,part); assert(hit);
    p->ink=p->changed=0;
    if(rich_prepare(a,a->edit))
        ce_rich_layout_selection_rects(a->rich,(size_t)(hit-text),(size_t)(hit-text)+strlen(part),sentence_pixels_rect,p);
    else {
        TTF_SubString **rects=TTF_GetTextSubStringsForRange(a->edit->text,(int)(hit-text),(int)strlen(part),NULL);
        assert(rects);
        for(size_t i=0;rects[i];i++) {
            SDL_FRect rect; SDL_RectToFRect(&rects[i]->rect,&rect); sentence_pixels_rect(&rect,p);
        }
        SDL_free(rects);
    }
    assert(p->ink>4);
    if(dim) assert(p->changed>p->ink*8/10);
    else assert(!p->changed);
}

static void sentence_frames(SentencePixels *p,const char *label) {
    App *a=p->app;
    a->sentence_focus=false; a->edit->last_cursor_change=SDL_GetTicks(); a->edit->cursor_visible=false;
    p->plain=marker_frame(a,"sentence-baseline");
    a->sentence_focus=true; a->edit->last_cursor_change=SDL_GetTicks(); a->edit->cursor_visible=false;
    p->focused=marker_frame(a,label);
}
static void sentence_frames_free(SentencePixels *p) {
    SDL_DestroySurface(p->plain); SDL_DestroySurface(p->focused);
}
static void test_sentence_focus(App *a) {
    bool dark=a->dark,typewriter=a->typewriter,paragraph=a->paragraph_focus;
    a->typewriter=false; a->line_marker=false; a->paragraph_focus=false; a->sentence_focus=false;
    a->sidebar=false; a->sidebar_manual=true;
    assert(SDL_SetWindowSize(a->window,660,450)); layout(a);
    reset_writing(a,"<p>Before. <strong>Active</strong> <em>words</em>. After.</p><p>Outside.</p>",CE_FORMAT_HTML);
    a->edit->cursor=(int)strlen("Before. Act"); reveal_cursor(a);
    SentencePixels p={.app=a};
    uint64_t revision=ce_document_content_revision(a->doc);
    for(int theme=0;theme<2;theme++) {
        a->dark=theme!=0; a->rich_dirty=true; layout(a);
        sentence_frames(&p,"sentence-rich");
        sentence_pixels_text(&p,"Before",true); sentence_pixels_text(&p,"Active",false);
        sentence_pixels_text(&p,"words",false); sentence_pixels_text(&p,"After",true);
        sentence_pixels_text(&p,"Outside",true); sentence_frames_free(&p);
    }
    a->edit->highlight1=2; a->edit->highlight2=a->edit->cursor=15;
    action(a,ACT_SENTENCE_FOCUS); action(a,ACT_SENTENCE_FOCUS);
    assert(a->edit->highlight1==2 && a->edit->highlight2==15 && ce_document_content_revision(a->doc)==revision);
    sentence_frames(&p,"sentence-selection");
    sentence_pixels_text(&p,"Before",false); sentence_pixels_text(&p,"Outside",false); sentence_frames_free(&p);

    char long_text[2048]="Earlier. First focused ";
    for(int i=0;i<25;i++) SDL_strlcat(long_text,"wrapping ",sizeof long_text);
    SDL_strlcat(long_text,"last focused. Later.\nAnother para.",sizeof long_text);
    for(int i=0;i<40;i++) SDL_strlcat(long_text,"\nMiddle paragraph.",sizeof long_text);
    SDL_strlcat(long_text,"\nFar below.",sizeof long_text);
    assert(SDL_SetWindowSize(a->window,320,640)); layout(a); reset_writing(a,long_text,CE_FORMAT_TEXT);
    a->edit->cursor=(int)strlen("Earlier. First"); reveal_cursor(a);
    SDL_FRect begin,end; assert(EditBox_CaretRect(a->edit,a->edit->cursor,&begin));
    assert(EditBox_CaretRect(a->edit,(int)(strstr(long_text,"last focused")-long_text),&end) && end.y>begin.y);
    float scroll=a->scroll;
    sentence_frames(&p,"sentence-wrap");
    sentence_pixels_text(&p,"First focused",false); sentence_pixels_text(&p,"last focused",false);
    sentence_pixels_text(&p,"Later",true); sentence_frames_free(&p); assert(a->scroll==scroll);
    manual_editor_scroll(a,10000);
    scroll=a->scroll; assert(a->scroll_manual && scroll>end.y+end.h);
    sentence_frames(&p,"sentence-offscreen");
    sentence_pixels_text(&p,"Far below",true); sentence_frames_free(&p); assert(a->scroll==scroll);

    action(a,ACT_PREVIEW); layout(a); assert(preview_visible(a));
    sentence_frames(&p,"sentence-preview");
    SDL_FRect viewport=a->preview.viewport;
    SDL_Rect pane={(int)viewport.x,(int)viewport.y,(int)viewport.w,(int)viewport.h}; assert(pane.w>2 && pane.h>2);
    for(int y=pane.y+1;y<pane.y+pane.h-1;y++)
        assert(!memcmp((Uint8 *)p.plain->pixels+y*p.plain->pitch+(pane.x+1)*4,
                       (Uint8 *)p.focused->pixels+y*p.focused->pitch+(pane.x+1)*4,(size_t)(pane.w-2)*4));
    sentence_frames_free(&p); action(a,ACT_PREVIEW);

    reset_writing(a,"Before. After.",CE_FORMAT_TEXT);
    a->edit->cursor=(int)strlen("Before. "); reveal_cursor(a); revision=ce_document_content_revision(a->doc);
    SDL_Event ime; SDL_zero(ime); ime.type=SDL_EVENT_TEXT_EDITING; ime.edit.text="候选。"; ime.edit.start=1;
    assert(SDL_AppEvent(a,&ime)==SDL_APP_CONTINUE && a->edit->composition_snapshot);
    sentence_frames(&p,"sentence-ime");
    sentence_pixels_text(&p,"Before",true); sentence_pixels_text(&p,"候选",false);
    sentence_pixels_text(&p,"After",true); sentence_frames_free(&p);
    assert(position_cancel_preedit(a) && ce_document_content_revision(a->doc)==revision);

    reset_writing(a,"ألف. باء. تاء.\nOutside.",CE_FORMAT_TEXT);
    a->edit->cursor=(int)strlen("ألف. ب"); reveal_cursor(a); assert(!rich_prepare(a,a->edit));
    sentence_frames(&p,"sentence-rtl");
    sentence_pixels_text(&p,"ألف",true); sentence_pixels_text(&p,"باء",false);
    sentence_pixels_text(&p,"تاء",true); sentence_pixels_text(&p,"Outside",true); sentence_frames_free(&p);
    action(a,ACT_ZOOM_IN);
    action(a,ACT_LINE_SPACING);
    sentence_frames(&p,"sentence-rtl-reflow");
    sentence_pixels_text(&p,"باء",false); sentence_pixels_text(&p,"تاء",true); sentence_frames_free(&p);
    action(a,ACT_ZOOM_OUT); action(a,ACT_LINE_SPACING); action(a,ACT_LINE_SPACING);
    a->sentence_focus=false; a->paragraph_focus=paragraph; a->dark=dark; a->typewriter=typewriter; a->rich_dirty=true;
}
