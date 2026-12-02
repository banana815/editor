static void manager_close(App *a);
static void list_stats_edit_goal(App *a);
static void prompt_button(App *a,SDL_FRect box,const char *name,SDL_Color bg,SDL_Color fg);
enum { STATS_ROW=40 };

static void list_panel_clear(ListStatsPanel *p) {
    TTF_DestroyText(p->scope); TTF_DestroyText(p->detail); TTF_DestroyText(p->goal);
    *p=(ListStatsPanel){0};
}

static void stats_scope_part(char *scope,size_t size,const char *label,const char *value) {
    if(!value || !*value) return;
    if(*scope) SDL_strlcat(scope," · ",size);
    SDL_strlcat(scope,label,size); SDL_strlcat(scope,value,size);
}
static void list_panel_scope(const App *a,char scope[1024]) {
    static const char *const states[]={"","草稿","待修改","已发布"};
    scope[0]=0;
    stats_scope_part(scope,1024,"文件夹：",a->folder_filter);
    stats_scope_part(scope,1024,"标签：",a->tag_filter);
    stats_scope_part(scope,1024,"状态：",states[a->status_filter]);
    stats_scope_part(scope,1024,"类型：",a->material_filter==1?"正文":a->material_filter==2?"素材":"");
    if(!*scope) SDL_strlcpy(scope,"全部文章",1024);
}

/* Wrap once per text/width change. Long folder names and failed filenames
 * remain readable by scrolling the body on small screens. */
static int list_panel_wrap(App *a,TTF_Text **owned,const char *value,float width) {
    if(!value || !*value) { TTF_DestroyText(*owned); *owned=NULL; return 0; }
    if(!*owned) *owned=TTF_CreateText(a->engine,a->ui_font,value,0);
    else if(strcmp((*owned)->text,value)) TTF_SetTextString(*owned,value,0);
    if(!*owned) return 0;
    int wrap=SDL_max(1,(int)width),old=0,h=0;
    if(!TTF_GetTextWrapWidth(*owned,&old) || old!=wrap) TTF_SetTextWrapWidth(*owned,wrap);
    TTF_GetTextSize(*owned,NULL,&h);
    return h;
}
static void list_panel_scroll(App *a,float value) {
    a->manager_scroll=SDL_clamp(value,0,SDL_max(0,a->list_panel.content_height-a->list_panel.body.h));
}
static void list_panel_goal_text(const App *a,const CeListStatsView *v,bool measured,char text[1024]) {
    text[0]=0;
    if(!v->goal_available) return;
    const char *scope=*a->folder_filter?"文件夹正文目标":"全库正文目标";
    const char *unit=v->goal_words?"词":"字符";
    if(v->goal_error && *v->goal_error) SDL_snprintf(text,1024,"%s · %s",scope,v->goal_error);
    else if(!v->goal_target) SDL_snprintf(text,1024,"%s：未设置",scope);
    else if(!measured) SDL_snprintf(text,1024,"%s：— / %llu %s",scope,(unsigned long long)v->goal_target,unit);
    else if(v->goal_skipped)
        SDL_snprintf(text,1024,"%s · 已读正文 %llu / %llu %s（跳过 %llu 篇正文）",scope,
                     (unsigned long long)v->goal_progress,(unsigned long long)v->goal_target,unit,
                     (unsigned long long)v->goal_skipped);
    else SDL_snprintf(text,1024,"%s：%llu / %llu %s",scope,(unsigned long long)v->goal_progress,
                      (unsigned long long)v->goal_target,unit);
}
static void list_panel_layout(App *a) {
    ListStatsPanel *p=&a->list_panel;
    float w=SDL_max(1,SDL_min(560,a->width-16)),h=SDL_max(1,SDL_min(436,a->height-12));
    a->manager_area=(SDL_FRect){SDL_floorf((a->width-w)/2),SDL_floorf((a->height-h)/2),w,h};
    float pad=SDL_min(18,w*.045f),edge=SDL_min(14,h*.04f),gap=SDL_min(8,h*.025f);
    float x=a->manager_area.x+pad,y=a->manager_area.y+edge,inner=w-2*pad;
    float button=SDL_min(44,h*.185f),close=SDL_min(70,inner*.26f);
    a->manager_close=p->buttons[STATS_CLOSE]=(SDL_FRect){x+inner-close,y,close,button};
    float bottom=a->manager_area.y+h-edge-button;
    float refresh=SDL_min(90,inner*.27f),segment=(inner-refresh-gap*2)/2;
    p->buttons[STATS_TEXT]=(SDL_FRect){x,bottom,segment,button};
    p->buttons[STATS_ALL]=(SDL_FRect){x+segment+gap,bottom,segment,button};
    p->buttons[STATS_REFRESH]=(SDL_FRect){x+inner-refresh,bottom,refresh,button};
    p->body=(SDL_FRect){x,y+button+gap,inner,SDL_max(1,bottom-y-button-2*gap)};
    char scope[1024],detail[1024]="";
    list_panel_scope(a,scope);
    CeListStatsView v=list_stats_view(a,p->include_material);
    bool failed=v.error && *v.error;
    bool measured=!list_stats_running(a) && !failed;
    p->goal_editable=v.goal_available && measured && !(v.goal_error && *v.goal_error);
    float goal_width=SDL_min(64,inner*.22f);
    p->buttons[STATS_GOAL]=v.goal_available?(SDL_FRect){a->manager_close.x-gap-goal_width,y,goal_width,button}:(SDL_FRect){0};
    if(failed) SDL_strlcpy(detail,v.error,sizeof detail);
    else if(!list_stats_running(a)) {
        if(v.skipped && v.skipped_name && *v.skipped_name)
            SDL_snprintf(detail,sizeof detail,"跳过示例：%s%s%s",v.skipped_name,
                         v.skipped_reason && *v.skipped_reason?" · ":"",v.skipped_reason?v.skipped_reason:"");
        else if(!v.total) SDL_strlcpy(detail,"当前列表没有文章。",sizeof detail);
        else if(!v.included && !v.skipped)
            SDL_strlcpy(detail,p->include_material?"当前范围没有可统计的文章。":"当前范围没有正文稿。",sizeof detail);
    }
    p->scope_height=list_panel_wrap(a,&p->scope,scope,inner-8);
    char goal[1024];
    list_panel_goal_text(a,&v,measured,goal);
    p->goal_height=list_panel_wrap(a,&p->goal,goal,inner-8);
    p->detail_height=list_panel_wrap(a,&p->detail,detail,inner-8);
    p->content_height=39+p->scope_height+12+(p->goal_height?p->goal_height+14:0)+
        (failed?0:5*STATS_ROW)+(p->detail_height?p->detail_height+15:0);
    list_panel_scroll(a,a->manager_scroll);
}
static bool list_panel_enabled(const App *a,StatsControl control) {
    if(control==STATS_GOAL) return a->list_panel.goal_editable;
    if(control==STATS_REFRESH) return !list_stats_running(a);
    return true;
}

static void list_panel_wrapped(App *a,TTF_Text *text,float x,float y,SDL_Color ink_color) {
    if(!text) return;
    TTF_SetTextColor(text,ink_color.r,ink_color.g,ink_color.b,255);
    ce_draw_text(a->renderer,text,x,y);
}
static void list_panel_draw(App *a) {
    list_panel_layout(a);
    ListStatsPanel *p=&a->list_panel;
    CeListStatsView v=list_stats_view(a,p->include_material);
    bool running=list_stats_running(a),failed=v.error && *v.error;
    SDL_Color fg=ink(a),muted=secondary_ink(a),bg=paper(a);
    SDL_Color surface=a->dark?(SDL_Color){43,52,54,255}:(SDL_Color){237,242,238,255};
    SDL_Color active=a->dark?(SDL_Color){153,199,176,255}:(SDL_Color){51,105,81,255};
    SDL_Color rule=a->dark?(SDL_Color){65,77,72,255}:(SDL_Color){214,223,216,255};
    SDL_Color warning=a->dark?(SDL_Color){241,180,159,255}:(SDL_Color){143,66,43,255};
    SDL_BlendMode blend=SDL_BLENDMODE_NONE; SDL_GetRenderDrawBlendMode(a->renderer,&blend);
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_BLEND);
    fill(a,(SDL_FRect){0,0,(float)a->width,(float)a->height},(SDL_Color){15,22,21,90});
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_NONE);
    SDL_FRect frame=a->manager_area,body=p->body,close=a->manager_close;
    fill(a,frame,rule); fill(a,(SDL_FRect){frame.x+1,frame.y+1,frame.w-2,frame.h-2},bg);
    float title_end=v.goal_available?p->buttons[STATS_GOAL].x:close.x;
    clipped_font_label(a,a->font,"当前列表统计",(SDL_FRect){body.x,close.y+SDL_max(0,(close.h-30)/2),title_end-body.x-4,close.h},fg);
    const char *names[]={"仅正文","含素材","刷新","目标",running?"取消":"关闭"};
    for(int i=0;i<STATS_BUTTONS;i++) {
        if(i==STATS_GOAL && !v.goal_available) continue;
        bool selected=i==(p->include_material?STATS_ALL:STATS_TEXT);
        bool disabled=!list_panel_enabled(a,(StatsControl)i);
        SDL_FRect box=p->buttons[i];
        prompt_button(a,box,names[i],selected?active:surface,selected?bg:disabled?muted:fg);
        if(p->focus==(StatsControl)i && !disabled) {
            SDL_SetRenderDrawColor(a->renderer,fg.r,fg.g,fg.b,255); SDL_RenderRect(a->renderer,&box);
        }
    }
    SDL_Rect previous,clip={(int)body.x,(int)body.y,(int)body.w,(int)body.h};
    bool clipped=SDL_RenderClipEnabled(a->renderer) && SDL_GetRenderClipRect(a->renderer,&previous);
    if(clipped && !SDL_GetRectIntersection(&clip,&previous,&clip)) clip=(SDL_Rect){0};
    SDL_SetRenderClipRect(a->renderer,&clip);
    float y=body.y-a->manager_scroll;
    char status[192];
    if(failed) SDL_strlcpy(status,"统计未完成",sizeof status);
    else if(running) SDL_snprintf(status,sizeof status,"正在统计 · 已检查 %zu / %zu 篇",v.checked,v.total);
    else SDL_snprintf(status,sizeof status,"已检查 %zu / %zu 篇 · 已跳过 %llu 篇",v.checked,v.total,(unsigned long long)v.skipped);
    small_label(a,status,(SDL_FRect){body.x,y+3,body.w-6,23},failed?warning:muted);
    if(running) {
        fill(a,(SDL_FRect){body.x,y+27,body.w-6,3},surface);
        if(v.total) fill(a,(SDL_FRect){body.x,y+27,(body.w-6)*(float)v.checked/(float)v.total,3},active);
    }
    y+=39;
    list_panel_wrapped(a,p->scope,body.x,y,fg); y+=p->scope_height+12;
    if(p->goal_height) {
        bool bad_goal=v.goal_error && *v.goal_error;
        list_panel_wrapped(a,p->goal,body.x,y,bad_goal?warning:fg); y+=p->goal_height;
        if(p->goal_editable && v.goal_target) {
            double fraction=(double)v.goal_progress/(double)v.goal_target;
            fill(a,(SDL_FRect){body.x,y+3,body.w-6,3},rule);
            fill(a,(SDL_FRect){body.x,y+3,(body.w-6)*(float)SDL_min(1.0,fraction),3},active);
        }
        y+=14;
    }
    if(!failed) {
        const char *metrics[]={"已统计文章","字符","词","段落","预计阅读"};
        uint64_t counts[]={v.included,v.characters,v.words,v.paragraphs,v.reading_minutes};
        for(size_t i=0;i<SDL_arraysize(metrics);i++) {
            char number[64]="—";
            if(!running) SDL_snprintf(number,sizeof number,"%llu%s",(unsigned long long)counts[i],i==4?" 分钟":i==0?" 篇":"");
            float width=ui_label_width(a,a->ui_font,number);
            fill(a,(SDL_FRect){body.x,y,body.w-6,1},rule);
            clipped_label(a,metrics[i],(SDL_FRect){body.x,y+8,SDL_max(1,body.w-width-20),29},muted);
            clipped_label(a,number,(SDL_FRect){body.x+body.w-width-8,y+8,width+2,29},fg);
            y+=STATS_ROW;
        }
    }
    if(p->detail_height) list_panel_wrapped(a,p->detail,body.x,y+5,failed || v.skipped?warning:muted);
    if(p->content_height>body.h) {
        float thumb=SDL_min(body.h,SDL_max(10,body.h*body.h/p->content_height));
        fill(a,(SDL_FRect){body.x+body.w-3,body.y+(body.h-thumb)*a->manager_scroll/(p->content_height-body.h),3,thumb},rule);
    }
    SDL_SetRenderClipRect(a->renderer,clipped?&previous:NULL);
    SDL_SetRenderDrawBlendMode(a->renderer,blend);
}

static void list_panel_activate(App *a,StatsControl control) {
    ListStatsPanel *p=&a->list_panel;
    if(!list_panel_enabled(a,control)) return;
    if(control==STATS_CLOSE) { manager_close(a); return; }
    if(control==STATS_GOAL) { p->focus=control; list_stats_edit_goal(a); return; }
    if(control==STATS_REFRESH) {
        a->manager_scroll=0;
        list_stats_start(a);
        p->focus=p->include_material?STATS_ALL:STATS_TEXT;
    } else {
        p->include_material=control==STATS_ALL;
        p->focus=control;
    }
    list_panel_layout(a); a->redraw=true;
}
static StatsControl list_panel_hit(const App *a,float x,float y) {
    for(int i=0;i<STATS_BUTTONS;i++)
        if(contains(a->list_panel.buttons[i],x,y) && list_panel_enabled(a,(StatsControl)i)) return (StatsControl)i;
    return STATS_BUTTONS;
}
static void list_panel_event(App *a,SDL_Event *e) {
    ListStatsPanel *p=&a->list_panel;
    list_panel_layout(a);
    if(e->type==SDL_EVENT_KEY_DOWN) {
        a->manager_pointer=false;
        switch(e->key.key) {
            case SDLK_ESCAPE: if(!e->key.repeat) manager_close(a); break;
            case SDLK_TAB: {
                int direction=e->key.mod&SDL_KMOD_SHIFT?-1:1;
                do p->focus=(StatsControl)((p->focus+STATS_BUTTONS+direction)%STATS_BUTTONS);
                while(!list_panel_enabled(a,p->focus));
                break;
            }
            case SDLK_SPACE: case SDLK_RETURN: case SDLK_KP_ENTER:
                if(!e->key.repeat) list_panel_activate(a,p->focus);
                break;
            case SDLK_LEFT: case SDLK_RIGHT:
                if(p->focus==STATS_TEXT || p->focus==STATS_ALL)
                    list_panel_activate(a,e->key.key==SDLK_LEFT?STATS_TEXT:STATS_ALL);
                break;
            case SDLK_UP: list_panel_scroll(a,a->manager_scroll-STATS_ROW); break;
            case SDLK_DOWN: list_panel_scroll(a,a->manager_scroll+STATS_ROW); break;
            case SDLK_PAGEUP: list_panel_scroll(a,a->manager_scroll-p->body.h); break;
            case SDLK_PAGEDOWN: list_panel_scroll(a,a->manager_scroll+p->body.h); break;
            case SDLK_HOME: list_panel_scroll(a,0); break;
            case SDLK_END: list_panel_scroll(a,p->content_height); break;
            default: break;
        }
    } else if(e->type==SDL_EVENT_MOUSE_WHEEL && contains(p->body,e->wheel.mouse_x,e->wheel.mouse_y)) {
        float dy=e->wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-e->wheel.y:e->wheel.y;
        list_panel_scroll(a,a->manager_scroll-dy*STATS_ROW);
    } else if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button==SDL_BUTTON_LEFT) {
        a->manager_pointer=true; a->manager_moved=false;
        a->manager_pointer_x=e->button.x; a->manager_pointer_y=a->manager_pointer_last_y=e->button.y;
        a->manager_preview_drag=contains(p->body,e->button.x,e->button.y);
        p->pressed=list_panel_hit(a,e->button.x,e->button.y);
    } else if(e->type==SDL_EVENT_MOUSE_MOTION && a->manager_pointer) {
        if(SDL_fabsf(e->motion.y-a->manager_pointer_y)>=CE_TOUCH_SLOP ||
           SDL_fabsf(e->motion.x-a->manager_pointer_x)>=CE_TOUCH_SLOP) a->manager_moved=true;
        if(a->manager_moved && a->manager_preview_drag)
            list_panel_scroll(a,a->manager_scroll+a->manager_pointer_last_y-e->motion.y);
        a->manager_pointer_last_y=e->motion.y;
    } else if(e->type==SDL_EVENT_MOUSE_BUTTON_UP && a->manager_pointer && e->button.button==SDL_BUTTON_LEFT) {
        a->manager_pointer=false;
        StatsControl control=list_panel_hit(a,e->button.x,e->button.y);
        if(!a->manager_moved && control!=STATS_BUTTONS && control==p->pressed &&
           SDL_fabsf(e->button.y-a->manager_pointer_y)<CE_TOUCH_SLOP && SDL_fabsf(e->button.x-a->manager_pointer_x)<CE_TOUCH_SLOP)
            list_panel_activate(a,control);
    } else if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST) a->manager_pointer=false;
}
