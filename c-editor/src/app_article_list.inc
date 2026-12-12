/* Clip each side of the original shaped run at a cluster boundary. Keeping
 * filename endings distinguishes drafts whose long titles share a prefix. */
static void article_list_label(App *a,TTF_Font *font,const char *name,SDL_FRect box,
                               SDL_Color color,bool keep_ending) {
    if(!*name || box.w<=0 || box.h<=0) return;
    int dots=ui_label_width(a,font,"…");
    bool temporary;
    TTF_Text *text=ui_text(a,font,name,&temporary);
    int width=0,height=0;
    if(!text || !TTF_GetTextSize(text,&width,&height)) {
        if(temporary) TTF_DestroyText(text);
        return;
    }
    if(width<=box.w) {
        if(temporary) TTF_DestroyText(text);
        clipped_font_label(a,font,name,box,color);
        return;
    }
    int available=SDL_max(0,(int)box.w-dots);
    int tail=keep_ending && available>=32 ? available/3:0;
    int left=available-tail,right=width-tail;
    TTF_SubString cluster;
    if(left>0 && TTF_GetTextSubStringForPoint(text,left,height/2,&cluster))
        left=SDL_clamp(cluster.rect.x+(cluster.rect.x+cluster.rect.w<=left?cluster.rect.w:0),0,left);
    if(tail && TTF_GetTextSubStringForPoint(text,right,height/2,&cluster))
        right=SDL_clamp(cluster.rect.x+(cluster.rect.x<right?cluster.rect.w:0),right,width);
    if(temporary) TTF_DestroyText(text);
    if(left) clipped_font_label(a,font,name,(SDL_FRect){box.x,box.y,(float)left,box.h},color);
    SDL_FRect ellipsis={box.x+left,box.y,SDL_min(dots,box.w-left),box.h};
    clipped_font_label(a,font,"…",ellipsis,color);
    if(right<width) {
        SDL_FRect end={ellipsis.x+dots,box.y,(float)(width-right),box.h};
        clipped_font_label_at(a,font,name,end,end.x-right,color);
    }
}

static void article_row_detail(const App *a,const ArticleRow *item,char detail[384]) {
    const char *parts[]={item->material?"素材稿":"",item->pinned?"置顶":"",
                         item->status==1?"待修改":item->status==2?"已发布":"",
                         item->folder && !*a->folder_filter && !*a->sidebar_filter.folder?item->folder:""};
    detail[0]=0;
    for(size_t i=0;i<SDL_arraysize(parts);i++) if(*parts[i]) {
        if(*detail) SDL_strlcat(detail," · ",384);
        SDL_strlcat(detail,parts[i],384);
    }
}

static bool article_modified_date(int64_t milliseconds,char date[11]) {
    /* Convert at whole-second precision. Just before midnight, -1 ms still
     * belongs to the preceding second. Guard SDL_Time's nanosecond range. */
    int64_t seconds=milliseconds/1000-(milliseconds%1000<0);
    SDL_DateTime local;
    if(seconds<SDL_MIN_TIME/SDL_NS_PER_SECOND || seconds>SDL_MAX_TIME/SDL_NS_PER_SECOND ||
       !SDL_TimeToDateTime(seconds*SDL_NS_PER_SECOND,&local,true)) return false;
    return SDL_snprintf(date,11,"%04d-%02d-%02d",local.year,local.month,local.day)==10;
}

static void article_list_draw(App *a,SDL_Rect clip,SDL_Color text,SDL_Color muted,
                              SDL_Color selected,SDL_Color accent) {
    float width=a->sidebar_area.w;
    if(!a->visible_count) {
        const CeSmartFilter *f=&a->sidebar_filter;
        bool filtered=*a->folder_filter || *a->tag_filter || a->status_filter || a->material_filter ||
            *f->folder || *f->include_tags || *f->exclude_tags || *f->keyword || f->status || f->material_mode;
        article_list_label(a,a->ui_font,filtered?"没有匹配的文章":"暂无文章",
                           (SDL_FRect){18,clip.y+14,width-32,28},muted,false);
        return;
    }
    SDL_Color ring=a->dark?(SDL_Color){120,157,137,255}:(SDL_Color){119,150,129,255};
    size_t first=(size_t)(a->sidebar_scroll/ARTICLE_ROW_HEIGHT);
    for(size_t row=first;row<a->visible_count;row++) {
        float y=clip.y+(float)row*ARTICLE_ROW_HEIGHT-a->sidebar_scroll;
        if(y>=clip.y+clip.h) break;
        ArticleRow *item=&a->visible_files[row];
        const char *filename=a->files.names[item->file];
        if(a->active && !strcmp(a->active,filename)) {
            fill(a,(SDL_FRect){6,y+2,width-13,ARTICLE_ROW_HEIGHT-4},selected);
            fill(a,(SDL_FRect){6,y+12,3,ARTICLE_ROW_HEIGHT-24},accent);
        }
        if(article_list_candidate(a,row)) {
            SDL_FRect box={5,y+2,width-11,ARTICLE_ROW_HEIGHT-4};
            SDL_SetRenderDrawColor(a->renderer,ring.r,ring.g,ring.b,ring.a);
            SDL_RenderRect(a->renderer,&box);
        }
        char detail[384],title[256],date[11];
        article_row_detail(a,item,detail);
        article_title(filename,title);
        const char *excerpt=article_excerpt(a,row);
        bool dated=a->sort_modified && a->files.modified_ms && article_modified_date(a->files.modified_ms[item->file],date);
        int lines=dated?3:1+(*excerpt!=0)+(*detail!=0);
        float title_y=y+(lines==3?3:lines==2?12:24);
        SDL_FRect title_box={18,title_y,width-34,26};
        const char *extension=strrchr(filename,'.');
        const char *format=extension && !SDL_strcasecmp(extension,".md")?"MD":
                           extension && !SDL_strcasecmp(extension,".txt")?"TXT":NULL;
        if(format) {
            int format_width=ui_label_width(a,a->caption_font,format);
            small_label(a,format,(SDL_FRect){width-16-format_width,title_y+3,(float)format_width,22},muted);
            title_box.w-=format_width+8;
        }
        article_list_label(a,a->ui_font,title,title_box,text,true);
        if(*excerpt)
            article_list_label(a,a->caption_font,excerpt,(SDL_FRect){18,y+(lines==3?27:38),width-34,22},muted,false);
        SDL_FRect detail_box={18,y+(lines==3?48:38),width-34,22};
        if(dated) {
            int date_width=ui_label_width(a,a->caption_font,date);
            float date_x=SDL_max(0,width-16-date_width);
            small_label(a,date,(SDL_FRect){date_x,y+48,(float)date_width,22},muted);
            detail_box.w=date_x-8-detail_box.x;
        }
        if(*detail) article_list_label(a,a->caption_font,detail,detail_box,accent,false);
    }
    float content=(float)a->visible_count*ARTICLE_ROW_HEIGHT,track=clip.h-4.0f;
    if(content>clip.h && track>0) {
        float thumb=SDL_clamp(track*clip.h/content,SDL_min(18.0f,track),track);
        float progress=SDL_clamp(a->sidebar_scroll/(content-clip.h),0,1);
        float y=clip.y+2+(track-thumb)*progress;
        fill(a,(SDL_FRect){width-4,y,2,thumb},ring);
    }
}
