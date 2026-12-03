/* Included after the list statistics panel to share wrapped text rendering. */
static void saved_filters_add(App *a);
static void saved_filters_update(App *a);
static void saved_filters_delete(App *a);
static void saved_filters_apply(App *a);
static void saved_filters_close(App *a,bool applied);
static void saved_filters_summary(const CeWritingFilter *filter,char *text,size_t size);
static CeWritingFilter saved_filters_current(const App *a);
enum { SAVED_FILTER_ROW=44 };

static void saved_filters_panel_clear(App *a) {
    TTF_DestroyText(a->saved_filters.detail_text);
    a->saved_filters.detail_text=NULL;
}

static bool saved_filters_confirming(const SavedFiltersPanel *p) {
    return p->confirm_update || p->confirm_delete;
}
static bool saved_filters_enabled(const SavedFiltersPanel *p,SavedFilterControl control) {
    if(control>=FILTER_CONTROLS || p->controls[control].w<=0) return false;
    if(control==FILTER_DETAIL) return p->detail_height>p->controls[FILTER_DETAIL].h;
    if(control==FILTER_LIST) return p->list.count>0;
    if(control==FILTER_APPLY || control==FILTER_UPDATE || control==FILTER_DELETE || control==FILTER_CONFIRM)
        return p->selected<p->list.count;
    return true;
}

static void saved_filters_scroll(SavedFiltersPanel *p,SavedFilterControl control,float offset) {
    if(control==FILTER_DETAIL)
        p->detail_scroll=SDL_clamp(offset,0,SDL_max(0,p->detail_height-p->controls[FILTER_DETAIL].h));
    if(control==FILTER_LIST)
        p->scroll=SDL_clamp(offset,0,SDL_max(0,p->list.count*SAVED_FILTER_ROW-p->controls[FILTER_LIST].h));
}

static void saved_filters_layout(App *a) {
    SavedFiltersPanel *p=&a->saved_filters;
    bool confirming=saved_filters_confirming(p);
    float w=SDL_max(1,SDL_min(620,a->width-16)),h=SDL_max(1,SDL_min(528,a->height-16));
    float x=SDL_floorf((a->width-w)/2),y=SDL_floorf((a->height-h)/2);
    a->manager_area=(SDL_FRect){x,y,w,h};
    float pad=SDL_min(16,w*.045f),gap=SDL_min(8,h*.025f),inner=w-2*pad;
    float button=SDL_min(44,h*.17f),top=y+pad,bottom=y+h-pad-button;
    x+=pad;
    SDL_memset(p->controls,0,sizeof p->controls);
    if(!confirming) p->controls[FILTER_CLOSE]=(SDL_FRect){x+inner-68,top,68,button};
    a->manager_close=p->controls[FILTER_CLOSE];
    int columns=confirming || inner<420?2:4;
    int count=confirming?2:4;
    float bw=(inner-(columns-1)*gap)/columns;
    float actions=bottom-((count-1)/columns)*(button+gap);
    for(int i=0;i<count;i++)
        p->controls[(confirming?FILTER_CANCEL:FILTER_ADD)+i]=(SDL_FRect){
            x+(i%columns)*(bw+gap),actions+(i/columns)*(button+gap),bw,button};
    float body_y=top+button+gap,body_h=SDL_max(1,actions-gap-body_y);
    CeWritingFilter current=saved_filters_current(a);
    char current_scope[1024],selected_scope[1024],detail[4096];
    saved_filters_summary(&current,current_scope,sizeof current_scope);
    if(p->selected<p->list.count) {
        saved_filters_summary(&p->list.entries[p->selected].filter,selected_scope,sizeof selected_scope);
        SDL_snprintf(detail,sizeof detail,"当前：%s\n所选「%s」：%s",current_scope,
                     p->list.entries[p->selected].name,selected_scope);
    } else SDL_snprintf(detail,sizeof detail,"当前：%s",current_scope);
    if(p->list.skipped) {
        char skipped[96];
        SDL_snprintf(skipped,sizeof skipped,"\n已跳过 %zu 项无法读取的筛选",p->list.skipped);
        SDL_strlcat(detail,skipped,sizeof detail);
    }
    if(confirming) SDL_strlcat(detail,p->confirm_update?"\n\n将用当前条件替换所选筛选。":"\n\n删除后无法恢复。",sizeof detail);
    p->detail_height=(float)list_panel_wrap(a,&p->detail_text,detail,inner-12);
    float detail_h=confirming?body_h:SDL_min(p->detail_height,body_h*.46f);
    p->controls[FILTER_DETAIL]=(SDL_FRect){x,body_y,inner,detail_h};
    if(!confirming)
        p->controls[FILTER_LIST]=(SDL_FRect){x,body_y+detail_h+gap,inner,SDL_max(1,body_h-detail_h-gap)};
    if(!confirming && (!p->laid_out || p->selected!=p->layout_selected || p->list.count!=p->layout_count)) {
        p->detail_scroll=0;
        if(p->selected<p->list.count) {
            float row_y=p->selected*SAVED_FILTER_ROW;
            if(row_y<p->scroll) p->scroll=row_y;
            if(row_y+SAVED_FILTER_ROW>p->scroll+p->controls[FILTER_LIST].h)
                p->scroll=row_y+SAVED_FILTER_ROW-p->controls[FILTER_LIST].h;
        }
        p->laid_out=true; p->layout_selected=p->selected; p->layout_count=p->list.count;
    }
    saved_filters_scroll(p,FILTER_DETAIL,p->detail_scroll);
    saved_filters_scroll(p,FILTER_LIST,p->scroll);
    if(!saved_filters_enabled(p,p->focus)) p->focus=confirming?FILTER_CANCEL:p->list.count?FILTER_LIST:FILTER_ADD;
}

static void saved_filters_scrollbar(App *a,SDL_FRect box,float total,float offset) {
    if(total<=box.h || !box.h) return;
    float h=SDL_min(box.h,SDL_max(12,box.h*box.h/total));
    fill(a,(SDL_FRect){box.x+box.w-3,box.y+(box.h-h)*offset/(total-box.h),3,h},secondary_ink(a));
}

static void saved_filters_draw(App *a) {
    saved_filters_layout(a);
    SavedFiltersPanel *p=&a->saved_filters;
    bool confirming=saved_filters_confirming(p);
    SDL_Color fg=ink(a),bg=paper(a),muted=secondary_ink(a);
    SDL_Color surface=a->dark?(SDL_Color){43,52,54,255}:(SDL_Color){237,242,238,255};
    SDL_Color selected=a->dark?(SDL_Color){61,92,76,255}:(SDL_Color){211,231,216,255};
    SDL_BlendMode old=SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawBlendMode(a->renderer,&old);
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_BLEND);
    fill(a,(SDL_FRect){0,0,(float)a->width,(float)a->height},(SDL_Color){15,22,21,90});
    SDL_SetRenderDrawBlendMode(a->renderer,old);
    fill(a,a->manager_area,bg);
    SDL_FRect detail=p->controls[FILTER_DETAIL],rows=p->controls[FILTER_LIST];
    const char *title=p->confirm_delete?"删除常用筛选？":p->confirm_update?"更新常用筛选？":"常用筛选";
    float right=confirming?detail.x+detail.w:a->manager_close.x-4;
    clipped_label(a,title,(SDL_FRect){detail.x,detail.y-44,right-detail.x,35},fg);
    SDL_Rect previous;
    const SDL_Rect *outer=SDL_RenderClipEnabled(a->renderer) && SDL_GetRenderClipRect(a->renderer,&previous)?&previous:NULL;
    for(int i=FILTER_LIST;i<=FILTER_DETAIL;i++) {
        SDL_FRect box=p->controls[i];
        if(box.w<=0) continue;
        SDL_Rect clip={(int)box.x,(int)box.y,(int)box.w,(int)box.h};
        if(outer && !SDL_GetRectIntersection(outer,&clip,&clip)) clip=(SDL_Rect){0};
        SDL_SetRenderClipRect(a->renderer,&clip);
        if(i==FILTER_DETAIL) {
            list_panel_wrapped(a,p->detail_text,box.x+2,box.y-p->detail_scroll,muted);
            saved_filters_scrollbar(a,box,p->detail_height,p->detail_scroll);
        } else {
            if(!p->list.count) clipped_label(a,"尚未保存筛选",(SDL_FRect){box.x+8,box.y+8,box.w-16,30},muted);
            size_t start=(size_t)(p->scroll/SAVED_FILTER_ROW);
            for(size_t row=start;row<p->list.count;row++) {
                float y=rows.y+row*SAVED_FILTER_ROW-p->scroll;
                if(y>=rows.y+rows.h) break;
                if(row==p->selected) fill(a,(SDL_FRect){rows.x,y,rows.w,SAVED_FILTER_ROW},selected);
                clipped_label(a,p->list.entries[row].name,(SDL_FRect){rows.x+9,y+8,rows.w-22,30},fg);
            }
            saved_filters_scrollbar(a,rows,(float)p->list.count*SAVED_FILTER_ROW,p->scroll);
        }
        SDL_SetRenderClipRect(a->renderer,outer);
    }
    const char *const names[]={"保存当前","应用","更新","删除","关闭","取消",p->confirm_update?"确认更新":"确认删除"};
    for(int i=FILTER_ADD;i<FILTER_CONTROLS;i++) {
        SDL_FRect box=p->controls[i];
        if(box.w>0) prompt_button(a,box,names[i-FILTER_ADD],surface,saved_filters_enabled(p,(SavedFilterControl)i)?fg:muted);
    }
    if(saved_filters_enabled(p,p->focus)) {
        SDL_SetRenderDrawColor(a->renderer,fg.r,fg.g,fg.b,255);
        SDL_RenderRect(a->renderer,&p->controls[p->focus]);
    }
}

static void saved_filters_select(App *a,size_t row) {
    SavedFiltersPanel *p=&a->saved_filters;
    if(row>=p->list.count) return;
    p->selected=row; p->focus=FILTER_LIST; p->detail_scroll=0;
    p->laid_out=false;
    saved_filters_layout(a);
}

static void saved_filters_activate(App *a,SavedFilterControl control) {
    SavedFiltersPanel *p=&a->saved_filters;
    if(!saved_filters_enabled(p,control)) return;
    switch(control) {
        case FILTER_LIST: case FILTER_APPLY: saved_filters_apply(a); break;
        case FILTER_ADD: saved_filters_add(a); break;
        case FILTER_UPDATE: case FILTER_DELETE:
            p->confirm_update=control==FILTER_UPDATE; p->confirm_delete=control==FILTER_DELETE;
            p->focus=FILTER_CANCEL; p->detail_scroll=0; break;
        case FILTER_CONFIRM: {
            bool update=p->confirm_update;
            p->confirm_update=p->confirm_delete=false; p->focus=FILTER_LIST; p->detail_scroll=0;
            if(update) saved_filters_update(a); else saved_filters_delete(a);
            break;
        }
        case FILTER_CANCEL:
            p->focus=p->confirm_update?FILTER_UPDATE:FILTER_DELETE;
            p->confirm_update=p->confirm_delete=false; p->detail_scroll=0; break;
        case FILTER_CLOSE: saved_filters_close(a,false); break;
        default: break;
    }
    a->redraw=true;
}

static SavedFilterControl saved_filters_hit(const SavedFiltersPanel *p,float x,float y) {
    for(int i=0;i<FILTER_CONTROLS;i++) {
        SavedFilterControl control=(SavedFilterControl)i;
        if(saved_filters_enabled(p,control) && contains(p->controls[i],x,y)) return control;
    }
    return FILTER_CONTROLS;
}
static size_t saved_filters_row(const SavedFiltersPanel *p,float x,float y) {
    SDL_FRect list=p->controls[FILTER_LIST];
    if(!contains(list,x,y)) return SIZE_MAX;
    size_t row=(size_t)((p->scroll+y-list.y)/SAVED_FILTER_ROW);
    return row<p->list.count?row:SIZE_MAX;
}

static void saved_filters_key(App *a,const SDL_KeyboardEvent *key) {
    SavedFiltersPanel *p=&a->saved_filters;
    bool confirming=saved_filters_confirming(p);
    if(key->key==SDLK_ESCAPE) {
        if(!key->repeat) saved_filters_activate(a,confirming?FILTER_CANCEL:FILTER_CLOSE);
    } else if(key->key==SDLK_TAB) {
        int dir=key->mod&SDL_KMOD_SHIFT?-1:1;
        do p->focus=(SavedFilterControl)((p->focus+FILTER_CONTROLS+dir)%FILTER_CONTROLS);
        while(!saved_filters_enabled(p,p->focus));
    } else if(key->key==SDLK_RETURN || key->key==SDLK_KP_ENTER || key->key==SDLK_SPACE) {
        if(!key->repeat) saved_filters_activate(a,p->focus);
    } else if(p->focus==FILTER_DETAIL) {
        SDL_FRect box=p->controls[FILTER_DETAIL];
        float step=key->key==SDLK_UP?-44:key->key==SDLK_DOWN?44:key->key==SDLK_PAGEUP?-box.h:key->key==SDLK_PAGEDOWN?box.h:0;
        float y=key->key==SDLK_HOME?0:key->key==SDLK_END?p->detail_height:p->detail_scroll+step;
        saved_filters_scroll(p,FILTER_DETAIL,y);
    } else if(confirming && (key->key==SDLK_LEFT || key->key==SDLK_RIGHT)) {
        p->focus=key->key==SDLK_LEFT?FILTER_CANCEL:FILTER_CONFIRM;
    } else if(!confirming && p->list.count) {
        size_t row=SDL_min(p->selected,p->list.count-1);
        size_t page=SDL_max((size_t)1,(size_t)(p->controls[FILTER_LIST].h/SAVED_FILTER_ROW));
        switch(key->key) {
            case SDLK_UP: if(row) --row; break;
            case SDLK_DOWN: row=SDL_min(row+1,p->list.count-1); break;
            case SDLK_PAGEUP: row=row>page?row-page:0; break;
            case SDLK_PAGEDOWN: row=SDL_min(row+page,p->list.count-1); break;
            case SDLK_HOME: row=0; break;
            case SDLK_END: row=p->list.count-1; break;
            default: return;
        }
        saved_filters_select(a,row);
    }
}

static bool saved_filters_event(App *a,SDL_Event *e) {
    if(!a->manager_open || a->manager_mode!=MANAGER_SAVED_FILTERS) return false;
    SavedFiltersPanel *p=&a->saved_filters;
    saved_filters_layout(a);
    if(e->type==SDL_EVENT_KEY_DOWN) {
        a->manager_pointer=false;
        saved_filters_key(a,&e->key);
    } else if(e->type==SDL_EVENT_MOUSE_WHEEL) {
        float x=e->wheel.mouse_x,y=e->wheel.mouse_y;
        float delta=(e->wheel.direction==SDL_MOUSEWHEEL_FLIPPED?e->wheel.y:-e->wheel.y)*SAVED_FILTER_ROW;
        if(contains(p->controls[FILTER_DETAIL],x,y)) saved_filters_scroll(p,FILTER_DETAIL,p->detail_scroll+delta);
        else if(contains(p->controls[FILTER_LIST],x,y)) saved_filters_scroll(p,FILTER_LIST,p->scroll+delta);
    } else if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button==SDL_BUTTON_LEFT) {
        a->manager_pointer=true; a->manager_moved=false;
        a->manager_pointer_x=e->button.x; a->manager_pointer_y=e->button.y;
        p->pressed=saved_filters_hit(p,e->button.x,e->button.y);
        p->pressed_row=saved_filters_row(p,e->button.x,e->button.y);
        p->press_scroll=p->pressed==FILTER_DETAIL?p->detail_scroll:p->scroll;
    } else if(e->type==SDL_EVENT_MOUSE_MOTION && a->manager_pointer) {
        float dy=e->motion.y-a->manager_pointer_y;
        if(SDL_fabsf(dy)>=CE_TOUCH_SLOP || SDL_fabsf(e->motion.x-a->manager_pointer_x)>=CE_TOUCH_SLOP)
            a->manager_moved=true;
        if(a->manager_moved) saved_filters_scroll(p,p->pressed,p->press_scroll-dy);
    } else if(e->type==SDL_EVENT_MOUSE_BUTTON_UP && e->button.button==SDL_BUTTON_LEFT && a->manager_pointer) {
        a->manager_pointer=false;
        SavedFilterControl control=saved_filters_hit(p,e->button.x,e->button.y);
        if(!a->manager_moved && control==p->pressed && control!=FILTER_CONTROLS &&
            SDL_fabsf(e->button.x-a->manager_pointer_x)<CE_TOUCH_SLOP &&
            SDL_fabsf(e->button.y-a->manager_pointer_y)<CE_TOUCH_SLOP) {
            if(control==FILTER_LIST) {
                size_t row=saved_filters_row(p,e->button.x,e->button.y);
                if(row==p->pressed_row) saved_filters_select(a,row);
            } else {
                p->focus=control;
                saved_filters_activate(a,control);
            }
        }
    } else if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST) a->manager_pointer=false;
    a->redraw=true;
    return true;
}
