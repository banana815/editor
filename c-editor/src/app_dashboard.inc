/* Writing preferences are independent of the shared UI and publication fonts. */
static void writing_fonts_release(WritingFonts *fonts) {
    if(!fonts || --fonts->references) return;
    if(fonts->base) TTF_CloseFont(fonts->base);
    if(fonts->emoji) TTF_CloseFont(fonts->emoji);
    free(fonts);
}
static void writing_fonts_assign(WritingFonts **slot,WritingFonts *fonts) {
    if(fonts) ++fonts->references;
    writing_fonts_release(*slot); *slot=fonts;
}
static WritingFonts *writing_fonts_prepare(App *a,CeWritingPrefs prefs) {
    WritingFonts *fonts=calloc(1,sizeof *fonts);
    if(!fonts) return NULL;
    fonts->references=1; fonts->base=TTF_CopyFont(a->font); fonts->emoji=TTF_CopyFont(a->emoji_font);
    if(!fonts->base || !fonts->emoji || !TTF_SetFontSize(fonts->base,(float)prefs.font_size) ||
       !TTF_SetFontSize(fonts->emoji,(float)prefs.font_size) || !TTF_AddFallbackFont(fonts->base,fonts->emoji)) {
        writing_fonts_release(fonts); return NULL;
    }
    TTF_SetFontLineSkip(fonts->base,(int)SDL_ceilf(TTF_GetFontHeight(fonts->base)*prefs.line_height_pct/100.0f));
    return fonts;
}
static void writing_apply_prefs(App *a,CeWritingPrefs prefs,WritingFonts *fonts) {
    TTF_SetTextFont(a->edit->text,fonts->base); a->edit->font=fonts->base;
    writing_fonts_assign(&a->writing_fonts,fonts);
    a->prefs=prefs;
    a->inline_markdown_enabled=prefs.inline_markdown;
    a->dark=prefs.theme==CE_PAPER_THEME_MIDNIGHT;
    ce_rich_layout_set_font_size(a->rich,(float)prefs.font_size);
    ce_rich_layout_set_line_height(a->rich,prefs.line_height_pct/100.0f);
    a->rich_dirty=true;
}
static bool writing_prefs_equal(CeWritingPrefs a,CeWritingPrefs b) {
    return a.font_size==b.font_size && a.line_height_pct==b.line_height_pct &&
           a.column_width==b.column_width && a.theme==b.theme && a.inline_markdown==b.inline_markdown;
}
static void writing_flush_prefs(App *a);
static bool writing_retry_prefs(App *a) {
    if(!a->prefs_rollback_pending) return true;
    if(!ce_writing_prefs_set(&a->writing_store,&a->durable_prefs)) {
        message(a,a->writing_store.error); return false;
    }
    a->prefs_rollback_pending=false;
    return true;
}
static void writing_prefs_saved(bool success,const char *error,void *context) {
    App *a=context;
    a->prefs_flushing=false;
    if(success) {
        a->durable_prefs=a->flushing_prefs;
        writing_fonts_assign(&a->durable_fonts,a->flushing_fonts);
    }
    writing_fonts_assign(&a->flushing_fonts,NULL);
    if(!writing_prefs_equal(a->prefs,a->flushing_prefs)) {
        writing_flush_prefs(a); /* A newer edit arrived during this flush. */
    } else if(!success) {
        /* Rollback must still restore the live preferences if memory is too
         * tight even to queue the flush. Retain the last durable font pair. */
        writing_apply_prefs(a,a->durable_prefs,a->durable_fonts);
        a->prefs_rollback_pending=true;
        writing_retry_prefs(a);
        structure_persisted(false,error,a);
    }
}
static void writing_flush_prefs(App *a) {
    if(a->prefs_flushing) return;
    a->prefs_flushing=true; a->flushing_prefs=a->prefs;
    writing_fonts_assign(&a->flushing_fonts,a->writing_fonts);
    platform_persist(writing_prefs_saved,a);
}
static bool writing_change_prefs(App *a,CeWritingPrefs next,bool persist) {
    if(persist && !manager_ready(a)) return false;
    if(persist && writing_prefs_equal(a->prefs,next)) return true;
    bool resize=!a->writing_fonts || a->prefs.font_size!=next.font_size || a->prefs.line_height_pct!=next.line_height_pct;
    WritingFonts *fonts=resize?writing_fonts_prepare(a,next):NULL;
    if(resize && !fonts) {
        message(a,"无法准备写作字体，请重试"); return false;
    }
    /* Shape into separate storage before saving anything. The plain editor
     * also has a resized fallback chain for documents requiring bidi layout. */
    CeRichLayout *rich=NULL;
    bool reflow=resize || next.column_width!=a->prefs.column_width || next.theme!=a->prefs.theme;
    if(persist && reflow && a->active && ce_rich_layout_supports_text(ce_document_text(a->doc))) {
        rich=ce_rich_layout_create(a->renderer,a->font);
        ce_rich_layout_set_fallback(rich,a->emoji_font);
        ce_rich_layout_set_font_size(rich,(float)next.font_size);
        ce_rich_layout_set_line_height(rich,next.line_height_pct/100.0f);
        images_attach(a,rich);
        CeRichTheme theme=ce_rich_theme_for_paper(next.theme);
        CeRichCitationSource citations={a->citation_revision,a,citation_resolve};
        float width=SDL_min((float)next.column_width,a->editor_available);
        if(!rich || !ce_rich_layout_update_citations(rich,a->doc,width,&theme,&citations)) {
            message(a,rich?ce_rich_layout_error(rich):"内存不足，无法更新排版");
            ce_rich_layout_destroy(rich); writing_fonts_release(fonts); return false;
        }
    }
    if(persist && !ce_writing_prefs_set(&a->writing_store,&next)) {
        message(a,a->writing_store.error);
        ce_rich_layout_destroy(rich); writing_fonts_release(fonts); return false;
    }
    if(rich) { ce_rich_layout_destroy(a->rich); a->rich=rich; }
    writing_apply_prefs(a,next,fonts?fonts:a->writing_fonts);
    writing_fonts_release(fonts);
    a->prefs_rollback_pending=false;
    if(persist) { layout(a); reveal_cursor(a); writing_flush_prefs(a); }
    else { a->durable_prefs=next; writing_fonts_assign(&a->durable_fonts,a->writing_fonts); }
    return true;
}

static void writing_jump(App *a,size_t start,size_t end) {
    editing_break(a); a->typing_mask=0; a->edit->cursor_trailing=false;
    a->edit->cursor=(int)end;
    a->edit->highlight1=end>start?(int)start:-1;
    a->edit->highlight2=end>start?(int)end:-1;
    a->dashboard.navigating=false;
    if(a->width<860) a->dashboard_open=false;
    EditBox_SetFocus(a->edit,true);
    layout(a); reveal_cursor(a); platform_web_input_request_focus();
}
static void writing_excerpt(char *out,size_t capacity,const char *text,size_t length) {
    size_t n=SDL_min(length,capacity-1);
    while(n<length && n && ((unsigned char)text[n]&0xc0)==0x80) n--;
    memcpy(out,text,n); out[n]=0;
    for(size_t i=0;i<n;i++) if(out[i]=='\n' || out[i]=='\r' || out[i]=='\t') out[i]=' ';
}
static bool dashboard_prompt_accept(App *a,const char *value) {
    CeArticleInfo next=a->article_info;
    if(a->prompt_mode==PROMPT_SYNOPSIS) {
        if(strlen(value)>=sizeof next.synopsis) { message(a,"备注过长，请缩短后保存"); return true; }
        SDL_strlcpy(next.synopsis,value,sizeof next.synopsis);
    } else if(a->prompt_mode==PROMPT_DEADLINE) {
        if(!ce_writing_deadline_parse(value,&next.goal_deadline)) {
            message(a,"请输入有效日期 YYYY-MM-DD（1970 年起），或留空清除"); return true;
        }
    } else return false;
    if(writing_save_article(a,&next)) close_prompt(a);
    return true;
}
static void dashboard_toggle(App *a) {
    if(a->edit->composition_length || a->edit->composition_snapshot) return;
    if(a->preview.open) preview_toggle(a);
    if(a->focus) { a->focus=false; a->dashboard_open=false; }
    a->dashboard_open=!a->dashboard_open;
    a->dashboard.navigating=a->dashboard.pressed=a->touch_menu_visible=false;
    EditBox_SetFocus(a->edit,a->active!=NULL);
    layout(a); reveal_cursor(a);
}
static float dashboard_layout(App *a,float top) {
    Dashboard *d=&a->dashboard;
    d->area=(SDL_FRect){0};
    if(!a->dashboard_open || a->focus) return 0;
    float w=SDL_min(292.0f,(float)a->width);
    d->area=(SDL_FRect){a->width-w,top,w,SDL_max(1.0f,a->height-top-58)};
    d->close=(SDL_FRect){a->width-56.0f,top+4,50,32};
    for(size_t i=0;i<4;i++) d->tabs[i]=(SDL_FRect){d->area.x+8+i*(w-16)/4,top+41,(w-16)/4,36};
    d->body=(SDL_FRect){d->area.x+10,top+85,w-20,SDL_max(1.0f,d->area.h-91)};
    return a->width>=860?w:0;
}
static bool dashboard_refresh_marks(App *a) {
    Dashboard *d=&a->dashboard;
    uint64_t revision=ce_document_revision(a->doc);
    if(d->marks_valid && d->marks_revision==revision) return true;
    DashboardMark *items=NULL;
    size_t count=0,capacity=0,last[]={SIZE_MAX,SIZE_MAX};
    const char *previous_footnote="";
    const CeMark kinds[]={CE_MARK_COMMENT,CE_MARK_FOOTNOTE};
    for(size_t i=0;i<ce_document_span_count(a->doc);i++) {
        CeStyleSpan span;
        if(!ce_document_span(a->doc,i,&span)) continue;
        for(size_t k=0;k<2;k++) {
            if(!(span.style.marks&kinds[k])) continue;
            const char *note=span.style.footnote?span.style.footnote:"";
            if(last[k]!=SIZE_MAX && items[last[k]].end==span.start && (!k || !strcmp(previous_footnote,note))) {
                items[last[k]].end=span.end; continue;
            }
            if(count==capacity) {
                if(capacity>SIZE_MAX/2/sizeof *items) { free(items); return false; }
                size_t next=capacity?capacity*2:16;
                DashboardMark *p=realloc(items,next*sizeof *items);
                if(!p) { free(items); return false; }
                items=p; capacity=next;
            }
            if(k) previous_footnote=note;
            last[k]=count;
            items[count++]=(DashboardMark){kinds[k],span.start,span.end,i};
        }
    }
    free(d->marks); d->marks=items; d->mark_count=count;
    d->marks_revision=revision; d->marks_valid=true; return true;
}

typedef enum {
    DASH_NONE, DASH_TARGET, DASH_UNIT, DASH_MODE, DASH_MATERIAL, DASH_DEADLINE,
    DASH_SYNOPSIS, DASH_THEME, DASH_SIZE, DASH_SPACING, DASH_WIDTH, DASH_MARKDOWN, DASH_JUMP
} DashboardCommand;
typedef struct { DashboardCommand command; int value; size_t start,end; } DashboardTarget;
/* Drawing, pointer hits and keyboard traversal share the same row geometry. */
typedef struct {
    App *a; bool draw;
    float x,y,w,mx,my,max_scroll;
    SDL_FRect selected_box;
    size_t count;
    DashboardTarget hit,current;
} DashboardPage;
static bool dashboard_visible(DashboardPage *p,float h) {
    SDL_FRect body=p->a->dashboard.body;
    return p->y+h>body.y && p->y<body.y+body.h;
}
static void dashboard_line(DashboardPage *p,const char *title) {
    if(p->draw && dashboard_visible(p,26))
        clipped_label(p->a,title,(SDL_FRect){p->x+4,p->y,p->w-8,26},ink(p->a));
    p->y+=27;
}
static void dashboard_control(DashboardPage *p,SDL_FRect box,DashboardTarget target,const char *title,bool active) {
    App *a=p->a; Dashboard *d=&a->dashboard;
    bool selected=p->count++==d->selected;
    if(selected) { p->current=target; p->selected_box=box; }
    if(contains(d->body,p->mx,p->my) && contains(box,p->mx,p->my)) p->hit=target;
    if(!p->draw || !dashboard_visible(p,box.h)) return;
    unsigned swatch=target.command==DASH_THEME?(unsigned)target.value:a->prefs.theme;
    CeRichTheme theme=ce_rich_theme_for_paper(swatch);
    fill(a,box,paper_color(swatch));
    if(active) fill(a,(SDL_FRect){box.x,box.y+box.h-3,box.w,3},theme.link);
    if(selected && d->navigating) {
        SDL_SetRenderDrawColor(a->renderer,theme.link.r,theme.link.g,theme.link.b,255);
        SDL_RenderRect(a->renderer,&box);
    }
    clipped_label(a,title,(SDL_FRect){box.x+7,box.y+4,box.w-10,box.h-5},theme.text);
}
static void dashboard_button(DashboardPage *p,int col,int columns,DashboardCommand cmd,int value,const char *name,bool active) {
    float width=p->w/columns;
    dashboard_control(p,(SDL_FRect){p->x+col*width,p->y,width-3,32},(DashboardTarget){cmd,value},name,active);
}
static void dashboard_overview(DashboardPage *p) {
    App *a=p->a; Dashboard *d=&a->dashboard;
    CeArticleInfo *info=&a->article_info;
    int64_t now=(int64_t)time(NULL);
    char line[160];
    if(a->active) {
        CeWritingStats stats=document_stats(a);
        SDL_snprintf(line,sizeof line,"%zu 字符 · %zu 词",stats.characters,stats.words); dashboard_line(p,line);
        SDL_snprintf(line,sizeof line,"%zu 段落 · 约 %zu 分钟阅读",stats.paragraphs,stats.reading_minutes); dashboard_line(p,line);
        p->y+=6;
        CeGoalProgress goal=ce_writing_goal_progress(&stats,info->goal,(CeGoalUnit)info->goal_unit,
            (CeGoalMode)info->goal_mode,info->goal_deadline,now);
        const char *state=goal.state==CE_GOAL_STATE_MET?"目标达成":goal.state==CE_GOAL_STATE_OVER_LIMIT?"超出上限":"进行中";
        if(goal.target) SDL_snprintf(line,sizeof line,"%s · %zu / %zu %s",state,goal.current,goal.target,goal_unit_label(info->goal_unit));
        else SDL_strlcpy(line,"尚未设置目标",sizeof line);
        dashboard_line(p,line);
        if(p->draw && dashboard_visible(p,5)) {
            fill(a,(SDL_FRect){p->x,p->y,p->w,4},paper(a));
            SDL_Color color=goal.state==CE_GOAL_STATE_OVER_LIMIT?(SDL_Color){182,87,62,255}:ce_rich_theme_for_paper(a->prefs.theme).link;
            fill(a,(SDL_FRect){p->x,p->y,p->w*SDL_min(goal.percent,100u)/100.0f,4},color);
        }
        p->y+=13;
        if(goal.target && goal.days_remaining>=0) {
            SDL_snprintf(line,sizeof line,"剩余 %lld 天 · 每日需写 %zu %s",(long long)goal.days_remaining,goal.daily_needed,goal_unit_label(info->goal_unit));
            dashboard_line(p,line);
        }
        const char *units[]={"字符","词数","分钟"},*modes[]={"至少","约等于","至多"};
        dashboard_button(p,0,3,DASH_TARGET,0,"改目标",false);
        dashboard_button(p,1,3,DASH_UNIT,0,units[info->goal_unit],false);
        dashboard_button(p,2,3,DASH_MODE,0,modes[info->goal_mode],false); p->y+=38;
        char date[16]="";
        ce_writing_deadline_format(info->goal_deadline,date);
        if(*date) SDL_snprintf(line,sizeof line,"截止 %s",date);
        else SDL_strlcpy(line,"设置截止日期",sizeof line);
        dashboard_button(p,0,1,DASH_DEADLINE,0,line,false); p->y+=38;
        dashboard_button(p,0,1,DASH_MATERIAL,0,info->material?"素材页 · 开":"素材页 · 关",info->material); p->y+=44;
    } else dashboard_line(p,"打开文章后可设置写作目标");
    if(!d->history_loaded || d->history_day!=now/86400) {
        d->history_ok=ce_writing_session_summary(&a->writing_store,now,&d->history);
        d->history_day=now/86400; d->history_loaded=true;
    }
    dashboard_line(p,"写作记录");
    if(!d->history_ok) { dashboard_line(p,"无法读取写作记录"); return; }
    CeWritingHistorySummary *h=&d->history;
    SDL_snprintf(line,sizeof line,"今日  %zu 字符 · %zu 词",h->today_chars,h->today_words); dashboard_line(p,line);
    SDL_snprintf(line,sizeof line,"七天  %zu 字符 · %zu 词",h->week_chars,h->week_words); dashboard_line(p,line);
    SDL_snprintf(line,sizeof line,"连续 %u 天 · 最长 %u 天",h->current_streak,h->best_streak); dashboard_line(p,line);
}
static void dashboard_stepper(DashboardPage *p,const char *title,DashboardCommand command) {
    if(p->draw && dashboard_visible(p,32))
        clipped_label(p->a,title,(SDL_FRect){p->x+4,p->y+4,p->w*.5f-6,28},ink(p->a));
    dashboard_button(p,2,4,command,-1,"−",false);
    dashboard_button(p,3,4,command,1,"+",false); p->y+=40;
}
static void dashboard_typography(DashboardPage *p) {
    CeWritingPrefs prefs=p->a->prefs;
    const char *themes[]={"暖白","羊皮纸","护眼绿","深夜"};
    dashboard_line(p,"纸张");
    for(int i=0;i<4;i++) {
        dashboard_button(p,i%2,2,DASH_THEME,i,themes[i],prefs.theme==(unsigned)i);
        if(i%2) p->y+=38;
    }
    p->y+=6;
    char line[80];
    SDL_snprintf(line,sizeof line,"字号  %u",prefs.font_size); dashboard_stepper(p,line,DASH_SIZE);
    SDL_snprintf(line,sizeof line,"行距  %u%%",prefs.line_height_pct); dashboard_stepper(p,line,DASH_SPACING);
    SDL_snprintf(line,sizeof line,"栏宽  %u px",prefs.column_width); dashboard_stepper(p,line,DASH_WIDTH);
    dashboard_button(p,0,1,DASH_MARKDOWN,0,prefs.inline_markdown?"行内 MD · 开":"行内 MD · 关",prefs.inline_markdown); p->y+=38;
}
static void dashboard_synopsis(DashboardPage *p) {
    App *a=p->a;
    dashboard_button(p,0,1,DASH_SYNOPSIS,0,"编辑备注",false); p->y+=38;
    if(!*a->article_info.synopsis) { dashboard_line(p,"暂无备注"); return; }
    TTF_Text *text=TTF_CreateText(a->engine,a->ui_font,a->article_info.synopsis,0);
    int w,h;
    if(text && TTF_SetTextWrapWidth(text,(int)SDL_max(1,p->w-8)) && TTF_GetTextSize(text,&w,&h)) {
        if(p->draw && dashboard_visible(p,(float)h)) {
            SDL_Color color=ink(a); TTF_SetTextColor(text,color.r,color.g,color.b,255);
            TTF_DrawRendererText(text,p->x+4,p->y);
        }
        p->y+=h+8;
    }
    TTF_DestroyText(text);
}
static void dashboard_list(DashboardPage *p,bool headings) {
    App *a=p->a; Dashboard *d=&a->dashboard;
    if(!a->active) { dashboard_line(p,"请先打开文章"); return; }
    if(!headings) { dashboard_synopsis(p); p->y+=6; dashboard_line(p,"草稿注释与脚注"); }
    if(!(headings?outline_refresh(a):dashboard_refresh_marks(a))) { dashboard_line(p,"无法更新列表"); return; }
    size_t count=headings?a->outline_view.index.count:d->mark_count;
    if(!count) { dashboard_line(p,headings?"文章中还没有标题":"暂无注释或脚注"); return; }
    /* Skip offscreen rows, including hit testing for long outlines. */
    const float step=36;
    float top=p->y;
    size_t first=(size_t)SDL_max(0.0f,(d->body.y-top)/step);
    size_t stop=SDL_min(count,(size_t)SDL_max(0.0f,(d->body.y+d->body.h-top)/step+1));
    size_t initial=p->count;
    for(size_t i=first;i<stop;i++) {
        char excerpt[224],title[256]; size_t start,end; float indent=0;
        if(headings) {
            const CeOutlineEntry *e=&a->outline_view.index.entries[i];
            start=end=e->start; indent=(e->level-1)*6.0f;
            writing_excerpt(excerpt,sizeof excerpt,ce_document_text(a->doc)+start,e->end-start);
            SDL_snprintf(title,sizeof title,"H%u  %s",e->level,*excerpt?excerpt:"无标题");
        } else {
            DashboardMark *m=&d->marks[i]; start=m->start; end=m->end;
            CeStyleSpan span;
            if(m->kind==CE_MARK_FOOTNOTE && ce_document_span(a->doc,m->span,&span) && span.style.footnote)
                writing_excerpt(excerpt,sizeof excerpt,span.style.footnote,strlen(span.style.footnote));
            else writing_excerpt(excerpt,sizeof excerpt,ce_document_text(a->doc)+start,end-start);
            SDL_snprintf(title,sizeof title,"%s  %s",m->kind==CE_MARK_COMMENT?"注释":"脚注",excerpt);
        }
        p->y=top+i*step; p->count=initial+i;
        dashboard_control(p,(SDL_FRect){p->x+indent,p->y,p->w-indent,32},(DashboardTarget){DASH_JUMP,0,start,end},title,false);
    }
    if(d->selected>=initial && d->selected-initial<count) {
        p->selected_box.y=top+(d->selected-initial)*step; p->selected_box.h=32;
    }
    p->count=initial+count; p->y=top+count*step;
}
static DashboardPage dashboard_page(App *a,bool draw,float mx,float my) {
    Dashboard *d=&a->dashboard;
    DashboardPage p={.a=a,.draw=draw,.x=d->body.x,.y=d->body.y+2-d->scroll,.w=d->body.w,.mx=mx,.my=my};
    switch(d->tab) {
        case DASH_OVERVIEW: dashboard_overview(&p); break;
        case DASH_TYPOGRAPHY: dashboard_typography(&p); break;
        case DASH_OUTLINE: case DASH_NOTES: dashboard_list(&p,d->tab==DASH_OUTLINE); break;
    }
    p.max_scroll=SDL_max(0.0f,p.y+d->scroll+4-d->body.y-d->body.h);
    return p;
}
static void dashboard_tab(App *a,DashboardTab tab) {
    a->dashboard.tab=tab; a->dashboard.scroll=0; a->dashboard.selected=0;
}
static void dashboard_activate(App *a,DashboardTarget target) {
    CeWritingPrefs prefs=a->prefs;
    CeArticleInfo info=a->article_info;
    char date[16]="";
    switch(target.command) {
        case DASH_TARGET: manager_action(a,MAN_GOAL); return;
        case DASH_UNIT: info.goal_unit=(info.goal_unit+1)%3; break;
        case DASH_MODE: info.goal_mode=(info.goal_mode+1)%3; break;
        case DASH_MATERIAL: info.material=!info.material; break;
        case DASH_DEADLINE:
            ce_writing_deadline_format(info.goal_deadline,date); manager_prompt(a,PROMPT_DEADLINE,date); return;
        case DASH_SYNOPSIS: manager_prompt(a,PROMPT_SYNOPSIS,info.synopsis); return;
        case DASH_JUMP: writing_jump(a,target.start,target.end); return;
        case DASH_THEME: prefs.theme=(unsigned)target.value; break;
        case DASH_SIZE: prefs.font_size=(unsigned)SDL_clamp((int)prefs.font_size+2*target.value,14,26); break;
        case DASH_SPACING: prefs.line_height_pct=(unsigned)SDL_clamp((int)prefs.line_height_pct+10*target.value,130,200); break;
        case DASH_WIDTH: prefs.column_width=(unsigned)SDL_clamp((int)prefs.column_width+40*target.value,560,920); break;
        case DASH_MARKDOWN: prefs.inline_markdown=!prefs.inline_markdown; break;
        default: return;
    }
    if(target.command==DASH_UNIT || target.command==DASH_MODE || target.command==DASH_MATERIAL)
        writing_save_article(a,&info);
    else writing_change_prefs(a,prefs,true);
}
static void dashboard_draw(App *a) {
    Dashboard *d=&a->dashboard; SDL_Color text=ink(a);
    CeRichTheme theme=ce_rich_theme_for_paper(a->prefs.theme);
    fill(a,d->area,chrome(a));
    fill(a,(SDL_FRect){d->area.x,d->area.y,1,d->area.h},theme.atom_border);
    label(a,d->navigating?"← → 切换 · ↑ ↓ 选择":"仪表盘 · F6 键盘导航",d->area.x+10,d->area.y+8,text);
    clipped_label(a,"关闭",(SDL_FRect){d->close.x+6,d->close.y+4,d->close.w-6,26},text);
    const char *tabs[]={"概览","大纲","备注","排版"};
    for(int i=0;i<4;i++) {
        SDL_FRect r=d->tabs[i]; label(a,tabs[i],r.x+8,r.y+4,text);
        if(i==(int)d->tab) fill(a,(SDL_FRect){r.x,r.y+r.h-3,r.w-3,3},theme.link);
    }
    SDL_Rect clip={(int)d->body.x,(int)d->body.y,(int)d->body.w,(int)d->body.h};
    SDL_SetRenderClipRect(a->renderer,&clip);
    DashboardPage p=dashboard_page(a,true,-1,-1);
    if(d->scroll>p.max_scroll) d->scroll=p.max_scroll;
    if(p.max_scroll>0) {
        float h=d->body.h*d->body.h/(d->body.h+p.max_scroll);
        fill(a,(SDL_FRect){d->body.x+d->body.w-1,d->body.y+(d->body.h-h)*d->scroll/p.max_scroll,2,h},theme.atom_border);
    }
    SDL_SetRenderClipRect(a->renderer,NULL);
}
static void dashboard_reveal_selected(App *a) {
    Dashboard *d=&a->dashboard;
    DashboardPage page=dashboard_page(a,false,-1,-1);
    if(!page.count) return;
    if(d->selected>=page.count) { d->selected=page.count-1; page=dashboard_page(a,false,-1,-1); }
    SDL_FRect box=page.selected_box;
    if(box.y<d->body.y) d->scroll+=box.y-d->body.y;
    else if(box.y+box.h>d->body.y+d->body.h) d->scroll+=box.y+box.h-d->body.y-d->body.h;
    d->scroll=SDL_clamp(d->scroll,0,page.max_scroll);
}
static bool dashboard_event(App *a,SDL_Event *e) {
    Dashboard *d=&a->dashboard;
    if(!d->area.w) return false;
    if(e->type==SDL_EVENT_KEY_DOWN) {
        bool plain=!(e->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_ALT));
        SDL_Keycode key=e->key.key;
        if(plain && key==SDLK_ESCAPE) { dashboard_toggle(a); return true; }
        if(plain && key==SDLK_F6) {
            if(!e->key.repeat) { d->navigating=!d->navigating; if(d->navigating) dashboard_reveal_selected(a); }
            return true;
        }
        if(!d->navigating || !plain) return false;
        if(key==SDLK_LEFT || key==SDLK_RIGHT) { dashboard_tab(a,(DashboardTab)((d->tab+(key==SDLK_LEFT?3:1))%4)); return true; }
        DashboardPage page=dashboard_page(a,false,-1,-1);
        if(key==SDLK_RETURN || key==SDLK_KP_ENTER) { dashboard_activate(a,page.current); return true; }
        if(key!=SDLK_TAB && key!=SDLK_UP && key!=SDLK_DOWN) { d->navigating=false; return false; }
        if(page.count) {
            bool back=key==SDLK_UP || (key==SDLK_TAB && (e->key.mod&SDL_KMOD_SHIFT));
            d->selected=(d->selected+(back?page.count-1:1))%page.count;
            dashboard_reveal_selected(a);
        }
        return true;
    }
    if(e->type==SDL_EVENT_TEXT_INPUT) d->navigating=false;
    if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST) d->pressed=false;
    if(e->type==SDL_EVENT_MOUSE_WHEEL && contains(d->area,e->wheel.mouse_x,e->wheel.mouse_y)) {
        DashboardPage page=dashboard_page(a,false,-1,-1);
        d->scroll=SDL_clamp(d->scroll-e->wheel.y*40,0,page.max_scroll); return true;
    }
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
        float x=e->button.x,y=e->button.y; d->navigating=false;
        if(!contains(d->area,x,y)) return false;
        if(e->button.button!=SDL_BUTTON_LEFT) return true;
        if(contains(d->close,x,y)) { dashboard_toggle(a); return true; }
        for(int i=0;i<4;i++) if(contains(d->tabs[i],x,y)) { dashboard_tab(a,(DashboardTab)i); return true; }
        d->pressed=contains(d->body,x,y); d->dragged=false;
        d->down_x=x; d->down_y=y; d->origin=d->scroll; return true;
    }
    if(d->pressed && e->type==SDL_EVENT_MOUSE_MOTION) {
        if(SDL_fabsf(e->motion.y-d->down_y)>=CE_TOUCH_SLOP || SDL_fabsf(e->motion.x-d->down_x)>=CE_TOUCH_SLOP) d->dragged=true;
        if(d->dragged) {
            DashboardPage page=dashboard_page(a,false,-1,-1);
            d->scroll=SDL_clamp(d->origin+d->down_y-e->motion.y,0,page.max_scroll);
        }
        return true;
    }
    if(d->pressed && e->type==SDL_EVENT_MOUSE_BUTTON_UP) {
        d->pressed=false;
        if(!d->dragged && e->button.button==SDL_BUTTON_LEFT) {
            DashboardTarget down=dashboard_page(a,false,d->down_x,d->down_y).hit;
            DashboardTarget up=dashboard_page(a,false,e->button.x,e->button.y).hit;
            if(down.command==up.command && down.value==up.value && down.start==up.start && down.end==up.end) dashboard_activate(a,up);
        }
        return true;
    }
    return false;
}
