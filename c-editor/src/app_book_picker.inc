/* Capture filenames when the picker opens. Changes to the sidebar or an
 * asynchronous file-list refresh cannot silently retarget a selected chapter. */
enum { BOOK_ROW_HEIGHT=44 };

static void book_picker_clear(BookPicker *b) {
    for(size_t i=0;i<b->file_count;i++) free(b->files[i].name);
    free(b->files); free(b->visible); free(b->order); free(b->title);
    *b=(BookPicker){0};
}

static bool book_read_kind(size_t index,const CeArticleInfo *info,void *context) {
    BookPicker *b=context;
    b->files[index].material=info->material;
    if(!info->material) ++b->manuscripts;
    return true;
}

static void book_picker_begin(App *a) {
    if(a->book.open || a->book_export || a->export_job || !a->files.count) return;
    if(!position_cancel_preedit(a)) { message(a,"请先完成输入法选词"); return; }
    BookPicker next={0};
    next.files=calloc(a->files.count,sizeof *next.files);
    next.order=calloc(a->files.count,sizeof *next.order);
    next.visible=calloc(a->visible_count?a->visible_count:1,sizeof *next.visible);
    const CeSmartFilter *smart=&a->sidebar_filter;
    const char *folder=*a->folder_filter?a->folder_filter:smart->folder;
    next.title=copy_string(*folder?folder:"文章合订本");
    if(next.files && next.order && next.visible && next.title) {
        while(next.file_count<a->files.count) {
            char *name=copy_string(a->files.names[next.file_count]);
            if(!name) break;
            next.files[next.file_count++].name=name;
        }
    }
    if(next.file_count!=a->files.count) {
        book_picker_clear(&next); message(a,"内存不足，无法打开合订选稿"); return;
    }
    next.manual_selection=!manager_ready(a) ||
        !ce_writing_visit_articles(&a->writing_store,&a->files,book_read_kind,&next);
    for(size_t i=0;i<a->visible_count;i++) {
        size_t file=a->visible_files[i].file;
        next.visible[i]=file;
        if(!next.files[file].material) ++next.visible_manuscripts;
    }
    next.visible_count=a->visible_count;
    next.filtered=*folder || *a->tag_filter || a->status_filter || a->material_filter ||
                  *smart->include_tags || *smart->exclude_tags || *smart->keyword ||
                  smart->status || smart->material_mode;
    next.open=true; next.restore_input=a->edit->has_focus;
    a->book=next;
    EditBox_SetFocus(a->edit,false);
    a->touch_menu_visible=false;
    layout(a); platform_web_input_request_focus(); a->redraw=true;
}

static void book_picker_close(App *a) {
    bool restore=a->book.restore_input;
    book_picker_clear(&a->book);
    EditBox_SetFocus(a->edit,restore && a->active);
    layout(a); platform_web_input_request_focus(); a->redraw=true;
}

static size_t book_rows(const BookPicker *b) {
    return b->arrange?b->count:b->all_files?b->file_count:b->visible_count;
}

static size_t book_file(const BookPicker *b,size_t row) {
    return b->arrange?b->order[row]:b->all_files?row:b->visible[row];
}

static void book_scroll(BookPicker *b,float value) {
    b->scroll=SDL_clamp(value,0,SDL_max(0,BOOK_ROW_HEIGHT*(float)book_rows(b)-b->list.h));
}

static void book_reveal(BookPicker *b) {
    float y=BOOK_ROW_HEIGHT*(float)b->row;
    if(y<b->scroll) book_scroll(b,y);
    else if(y+BOOK_ROW_HEIGHT>b->scroll+b->list.h) book_scroll(b,SDL_min(y,y+BOOK_ROW_HEIGHT-b->list.h));
    else book_scroll(b,b->scroll);
}

static void book_picker_layout(App *a) {
    BookPicker *b=&a->book;
    float w=SDL_max(1,SDL_min(600,a->width-16)),h=SDL_max(1,SDL_min(536,a->height-12));
    b->area=(SDL_FRect){SDL_floorf((a->width-w)/2),SDL_floorf((a->height-h)/2),w,h};
    float pad=SDL_min(16,w*.04f),edge=SDL_min(12,h*.03f),gap=SDL_min(6,h*.014f);
    float x=b->area.x+pad,y=b->area.y+edge,inner=SDL_max(1,w-2*pad);
    float button=SDL_min(44,h*.16f),summary=SDL_min(31,h*.11f),close=SDL_min(68,inner*.25f);
    memset(b->buttons,0,sizeof b->buttons);
    b->header=(SDL_FRect){x,y,inner-close-gap,button};
    b->buttons[BOOK_CLOSE]=(SDL_FRect){x+inner-close,y,close,button};
    y+=button+gap;
    BookControl first=b->arrange?BOOK_UP:BOOK_SCOPE;
    int tools=b->arrange?3:2;
    float cell=(inner-(tools-1)*gap)/tools;
    for(int i=0;i<tools;i++) b->buttons[first+i]=(SDL_FRect){x+i*(cell+gap),y,cell,button};
    y+=button+gap;
    float bottom=b->area.y+h-edge-button;
    b->summary=(SDL_FRect){x,bottom-summary-gap,inner,summary};
    float old=b->list.h;
    b->list=(SDL_FRect){x,y,inner,SDL_max(1,b->summary.y-y)};
    if(b->arrange) b->buttons[BOOK_BACK]=(SDL_FRect){x,bottom,(inner-gap)/2,button};
    float width=b->arrange?(inner-gap)/2:inner;
    b->buttons[BOOK_NEXT]=(SDL_FRect){x+inner-width,bottom,width,button};
    if(old!=b->list.h) book_reveal(b);
    else book_scroll(b,b->scroll);
}

static void book_title_prompt(App *a) {
    show_prompt(a,PROMPT_BOOK_TITLE);
    if(a->prompt_mode!=PROMPT_BOOK_TITLE) return;
    if(!EditBox_SetText(a->prompt,a->book.title)) {
        message(a,"无法载入合订本书名");
        return;
    }
    a->prompt->highlight1=0;
    a->prompt->highlight2=a->prompt->cursor=(int)strlen(a->book.title);
    layout(a); platform_web_input_request_focus();
}

static void book_picker_submit(App *a,const char *title) {
    BookPicker *b=&a->book;
    if(!b->open || !b->arrange || !b->count || a->book_export) return;
    if(strpbrk(title,"\r\n\t")) { message(a,"请输入单行书名"); return; }
    char *saved=copy_string(title);
    char **names=calloc(b->count,sizeof *names);
    if(!saved || !names) { free(saved); free(names); message(a,"内存不足，无法准备合订本"); return; }
    for(size_t i=0;i<b->count;i++) names[i]=b->files[b->order[i]].name;
    bool ok=book_export_start(a,saved,names,b->count);
    free(names);
    if(!ok) { free(saved); message(a,a->edit_error); return; }
    free(b->title); b->title=saved; b->focus=BOOK_CLOSE;
    close_prompt(a);
}

static void book_picker_export_done(App *a,bool success) {
    if(!a->book.open) return;
    if(success) a->book.awaiting_save=true;
    else {
        a->book.focus=BOOK_LIST;
        book_title_prompt(a);
        SDL_strlcpy(a->prompt_error,a->edit_error,sizeof a->prompt_error);
        a->prompt_invalid_value=copy_string(a->book.title);
        a->redraw=true;
    }
}

/* Native file choice and writing can finish after the EPUB has been built.
 * Keep the chapters until the platform confirms delivery. */
static void book_picker_save_result(App *a,PlatformExportStatus status,const char *detail) {
    if(!a->book.awaiting_save || status==PLATFORM_EXPORT_PENDING) return;
    a->book.awaiting_save=false; a->book.focus=BOOK_LIST;
    if(status==PLATFORM_EXPORT_DONE) book_picker_close(a);
    else if(status==PLATFORM_EXPORT_FAILED) {
        SDL_strlcpy(a->edit_error,detail && *detail?detail:"无法保存合订 EPUB",sizeof a->edit_error);
        book_picker_export_done(a,false);
    }
    a->redraw=true;
}

static void book_remove(BookPicker *b,size_t at) {
    b->files[b->order[at]].included=false;
    --b->count;
    memmove(b->order+at,b->order+at+1,(b->count-at)*sizeof *b->order);
}

static void book_toggle(BookPicker *b,size_t row) {
    size_t file=book_file(b,row);
    if(!b->files[file].included) {
        b->order[b->count++]=file; b->files[file].included=true;
    } else {
        for(size_t at=0;at<b->count;at++) if(b->order[at]==file) { book_remove(b,at); break; }
    }
}

static bool book_enabled(const App *a,BookControl which) {
    const BookPicker *b=&a->book;
    if(b->awaiting_save) return false;
    if(a->book_export) return which==BOOK_CLOSE;
    switch(which) {
        case BOOK_LIST: case BOOK_CLOSE: return true;
        case BOOK_SCOPE: return !b->arrange && b->filtered;
        case BOOK_ALL: return !b->arrange && !b->manual_selection &&
            (b->all_files?b->manuscripts:b->visible_manuscripts)>0;
        case BOOK_UP: return b->arrange && b->row>0;
        case BOOK_DOWN: return b->arrange && b->row+1<b->count;
        case BOOK_REMOVE: return b->arrange && b->count;
        case BOOK_BACK: return b->arrange;
        case BOOK_NEXT: return b->count!=0;
        default: return false;
    }
}

static void book_activate(App *a,BookControl which) {
    BookPicker *b=&a->book;
    if(!book_enabled(a,which)) return;
    if(which==BOOK_CLOSE) {
        if(a->book_export) { book_export_cancel(a); b->focus=BOOK_LIST; }
        else book_picker_close(a);
        return;
    }
    switch(which) {
        case BOOK_SCOPE: b->all_files=!b->all_files; b->row=0; b->scroll=0; break;
        case BOOK_ALL:
            for(size_t i=0;i<book_rows(b);i++) {
                size_t file=book_file(b,i);
                if(!b->files[file].included && !b->files[file].material) {
                    b->order[b->count++]=file; b->files[file].included=true;
                }
            }
            break;
        case BOOK_UP: case BOOK_DOWN: {
            size_t other=which==BOOK_UP?b->row-1:b->row+1,was=b->order[b->row];
            b->order[b->row]=b->order[other]; b->order[other]=was; b->row=other;
            break;
        }
        case BOOK_REMOVE:
            book_remove(b,b->row);
            if(b->row && b->row==b->count) --b->row;
            break;
        case BOOK_NEXT:
            if(b->arrange) { book_title_prompt(a); return; }
            b->arrange=true; b->row=0; b->scroll=0;
            break;
        case BOOK_BACK: b->arrange=false; b->row=0; b->scroll=0; break;
        default: break;
    }
    b->focus=BOOK_LIST; book_picker_layout(a); book_reveal(b);
}

static void book_picker_key(App *a,const SDL_KeyboardEvent *key) {
    BookPicker *b=&a->book;
    if(key->key==SDLK_TAB) {
        int step=(key->mod&SDL_KMOD_SHIFT)?-1:1;
        do b->focus=(BookControl)((b->focus+BOOK_CONTROL_COUNT+step)%BOOK_CONTROL_COUNT);
        while(!book_enabled(a,b->focus));
        return;
    }
    if(key->key==SDLK_ESCAPE) {
        if(!key->repeat) book_activate(a,b->arrange && !a->book_export?BOOK_BACK:BOOK_CLOSE);
        return;
    }
    bool enter=key->key==SDLK_RETURN || key->key==SDLK_KP_ENTER;
    if(enter || key->key==SDLK_SPACE) {
        if(key->repeat) return;
        if(b->focus!=BOOK_LIST) book_activate(a,b->focus);
        else if(enter) book_activate(a,BOOK_NEXT);
        else if(!b->arrange && book_rows(b)) book_toggle(b,b->row);
        return;
    }
    if(a->book_export || b->focus!=BOOK_LIST) return;
    if(key->mod&SDL_KMOD_ALT) {
        if(key->key==SDLK_UP || key->key==SDLK_DOWN) book_activate(a,key->key==SDLK_UP?BOOK_UP:BOOK_DOWN);
        return;
    }
    if(key->key==SDLK_DELETE) { if(!key->repeat) book_activate(a,BOOK_REMOVE); return; }
    size_t count=book_rows(b);
    if(!count) return;
    size_t page=SDL_max((size_t)1,(size_t)(b->list.h/BOOK_ROW_HEIGHT));
    switch(key->key) {
        case SDLK_HOME: b->row=0; break;
        case SDLK_END: b->row=count-1; break;
        case SDLK_UP: case SDLK_PAGEUP: b->row-=SDL_min(b->row,key->key==SDLK_UP?1:page); break;
        case SDLK_DOWN: case SDLK_PAGEDOWN: b->row+=SDL_min(count-1-b->row,key->key==SDLK_DOWN?1:page); break;
        default: return;
    }
    book_reveal(b);
}

static BookControl book_hit(const BookPicker *b,float x,float y,size_t *row) {
    *row=SIZE_MAX;
    if(contains(b->list,x,y)) {
        size_t pos=(size_t)((y-b->list.y+b->scroll)/BOOK_ROW_HEIGHT);
        if(pos<book_rows(b)) *row=pos;
        return BOOK_LIST;
    }
    for(int i=1;i<BOOK_CONTROL_COUNT;i++)
        if(b->buttons[i].w && contains(b->buttons[i],x,y)) return (BookControl)i;
    return BOOK_CONTROL_COUNT;
}

static void book_picker_event(App *a,SDL_Event *event) {
    BookPicker *b=&a->book;
    if(b->awaiting_save) return;
    if(event->type==SDL_EVENT_KEY_DOWN) {
        b->pressed=false; book_picker_key(a,&event->key);
    } else if(event->type==SDL_EVENT_MOUSE_WHEEL && contains(b->list,event->wheel.mouse_x,event->wheel.mouse_y)) {
        float dy=event->wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-event->wheel.y:event->wheel.y;
        b->pressed=false; book_scroll(b,b->scroll-dy*BOOK_ROW_HEIGHT);
    } else if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.button==SDL_BUTTON_LEFT) {
        b->pressed_control=book_hit(b,event->button.x,event->button.y,&b->pressed_row);
        b->pressed=book_enabled(a,b->pressed_control);
        b->dragged=false; b->press_x=event->button.x; b->press_y=event->button.y; b->press_scroll=b->scroll;
    } else if(b->pressed && event->type==SDL_EVENT_MOUSE_MOTION) {
        float dy=event->motion.y-b->press_y;
        if(SDL_fabsf(dy)>=CE_TOUCH_SLOP || SDL_fabsf(event->motion.x-b->press_x)>=CE_TOUCH_SLOP) b->dragged=true;
        if(b->dragged && b->pressed_control==BOOK_LIST) book_scroll(b,b->press_scroll-dy);
    } else if(b->pressed && event->type==SDL_EVENT_MOUSE_BUTTON_UP && event->button.button==SDL_BUTTON_LEFT) {
        b->pressed=false;
        size_t row;
        BookControl hit=book_hit(b,event->button.x,event->button.y,&row);
        if(b->dragged || hit!=b->pressed_control || row!=b->pressed_row ||
           SDL_fabsf(event->button.x-b->press_x)>=CE_TOUCH_SLOP ||
           SDL_fabsf(event->button.y-b->press_y)>=CE_TOUCH_SLOP) return;
        if(hit==BOOK_LIST) {
            if(row==SIZE_MAX) return;
            b->focus=BOOK_LIST; b->row=row;
            if(!b->arrange) book_toggle(b,row);
        } else book_activate(a,hit);
    }
}

static void book_picker_draw(App *a) {
    BookPicker *b=&a->book;
    SDL_Color fg=ink(a),muted=secondary_ink(a);
    SDL_Color accent=a->dark?(SDL_Color){151,201,175,255}:(SDL_Color){49,103,79,255};
    SDL_Color control=a->dark?(SDL_Color){42,50,52,255}:(SDL_Color){239,244,240,255};
    SDL_Color selected=a->dark?(SDL_Color){49,69,59,255}:(SDL_Color){224,237,228,255};
    SDL_Color edge=a->dark?(SDL_Color){77,88,85,255}:(SDL_Color){202,213,206,255};
    SDL_Color disabled=a->dark?(SDL_Color){120,131,127,255}:(SDL_Color){111,124,116,255};
    SDL_BlendMode blend=SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawBlendMode(a->renderer,&blend);
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_BLEND);
    fill(a,(SDL_FRect){0,0,(float)a->width,(float)a->height},(SDL_Color){15,22,21,90});
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_NONE);
    fill(a,b->area,edge);
    fill(a,(SDL_FRect){b->area.x+1,b->area.y+1,b->area.w-2,b->area.h-2},paper(a));
    SDL_FRect heading=b->header;
    heading.y+=SDL_max(0,(heading.h-30)/2);
    clipped_font_label(a,a->font,b->arrange?"合订本 · 编排章节":"合订本 · 选择文章",heading,fg);
    static const char *const buttons[BOOK_CONTROL_COUNT]={
        [BOOK_ALL]="全选正文",[BOOK_UP]="上移",[BOOK_DOWN]="下移",[BOOK_REMOVE]="移除",
        [BOOK_BACK]="返回选稿"
    };
    for(int i=1;i<BOOK_CONTROL_COUNT;i++) {
        SDL_FRect r=b->buttons[i]; if(r.w<=0) continue;
        bool enabled=book_enabled(a,(BookControl)i);
        const char *name=buttons[i];
        if(i==BOOK_CLOSE) name=a->book_export?"停止":"关闭";
        if(i==BOOK_NEXT) name=b->arrange?"导出 EPUB":"编排章节";
        if(i==BOOK_SCOPE) name=b->filtered && !b->all_files?"范围：当前筛选":"范围：全部文章";
        bool primary=i==BOOK_NEXT && enabled;
        prompt_button(a,r,name,primary?accent:control,primary?paper(a):enabled?fg:disabled);
        if(enabled && b->focus==(BookControl)i) {
            SDL_SetRenderDrawColor(a->renderer,fg.r,fg.g,fg.b,255);
            SDL_RenderRect(a->renderer,&r);
        }
    }
    char summary[144];
    if(b->awaiting_save) SDL_strlcpy(summary,"请选择 EPUB 保存位置",sizeof summary);
    else if(a->book_export) SDL_snprintf(summary,sizeof summary,"正在准备电子书 · %zu / %zu 篇",book_export_done_count(a),b->count);
    else if(b->manual_selection && !b->arrange) SDL_snprintf(summary,sizeof summary,"已选 %zu 篇 · 分类读取失败，可逐篇勾选",b->count);
    else SDL_snprintf(summary,sizeof summary,b->arrange?"共 %zu 章":"已选 %zu 篇",b->count);
    SDL_FRect info=b->summary;
    info.y+=SDL_max(0,(info.h-20)/2);
    small_label(a,summary,info,muted);
    if(!a->book_export && !b->awaiting_save && !b->manual_selection && info.w>390) {
        SDL_FRect hint={info.x+info.w-270,info.y,270,info.h};
        small_label(a,b->arrange?"Alt + ↑ / ↓ 调整顺序 · Delete 移除":"↑ / ↓ 浏览 · 空格勾选 · Enter 编排",hint,muted);
    }
    SDL_Rect previous;
    const SDL_Rect *outer=SDL_RenderClipEnabled(a->renderer) && SDL_GetRenderClipRect(a->renderer,&previous)?&previous:NULL;
    SDL_FRect list=b->list;
    picker_clip(a,list,outer);
    size_t n=book_rows(b);
    if(!n) {
        clipped_label(a,b->arrange?"尚无章节，返回选稿添加文章":"当前范围没有文章",
                      (SDL_FRect){list.x+10,list.y+8,list.w-16,list.h},muted);
    }
    for(size_t row=(size_t)(b->scroll/BOOK_ROW_HEIGHT);row<n;row++) {
        float y=list.y+BOOK_ROW_HEIGHT*(float)row-b->scroll;
        if(y>=list.y+list.h) break;
        const BookFile *file=&b->files[book_file(b,row)];
        SDL_FRect item={list.x,y+1,list.w,BOOK_ROW_HEIGHT-2};
        if(row==b->row) {
            fill(a,item,selected);
            if(b->focus==BOOK_LIST) fill(a,(SDL_FRect){item.x,y+9,3,BOOK_ROW_HEIGHT-18},accent);
        }
        float leading=36;
        if(b->arrange) {
            char number[32]; SDL_snprintf(number,sizeof number,"%zu",row+1);
            leading=SDL_max(leading,ui_label_width(a,a->caption_font,number)+16);
            small_label(a,number,(SDL_FRect){list.x+10,y+13,leading-12,24},accent);
        } else {
            SDL_FRect box={list.x+10,y+14,16,16};
            fill(a,box,file->included?accent:muted);
            if(!file->included) fill(a,(SDL_FRect){box.x+1,box.y+1,14,14},row==b->row?selected:paper(a));
            else {
                SDL_Color tick=paper(a); SDL_SetRenderDrawColor(a->renderer,tick.r,tick.g,tick.b,255);
                SDL_RenderLine(a->renderer,box.x+3,box.y+8,box.x+6,box.y+11);
                SDL_RenderLine(a->renderer,box.x+6,box.y+11,box.x+13,box.y+4);
            }
        }
        float right=list.x+list.w-10;
        if(file->material) {
            right-=48;
            small_label(a,"素材稿",(SDL_FRect){right,y+12,48,24},muted);
        }
        article_list_label(a,a->ui_font,file->name,(SDL_FRect){list.x+leading,y+10,right-list.x-leading,26},fg,true);
    }
    float content=(float)n*BOOK_ROW_HEIGHT;
    if(content>list.h) {
        float thumb=SDL_max(10,list.h*list.h/content);
        float y=list.y+(list.h-thumb)*b->scroll/(content-list.h);
        fill(a,(SDL_FRect){list.x+list.w-3,y,3,thumb},edge);
    }
    SDL_SetRenderClipRect(a->renderer,outer);
    SDL_SetRenderDrawBlendMode(a->renderer,blend);
}
