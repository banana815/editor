/* Search the catalog and the live outline without opening article bodies. */
typedef struct { Uint32 scalar; size_t prefix; } QuickLetter;
static Uint32 quick_scalar(const char **text,size_t *remaining) {
    Uint32 c=SDL_StepUTF8(text,remaining);
    return c>='A' && c<='Z' ? c+('a'-'A') : c;
}
/* Prefix lengths let us rank contiguous matches in linear time, even for a
 * long heading with repeated characters. The second cursor admits gaps. */
static int quick_score(const char *text,size_t length,const QuickLetter *pattern,size_t n) {
    if(!n) return 1;
    size_t contiguous=0,subsequence=0,position=0;
    int score=0;
    while(length) {
        Uint32 c=quick_scalar(&text,&length); ++position;
        if(subsequence<n && pattern[subsequence].scalar==c) ++subsequence;
        while(contiguous && pattern[contiguous].scalar!=c) contiguous=pattern[contiguous-1].prefix;
        if(pattern[contiguous].scalar==c) ++contiguous;
        if(contiguous==n) {
            int rank=position==n ? (length?3:4) : 2;
            score=SDL_max(score,rank); contiguous=pattern[n-1].prefix;
        }
    }
    return score?score:(subsequence==n);
}
static int quick_compare(const void *left,const void *right) {
    const QuickHit *a=left,*b=right;
    if(a->score!=b->score) return b->score-a->score;
    if(a->heading!=b->heading) return a->heading?1:-1;
    return a->index<b->index?-1:a->index>b->index;
}
static bool quick_refresh(App *a) {
    QuickOpen *q=&a->quick;
    const char *input=a->prompt->text->text?a->prompt->text->text:"";
    uint64_t revision=ce_document_revision(a->doc);
    if(a->prompt->composition_snapshot) input=a->prompt->composition_snapshot;
    if(q->query && q->revision==revision && !strcmp(q->query,input)) return true;
    bool headings_only=*input=='#';
    const char *query=input+headings_only;
    while(*query==' ') query++;
    size_t bytes=strlen(query),n=0;
    if(!outline_refresh(a)) { message(a,"无法读取文章大纲"); return false; }
    size_t articles=headings_only?0:a->files.count,headings=a->active?a->outline_view.index.count:0;
    if(headings>SIZE_MAX/sizeof(QuickHit) || articles>SIZE_MAX/sizeof(QuickHit)-headings ||
       bytes>SIZE_MAX/sizeof(QuickLetter)) return false;
    size_t capacity=articles+headings,count=0;
    QuickHit *hits=capacity?malloc(capacity*sizeof *hits):NULL;
    QuickLetter *pattern=bytes?malloc(bytes*sizeof *pattern):NULL;
    char *saved=copy_string(input);
    if((capacity && !hits) || (bytes && !pattern) || !saved) {
        free(hits); free(pattern); free(saved); message(a,"内存不足，无法更新快开列表"); return false;
    }
    while(bytes) {
        Uint32 c=quick_scalar(&query,&bytes);
        size_t prefix=n?pattern[n-1].prefix:0;
        while(prefix && pattern[prefix].scalar!=c) prefix=pattern[prefix-1].prefix;
        if(n && pattern[prefix].scalar==c) ++prefix;
        pattern[n++]=(QuickLetter){c,prefix};
    }
    for(size_t i=0;i<articles;i++) {
        CeArticleInfo info={0};
        ce_writing_article_get(&a->writing_store,a->files.names[i],&info);
        const char *fields[]={a->files.names[i],info.folder,info.tags,info.synopsis};
        int best=0;
        for(size_t f=0;f<SDL_arraysize(fields);f++) {
            int rank=quick_score(fields[f],strlen(fields[f]),pattern,n);
            if(rank) best=SDL_max(best,rank*10+4-(int)f);
        }
        if(best) hits[count++]=(QuickHit){i,best,false};
    }
    for(size_t i=0;i<headings;i++) {
        const CeOutlineEntry *e=&a->outline_view.index.entries[i];
        int rank=quick_score(ce_document_text(a->doc)+e->start,e->end-e->start,pattern,n);
        if(rank) hits[count++]=(QuickHit){i,rank*10+3,true};
    }
    if(count>1) qsort(hits,count,sizeof *hits,quick_compare);
    free(pattern); free(q->query); free(q->hits);
    q->query=saved; q->hits=hits; q->count=count; q->revision=revision;
    q->selected=q->first=0; q->pressed=false;
    return true;
}
static void quick_layout(App *a) {
    QuickOpen *q=&a->quick;
    float width=SDL_min(620.0f,SDL_max(1.0f,a->width-24.0f));
    q->visible=(size_t)SDL_clamp((a->height-136)/52,1,8);
    float height=SDL_min(108+52.0f*q->visible,SDL_max(1.0f,a->height-12.0f));
    a->prompt_area=(SDL_FRect){(a->width-width)/2,(a->height-height)/2,width,height};
    SDL_FRect area=a->prompt_area;
    a->prompt_input_area=(SDL_FRect){area.x+12,area.y+38,width-24,38};
    q->rows=(SDL_FRect){area.x+12,area.y+82,width-24,SDL_max(1.0f,height-108)};
    q->first=SDL_min(q->first,q->count>q->visible?q->count-q->visible:0);
}
static void quick_show(App *a) {
    if(a->edit->composition_length || a->edit->composition_snapshot || a->prompt_mode!=PROMPT_NONE) return;
    a->touch_menu_visible=a->dashboard.navigating=false;
    show_prompt(a,PROMPT_QUICK_OPEN);
    quick_refresh(a); layout(a); platform_web_input_request_focus();
}
static void quick_close(App *a) {
    close_prompt(a); layout(a); platform_web_input_request_focus();
}
static void quick_open_article(App *a,const char *name) {
    if(a->active && !strcmp(a->active,name)) { quick_close(a); return; }
    if(open_note(a,name)) { quick_close(a); return; }
    if(!a->saving && !platform_persist_pending()) return;
    if(!a->quick.pending_note) {
        a->quick.pending_note=copy_string(name);
        if(!a->quick.pending_note) message(a,"内存不足，请重新选择文章");
    }
}
static void quick_finish_pending(App *a) {
    QuickOpen *q=&a->quick;
    if(a->prompt_mode!=PROMPT_QUICK_OPEN || !q->pending_note || a->saving || platform_persist_pending()) return;
    char *name=q->pending_note; q->pending_note=NULL;
    if(!a->persistence_error) quick_open_article(a,name);
    free(name);
}
static void quick_activate(App *a) {
    QuickOpen *q=&a->quick;
    if(q->pending_note || !quick_refresh(a) || q->selected>=q->count) return;
    QuickHit hit=q->hits[q->selected];
    if(hit.heading) {
        size_t offset=a->outline_view.index.entries[hit.index].start;
        close_prompt(a); writing_jump(a,offset,offset);
    } else quick_open_article(a,a->files.names[hit.index]);
}
static void quick_select(App *a,size_t i) {
    QuickOpen *q=&a->quick;
    if(!q->count) return;
    q->selected=SDL_min(i,q->count-1);
    if(q->selected<q->first) q->first=q->selected;
    else if(q->selected-q->first>=q->visible) q->first=q->selected-q->visible+1;
}
static void quick_scroll(QuickOpen *q,float first) {
    q->first=(size_t)SDL_clamp(first,0.0f,(float)(q->count>q->visible?q->count-q->visible:0));
    if(q->count) q->selected=SDL_clamp(q->selected,q->first,SDL_min(q->count,q->first+q->visible)-1);
}
static void quick_event(App *a,SDL_Event *e) {
    QuickOpen *q=&a->quick;
    bool composing=a->prompt->composition_length || a->prompt->composition_snapshot;
    if(e->type==SDL_EVENT_KEY_DOWN) {
        if(composing) return;
        if(e->key.key==SDLK_ESCAPE) { quick_close(a); return; }
        if(q->pending_note) return;
        switch(e->key.key) {
            case SDLK_UP: if(quick_refresh(a)) quick_select(a,q->selected?q->selected-1:0); return;
            case SDLK_DOWN: if(quick_refresh(a)) quick_select(a,q->selected+1); return;
            case SDLK_KP_ENTER: case SDLK_RETURN: quick_activate(a); return;
        }
        if(e->key.mod&SDL_KMOD_GUI) e->key.mod|=SDL_KMOD_CTRL;
    }
    if(q->pending_note) return;
    if(e->type==SDL_EVENT_MOUSE_WHEEL) { quick_scroll(q,(float)q->first-e->wheel.y); return; }
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
        float x=e->button.x,y=e->button.y;
        if(composing || e->button.button!=SDL_BUTTON_LEFT) return;
        if(!contains(a->prompt_area,x,y)) { quick_close(a); return; }
        if(contains(q->rows,x,y)) {
            q->pressed=true; q->dragged=false; q->down_x=x; q->down_y=y; q->drag_first=q->first; return;
        }
        if(!contains(a->prompt_input_area,x,y)) return;
    }
    if(e->type==SDL_EVENT_MOUSE_MOTION && q->pressed) {
        if(SDL_fabsf(e->motion.y-q->down_y)>=CE_TOUCH_SLOP || SDL_fabsf(e->motion.x-q->down_x)>=CE_TOUCH_SLOP) q->dragged=true;
        if(q->dragged) quick_scroll(q,(float)q->drag_first+(q->down_y-e->motion.y)/52);
        return;
    }
    if(e->type==SDL_EVENT_MOUSE_BUTTON_UP && q->pressed) {
        q->pressed=false;
        if(!q->dragged && !composing && contains(q->rows,e->button.x,e->button.y)) {
            size_t row=(size_t)((e->button.y-q->rows.y)/52);
            if(row==(size_t)((q->down_y-q->rows.y)/52) && q->first+row<q->count) {
                q->selected=q->first+row; quick_activate(a);
            }
        }
        return;
    }
    if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST) q->pressed=false;
    EditBox_HandleEvent(a->prompt,e);
    quick_refresh(a);
}
static void quick_draw(App *a) {
    QuickOpen *q=&a->quick;
    bool ready=quick_refresh(a);
    SDL_FRect area=a->prompt_area; SDL_Color text=ink(a);
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_BLEND);
    fill(a,(SDL_FRect){0,0,(float)a->width,(float)a->height},(SDL_Color){0,0,0,100});
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_NONE);
    fill(a,area,paper(a)); label(a,"快速打开",area.x+14,area.y+8,text);
    fill(a,a->prompt_input_area,chrome(a));
    SDL_Rect input={(int)a->prompt_input_area.x,(int)a->prompt_input_area.y,(int)a->prompt_input_area.w,(int)a->prompt_input_area.h};
    SDL_SetRenderClipRect(a->renderer,&input);
    TTF_SetTextColor(a->prompt->text,text.r,text.g,text.b,255); EditBox_Draw(a->prompt);
    SDL_SetRenderClipRect(a->renderer,NULL);
    if(!ready || !q->count) label(a,ready?"没有匹配的文章或标题":"无法更新快开列表",q->rows.x+6,q->rows.y+8,text);
    const char *status[]={"草稿","待修改","已发布"};
    for(size_t row=0;ready && row<q->visible && q->first+row<q->count;row++) {
        size_t index=q->first+row; QuickHit hit=q->hits[index];
        SDL_FRect r={q->rows.x,q->rows.y+row*52,q->rows.w,50};
        if(index==q->selected) {
            fill(a,r,chrome(a));
            fill(a,(SDL_FRect){r.x,r.y,3,r.h},ce_rich_theme_for_paper(a->prefs.theme).link);
        }
        char heading[256],detail[1024];
        const char *title;
        if(hit.heading) {
            const CeOutlineEntry *e=&a->outline_view.index.entries[hit.index];
            writing_excerpt(heading,sizeof heading,ce_document_text(a->doc)+e->start,e->end-e->start);
            title=*heading?heading:"无标题";
            SDL_snprintf(detail,sizeof detail,"H%u · %s",e->level,a->active);
        } else {
            title=a->files.names[hit.index]; CeArticleInfo info={0};
            ce_writing_article_get(&a->writing_store,title,&info);
            SDL_snprintf(detail,sizeof detail,"%s · %s%s%s%s",*info.folder?info.folder:"未分类",status[info.status],
                info.material?" · 素材页":"",*info.tags?" · ":"",info.tags);
        }
        clipped_label(a,title,(SDL_FRect){r.x+9,r.y+1,r.w-15,24},text);
        clipped_label(a,detail,(SDL_FRect){r.x+9,r.y+25,r.w-15,24},text);
    }
    clipped_label(a,q->pending_note?"正在保存当前文章…":"↑ ↓ 选择 · Enter 打开 · # 查找标题",
        (SDL_FRect){area.x+14,area.y+area.h-25,area.w-28,25},text);
}
