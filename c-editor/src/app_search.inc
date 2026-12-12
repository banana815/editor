/* Search is an explicit, read-only traversal of the article store. The active
 * in-memory article wins over its saved copy, including unsaved changes. */
typedef struct SearchScan {
    NoteList files;
    char *query;
    SearchHit *hits;
    size_t count,capacity,next,skipped;
    bool active_seen;
    unsigned flags;
    char folder[256];
} SearchScan;

static void search_free_hits(SearchHit *hits,size_t count) {
    for(size_t i=0;i<count;i++) { free(hits[i].name); free(hits[i].snippet); }
    free(hits);
}
static void search_cancel_scan(App *a) {
    SearchScan *scan=a->search_scan;
    if(scan) {
        note_store_list_free(&scan->files);
        search_free_hits(scan->hits,scan->count);
        free(scan->query); free(scan);
        a->search_scan=NULL;
    }
}
static bool search_select(App *a,const char *query,size_t from,bool backward) {
    size_t start,end,total,index;
    if(!ce_document_search_next_ex(a->doc,query,from,backward,true,a->search_flags,&start,&end)) {
        message(a,"没有找到匹配文本"); return false;
    }
    if(!ce_document_search_count(a->doc,query,start,a->search_flags,&total,&index)) {
        message(a,"无法统计匹配文字"); return false;
    }
    a->edit->highlight1=(int)start; a->edit->highlight2=a->edit->cursor=(int)end;
    a->edit->cursor_trailing=false;
    char status[96]; SDL_snprintf(status,sizeof status,"第 %zu / %zu 处",index,total); message(a,status);
    return true;
}
static const char *search_folder(const App *a) {
    return *a->sidebar_filter.folder?a->sidebar_filter.folder:a->article_info.folder;
}
static void search_results_clear(App *a) {
    search_cancel_scan(a);
    search_free_hits(a->search_hits,a->search_count);
    a->search_hits=NULL; a->search_count=0; a->search_selected=0; a->search_scroll=0;
}
static void search_close(App *a) {
    search_cancel_scan(a);
    a->search_open=false; a->search_dragging=false; SDL_CaptureMouse(false);
    EditBox_SetFocus(a->edit,a->active!=NULL && !a->library_open && !a->manager_open);
}
static char *search_snippet(const CeDocument *doc,size_t start,size_t end) {
    const char *text=ce_document_text(doc); size_t length=ce_document_length(doc);
    size_t left=start>36?start-36:0,right=SDL_min(length,end+90);
    while(left<start && ((unsigned char)text[left]&0xc0)==0x80) ++left;
    while(right>left && ((unsigned char)text[right]&0xc0)==0x80) --right;
    char *out=malloc(right-left+1); if(!out) return NULL;
    memcpy(out,text+left,right-left); out[right-left]=0;
    for(char *p=out;*p;p++) if(*p=='\n' || *p=='\r' || *p=='\t') *p=' ';
    return out;
}
static bool search_add(SearchScan *scan,const char *name,const CeDocument *doc) {
    size_t start,end,total,index;
    if(!ce_document_search_next_ex(doc,scan->query,0,false,false,scan->flags,&start,&end)) return true;
    if(!ce_document_search_count(doc,scan->query,start,scan->flags,&total,&index)) return false;
    if(scan->count==scan->capacity) {
        if(scan->capacity>SIZE_MAX/2/sizeof *scan->hits) return false;
        size_t capacity=scan->capacity?scan->capacity*2:8;
        SearchHit *hits=realloc(scan->hits,capacity*sizeof *hits);
        if(!hits) return false;
        scan->hits=hits; scan->capacity=capacity;
    }
    SearchHit hit={copy_string(name),search_snippet(doc,start,end),start,end,total};
    if(!hit.name || !hit.snippet) { free(hit.name); free(hit.snippet); return false; }
    scan->hits[scan->count++]=hit;
    return true;
}
static bool search_article(App *a,SearchScan *scan,const char *name) {
    bool active=a->active && !strcmp(a->active,name);
    if(active) scan->active_seen=true;
    if(*scan->folder) {
        CeArticleInfo info;
        if(active) info=a->article_info;
        else if(!ce_writing_article_get(&a->writing_store,name,&info)) { ++scan->skipped; return true; }
        if(!ce_writing_folder_matches(info.folder,scan->folder)) return true;
    }
    if(active) {
        return search_add(scan,name,a->doc);
    }
    char *data=NULL; size_t length=0; char error[256];
    if(note_store_read(&a->store,name,&data,&length)!=NOTE_OK) { ++scan->skipped; return true; }
    CeDocument *doc=ce_document_new();
    if(!doc) { note_store_free(data); return false; }
    bool loaded=length<=INT_MAX && !memchr(data,0,length) &&
        ce_document_import(doc,data,CE_FORMAT_AUTO,error,sizeof error);
    note_store_free(data);
    if(!loaded) ++scan->skipped;
    bool ok=!loaded || search_add(scan,name,doc);
    ce_document_free(doc); return ok;
}

static bool search_collect(App *a,const char *query) {
    if(!ce_document_search_query_valid(query)) { message(a,"请输入非空的单行查找文字"); return false; }
    SearchScan *scan=calloc(1,sizeof *scan);
    if(!scan || !(scan->query=copy_string(query))) {
        free(scan); message(a,"内存不足，无法开始搜索"); return false;
    }
    if(note_store_list(&a->store,&scan->files)!=NOTE_OK) {
        free(scan->query); free(scan); message(a,a->store.error); return false;
    }
    scan->flags=a->search_flags;
    if(a->search_scope_folder) SDL_strlcpy(scan->folder,search_folder(a),sizeof scan->folder);
    search_cancel_scan(a); a->search_scan=scan;
    a->search_open=true; a->manager_open=false; a->touch_menu_visible=false;
    a->search_dragging=false; SDL_CaptureMouse(false);
    EditBox_SetFocus(a->edit,false);
    return true;
}

/* Yield between articles so scrolling, cancellation and persistence callbacks
 * can run. Publish the new results together after the final article. */
static void search_tick(App *a) {
    SearchScan *scan=a->search_scan;
    if(!scan || a->prompt_mode!=PROMPT_NONE) return;
    Uint64 start=SDL_GetTicks();
    bool ok=true;
    for(unsigned batch=0;batch<8 && scan->next<scan->files.count;batch++) {
        ok=search_article(a,scan,scan->files.names[scan->next++]);
        if(!ok || SDL_GetTicks()-start>=4) break;
    }
    a->redraw=true;
    if(ok && scan->next<scan->files.count) return;
    if(ok && a->active && !scan->active_seen) ok=search_article(a,scan,a->active);
    if(!ok) {
        search_close(a);
        message(a,"内存不足，搜索结果保持不变"); return;
    }
    search_free_hits(a->search_hits,a->search_count);
    free(a->all_search_query);
    a->search_hits=scan->hits; a->search_count=scan->count;
    a->all_search_query=scan->query; a->search_skipped=scan->skipped;
    a->search_selected=0; a->search_scroll=0;
    scan->hits=NULL; scan->count=0; scan->query=NULL;
    search_cancel_scan(a);
    char status[256];
    if(a->search_skipped) SDL_snprintf(status,sizeof status,"找到 %zu 篇文章 · %zu 个文件无法读取 · 当前文章以编辑内容为准",a->search_count,a->search_skipped);
    else SDL_snprintf(status,sizeof status,"找到 %zu 篇文章 · 当前文章以编辑内容为准",a->search_count);
    message(a,status);
}
/* A short single-line selection is the natural starting query. Large or
 * structural selections stay in the manuscript and keep the last query. */
static void search_seed_prompt(App *a,const char *last) {
    char selection[513];
    size_t start,end;
    get_selection(a,&start,&end);
    if(end>start && end<=ce_document_length(a->doc) && end-start<sizeof selection) {
        memcpy(selection,ce_document_text(a->doc)+start,end-start);
        selection[end-start]=0;
        if(ce_document_search_query_valid(selection)) last=selection;
    }
    if(last && *last && EditBox_SetText(a->prompt,last)) EditBox_SelectAll(a->prompt);
}

static void search_begin_find(App *a) {
    show_prompt(a,PROMPT_FIND);
    if(a->prompt_mode==PROMPT_FIND) search_seed_prompt(a,a->search_keyword);
}

static bool search_select_match(App *a,const char *query,bool previous) {
    size_t start,end;
    get_selection(a,&start,&end);
    size_t from=previous?start:end,hit;
    if(!previous && end-start==strlen(query) &&
       ce_document_search_next_ex(a->doc,query,start,false,false,a->search_flags,&hit,NULL) && hit==start)
        from=start+1;
    if(!search_select(a,query,from,previous)) return false;
    a->typing_mask=0; reveal_cursor(a); return true;
}
static void search_begin_all(App *a) {
    a->manager_open=false;
    show_prompt(a,PROMPT_SEARCH_ALL);
    if(a->prompt_mode==PROMPT_SEARCH_ALL) {
        const char *query=a->search_scan?a->search_scan->query:a->all_search_query;
        if(query && EditBox_SetText(a->prompt,query)) EditBox_SelectAll(a->prompt);
    }
}
static void search_begin_replace(App *a,bool all) {
    if(!a->active) { message(a,"请先打开文章"); return; }
    a->replace_all=all; show_prompt(a,PROMPT_REPLACE_QUERY);
    if(a->prompt_mode==PROMPT_REPLACE_QUERY) search_seed_prompt(a,a->search_keyword);
}
/* Returns true for every search-owned prompt, including a validation error;
 * unrelated prompt types continue through the app's normal dispatcher. */
static bool search_prompt_accept(App *a,const char *value) {
    if(a->prompt_mode==PROMPT_FIND) {
        if(!*value) { message(a,"请输入查找文字"); return true; }
        char *keyword=copy_string(value);
        if(!keyword) { message(a,"内存不足"); return true; }
        if(search_select_match(a,keyword,false)) {
            free(a->search_keyword); a->search_keyword=keyword;
            close_prompt(a);
        } else free(keyword);
        return true;
    }
    if(a->prompt_mode==PROMPT_SEARCH_ALL) {
        if(search_collect(a,value)) { close_prompt(a); EditBox_SetFocus(a->edit,false); }
        return true;
    }
    if(a->prompt_mode==PROMPT_REPLACE_QUERY) {
        if(!ce_document_search_query_valid(value)) { message(a,"请输入非空的单行查找文字"); return true; }
        char *query=copy_string(value); if(!query) { message(a,"内存不足"); return true; }
        free(a->replace_query); a->replace_query=query;
        size_t from=a->selection_start;
        show_prompt(a,PROMPT_REPLACE_VALUE); a->selection_start=from;
        if(a->replace_text) { EditBox_SetText(a->prompt,a->replace_text); a->prompt->cursor=(int)strlen(a->replace_text); }
        return true;
    }
    if(a->prompt_mode!=PROMPT_REPLACE_VALUE) return false;
    char *replacement=copy_string(value);
    if(!replacement) { message(a,"内存不足，原文保持不变"); return true; }
    CeDocument *candidate=edit_candidate(a); size_t count=0,cursor=0;
    bool ok=candidate && ce_document_search_replace_ex(candidate,a->replace_query,replacement,
        a->selection_start,a->replace_all,a->search_flags,&count,&cursor,a->edit_error,sizeof a->edit_error);
    if(!ok) { ce_document_free(candidate); free(replacement); message(a,a->edit_error); return true; }
    if(!count) { ce_document_free(candidate); free(replacement); close_prompt(a); message(a,"没有找到匹配文字"); return true; }
    if(!edit_commit(a,candidate,true,NULL,false)) { free(replacement); message(a,a->edit_error); return true; }
    free(a->replace_text); a->replace_text=replacement;
    char *query=copy_string(a->replace_query); if(query) { free(a->search_keyword); a->search_keyword=query; }
    close_prompt(a); sync_view(a); a->typing_mask=0;
    a->edit->cursor=(int)SDL_min(cursor,ce_document_length(a->doc));
    mark_changed(a); reveal_cursor(a);
    char status[128]; SDL_snprintf(status,sizeof status,"已替换 %zu 处 · 可一次撤销",count); message(a,status);
    return true;
}
enum { SEARCH_ROW_HEIGHT=70, SEARCH_HEADER_HEIGHT=122 };
static SDL_FRect search_list_area(const App *a) {
    return (SDL_FRect){a->search_area.x+8,a->search_area.y+SEARCH_HEADER_HEIGHT,
        a->search_area.w-16,SDL_max(0,a->search_area.h-SEARCH_HEADER_HEIGHT-8)};
}
static void search_layout(App *a) {
    float width=SDL_min(720.0f,SDL_max(1.0f,a->width-24.0f));
    float content=(float)(a->search_scan?1:SDL_max(a->search_count,(size_t)1))*SEARCH_ROW_HEIGHT;
    float height=SDL_min(content+SEARCH_HEADER_HEIGHT+8,SDL_max(60.0f,a->height-64.0f));
    a->search_area=(SDL_FRect){(a->width-width)/2,12,width,height};
    a->search_close=(SDL_FRect){a->search_area.x+width-80,22,68,36};
    a->search_again=(SDL_FRect){a->search_area.x+width-172,22,84,36};
    float w=SDL_min(126.0f,(width-32)/3);
    for(size_t i=0;i<3;i++) a->search_toggles[i]=(SDL_FRect){a->search_area.x+8+i*(w+8),64,w,34};
    a->search_rows=search_list_area(a);
    a->search_scroll=SDL_clamp(a->search_scroll,0,SDL_max(0,(float)a->search_count*70-a->search_rows.h));
}
static void search_toggle(App *a,size_t option) {
    if(a->search_scan || (option==2 && !*search_folder(a))) return;
    unsigned flags=a->search_flags;
    bool scoped=a->search_scope_folder;
    if(option==2) a->search_scope_folder=!scoped;
    else a->search_flags^=option==0?CE_SEARCH_CASE_SENSITIVE:CE_SEARCH_WHOLE_WORD;
    if(!search_collect(a,a->all_search_query)) {
        a->search_flags=flags; a->search_scope_folder=scoped;
    }
}
static void search_open_hit(App *a,size_t index) {
    if(a->search_scan || index>=a->search_count) return;
    SearchHit *hit=&a->search_hits[index];
    if(!a->active || strcmp(a->active,hit->name)) {
        open_note(a,hit->name);
        if(!a->active || strcmp(a->active,hit->name)) {
            message(a,"文章未打开；请先完成当前文章保存，再重试"); return;
        }
    }
    if(!search_select(a,a->all_search_query,hit->start,false)) {
        message(a,"文章内容已变化，未找到原匹配；请重新搜索"); return;
    }
    search_close(a); a->typing_mask=0;
    char *query=copy_string(a->all_search_query); if(query) { free(a->search_keyword); a->search_keyword=query; }
    layout(a); reveal_cursor(a); platform_web_input_request_focus();
}
/* Parent calls after library/prompt routing and before normal editor input. */
static bool search_event(App *a,SDL_Event *event) {
    if(!a->search_open) return false;
    search_layout(a);
    SDL_FRect list=search_list_area(a);
    if(event->type==SDL_EVENT_KEY_DOWN) {
        SDL_Keycode key=event->key.key;
        if(key==SDLK_ESCAPE) { search_close(a); return true; }
        if(key==SDLK_P && (event->key.mod&(SDL_KMOD_GUI|SDL_KMOD_CTRL)) && (event->key.mod&SDL_KMOD_SHIFT)) {
            search_begin_all(a); return true;
        }
        if(a->search_scan || !a->search_count) return true;
        size_t row=a->search_selected,last=a->search_count-1;
        size_t page=SDL_max((size_t)1,(size_t)(list.h/SEARCH_ROW_HEIGHT));
        switch(key) {
            case SDLK_DOWN: row=SDL_min(last,row+1); break;
            case SDLK_UP: if(row) --row; break;
            case SDLK_HOME: row=0; break;
            case SDLK_END: row=last; break;
            case SDLK_PAGEDOWN: row+=SDL_min(last-row,page); break;
            case SDLK_PAGEUP: row-=SDL_min(row,page); break;
            case SDLK_RETURN: case SDLK_KP_ENTER:
                if(!event->key.repeat) search_open_hit(a,row);
                return true;
            default: return true;
        }
        a->search_selected=row;
        float top=(float)row*SEARCH_ROW_HEIGHT;
        if(top<a->search_scroll) a->search_scroll=top;
        else if(top+SEARCH_ROW_HEIGHT>a->search_scroll+list.h)
            a->search_scroll=SDL_min(top,top+SEARCH_ROW_HEIGHT-list.h);
    }
    else if(event->type==SDL_EVENT_WINDOW_FOCUS_LOST) {
        a->search_dragging=false; SDL_CaptureMouse(false);
    } else if(event->type==SDL_EVENT_MOUSE_WHEEL) {
        a->search_scroll-=event->wheel.y*45; search_layout(a);
    } else if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
        float x=event->button.x,y=event->button.y;
        if(contains(a->search_close,x,y)) search_close(a);
        else if(contains(a->search_again,x,y)) search_begin_all(a);
        else if(!a->search_scan && contains(list,x,y)) {
            float row=y-list.y+a->search_scroll;
            a->search_dragging=true; a->search_drag_moved=false;
            a->search_drag_x=x; a->search_drag_y=y; a->search_drag_scroll=a->search_scroll;
            a->search_pressed_row=row>=0?(size_t)(row/SEARCH_ROW_HEIGHT):SIZE_MAX;
            SDL_CaptureMouse(true);
        } else for(size_t i=0;i<3;i++) if(contains(a->search_toggles[i],x,y)) { search_toggle(a,i); break; }
    } else if(event->type==SDL_EVENT_MOUSE_MOTION && a->search_dragging) {
        float dx=event->motion.x-a->search_drag_x,dy=event->motion.y-a->search_drag_y;
        if(SDL_fabsf(dx)>=CE_TOUCH_SLOP || SDL_fabsf(dy)>=CE_TOUCH_SLOP) a->search_drag_moved=true;
        if(a->search_drag_moved) { a->search_scroll=a->search_drag_scroll-dy; search_layout(a); }
    } else if(event->type==SDL_EVENT_MOUSE_BUTTON_UP && a->search_dragging) {
        a->search_dragging=false; SDL_CaptureMouse(false);
        float x=event->button.x,y=event->button.y;
        float row=y-list.y+a->search_scroll;
        if(!a->search_drag_moved && contains(list,x,y) && row>=0 &&
           (size_t)(row/SEARCH_ROW_HEIGHT)==a->search_pressed_row) search_open_hit(a,a->search_pressed_row);
    }
    return true;
}
static void search_draw(App *a) {
    if(!a->search_open) return;
    search_layout(a);
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_BLEND);
    fill(a,(SDL_FRect){0,0,(float)a->width,(float)a->height},(SDL_Color){0,0,0,100});
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_NONE);
    SDL_Color text=ink(a),surface=a->dark?(SDL_Color){44,51,58,255}:(SDL_Color){237,242,238,255};
    fill(a,a->search_area,paper(a)); fill(a,a->search_again,surface); fill(a,a->search_close,surface);
    label(a,"重新搜索",a->search_again.x+8,a->search_again.y+7,text);
    label(a,"关闭",a->search_close.x+16,a->search_close.y+7,text);
    clipped_label(a,"搜索文章",(SDL_FRect){a->search_area.x+14,29,a->search_area.w-196,28},text);
    const char *labels[]={"区分大小写","整词匹配","仅当前分组"};
    const bool selected[]={(a->search_flags&CE_SEARCH_CASE_SENSITIVE)!=0,
        (a->search_flags&CE_SEARCH_WHOLE_WORD)!=0,a->search_scope_folder};
    CeRichTheme theme=ce_rich_theme_for_paper(a->prefs.theme);
    for(size_t i=0;i<3;i++) {
        if(i==2 && !*search_folder(a)) continue;
        SDL_FRect box=a->search_toggles[i];
        fill(a,box,selected[i]?theme.selection:surface);
        clipped_label(a,labels[i],(SDL_FRect){box.x+6,box.y+5,box.w-10,26},text);
    }
    char title[512];
    if(a->search_scan) {
        SearchScan *scan=a->search_scan;
        SDL_snprintf(title,sizeof title,"正在搜索 %zu / %zu 篇 · %s",scan->next,scan->files.count,scan->query);
        clipped_label(a,title,(SDL_FRect){a->search_area.x+14,103,a->search_area.w-28,28},text);
        return;
    }
    SDL_snprintf(title,sizeof title,"%zu 篇 · %s",a->search_count,a->all_search_query?a->all_search_query:"");
    SDL_Color muted=secondary_ink(a);
    bool hint=a->search_count && a->search_area.w>=560;
    clipped_label(a,title,(SDL_FRect){a->search_area.x+14,103,a->search_area.w-(hint?190:28),28},text);
    if(hint) small_label(a,"↑ ↓ 选择 · Enter 打开",(SDL_FRect){a->search_area.x+a->search_area.w-158,107,148,22},muted);
    SDL_FRect list=search_list_area(a);
    SDL_Rect clip={(int)list.x,(int)list.y,(int)list.w,(int)list.h};
    SDL_SetRenderClipRect(a->renderer,&clip);
    if(!a->search_count) label(a,"没有匹配文章，请换一个关键词",clip.x+6,clip.y+12,text);
    size_t first=(size_t)(a->search_scroll/SEARCH_ROW_HEIGHT);
    for(size_t i=first;i<a->search_count;i++) {
        float y=clip.y+(float)i*SEARCH_ROW_HEIGHT-a->search_scroll;
        if(y>=clip.y+clip.h) break;
        if(i==a->search_selected) {
            fill(a,(SDL_FRect){clip.x,y,clip.w,SEARCH_ROW_HEIGHT-4},surface);
            fill(a,(SDL_FRect){clip.x,y+9,3,SEARCH_ROW_HEIGHT-22},a->dark?(SDL_Color){157,205,180,255}:(SDL_Color){66,113,87,255});
        }
        clipped_label(a,a->search_hits[i].name,(SDL_FRect){clip.x+12,y+5,clip.w-24,28},text);
        small_label(a,a->search_hits[i].snippet,(SDL_FRect){clip.x+12,y+36,clip.w-24,24},muted);
    }
    SDL_SetRenderClipRect(a->renderer,NULL);
}
