/* Folding is presentation state; only a successful section move edits JSON. */
typedef struct { uint64_t key; size_t ordinal; unsigned char folded; size_t used; } OutlineFold;
static int outline_fold_compare(const void *left,const void *right) {
    const OutlineFold *a=left,*b=right;
    return a->key<b->key?-1:a->key>b->key?1:a->ordinal<b->ordinal?-1:a->ordinal>b->ordinal;
}
static void outline_cancel_pointer(App *a) {
    if(a->outline_view.pointer) SDL_CaptureMouse(false);
    a->outline_view.pointer=false;
}
static void outline_clear(App *a) {
    outline_cancel_pointer(a);
    ce_outline_free(&a->outline_view.index); free(a->outline_view.folded);
    free(a->outline_view.visible); free(a->outline_view.note);
    a->outline_view=(OutlineView){0};
}
static void outline_visible(App *a) {
    OutlineView *v=&a->outline_view; v->count=0; v->context.lookup_valid=false;
    unsigned hidden=0;
    for(size_t i=0;i<v->index.count;i++) {
        const CeOutlineEntry *e=&v->index.entries[i];
        if(hidden && e->level>hidden) continue;
        hidden=0; v->visible[v->count++]=i;
        if(v->folded[i] && e->children) hidden=e->level;
    }
}
static bool outline_refresh(App *a) {
    OutlineView *v=&a->outline_view;
    uint64_t revision=ce_document_revision(a->doc);
    const char *name=a->active?a->active:"";
    if(v->valid && v->model==a->doc && v->revision==revision && v->note && !strcmp(v->note,name)) return true;
    CeOutline next={0};
    if(!ce_outline_build(a->doc,&next)) return false;
    unsigned char *folded=next.count?calloc(next.count,1):NULL;
    size_t *visible=next.count?malloc(next.count*sizeof *visible):NULL;
    char *note=copy_string(name);
    bool same=v->model==a->doc && v->note && !strcmp(v->note,name);
    OutlineFold *old=same && v->index.count?malloc(v->index.count*sizeof *old):NULL;
    if(!note || (next.count && (!folded || !visible)) || (same && v->index.count && !old)) {
        ce_outline_free(&next); free(folded); free(visible); free(note); free(old); return false;
    }
    if(old) {
        for(size_t i=0;i<v->index.count;i++) old[i]=(OutlineFold){v->index.entries[i].key,i,v->folded[i],0};
        qsort(old,v->index.count,sizeof *old,outline_fold_compare);
        for(size_t i=0;i<next.count;i++) {
            size_t lo=0,hi=v->index.count;
            while(lo<hi) { size_t mid=lo+(hi-lo)/2; if(old[mid].key<next.entries[i].key) lo=mid+1; else hi=mid; }
            if(lo<v->index.count && old[lo].key==next.entries[i].key) {
                /* Equal headings are matched in their previous stable order. */
                size_t pick=lo+old[lo].used++;
                if(pick<v->index.count && old[pick].key==old[lo].key) folded[i]=old[pick].folded;
            }
        }
    }
    free(old);
    OutlineContext context=same?v->context:(OutlineContext){0};
    size_t selected=same?v->selected:0;
    outline_clear(a); v=&a->outline_view;
    v->index=next; v->folded=folded; v->visible=visible; v->note=note;
    v->model=a->doc; v->revision=revision; v->valid=true;
    v->context=context;
    outline_visible(a); v->selected=v->count?SDL_min(selected,v->count-1):0;
    return true;
}
static size_t outline_count(App *a) { return outline_refresh(a)?a->outline_view.count:0; }
static SDL_FRect outline_list_box(const App *a) {
    SDL_FRect side=a->sidebar_area;
    return (SDL_FRect){side.x,side.y+SIDEBAR_LIST_TOP,SDL_max(0,side.w-1),SDL_max(0,side.h-SIDEBAR_LIST_TOP)};
}
static void outline_reveal_row(App *a,size_t row) {
    if(row>=a->outline_view.count) return;
    float h=outline_list_box(a).h,top=(float)row*OUTLINE_ROW_HEIGHT;
    if(top<a->sidebar_scroll) a->sidebar_scroll=top;
    else if(top+OUTLINE_ROW_HEIGHT>a->sidebar_scroll+h)
        a->sidebar_scroll=SDL_min(top,top+OUTLINE_ROW_HEIGHT-h);
}
#include "app_outline_context.inc"
static void outline_select_context(App *a) {
    if(!outline_refresh(a)) return;
    size_t row=outline_follow_context(a,true);
    a->outline_view.selected=row==SIZE_MAX?0:row;
    a->outline_view.list_height=outline_list_box(a).h;
}
static void outline_jump(App *a,size_t row) {
    if(!outline_refresh(a) || row>=a->outline_view.count) return;
    const CeOutlineEntry *entry=&a->outline_view.index.entries[a->outline_view.visible[row]];
    int offset=(int)entry->start;
    outline_return_to_manuscript(a);
    a->edit->cursor=offset; a->edit->cursor_trailing=false; a->edit->highlight1=a->edit->highlight2=-1;
    a->typing_mask=0; EditBox_SetFocus(a->edit,true);
    reveal_cursor(a); layout(a); platform_web_input_request_focus();
}
static bool outline_reorder(App *a,size_t source,size_t target,bool after) {
    OutlineView *v=&a->outline_view;
    if(source>=v->index.count || target>=v->index.count) return false;
    CeDocument *candidate=edit_candidate(a); if(!candidate) return false;
    size_t offset=0; uint64_t before=ce_document_revision(candidate);
    bool ok=ce_outline_move(candidate,v->index.entries[source].block_index,v->index.entries[target].block_index,
        after,&offset,a->edit_error,sizeof a->edit_error);
    if(!ok) { ce_document_free(candidate); message(a,a->edit_error); return false; }
    if(before==ce_document_revision(candidate)) { ce_document_free(candidate); return true; }
    if(!edit_commit(a,candidate,true,NULL,false)) { message(a,a->edit_error); return false; }
    sync_view(a); a->edit->cursor=(int)SDL_min(offset,ce_document_length(a->doc));
    a->edit->highlight1=a->edit->highlight2=-1; a->typing_mask=0;
    mark_changed(a); reveal_cursor(a);
    if(a->outline_keyboard) outline_select_context(a);
    message(a,"章节及其正文已移动 · 撤销可完整还原"); return true;
}
static size_t outline_hit_row(const App *a,float x,float y) {
    SDL_FRect list=outline_list_box(a);
    if(!contains(list,x,y)) return SIZE_MAX;
    size_t row=(size_t)((y-list.y+a->sidebar_scroll)/OUTLINE_ROW_HEIGHT);
    return row<a->outline_view.count?row:SIZE_MAX;
}
static float outline_indent(const App *a,size_t index) {
    const CeOutlineEntry *e=a->outline_view.index.entries;
    int depth=0;
    while(e[index].parent!=SIZE_MAX) { index=e[index].parent; depth++; }
    return a->sidebar_area.x+12+depth*SDL_clamp((a->sidebar_area.w-116)/5,4,12);
}
static bool outline_disclosure_at(const App *a,size_t index,float x) {
    float indent=outline_indent(a,index);
    return a->outline_view.index.entries[index].children && x>=indent-3 && x<indent+22;
}
static void outline_toggle_fold(App *a,size_t row) {
    OutlineView *v=&a->outline_view;
    size_t index=v->visible[row];
    v->folded[index]=!v->folded[index];
    outline_visible(a); v->selected=row;
    a->sidebar_scroll=SDL_clamp(a->sidebar_scroll,0,sidebar_scroll_max(a));
}
static void outline_title(App *a,const CeOutlineEntry *e,SDL_FRect box,SDL_Color color) {
    if(box.w<=0) return;
    char title[256];
    size_t bytes=e->end-e->start,n=SDL_min(bytes,sizeof title-1);
    const char *source=ce_document_text(a->doc)+e->start;
    while(n && ((unsigned char)source[n]&0xc0)==0x80) n--;
    memcpy(title,source,n); title[n]=0;
    const char *name=n?title:"无标题";
    bool temporary; int w=0,h=0;
    TTF_Text *text=ui_text(a,a->ui_font,name,&temporary);
    bool truncated=text && TTF_GetTextSize(text,&w,&h) && ((float)w>box.w || n<bytes);
    float end=box.w;
    if(truncated) {
        /* End on a shaped cluster and leave room for the ellipsis. */
        end=SDL_max(0,box.w-16);
        TTF_SubString cluster;
        if(TTF_GetTextSubStringForPoint(text,(int)end,h/2,&cluster))
            end=SDL_clamp(cluster.rect.x+(cluster.rect.x+cluster.rect.w<=end?cluster.rect.w:0),0,end);
    }
    if(temporary) TTF_DestroyText(text);
    clipped_label(a,name,(SDL_FRect){box.x,box.y,end,box.h},color);
    if(truncated) clipped_label(a,"…",(SDL_FRect){box.x+end,box.y,box.w-end,box.h},color);
}
static void outline_draw(App *a,SDL_Rect side,SDL_Color text) {
    if(!outline_refresh(a)) { clipped_label(a,"无法更新大纲",(SDL_FRect){16,side.y+12,side.w-24,30},text); return; }
    OutlineView *v=&a->outline_view;
    SDL_FRect list=outline_list_box(a);
    if(v->pointer && !SDL_RectsEqualFloat(&list,&v->pressed_list)) outline_cancel_pointer(a);
    if(a->outline_keyboard && v->list_height>list.h && v->selected<v->count) {
        float top=(float)v->selected*OUTLINE_ROW_HEIGHT;
        if(top>=a->sidebar_scroll && top+OUTLINE_ROW_HEIGHT<=a->sidebar_scroll+v->list_height)
            outline_reveal_row(a,v->selected);
    }
    v->list_height=list.h;
    size_t current=outline_follow_context(a,false);
    size_t first=(size_t)(a->sidebar_scroll/OUTLINE_ROW_HEIGHT),hover=SIZE_MAX;
    if(SDL_GetMouseFocus()==a->window && !a->tools && a->prompt_mode==PROMPT_NONE &&
       !a->library_open && !a->manager_open && !a->search_open) {
        float x,y; SDL_GetMouseState(&x,&y);
        if(SDL_RenderCoordinatesFromWindow(a->renderer,x,y,&x,&y)) hover=outline_hit_row(a,x,y);
    }
    SDL_Color muted=secondary_ink(a);
    SDL_Color accent=a->dark?(SDL_Color){151,197,174,255}:(SDL_Color){67,124,98,255};
    SDL_Color wash=a->dark?(SDL_Color){43,66,62,255}:(SDL_Color){222,235,226,255};
    SDL_Color border=a->dark?(SDL_Color){103,146,126,255}:(SDL_Color){130,160,142,255};
    for(size_t row=first;row<v->count;row++) {
        size_t index=v->visible[row]; const CeOutlineEntry *e=&v->index.entries[index];
        float y=side.y+(float)row*OUTLINE_ROW_HEIGHT-a->sidebar_scroll;
        if(y>=side.y+side.h) break;
        float left=(float)side.x,right=(float)(side.x+side.w),indent=outline_indent(a,index);
        SDL_FRect face={left+5,y+2,right-left-10,OUTLINE_ROW_HEIGHT-4};
        bool keyboard=a->outline_keyboard && row==v->selected;
        if(row==current) {
            fill(a,face,wash);
            fill(a,(SDL_FRect){left+6,y+11,3,22},accent);
        } else if(row==hover) {
            fill(a,face,a->dark?(SDL_Color){45,55,56,255}:(SDL_Color){230,236,231,255});
        }
        if(keyboard) {
            SDL_SetRenderDrawColor(a->renderer,border.r,border.g,border.b,255);
            SDL_RenderRect(a->renderer,&face);
        }
        SDL_Color glyphs=row==current?accent:muted;
        if(e->children) {
            float cx=indent+7,cy=y+OUTLINE_ROW_HEIGHT/2;
            SDL_FPoint chev[3]={{cx-5,cy-2},{cx,cy+3},{cx+5,cy-2}};
            if(v->folded[index]) {
                chev[0]=(SDL_FPoint){cx-2,cy-5}; chev[1]=(SDL_FPoint){cx+3,cy}; chev[2]=(SDL_FPoint){cx-2,cy+5};
            }
            SDL_SetRenderDrawColor(a->renderer,glyphs.r,glyphs.g,glyphs.b,255);
            SDL_RenderLines(a->renderer,chev,3);
        }
        float x=indent+22;
        float text_width=right-33-x;
        outline_title(a,e,(SDL_FRect){x,y+1,text_width,24},text);
        char length[48];
        SDL_snprintf(length,sizeof length,"%zu 字符",e->characters);
        float caption_right=right-27;
        float caption_x=SDL_max(left+12,SDL_min(x,caption_right-ui_label_width(a,a->caption_font,length)));
        small_label(a,length,(SDL_FRect){caption_x,y+23,caption_right-caption_x,20},muted);
        for(int r=0;r<3;r++) for(int c=0;c<2;c++)
            fill(a,(SDL_FRect){right-22+4*c,y+17+4*r,2,2},glyphs);
        if(v->pointer && v->handle && v->moved && index==v->target)
            fill(a,(SDL_FRect){left+8,y+(v->after?OUTLINE_ROW_HEIGHT-3:0),right-left-16,3},accent);
    }
    if(!v->count) {
        clipped_label(a,"用标题组织文章",(SDL_FRect){16,side.y+12,side.w-24,30},text);
        small_label(a,"输入 # 空格创建标题",(SDL_FRect){16,side.y+45,side.w-24,24},muted);
    }
}
static bool outline_key_event(App *a,SDL_Event *event) {
    if(!a->outline_keyboard || !outline_is_visible(a)) return false;
    if(event->type!=SDL_EVENT_KEY_DOWN) return event->type==SDL_EVENT_TEXT_INPUT ||
        event->type==SDL_EVENT_TEXT_EDITING || event->type==SDL_EVENT_KEY_UP;
    if(event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_ALT)) return false;
    outline_cancel_pointer(a);
    SDL_Keycode key=event->key.key;
    if(key==SDLK_ESCAPE || key==SDLK_TAB) {
        if(!event->key.repeat) outline_leave_keyboard(a);
        return true;
    }
    if(!outline_refresh(a) || !a->outline_view.count) return true;
    OutlineView *v=&a->outline_view;
    size_t row=SDL_min(v->selected,v->count-1),index=v->visible[row];
    const CeOutlineEntry *e=&v->index.entries[index];
    switch(key) {
        case SDLK_UP: if(row) row--; break;
        case SDLK_DOWN: if(row+1<v->count) row++; break;
        case SDLK_HOME: row=0; break;
        case SDLK_END: row=v->count-1; break;
        case SDLK_RIGHT:
            if(e->children && v->folded[index]) outline_toggle_fold(a,row);
            else if(e->children && row+1<v->count) row++;
            break;
        case SDLK_LEFT:
            if(e->children && !v->folded[index]) outline_toggle_fold(a,row);
            else if(e->parent!=SIZE_MAX) {
                size_t lo=0,hi=row;
                while(lo<hi) {
                    size_t mid=lo+(hi-lo)/2;
                    if(v->visible[mid]<e->parent) lo=mid+1;
                    else hi=mid;
                }
                row=lo;
            }
            break;
        case SDLK_RETURN: case SDLK_KP_ENTER:
            if(!event->key.repeat) outline_jump(a,row);
            return true;
        default: return true;
    }
    v->selected=row; outline_reveal_row(a,row);
    return true;
}
static void outline_drop_target(App *a,SDL_FRect list,float y) {
    OutlineView *v=&a->outline_view;
    float position=SDL_clamp(y-list.y+a->sidebar_scroll,0,(float)v->count*OUTLINE_ROW_HEIGHT-1);
    size_t row=(size_t)(position/OUTLINE_ROW_HEIGHT);
    v->target=v->visible[row];
    v->after=position-row*OUTLINE_ROW_HEIGHT>=OUTLINE_ROW_HEIGHT/2;
}
static bool outline_event(App *a,SDL_Event *event) {
    OutlineView *v=&a->outline_view;
    if(event->type==SDL_EVENT_WINDOW_FOCUS_LOST) { outline_cancel_pointer(a); return false; }
    SDL_FRect list=outline_list_box(a);
    if(v->pointer && (event->type==SDL_EVENT_MOUSE_MOTION || event->type==SDL_EVENT_MOUSE_BUTTON_UP)) {
        if(v->model!=a->doc || !v->note || !a->active || strcmp(v->note,a->active) ||
           v->drag_revision!=ce_document_revision(a->doc) || !outline_is_visible(a) ||
           !SDL_RectsEqualFloat(&list,&v->pressed_list)) {
            outline_cancel_pointer(a); return true;
        }
        float x=event->type==SDL_EVENT_MOUSE_MOTION?event->motion.x:event->button.x;
        float y=event->type==SDL_EVENT_MOUSE_MOTION?event->motion.y:event->button.y;
        if(event->type==SDL_EVENT_MOUSE_BUTTON_UP && event->button.button!=SDL_BUTTON_LEFT) return true;
        if(SDL_fabsf(x-v->down_x)>=CE_TOUCH_SLOP || SDL_fabsf(y-v->down_y)>=CE_TOUCH_SLOP) v->moved=true;
        if(event->type==SDL_EVENT_MOUSE_MOTION) {
            float limit=sidebar_scroll_max(a);
            if(v->moved && !v->handle) a->sidebar_scroll=SDL_clamp(a->sidebar_scroll+v->last_y-y,0,limit);
            if(v->moved && v->handle) {
                if(y<list.y+18) a->sidebar_scroll=SDL_max(0,a->sidebar_scroll-12);
                if(y>list.y+list.h-24) a->sidebar_scroll=SDL_min(limit,a->sidebar_scroll+12);
                outline_drop_target(a,list,y);
            }
            v->last_y=y; return true;
        }
        size_t row=outline_hit_row(a,x,y),pressed=v->pressed;
        bool move=v->moved && v->handle,click=!v->moved,disclosure=v->disclosure;
        outline_cancel_pointer(a);
        if(move && contains(list,x,y)) {
            /* The wheel can move the list after the last pointer motion. */
            outline_drop_target(a,list,y);
            outline_reorder(a,pressed,v->target,v->after);
        }
        else if(click && row!=SIZE_MAX && v->visible[row]==pressed) {
            bool fold=outline_disclosure_at(a,pressed,x);
            if(disclosure && fold) outline_toggle_fold(a,row);
            else if(!disclosure && !fold && !v->handle) outline_jump(a,row);
        }
        return true;
    }
    if(event->type!=SDL_EVENT_MOUSE_BUTTON_DOWN || event->button.button!=SDL_BUTTON_LEFT ||
       !outline_is_visible(a) || !contains(a->sidebar_area,event->button.x,event->button.y)) return false;
    float x=event->button.x,y=event->button.y;
    if(!a->focus && a->width>=700 && x>=a->sidebar_area.x+a->sidebar_area.w-4) return false;
    if(!outline_refresh(a)) return true;
    size_t row=outline_hit_row(a,x,y);
    if(row==SIZE_MAX) return true;
    size_t index=v->visible[row];
    v->selected=row; v->pointer=true; v->moved=false;
    v->handle=x>=list.x+list.w-32;
    v->disclosure=outline_disclosure_at(a,index,x);
    v->pressed=v->target=index; v->after=false;
    v->down_x=x; v->down_y=v->last_y=y;
    v->pressed_list=list; v->drag_revision=ce_document_revision(a->doc); SDL_CaptureMouse(true); return true;
}
