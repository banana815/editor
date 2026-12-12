#include "app_tools_panel.inc"

/* All toolbar controls are measured in safe-area window points, including the
 * hit rectangles consumed by the mouse and touch event paths. */
enum { NARROW_TOOLBAR_HEIGHT=98 };
static float toolbar_layout(App *a) {
    a->picker_title_button=(SDL_FRect){0};
    a->dashboard_button=(SDL_FRect){0};
    a->focus_options_button=(SDL_FRect){0};
    a->focus_button=(SDL_FRect){a->width-340.0f,3,76,42};
    a->outline_button=(SDL_FRect){a->width-258.0f,3,76,42};
    a->tools_button=(SDL_FRect){a->width-176.0f,3,76,42};
    if(a->width<360) {
        float slot=SDL_max(1.0f,(a->width-16.0f)/4);
        a->focus_button=(SDL_FRect){8,3,slot-4,42};
        a->outline_button=(SDL_FRect){8+slot,3,slot-4,42};
        a->tools_button=(SDL_FRect){8+slot*2,3,slot-4,42};
        a->library_button=(SDL_FRect){8+slot*3,3,slot-4,42};
    }
    for(size_t i=0;i<SDL_arraysize(a->buttons);i++) a->buttons[i].box=(SDL_FRect){0};
    if(preview_short_reader(a)) {
        a->focus_button=a->outline_button=a->tools_button=a->library_button=(SDL_FRect){0};
        a->tools_panel=a->tools_list=(SDL_FRect){0};
        /* The hidden manuscript keeps its ordinary viewport and reading position. */
        return NARROW_TOOLBAR_HEIGHT;
    }
    if(a->focus) {
        float slot=SDL_min(88.0f,SDL_max(1,(a->width-16.0f)/2));
        a->focus_options_button=(SDL_FRect){8,0,slot,44};
        a->focus_button=(SDL_FRect){a->width-8-slot,0,slot,44};
        a->outline_button=a->tools_button=a->library_button=(SDL_FRect){0};
        tools_layout(a);
        return 44;
    }
    const Action primary[]={ACT_SIDEBAR,ACT_NEW,ACT_SEARCH_ALL,ACT_PICKER};
    bool narrow=a->width<700;
    if(a->width>=780) a->dashboard_button=(SDL_FRect){a->width-422.0f,3,76,42};
    else if(narrow && a->width>=360) {
        float unit=(a->width-16)/5.0f;
        float first=SDL_min(unit,64.0f);
        a->dashboard_button=(SDL_FRect){8,3,first-4,42};
        a->focus_button=(SDL_FRect){8+first,3,2*unit-first-4,42};
        a->outline_button=(SDL_FRect){8+unit*2,3,unit-4,42};
        a->tools_button=(SDL_FRect){8+unit*3,3,unit-4,42};
        a->library_button=(SDL_FRect){8+unit*4,3,unit-4,42};
    }
    float slot=narrow?SDL_min(108.0f,(a->width-16.0f)/4):76.0f;
    size_t count=narrow?4:3;
    if(!narrow) a->picker_title_button=(SDL_FRect){250,3,SDL_min(280,(a->dashboard_button.w?a->dashboard_button.x:a->focus_button.x)-258),42};
    for(size_t i=0;i<SDL_arraysize(a->buttons);i++)
        for(size_t j=0;j<count;j++) if(a->buttons[i].action==primary[j])
            a->buttons[i].box=(SDL_FRect){8+j*slot,narrow?48.0f:3.0f,slot-2,42};
    tools_layout(a);
    return narrow?NARROW_TOOLBAR_HEIGHT:52;
}

static void toolbar_icon(App *a,Action action,float x,float y,SDL_Color color) {
    SDL_SetRenderDrawColor(a->renderer,color.r,color.g,color.b,255);
    if(action==ACT_SIDEBAR) {
        SDL_FRect frame={x,y+1,15,12};
        SDL_RenderRect(a->renderer,&frame);
        SDL_RenderLine(a->renderer,x+5,y+2,x+5,y+11);
    } else if(action==ACT_NEW) {
        SDL_RenderLine(a->renderer,x+7,y+1,x+7,y+13);
        SDL_RenderLine(a->renderer,x+1,y+7,x+13,y+7);
    } else if(action==ACT_PICKER) {
        SDL_FRect back={x+4,y+1,10,10},front={x,y+5,10,10};
        SDL_RenderLine(a->renderer,back.x,back.y,back.x+back.w,back.y);
        SDL_RenderLine(a->renderer,back.x+back.w,back.y,back.x+back.w,back.y+back.h);
        SDL_RenderRect(a->renderer,&front);
    } else {
        const SDL_FPoint lens[]={{x+4,y+1},{x+8,y+1},{x+11,y+4},{x+11,y+8},
            {x+8,y+11},{x+4,y+11},{x+1,y+8},{x+1,y+4},{x+4,y+1}};
        SDL_RenderLines(a->renderer,lens,SDL_arraysize(lens));
        SDL_RenderLine(a->renderer,x+10,y+10,x+15,y+15);
    }
}

static void toolbar_item(App *a,SDL_FRect box,const char *name,Action action,bool primary,
                         bool selected,SDL_FPoint mouse) {
    if(box.w<=0) return;
    SDL_Color accent=a->dark?(SDL_Color){158,207,184,255}:(SDL_Color){46,104,81,255};
    SDL_Color color=selected?accent:ink(a);
    if(selected || contains(box,mouse.x,mouse.y)) {
        SDL_FRect face={box.x+2,box.y+5,box.w-4,box.h-10};
        SDL_Color tint=a->dark?(SDL_Color){46,58,58,255}:(SDL_Color){226,236,229,255};
        fill(a,face,tint);
        if(selected)
            fill(a,(SDL_FRect){face.x+6,face.y+face.h-1,face.w-12,1},accent);
    }
    float inset=0;
    if(primary && box.w>=64) {
        toolbar_icon(a,action,box.x+8,SDL_floorf(box.y+(box.h-14)/2),color);
        inset=30;
    }
    TTF_Font *font=a->ui_font;
    bool temporary;
    TTF_Text *text=ui_text(a,font,name,&temporary);
    int w,h;
    if(text && TTF_GetTextSize(text,&w,&h)) {
        float x=inset?box.x+inset:box.x+SDL_max(0,(box.w-w)/2);
        float y=box.y+(box.h-h)/2;
        if(x+w<=box.x+box.w) {
            TTF_SetTextColor(text,color.r,color.g,color.b,255);
            ce_draw_text(a->renderer,text,SDL_floorf(x),SDL_floorf(y));
        } else {
            clipped_font_label(a,font,name,(SDL_FRect){x,y,box.x+box.w-x,(float)h},color);
        }
    }
    if(temporary) TTF_DestroyText(text);
}

static void focus_link(App *a,SDL_FRect box,const char *name,bool open,SDL_FPoint mouse) {
    bool highlight=open || contains(box,mouse.x,mouse.y);
    if(highlight)
        fill(a,(SDL_FRect){box.x+3,box.y+7,box.w-6,box.h-14},
             a->dark?(SDL_Color){44,55,55,255}:(SDL_Color){237,241,236,255});
    /* Both labels have four full-width characters at the 13-point caption size. */
    float inset=SDL_max(0,(box.w-52)/2);
    small_label(a,name,(SDL_FRect){box.x+inset,box.y+12,box.w-inset,22},highlight?ink(a):secondary_ink(a));
}

static void toolbar_draw(App *a) {
    SDL_Color divider=a->dark?(SDL_Color){56,65,69,255}:(SDL_Color){217,224,220,255};
    SDL_Color bar=a->dark?(SDL_Color){31,37,42,255}:(SDL_Color){249,250,247,255};
    float bottom=a->sidebar_area.y;
    if(!a->focus) {
        fill(a,(SDL_FRect){0,0,(float)a->width,bottom},bar);
        fill(a,(SDL_FRect){0,bottom-1,(float)a->width,1},divider);
    }
    SDL_FPoint mouse={-1,-1};
    if(SDL_GetMouseFocus()==a->window && !a->library_open && !a->manager_open &&
       !a->search_open && a->prompt_mode==PROMPT_NONE) {
        float x,y; SDL_GetMouseState(&x,&y);
        SDL_RenderCoordinatesFromWindow(a->renderer,x,y,&mouse.x,&mouse.y);
    }
    if(a->focus) {
        focus_link(a,a->focus_options_button,"写作选项",a->focus_options_open,mouse);
        focus_link(a,a->focus_button,"退出专注",false,mouse);
        return;
    }
    float title_x=20;
    if(a->width>=700) {
        title_x=258;
        fill(a,(SDL_FRect){240,15,1,18},divider);
    }
    if(a->dashboard_button.w) focus_link(a,a->dashboard_button,"仪表盘",a->dashboard_open,mouse);
    float title_width=(a->dashboard_button.w?a->dashboard_button.x:a->focus_button.x)-title_x-12;
    if(a->picker_title_button.w>0) {
        SDL_FRect target=a->picker_title_button;
        char title[256]="切换文章";
        if(a->active) article_title(a->active,title);
        SDL_Color color=contains(target,mouse.x,mouse.y)?ink(a):secondary_ink(a);
        int w=0;
        bool temporary;
        TTF_Text *name=ui_text(a,a->ui_font,title,&temporary);
        if(name) TTF_GetTextSize(name,&w,NULL);
        if(temporary) TTF_DestroyText(name);
        float label_w=SDL_min(w,target.w-32);
        clipped_label(a,title,(SDL_FRect){title_x,12,label_w,26},color);
        float x=title_x+label_w+8,y=23;
        SDL_SetRenderDrawColor(a->renderer,color.r,color.g,color.b,255);
        SDL_RenderLine(a->renderer,x,y,x+4,y+4);
        SDL_RenderLine(a->renderer,x+4,y+4,x+8,y);
    } else if(title_width>=80) {
        char title[256];
        if(a->active) article_title(a->active,title);
        clipped_label(a,a->active?title:"Note Lab",(SDL_FRect){title_x,12,title_width,26},secondary_ink(a));
    }
    toolbar_item(a,a->focus_button,"专注",ACT_FOCUS,false,false,mouse);
    toolbar_item(a,a->outline_button,"大纲",ACT_OUTLINE,false,a->outline&&a->sidebar,mouse);
    toolbar_item(a,a->tools_button,"工具",ACT_TOOLS,false,a->tools,mouse);
    toolbar_item(a,a->library_button,*a->library_warning?"文献 !":"文献",ACT_TOOLS,false,a->library_open,mouse);
    for(size_t i=0;i<SDL_arraysize(a->buttons);i++) {
        Button *button=&a->buttons[i];
        if(!button->box.w) continue;
        bool selected=button->action==ACT_SIDEBAR && a->sidebar_area.w>0;
        const char *name=button->action==ACT_SEARCH_ALL?"搜索":button->label;
        toolbar_item(a,button->box,name,button->action,true,selected,mouse);
    }
}
