static bool preview_stacked(const App *a) {
    return !preview_short_reader(a) && a->preview.area.w<540 && a->preview.area.h>=200;
}
static void preview_layout(App *a,float left,float top) {
    BlogPreview *p=&a->preview;
    p->area=p->viewport=p->error_view=(SDL_FRect){0};
    SDL_zero(p->buttons);
    if(!preview_visible(a)) return;
    bool reader=preview_short_reader(a);
    if(reader) top=0;
    float available=a->width-left;
    float footer=reader?PREVIEW_SHORT_FOOTER_HEIGHT:workspace_footer_height(a);
    float height=SDL_max(40,a->height-top-footer);
    if(!a->focus && available>=760) {
        float half=available*.5f;
        a->editor_area.x=left+24; a->editor_area.w=half-48;
        p->area=(SDL_FRect){left+half,top,half,height};
    } else {
        p->area=(SDL_FRect){0,top,(float)a->width,height};
        if(!outline_is_visible(a)) a->sidebar_area.w=0;
    }
    if(p->choose_initial) {
        if(!p->preset_explicit) p->mobile=(p->area.w-20)/720<.75f;
        p->choose_initial=false;
    }
    bool stack=preview_stacked(a);
    float margin=SDL_min(8,p->area.w*.025f),right=p->area.x+p->area.w-margin;
    float close=SDL_min(52,p->area.w*.163f),export=SDL_min(94,p->area.w*.295f);
    float gap=SDL_min(6,p->area.w*.019f);
    float x=p->area.x+(p->area.w>=540?108:margin),y=p->area.y+(stack?44:0);
    p->buttons[3]=(SDL_FRect){right-close,p->area.y,close,44};
    float export_right=stack?right:p->buttons[3].x-gap;
    p->buttons[2]=(SDL_FRect){export_right-export,y,export,44};
    float preset=SDL_min(82,SDL_max(1,(p->buttons[2].x-gap-x)/2));
    p->buttons[0]=(SDL_FRect){x,y,preset,44};
    p->buttons[1]=(SDL_FRect){x+preset,y,preset,44};
    float width=p->mobile?390.0f:720.0f;
    float page=SDL_min(width,SDL_max(1,p->area.w-20));
    float offset=SDL_min(stack?102:58,SDL_max(44,height-2));
    p->viewport=(SDL_FRect){p->area.x+(p->area.w-page)*.5f,top+offset,page,SDL_max(1,height-offset-10)};
    p->scale=page/width;
}
static void preview_activate_control(App *a,int control) {
    BlogPreview *p=&a->preview;
    if(control==0 || control==1) {
        p->preset_explicit=true;
        if((control==1)!=p->mobile) {
            p->mobile=control==1;
            layout(a);
        }
    } else if(control==2) {
        if(!a->export_job && preview_prepare(a)) publish_action(a,CE_PUBLISH_HTML,false);
    } else if(control==3) preview_toggle(a);
}

static void preview_control_text(App *a,const char *label,SDL_FRect box,SDL_Color color) {
    bool temporary; int w=0,h=0;
    TTF_Text *text=ui_text(a,a->ui_font,label,&temporary);
    if(text && TTF_GetTextSize(text,&w,&h)) {
        float x=box.x+SDL_max(0,(box.w-w)*.5f),y=box.y+(box.h-h)*.5f;
        clipped_label(a,label,(SDL_FRect){SDL_floorf(x),SDL_floorf(y),box.x+box.w-x,(float)h},color);
    }
    if(temporary) TTF_DestroyText(text);
}
static void preview_summary(App *a,SDL_FRect box,bool show_width,bool ready) {
    BlogPreview *p=&a->preview;
    if(box.w<30) return;
    char line[128]="",entry[40];
    if(show_width) SDL_snprintf(line,sizeof line,"%d px",p->mobile?390:720);
    size_t prefix=SDL_strlen(line);
    const char *names[]={"图片","链接","代码"};
    const size_t counts[]={p->images,p->links,p->code};
    if(ready) for(size_t i=0;i<SDL_arraysize(counts);i++) if(counts[i]) {
        SDL_snprintf(entry,sizeof entry,"%s%s %zu",*line?" · ":"",names[i],counts[i]);
        SDL_strlcat(line,entry,sizeof line);
    }
    if(!*line) return;
    if(SDL_strlen(line)>prefix) {
        int w=0; bool temporary;
        TTF_Text *text=ui_text(a,a->caption_font,line,&temporary);
        if(!text || !TTF_GetTextSize(text,&w,NULL) || w>box.w) line[prefix]=0;
        if(temporary) TTF_DestroyText(text);
    }
    if(*line) small_label(a,line,box,secondary_ink(a));
}
static void preview_draw_chrome(App *a,bool ready) {
    BlogPreview *p=&a->preview;
    SDL_FRect area=p->area;
    SDL_Color frame=a->dark?(SDL_Color){37,44,49,255}:(SDL_Color){235,239,235,255};
    SDL_Color head=a->dark?(SDL_Color){32,39,43,255}:(SDL_Color){247,249,245,255};
    SDL_Color line=a->dark?(SDL_Color){69,79,78,255}:(SDL_Color){207,216,208,255};
    SDL_Color accent=a->dark?(SDL_Color){171,215,192,255}:(SDL_Color){48,103,75,255};
    SDL_Color selected=a->dark?(SDL_Color){48,71,62,255}:(SDL_Color){222,235,226,255};
    SDL_Color text=ink(a),muted=secondary_ink(a);
    bool stack=preview_stacked(a),title=stack || area.w>=540;
    float header_h=stack?92:48;
    fill(a,area,frame);
    fill(a,(SDL_FRect){area.x,area.y,area.w,header_h},head);
    fill(a,(SDL_FRect){area.x,area.y+header_h-1,area.w,1},line);
    fill(a,(SDL_FRect){area.x,area.y,1,area.h},line);
    if(title) clipped_label(a,"发布预览",(SDL_FRect){area.x+13,area.y+10,86,26},text);
    if(stack) preview_summary(a,(SDL_FRect){area.x+94,area.y+13,p->buttons[3].x-area.x-100,22},true,ready);
    else if(title) {
        float x=p->buttons[1].x+p->buttons[1].w+12;
        preview_summary(a,(SDL_FRect){x,area.y+13,p->buttons[2].x-x-10,22},false,ready);
    }
    SDL_FPoint mouse={-1,-1};
    if(SDL_GetMouseFocus()==a->window && !a->tools && !a->manager_open && !a->search_open &&
       !a->library_open && a->prompt_mode==PROMPT_NONE) {
        float x,y; SDL_GetMouseState(&x,&y);
        SDL_RenderCoordinatesFromWindow(a->renderer,x,y,&mouse.x,&mouse.y);
    }
    const char *names[]={ "桌面","手机","导出 HTML","关闭" };
    for(int i=0;i<4;i++) {
        SDL_FRect button=p->buttons[i];
        SDL_FRect face={button.x+1,button.y+5,button.w-2,34};
        bool active=i==(p->mobile?1:0),enabled=i!=2 || (ready && !a->export_job);
        bool hover=enabled && contains(button,mouse.x,mouse.y);
        SDL_Color color=enabled?(active || i==2?accent:text):muted;
        if(i<2 || hover) fill(a,face,active || hover?selected:frame);
        if(i==2) {
            fill(a,face,line);
            fill(a,(SDL_FRect){face.x+1,face.y+1,face.w-2,face.h-2},hover?selected:head);
        }
        if(active) fill(a,(SDL_FRect){button.x+7,button.y+37,button.w-14,2},accent);
        const char *name=names[i];
        if(i<2 && !stack && button.w>=78) name=i==0?"桌面 720":"手机 390";
        preview_control_text(a,name,button,color);
        if(p->keyboard && p->keyboard_control==i+1) {
            SDL_SetRenderDrawColor(a->renderer,accent.r,accent.g,accent.b,255);
            SDL_RenderRect(a->renderer,&face);
        }
    }
    SDL_FRect page=p->viewport;
    fill(a,(SDL_FRect){page.x-1,page.y-1,page.w+2,page.h+2},line);
    if(!ready) fill(a,page,paper(a));
}
static int preview_error_layout(App *a) {
    BlogPreview *p=&a->preview;
    const char *reason=*p->error?p->error:"请检查文章内容后重试。";
    SDL_FRect page=p->viewport;
    float pad=SDL_min(20,page.w*.05f),top=page.h>=80?43:3;
    p->error_view=(SDL_FRect){page.x+pad,page.y+top,SDL_max(1,page.w-2*pad),SDL_max(1,page.h-top-4)};
    if(!p->error_detail) {
        p->error_detail=TTF_CreateText(a->engine,a->ui_font,reason,0);
        p->error_scroll=0;
    } else if(strcmp(p->error_detail->text,reason)) {
        if(!TTF_SetTextString(p->error_detail,reason,0)) {
            TTF_DestroyText(p->error_detail);
            p->error_detail=NULL;
        }
        p->error_scroll=0;
    }
    int h=0,wrap=SDL_max(1,(int)p->error_view.w-6),old=0;
    if(p->error_detail) {
        TTF_GetTextWrapWidth(p->error_detail,&old);
        if(old!=wrap) TTF_SetTextWrapWidth(p->error_detail,wrap);
        TTF_GetTextSize(p->error_detail,NULL,&h);
    }
    p->error_scroll=SDL_clamp(p->error_scroll,0,SDL_max(0,h-p->error_view.h));
    return h;
}
static void preview_scroll_by(App *a,float delta_points) {
    BlogPreview *p=&a->preview;
    if(!preview_finite(delta_points)) return;
    if(preview_prepare(a)) {
        if(p->scale>0) preview_scroll(a,(float)SDL_clamp((double)delta_points/p->scale,-(double)FLT_MAX,(double)FLT_MAX));
    } else {
        int h=preview_error_layout(a);
        p->error_scroll=SDL_clamp(p->error_scroll+delta_points,0,SDL_max(0,h-p->error_view.h));
    }
}
static void preview_draw_error(App *a) {
    BlogPreview *p=&a->preview;
    int h=preview_error_layout(a);
    SDL_Color text=ink(a),muted=secondary_ink(a);
    SDL_FRect bounds=p->error_view,page=p->viewport;
    if(page.h>=80) clipped_label(a,"无法预览这篇文章",(SDL_FRect){bounds.x,page.y+12,bounds.w,26},text);
    if(!p->error_detail) { clipped_label(a,p->error,bounds,muted); return; }
    SDL_Rect outer,clip={(int)bounds.x,(int)bounds.y,(int)bounds.w,(int)bounds.h};
    bool clipped=SDL_RenderClipEnabled(a->renderer) && SDL_GetRenderClipRect(a->renderer,&outer);
    if(clipped && !SDL_GetRectIntersection(&outer,&clip,&clip)) return;
    SDL_SetRenderClipRect(a->renderer,&clip);
    TTF_SetTextColor(p->error_detail,muted.r,muted.g,muted.b,255);
    ce_draw_text(a->renderer,p->error_detail,bounds.x,bounds.y-p->error_scroll);
    if(h>bounds.h) {
        float ratio=bounds.h/h;
        fill(a,(SDL_FRect){bounds.x+bounds.w-2,bounds.y+p->error_scroll*ratio,2,bounds.h*ratio},muted);
    }
    SDL_SetRenderClipRect(a->renderer,clipped?&outer:NULL);
}
