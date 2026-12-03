/* The first and last visual rows can contain other sentences. Rows between
 * them belong entirely to the active sentence. The EditBox draws its caret,
 * IME underlines and candidates after this pass. */
static void sentence_dim_rect(App *a,float x,float y,float right,float bottom,SDL_Color dim) {
    SDL_FRect rect={x,y,right-x,bottom-y},visible;
    if(rect.w>0 && rect.h>0 && SDL_GetRectIntersectionFloat(&a->editor_area,&rect,&visible) &&
       visible.w>0 && visible.h>0) fill(a,visible,dim);
}

static void sentence_plain_line(App *a,TTF_SubString cluster,int first,int last,SDL_Color dim) {
    TTF_Text *text=a->edit->text;
    int line=cluster.line_index;
    while(cluster.cluster_index>0) {
        TTF_SubString previous;
        if(!TTF_GetPreviousTextSubString(text,&cluster,&previous) || previous.line_index!=line) break;
        cluster=previous;
    }
    /* Logical neighbours can occupy either visual edge in bidirectional text.
     * Use SDL_ttf's actual clusters instead of assuming left-to-right order. */
    while(cluster.line_index==line) {
        if(cluster.offset<first || cluster.offset>=last) {
            float x=a->edit->rect.x+cluster.rect.x,y=a->edit->rect.y+cluster.rect.y;
            sentence_dim_rect(a,x,y,x+cluster.rect.w,y+cluster.rect.h,dim);
        }
        TTF_SubString next;
        if((cluster.flags&TTF_SUBSTRING_TEXT_END) || !TTF_GetNextTextSubString(text,&cluster,&next) ||
           next.cluster_index<=cluster.cluster_index) break;
        cluster=next;
    }
}

static void sentence_focus_draw(void *userdata,bool rich,int selected_start,int selected_end) {
    App *a=userdata; EditBox *edit=a->edit;
    if(!a->sentence_focus || !a->active || selected_start!=selected_end) return;
    const char *text=edit->text->text;
    if(!text) return;
    size_t caret=(size_t)SDL_max(0,edit->composition_snapshot?edit->composition_start+edit->composition_cursor:edit->cursor);
    uint64_t revision=ce_document_content_revision(a->doc);
    bool in_sentence=caret==a->sentence_caret || (caret>=a->sentence_first && caret<a->sentence_last);
    if(a->sentence_model!=a->doc || a->sentence_revision!=revision ||
       a->sentence_text_revision!=edit->text_revision || !in_sentence) {
        CeBlockInfo block={0};
        if(edit->composition_snapshot) {
            if(a->preedit_block_start==SIZE_MAX) return;
            block.start=a->preedit_block_start; block.end=a->preedit_block_end;
        } else if(!ce_document_block_at(a->doc,caret,&block)) return;
        if(!ce_sentence_range(text,block.start,block.end,caret,&a->sentence_first,&a->sentence_last)) return;
        a->sentence_plain_valid=false;
        a->sentence_model=a->doc; a->sentence_revision=revision;
        a->sentence_text_revision=edit->text_revision; a->sentence_caret=caret;
    }
    size_t first=a->sentence_first,last=a->sentence_last;
    SDL_FRect left,right;
    TTF_SubString *from=&a->sentence_plain_from,*to=&a->sentence_plain_to;
    if(rich) {
        if(!ce_rich_layout_caret(a->rich,first,&left) ||
           !ce_rich_layout_caret_affinity(a->rich,last,last>first,&right)) return;
    } else {
        /* SDL_ttf checks the UTF-8 string length before looking up a cluster.
         * Keep its two boundary clusters until the text reflows or the sentence changes. */
        if(!a->sentence_plain_valid) {
            if(!TTF_GetTextSubString(edit->text,(int)first,from) ||
               !TTF_GetTextSubString(edit->text,(int)(last>first?last-1:last),to)) return;
            a->sentence_plain_valid=true;
        }
        SDL_RectToFRect(&from->rect,&left); SDL_RectToFRect(&to->rect,&right);
    }
    float x=edit->rect.x,y=edit->rect.y;
    SDL_FRect view=a->editor_area;
    float max_x=view.x+view.w,max_y=view.y+view.h;
    SDL_Color dim=paper(a); dim.a=a->dark?119:117;
    SDL_BlendMode previous;
    if(!SDL_GetRenderDrawBlendMode(a->renderer,&previous)) return;
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_BLEND);
    sentence_dim_rect(a,view.x,view.y,max_x,y+left.y,dim);
    sentence_dim_rect(a,view.x,y+right.y+right.h,max_x,max_y,dim);
    if(rich) {
        sentence_dim_rect(a,view.x,y+left.y,x+left.x,y+left.y+left.h,dim);
        sentence_dim_rect(a,x+right.x,y+right.y,max_x,y+right.y+right.h,dim);
    } else {
        if(y+left.y+left.h>view.y && y+left.y<max_y)
            sentence_plain_line(a,*from,(int)first,(int)last,dim);
        if(to->line_index!=from->line_index && y+right.y+right.h>view.y && y+right.y<max_y)
            sentence_plain_line(a,*to,(int)first,(int)last,dim);
    }
    SDL_SetRenderDrawBlendMode(a->renderer,previous);
}
