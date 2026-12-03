/* Results index the full article list or heading outline. All geometry is local
 * to the safe-area viewport. */
#include "app_picker_viewport.inc"
enum { PICKER_ROW_HEIGHT=44, PICKER_VISIBLE_ROWS=8 };

/* Clipboard and native/DOM text commits converge here. A preedit belongs
 * to the IME until it commits; rewriting it would discard its snapshot. */
static void picker_normalize_query(EditBox *edit) {
    const char *value=edit->text->text;
    if(!value || edit->composition_snapshot || edit->composition_length) return;
    const char *newline=strpbrk(value,"\r\n");
    if(!newline) return;
    char *clean=copy_string(value);
    if(!clean) return;
    int cursor=edit->cursor,h1=edit->highlight1,h2=edit->highlight2;
    char *out=clean+(newline-value);
    for(const char *p=newline;*p;p++) {
        if(*p=='\r' && p[1]=='\n') {
            int skipped=(int)(++p-value);
            if(edit->cursor>skipped) --cursor;
            if(edit->highlight1>skipped) --h1;
            if(edit->highlight2>skipped) --h2;
        }
        *out++=*p=='\r' || *p=='\n'?' ':*p;
    }
    *out='\0';
    if(EditBox_SetText(edit,clean)) {
        edit->cursor=cursor;
        edit->highlight1=h1; edit->highlight2=h2;
    }
    free(clean);
}

static void picker_scroll_to(App *a,float position) {
    float last=SDL_max(0,(float)a->picker_count*PICKER_ROW_HEIGHT-a->picker_list.h);
    a->picker_scroll=SDL_clamp(position,0,last);
}

static void picker_reveal(App *a) {
    float top=(float)a->picker_selected*PICKER_ROW_HEIGHT;
    if(top<a->picker_scroll) picker_scroll_to(a,top);
    else if(top+PICKER_ROW_HEIGHT>a->picker_scroll+a->picker_list.h)
        picker_scroll_to(a,SDL_min(top,top+PICKER_ROW_HEIGHT-a->picker_list.h));
}

static void picker_layout(App *a) {
    picker_update(a);
    SDL_FRect visible=picker_visible_area(a);
    float width=SDL_max(1,SDL_min(560,visible.w-2*SDL_min(12,visible.w*.04f)));
    float available=SDL_max(1,visible.h-2*SDL_min(16,visible.h*.035f));
    float pad=SDL_min(width*.045f,20),inner=SDL_max(1,width-2*pad);
    float edge=SDL_min(14,available*.045f),header=SDL_min(40,available*.19f);
    float field=SDL_min(46,available*.24f),summary=SDL_min(30,available*.14f);
    float gap=SDL_min(6,available*.025f);
    a->prompt_detail_height=0;
    if(*a->prompt_error) {
        if(!a->prompt_detail) a->prompt_detail=TTF_CreateText(a->engine,a->caption_font,a->prompt_error,0);
        else if(strcmp(a->prompt_detail->text,a->prompt_error)) TTF_SetTextString(a->prompt_detail,a->prompt_error,0);
        if(a->prompt_detail) {
            TTF_SetTextWrapWidth(a->prompt_detail,SDL_max(1,(int)inner-6));
            TTF_GetTextSize(a->prompt_detail,NULL,&a->prompt_detail_height);
            summary=SDL_min(SDL_max(summary,a->prompt_detail_height+4),available*.28f);
        }
    }
    float frame=2*edge+header+gap+field+summary;
    float list_max=SDL_max(1,available-frame);
    bool headings=a->prompt_mode==PROMPT_HEADING_PICKER;
    size_t total=headings?a->outline_view.index.count:a->files.count;
    size_t possible=SDL_max((size_t)1,SDL_min(total,(size_t)PICKER_VISIBLE_ROWS));
    float max_sheet=frame+SDL_min(list_max,(float)possible*PICKER_ROW_HEIGHT);
    float height=SDL_min(max_sheet-frame,(float)SDL_max((size_t)1,a->picker_count)*PICKER_ROW_HEIGHT);
    /* Keep the field and the first row anchored as the result count changes. */
    a->prompt_area=(SDL_FRect){SDL_floorf(visible.x+(visible.w-width)/2),SDL_floorf(visible.y+(visible.h-max_sheet)/2),width,frame+height};
    float x=a->prompt_area.x+pad,y=a->prompt_area.y+edge;
    float close_w=SDL_min(62,inner*.27f);
    a->prompt_cancel=(SDL_FRect){x+inner-close_w,y,close_w,header};
    a->prompt_accept=(SDL_FRect){0};
    /* Share the title row so opening the software keyboard never sacrifices
     * a result. Very narrow floating viewports retain the title and close. */
    float history_w=SDL_min(56,(inner-close_w-94)/2);
    for(int i=0;i<2;i++) {
        float extra=SDL_min(2,gap*.4f);
        a->picker_history_buttons[i]=!headings && history_w>=44?
            (SDL_FRect){a->prompt_cancel.x-(2-i)*(history_w+3),y-extra,history_w,header+2*extra}:(SDL_FRect){0};
    }
    float field_y=y+header+gap;
    float icon=SDL_min(36,inner*.15f);
    a->prompt_input_area=(SDL_FRect){x+icon,field_y+5,SDL_max(1,inner-icon-8),SDL_max(1,field-10)};
    a->prompt_detail_area=(SDL_FRect){x,field_y+field,inner,summary};
    a->prompt_detail_scroll=SDL_clamp(a->prompt_detail_scroll,0,SDL_max(0,a->prompt_detail_height-summary));
    float previous_height=a->picker_list.h;
    a->picker_list=(SDL_FRect){x,field_y+field+summary,inner,height};
    picker_scroll_to(a,a->picker_scroll);
    if(previous_height!=height || a->picker_reveal_selection) {
        picker_reveal(a); a->picker_reveal_selection=false;
    }

    SDL_FRect input=a->prompt_input_area,caret;
    TTF_SetTextWrapWidth(a->prompt->text,0);
    int cursor=a->prompt->composition_length?a->prompt->composition_start+a->prompt->composition_cursor:a->prompt->cursor;
    if(EditBox_CaretRect(a->prompt,cursor,&caret)) {
        float dx=SDL_max(0,caret.x-input.w+3),dy=SDL_max(0,caret.y+caret.h-input.h);
        input.x-=dx; input.w+=dx;
        input.y-=dy; input.h+=dy;
    }
    a->prompt->rect=input;
}

static size_t picker_row_at(const App *a,float x,float y) {
    if(!contains(a->picker_list,x,y)) return SIZE_MAX;
    size_t row=(size_t)((y-a->picker_list.y+a->picker_scroll)/PICKER_ROW_HEIGHT);
    return row<a->picker_count?row:SIZE_MAX;
}

static int picker_history_hit(const App *a,float x,float y) {
    if(a->prompt_mode!=PROMPT_PICKER) return 0;
    for(int i=0;i<2;i++)
        if(a->picker_history_buttons[i].w>0 && contains(a->picker_history_buttons[i],x,y)) return i?1:-1;
    return 0;
}

static bool picker_event(App *a,SDL_Event *event) {
    size_t n=a->picker_count;
    bool composing=a->prompt->composition_snapshot || a->prompt->composition_length;
    if(event->type==SDL_EVENT_KEY_DOWN) {
        a->picker_pressed=0; a->picker_history_pressed=0;
        SDL_Keycode key=event->key.key;
        if(key==SDLK_ESCAPE) {
            if(composing) {
                if(EditBox_CancelComposition(a->prompt)) {
                    SDL_ClearComposition(a->window);
                    platform_web_input_cancel();
                }
            } else close_prompt(a);
            return true;
        }
        bool enter=key==SDLK_RETURN || key==SDLK_KP_ENTER;
        if(!enter && key!=SDLK_UP && key!=SDLK_DOWN && key!=SDLK_PAGEUP && key!=SDLK_PAGEDOWN) return false;
        if(composing || !n) return true;
        if(enter) {
            if(!event->key.repeat) accept_prompt(a);
            return true;
        }
        size_t page=SDL_max((size_t)1,(size_t)(a->picker_list.h/PICKER_ROW_HEIGHT));
        size_t step=(key==SDLK_PAGEUP || key==SDLK_PAGEDOWN)?page:1;
        size_t row=a->picker_selected;
        if(key==SDLK_UP || key==SDLK_PAGEUP) row-=SDL_min(step,row);
        else row+=SDL_min(step,n-1-row);
        if(row!=a->picker_selected) picker_cancel_pending(a);
        a->picker_selected=row;
        picker_reveal(a);
        return true;
    }
    if(event->type==SDL_EVENT_WINDOW_FOCUS_LOST) { a->picker_pressed=0; a->picker_history_pressed=0; }
    if(event->type==SDL_EVENT_MOUSE_WHEEL && contains(a->picker_list,event->wheel.mouse_x,event->wheel.mouse_y)) {
        float dy=event->wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-event->wheel.y:event->wheel.y;
        if(a->picker_pending && dy) picker_cancel_pending(a);
        picker_scroll_to(a,a->picker_scroll-dy*PICKER_ROW_HEIGHT);
        return true;
    }
    if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.button==SDL_BUTTON_LEFT) {
        a->picker_pressed=0; a->picker_history_pressed=0;
        int step=picker_history_hit(a,event->button.x,event->button.y);
        size_t row=picker_row_at(a,event->button.x,event->button.y);
        if(!step && row==SIZE_MAX) return false;
        if(!composing && (!step || history_available(a,step))) {
            if(a->picker_pending) picker_cancel_pending(a);
            if(step) a->picker_history_pressed=step; else a->picker_pressed=row+1;
            a->picker_dragged=false;
            a->picker_press_x=event->button.x; a->picker_press_y=event->button.y;
            a->picker_press_scroll=a->picker_scroll;
        }
        return true;
    }
    if((a->picker_pressed || a->picker_history_pressed) && event->type==SDL_EVENT_MOUSE_MOTION) {
        float dx=event->motion.x-a->picker_press_x,dy=event->motion.y-a->picker_press_y;
        if(SDL_fabsf(dx)>=CE_TOUCH_SLOP || SDL_fabsf(dy)>=CE_TOUCH_SLOP) a->picker_dragged=true;
        if(a->picker_dragged && a->picker_pressed) {
            if(a->picker_pending) picker_cancel_pending(a);
            picker_scroll_to(a,a->picker_press_scroll-dy);
        }
        return true;
    }
    if((a->picker_pressed || a->picker_history_pressed) && event->type==SDL_EVENT_MOUSE_BUTTON_UP && event->button.button==SDL_BUTTON_LEFT) {
        int step=a->picker_history_pressed;
        size_t pressed=a->picker_pressed;
        a->picker_pressed=0; a->picker_history_pressed=0;
        if(a->picker_dragged || composing || SDL_fabsf(event->button.x-a->picker_press_x)>=CE_TOUCH_SLOP ||
           SDL_fabsf(event->button.y-a->picker_press_y)>=CE_TOUCH_SLOP) return true;
        if(step) {
            if(step==picker_history_hit(a,event->button.x,event->button.y) && history_available(a,step)) {
                close_prompt(a); history_request(a,step);
                layout(a); platform_web_input_request_focus();
            }
        } else {
            size_t row=picker_row_at(a,event->button.x,event->button.y);
            if(pressed && row==pressed-1) {
                if(row!=a->picker_selected) picker_cancel_pending(a);
                a->picker_selected=row; accept_prompt(a);
            }
        }
        return true;
    }
    return false;
}

static void picker_clip(App *a,SDL_FRect box,const SDL_Rect *outer) {
    SDL_Rect r={(int)box.x,(int)box.y,(int)box.w,(int)SDL_ceilf(box.h)};
    if(outer && !SDL_GetRectIntersection(outer,&r,&r)) r=(SDL_Rect){0,0,0,0};
    SDL_SetRenderClipRect(a->renderer,&r);
}

/* Copy whole UTF-8 code points from the document slice for short UI labels. */
static size_t heading_label(const App *a,const CeOutlineEntry *e,char title[256]) {
    const char *source=ce_document_text(a->doc)+e->start;
    size_t n=SDL_min(e->end-e->start,(size_t)255);
    while(n && ((unsigned char)source[n]&0xc0)==0x80) n--;
    memcpy(title,source,n); title[n]=0;
    if(!n) SDL_strlcpy(title,"无标题",256);
    return n;
}
static void outline_title(App *a,const CeOutlineEntry *e,SDL_FRect box,SDL_Color color);

static void picker_draw(App *a) {
    bool headings=a->prompt_mode==PROMPT_HEADING_PICKER;
    SDL_FRect sheet=a->prompt_area,list=a->picker_list,input=a->prompt_input_area,summary=a->prompt_detail_area;
    SDL_Color fg=ink(a),muted=secondary_ink(a);
    SDL_Color rule=a->dark?(SDL_Color){65,76,76,255}:(SDL_Color){211,220,214,255};
    SDL_Color control=a->dark?(SDL_Color){37,45,47,255}:(SDL_Color){246,249,246,255};
    SDL_Color selected=a->dark?(SDL_Color){47,65,60,255}:(SDL_Color){225,237,229,255};
    SDL_Color accent=a->dark?(SDL_Color){157,205,180,255}:(SDL_Color){52,106,81,255};
    SDL_Rect original;
    const SDL_Rect *outer=SDL_RenderClipEnabled(a->renderer) && SDL_GetRenderClipRect(a->renderer,&original)?&original:NULL;
    SDL_BlendMode blend=SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawBlendMode(a->renderer,&blend);
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_BLEND);
    fill(a,(SDL_FRect){0,0,(float)a->width,(float)a->height},(SDL_Color){15,22,21,90});
    fill(a,(SDL_FRect){sheet.x-1,sheet.y+3,sheet.w+2,sheet.h+1},(SDL_Color){12,20,17,26});
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_NONE);
    fill(a,sheet,rule); fill(a,(SDL_FRect){sheet.x+1,sheet.y+1,sheet.w-2,sheet.h-2},paper(a));
    SDL_FRect close=a->prompt_cancel;
    SDL_Color unavailable=a->dark?(SDL_Color){118,129,124,255}:(SDL_Color){135,145,139,255};
    float title_end=a->picker_history_buttons[0].w?a->picker_history_buttons[0].x:close.x;
    clipped_font_label(a,a->font,headings?"查找标题":"快速打开",(SDL_FRect){list.x,close.y+SDL_max(0,(close.h-31)/2),title_end-list.x-4,close.h},fg);
    for(int i=0;i<2;i++) {
        SDL_FRect r=a->picker_history_buttons[i]; if(!r.w) continue;
        int step=i?1:-1;
        bool enabled=!a->prompt->composition_snapshot && !a->prompt->composition_length && history_available(a,step);
        if(enabled) fill(a,r,a->picker_history_pressed==step && !a->picker_dragged?selected:control);
        const char *name=i?"前进":"后退";
        float inset=(r.w-ui_label_width(a,a->ui_font,name))/2;
        clipped_label(a,name,(SDL_FRect){r.x+inset,r.y+SDL_max(0,(r.h-23)/2),r.w-inset,r.h},enabled?accent:unavailable);
    }
    clipped_label(a,"关闭",(SDL_FRect){close.x+SDL_max(0,(close.w-32)/2),close.y+SDL_max(0,(close.h-23)/2),close.w,close.h},muted);

    size_t n=a->picker_count;
    if(headings && (!a->outline_view.valid || a->outline_view.model!=a->doc ||
       a->outline_view.revision!=ce_document_content_revision(a->doc))) n=0;
    if(*a->prompt_error && a->prompt_detail) {
        SDL_Color status=a->picker_pending?muted:
            a->dark?(SDL_Color){238,170,156,255}:(SDL_Color){150,57,46,255};
        TTF_SetTextColor(a->prompt_detail,status.r,status.g,status.b,255);
        picker_clip(a,summary,outer);
        ce_draw_text(a->renderer,a->prompt_detail,summary.x,summary.y+SDL_max(0,(summary.h-a->prompt_detail_height)/2)-a->prompt_detail_scroll);
        if(a->prompt_detail_height>summary.h) {
            float ratio=summary.h/a->prompt_detail_height;
            fill(a,(SDL_FRect){summary.x+summary.w-2,summary.y+a->prompt_detail_scroll*ratio,2,summary.h*ratio},status);
        }
        SDL_SetRenderClipRect(a->renderer,outer);
    } else if(n) {
        char count[96];
        SDL_snprintf(count,sizeof count,headings?"%zu 个标题":"%zu 篇文章",n);
        float y=summary.y+SDL_max(0,(summary.h-20)/2);
        small_label(a,count,(SDL_FRect){summary.x+2,y,summary.w-4,summary.h},muted);
        if(summary.w>=410)
            small_label(a,headings?"↑ ↓ 选择 · Enter 跳转":"↑ ↓ 选择 · Enter 打开",(SDL_FRect){summary.x+summary.w-144,y,144,summary.h},muted);
    }
    picker_clip(a,list,outer);
    const char *empty=headings?(a->outline_view.index.count?"没有匹配的标题":"本文暂无标题"):
                               (a->files.count?"没有匹配的文章":"暂无文章");
    if(!n && !*a->prompt_error) clipped_label(a,empty,
        (SDL_FRect){list.x+10,list.y+8,list.w-20,list.h},muted);
    size_t hover=SIZE_MAX;
    if(!a->picker_pressed && SDL_GetMouseFocus()==a->window) {
        float wx,wy,x,y; SDL_GetMouseState(&wx,&wy);
        if(SDL_RenderCoordinatesFromWindow(a->renderer,wx,wy,&x,&y)) hover=picker_row_at(a,x,y);
    }
    size_t first=(size_t)(a->picker_scroll/PICKER_ROW_HEIGHT);
    for(size_t i=first;i<n;i++) {
        float y=list.y+(float)i*PICKER_ROW_HEIGHT-a->picker_scroll;
        if(y>=list.y+list.h) break;
        size_t index=a->picker_files[i];
        if(i==a->picker_selected) {
            fill(a,(SDL_FRect){list.x,y+1,list.w,PICKER_ROW_HEIGHT-2},selected);
            fill(a,(SDL_FRect){list.x,y+11,3,PICKER_ROW_HEIGHT-22},accent);
        } else if(i==hover) fill(a,(SDL_FRect){list.x,y+1,list.w,PICKER_ROW_HEIGHT-2},control);
        if(headings) {
            const CeOutline *outline=&a->outline_view.index;
            if(index>=outline->count) continue;
            const CeOutlineEntry *e=&outline->entries[index];
            char meta[288],parent[256]="";
            if(e->parent<outline->count) heading_label(a,&outline->entries[e->parent],parent);
            SDL_snprintf(meta,sizeof meta,"H%u%s%s",e->level,*parent?" · ":"",parent);
            outline_title(a,e,(SDL_FRect){list.x+12,y+1,list.w-24,24},fg);
            small_label(a,meta,(SDL_FRect){list.x+12,y+23,list.w-24,20},muted);
            continue;
        }
        if(index>=a->files.count) continue;
        const char *name=a->files.names[index],*dot=strrchr(name,'.');
        char title[256],detail[80];
        article_title(name,title);
        const char *state=a->active && !strcmp(a->active,name)?"当前":
            a->previous_article && !strcmp(a->previous_article,name)?"上一篇":"";
        SDL_snprintf(detail,sizeof detail,"%s%s%s",state,*state && dot?" · ":"",dot?dot+1:"");
        bool temporary;
        TTF_Text *meta=ui_text(a,a->caption_font,detail,&temporary);
        int w=0; if(meta) TTF_GetTextSize(meta,&w,NULL);
        float trail=SDL_min((float)w,list.w*.38f);
        clipped_label(a,title,(SDL_FRect){list.x+12,y+10,list.w-trail-34,27},fg);
        small_label(a,detail,(SDL_FRect){list.x+list.w-trail-12,y+13,trail,21},muted);
        if(temporary) TTF_DestroyText(meta);
    }
    float content=(float)n*PICKER_ROW_HEIGHT;
    if(content>list.h) {
        float thumb=SDL_clamp(list.h*list.h/content,SDL_min(12.0f,list.h),list.h);
        float offset=a->picker_scroll/(content-list.h)*(list.h-thumb);
        fill(a,(SDL_FRect){list.x+list.w-2,list.y+offset,2,thumb},muted);
    }
    SDL_SetRenderClipRect(a->renderer,outer);
    /* Draw the query last so IME candidates can overlap the result list. */
    SDL_FRect field={list.x,input.y-5,list.w,input.h+10};
    fill(a,field,rule);
    fill(a,(SDL_FRect){field.x+1,field.y+1,field.w-2,field.h-2},control);
    fill(a,(SDL_FRect){field.x+1,field.y+field.h-1,field.w-2,1},accent);
    toolbar_icon(a,ACT_SEARCH_ALL,field.x+9,SDL_floorf(field.y+(field.h-15)/2),muted);
    TTF_SetTextColor(a->prompt->text,fg.r,fg.g,fg.b,255);
    if(!a->prompt->text->text || !*a->prompt->text->text)
        clipped_label(a,headings?"按本篇标题查找":"按文章标题查找",(SDL_FRect){input.x+3,input.y,input.w-3,input.h},muted);
    picker_clip(a,input,outer);
    EditBox_Draw(a->prompt);
    SDL_SetRenderClipRect(a->renderer,outer);
    SDL_SetRenderDrawBlendMode(a->renderer,blend);
}
