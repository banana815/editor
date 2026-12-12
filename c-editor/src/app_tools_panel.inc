typedef struct { Action action; const char *name; } ToolCommand;
static const ToolCommand tool_text_commands[]={
    {ACT_BOLD,"粗体"},{ACT_ITALIC,"斜体"},{ACT_UNDERLINE,"下划线"},{ACT_HIGHLIGHT,"高亮"},
    {ACT_RED,"红色文字"},{ACT_LINK,"链接"},{ACT_CLEAR,"清除格式"},
    {ACT_ZOOM_IN,"放大正文"},{ACT_ZOOM_OUT,"缩小正文"},{ACT_ZOOM_RESET,"默认字号"},
    {ACT_CODE,"行内代码"},{ACT_STRIKE,"删除线"},{ACT_COMMENT,"草稿注释"},{ACT_FOOTNOTE,"脚注"},
    {ACT_COLUMN_WIDTH,"栏宽"},{ACT_LINE_SPACING,"行距"}
};
static const ToolCommand tool_block_commands[]={
    {ACT_PARAGRAPH,"正文"},{ACT_HEADING,"二级标题"},{ACT_BULLETS,"无序列表"},{ACT_NUMBERS,"有序列表"},
    {ACT_LEFT,"左对齐"},{ACT_CENTER,"居中对齐"},{ACT_RIGHT,"右对齐"},{ACT_JUSTIFY,"两端对齐"},
    {ACT_INDENT,"增加缩进"},{ACT_OUTDENT,"减少缩进"},{ACT_MOVE_UP,"段落上移"},{ACT_MOVE_DOWN,"段落下移"},
    {ACT_TABLE,"表格"},{ACT_TASK_TOGGLE,"待办"}
};
static const ToolCommand tool_edit_commands[]={
    {ACT_UNDO,"撤销"},{ACT_REDO,"重做"},{ACT_FIND,"查找"},{ACT_REPLACE,"替换"},
    {ACT_FIND_PREVIOUS,"上一匹配项"},{ACT_FIND_NEXT,"下一匹配项"},{ACT_REPLACE_ALL,"全部替换"},{ACT_SELECT_SENTENCE,"选本句"}
};
static const ToolCommand tool_article_commands[]={
    {ACT_NEW,"新建文章"},{ACT_PICKER,"切换文章"},{ACT_SAVE,"保存文章"},{ACT_MANAGE,"文章管理"},
    {ACT_SEARCH_ALL,"搜索文章"},{ACT_SIDEBAR,"显示侧栏"},{ACT_REFRESH,"刷新文章列表"},{ACT_DELETE,"删除文章"},
    {ACT_TYPEWRITER,"打字机模式"},{ACT_LINE_UPPER,"打字行靠上"},{ACT_LINE_MIDDLE,"打字行居中"},
    {ACT_LINE_LOWER,"打字行靠下"},{ACT_THEME,"深色外观"},{ACT_SYNOPSIS,"文章提要"},{ACT_LINE_MARKER,"当前行标记"},
    {ACT_HISTORY_BACK,"后退到上一篇"},{ACT_HISTORY_FORWARD,"前进到下一篇"},{ACT_MATERIAL,"素材稿"},{ACT_LIST_STATS,"列表统计"},
    {ACT_SAVE_EXCERPT,"选区另存为文章"},{ACT_SAVED_FILTERS,"常用筛选"},{ACT_SENTENCE_FOCUS,"句子聚焦"},
    {ACT_DASHBOARD,"仪表盘"},{ACT_QUICK_OPEN,"快速打开"},{ACT_SPLIT_REF,"参考对照"}
};
static const ToolCommand tool_publish_commands[]={
    {ACT_PREVIEW,"预览"},{ACT_JSON,"导出 JSON"},{ACT_COPY_MD,"复制 Markdown"},{ACT_COPY_HTML,"复制 HTML"},
    {ACT_EXPORT_MD,"导出 Markdown"},{ACT_EXPORT_HTML,"导出 HTML"},{ACT_IMAGE,"插入图片"},{ACT_IMAGE_ALT,"替代文本"},
    {ACT_IMAGE_CAPTION,"图片说明"},{ACT_IMAGE_WIDTH,"图片宽度"},{ACT_EXPORT_EPUB,"导出 EPUB"},
    {ACT_EXPORT_BOOK,"合订 EPUB"},{ACT_EXPORT_DOCX,"导出 Word"},
    {ACT_EXPORT_STYLED_EPUB,"排版 EPUB"},{ACT_EXPORT_STYLED_DOCX,"排版 Word"}
};
static const struct {
    const char *name;
    const ToolCommand *commands;
    int count;
} tool_groups[]={
    {"文字",tool_text_commands,SDL_arraysize(tool_text_commands)},
    {"段落",tool_block_commands,SDL_arraysize(tool_block_commands)},
    {"编辑",tool_edit_commands,SDL_arraysize(tool_edit_commands)},
    {"文章",tool_article_commands,SDL_arraysize(tool_article_commands)},
    {"发布",tool_publish_commands,SDL_arraysize(tool_publish_commands)}
};
enum { TOOLS_GROUP_COUNT=SDL_arraysize(tool_groups),TOOLS_ROW_HEIGHT=44 };

static int tools_count(int group) {
    return group>=0 && group<TOOLS_GROUP_COUNT?tool_groups[group].count:0;
}

static Action tools_action(int group,int index) {
    return index>=0 && index<tools_count(group)?tool_groups[group].commands[index].action:ACT_TOOLS;
}

static const char *tools_command_label(const App *a,const ToolCommand *cmd) {
    if(cmd->action==ACT_COLUMN_WIDTH || cmd->action==ACT_LINE_SPACING)
        return writing_layout_label(a,cmd->action);
    return cmd->name;
}

static SDL_FRect tools_tab_box(const App *a,int group) {
    float w=a->tools_list.w/TOOLS_GROUP_COUNT;
    return (SDL_FRect){a->tools_list.x+group*w,a->tools_panel.y+4,w,a->tools_list.y-a->tools_panel.y-8};
}

static SDL_FRect tools_item_box(const App *a,int index) {
    float w=a->tools_list.w/2;
    return (SDL_FRect){a->tools_list.x+(index%2)*w,a->tools_list.y+(index/2)*TOOLS_ROW_HEIGHT-a->tools_scroll,w,TOOLS_ROW_HEIGHT};
}

static int tools_hit_tab(const App *a,float x,float y) {
    for(int i=0;i<TOOLS_GROUP_COUNT;i++) if(contains(tools_tab_box(a,i),x,y)) return i;
    return -1;
}

static int tools_hit_item(const App *a,float x,float y) {
    if(!contains(a->tools_list,x,y)) return -1;
    int row=(int)((y-a->tools_list.y+a->tools_scroll)/TOOLS_ROW_HEIGHT);
    int index=row*2+(x>=a->tools_list.x+a->tools_list.w/2);
    return index<tools_count(a->tools_group)?index:-1;
}

static float tools_content_height(const App *a) {
    return (float)((tools_count(a->tools_group)+1)/2*TOOLS_ROW_HEIGHT);
}

static void tools_scroll_to(App *a,float offset) {
    a->tools_scroll=SDL_clamp(offset,0,SDL_max(0,tools_content_height(a)-a->tools_list.h));
}

static void tools_reveal(App *a) {
    float top=(float)(a->tools_selected/2*TOOLS_ROW_HEIGHT);
    if(top<a->tools_scroll) tools_scroll_to(a,top);
    else if(top+TOOLS_ROW_HEIGHT>a->tools_scroll+a->tools_list.h)
        tools_scroll_to(a,SDL_min(top,top+TOOLS_ROW_HEIGHT-a->tools_list.h));
}

static SDL_FRect picker_visible_area(App *a);

static void tools_layout(App *a) {
    if(!a->tools) {
        a->tools_panel=a->tools_list=(SDL_FRect){0};
        return;
    }
    a->tools_group=SDL_clamp(a->tools_group,0,TOOLS_GROUP_COUNT-1);
    a->tools_selected=SDL_clamp(a->tools_selected,0,tools_count(a->tools_group)-1);
    SDL_FRect visible=picker_visible_area(a);
    float edge=SDL_min(8.0f,SDL_min(visible.w,visible.h)*.04f);
    float w=SDL_min(452.0f,visible.w-2*edge);
    float right=a->focus?visible.x+visible.w-edge:a->tools_button.x+a->tools_button.w;
    float x=SDL_clamp(right-w,visible.x+edge,visible.x+visible.w-edge-w);
    float bottom=visible.y+visible.h-edge;
    float top=a->focus?47.0f:a->width<700?101.0f:55.0f;
    float y=SDL_clamp(top,visible.y+edge,SDL_max(visible.y+edge,bottom-104));
    float available=bottom-y;
    float header=SDL_min(51.0f,available*.5f),pad=SDL_min(8.0f,available*.07f);
    float list_h=SDL_min(tools_content_height(a),available-header-pad);
    float margin=SDL_min(8.0f,w*.05f);
    SDL_FRect before=tools_item_box(a,a->tools_selected);
    bool resize_focus=a->tools_list.h>0 && a->tools_list.h!=list_h &&
        before.y>=a->tools_list.y && before.y+before.h<=a->tools_list.y+a->tools_list.h;
    a->tools_panel=(SDL_FRect){x,y,w,header+list_h+pad};
    a->tools_list=(SDL_FRect){x+margin,y+header,w-2*margin,list_h};
    tools_scroll_to(a,a->tools_scroll);
    if(resize_focus) tools_reveal(a);
}

/* These mirror the editor shortcuts. The browser accepts both native modifiers. */
static const char *tools_shortcut(Action action) {
#if defined(__APPLE__)
#define TOOLS_MOD "Cmd+"
#elif defined(__EMSCRIPTEN__)
#define TOOLS_MOD "Ctrl/Cmd+"
#else
#define TOOLS_MOD "Ctrl+"
#endif
    switch(action) {
        case ACT_BOLD: return TOOLS_MOD "B";
        case ACT_ITALIC: return TOOLS_MOD "I";
        case ACT_UNDERLINE: return TOOLS_MOD "U";
        case ACT_LINK: return TOOLS_MOD "K";
        case ACT_ZOOM_IN: return TOOLS_MOD "+";
        case ACT_ZOOM_OUT: return TOOLS_MOD "-";
        case ACT_ZOOM_RESET: return TOOLS_MOD "0";
        case ACT_PARAGRAPH: return TOOLS_MOD "Alt+0";
        case ACT_HEADING: return TOOLS_MOD "Alt+2";
        case ACT_NEW: return TOOLS_MOD "N";
        case ACT_SAVE: return TOOLS_MOD "S";
        case ACT_PICKER: return TOOLS_MOD "P";
        case ACT_HISTORY_BACK: return TOOLS_MOD "[";
        case ACT_HISTORY_FORWARD: return TOOLS_MOD "]";
        case ACT_FIND: return TOOLS_MOD "F";
        case ACT_FIND_NEXT: return "F3";
        case ACT_FIND_PREVIOUS: return "Shift+F3";
        case ACT_REPLACE: return TOOLS_MOD "H";
        case ACT_UNDO: return TOOLS_MOD "Z";
        case ACT_REDO: return TOOLS_MOD "Shift+Z";
        case ACT_TYPEWRITER: return "F8";
        case ACT_PREVIEW: return TOOLS_MOD "Shift+E";
        default: return NULL;
    }
#undef TOOLS_MOD
}

static void tools_draw_shortcut(App *a,SDL_FRect cell,const char *name,const char *shortcut,SDL_Color color) {
    if(!shortcut || cell.w<210 || a->width<700) return;
    bool temporary;
    int w,h,name_w;
    TTF_Text *title=ui_text(a,a->ui_font,name,&temporary);
    bool measured=title && TTF_GetTextSize(title,&name_w,NULL);
    if(temporary) TTF_DestroyText(title);
    if(!measured) return;
    TTF_Text *hint=ui_text(a,a->caption_font,shortcut,&temporary);
    if(hint && TTF_GetTextSize(hint,&w,&h)) {
        float x=cell.x+cell.w-29-w;
        if(x>=cell.x+11+name_w+10) {
            TTF_SetTextColor(hint,color.r,color.g,color.b,255);
            ce_draw_text(a->renderer,hint,SDL_floorf(x),SDL_floorf(cell.y+(cell.h-h)*.5f));
        }
    }
    if(temporary) TTF_DestroyText(hint);
}

static void tools_draw(App *a) {
    if(!a->tools || !a->tools_panel.w) return;
    SDL_FRect box=a->tools_panel,list=a->tools_list;
    SDL_Color surface=a->dark?(SDL_Color){39,46,50,255}:paper(a);
    SDL_Color border=a->dark?(SDL_Color){74,85,88,255}:(SDL_Color){191,202,195,255};
    SDL_Color rule=a->dark?(SDL_Color){61,72,74,255}:(SDL_Color){222,229,223,255};
    SDL_Color tint=a->dark?(SDL_Color){48,65,60,255}:(SDL_Color){232,240,232,255};
    SDL_Color accent=a->dark?(SDL_Color){164,212,186,255}:(SDL_Color){44,98,72,255};
    SDL_Color muted=secondary_ink(a),text=ink(a);
    SDL_Color disabled=a->dark?(SDL_Color){136,148,150,255}:(SDL_Color){111,122,119,255};
    SDL_FPoint mouse={-1,-1};
    if(SDL_GetMouseFocus()==a->window) {
        float x,y; SDL_GetMouseState(&x,&y);
        SDL_RenderCoordinatesFromWindow(a->renderer,x,y,&mouse.x,&mouse.y);
    }

    SDL_BlendMode blend=SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawBlendMode(a->renderer,&blend);
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_BLEND);
    fill(a,(SDL_FRect){box.x-2,box.y+3,box.w+4,box.h},(SDL_Color){0,0,0,17});
    fill(a,(SDL_FRect){box.x,box.y+2,box.w,box.h+1},(SDL_Color){0,0,0,24});
    SDL_SetRenderDrawBlendMode(a->renderer,blend);
    fill(a,box,border);
    fill(a,(SDL_FRect){box.x+1,box.y+1,box.w-2,box.h-2},surface);
    for(int i=0;i<TOOLS_GROUP_COUNT;i++) {
        SDL_FRect tab=tools_tab_box(a,i);
        bool current=i==a->tools_group;
        if(!current && contains(tab,mouse.x,mouse.y))
            fill(a,(SDL_FRect){tab.x+2,tab.y+3,tab.w-4,tab.h-6},tint);
        /* Each group label is exactly two ideographs at the 16 pt UI size. */
        float inset=SDL_max(0,(tab.w-32)*.5f);
        clipped_label(a,tool_groups[i].name,(SDL_FRect){tab.x+inset,tab.y+SDL_max(0,(tab.h-24)*.5f),tab.w-inset,tab.h},
                      current?accent:muted);
    }
    fill(a,(SDL_FRect){list.x,list.y-4,list.w,1},rule);
    SDL_FRect current=tools_tab_box(a,a->tools_group);
    float mark=SDL_min(32.0f,current.w);
    fill(a,(SDL_FRect){current.x+(current.w-mark)*.5f,list.y-5,mark,2},accent);

    SDL_Rect clip={(int)SDL_ceilf(list.x),(int)SDL_ceilf(list.y),(int)SDL_floorf(list.w),(int)SDL_floorf(list.h)};
    SDL_Rect outer;
    bool clipped=SDL_RenderClipEnabled(a->renderer) && SDL_GetRenderClipRect(a->renderer,&outer);
    if(clipped && !SDL_GetRectIntersection(&outer,&clip,&clip)) return;
    SDL_SetRenderClipRect(a->renderer,&clip);
    int hover=tools_hit_item(a,mouse.x,mouse.y);
    for(int i=0;i<tools_count(a->tools_group);i++) {
        SDL_FRect cell=tools_item_box(a,i);
        if(!SDL_HasRectIntersectionFloat(&list,&cell)) continue;
        const ToolCommand *cmd=&tool_groups[a->tools_group].commands[i];
        ToolState state=tool_state(a,cmd->action);
        bool selected=i==a->tools_selected;
        if(selected || (i==hover && state!=TOOL_DISABLED)) {
            fill(a,(SDL_FRect){cell.x+2,cell.y+3,cell.w-4,cell.h-6},tint);
            if(selected) fill(a,(SDL_FRect){cell.x+2,cell.y+12,2,cell.h-24},accent);
        }
        bool marked=state==TOOL_ON || state==TOOL_MIXED;
        float reserved=marked?30:14;
        SDL_Color color=marked?accent:state==TOOL_DISABLED?disabled:text;
        const char *name=tools_command_label(a,cmd);
        clipped_label(a,name,
            (SDL_FRect){cell.x+11,cell.y+(cell.h-24)/2,cell.w-11-reserved,24},color);
        tools_draw_shortcut(a,cell,name,tools_shortcut(cmd->action),muted);
        if(marked) {
            float x=cell.x+cell.w-20,y=cell.y+cell.h/2;
            SDL_SetRenderDrawColor(a->renderer,accent.r,accent.g,accent.b,255);
            if(state==TOOL_MIXED) SDL_RenderLine(a->renderer,x,y,x+9,y);
            else {
                SDL_RenderLine(a->renderer,x,y,x+3,y+3);
                SDL_RenderLine(a->renderer,x+3,y+3,x+10,y-4);
            }
        }
    }
    float content=tools_content_height(a);
    if(content>list.h) {
        float ratio=list.h/content;
        fill(a,(SDL_FRect){list.x+list.w-2,list.y+a->tools_scroll*ratio,2,list.h*ratio},border);
    }
    SDL_SetRenderClipRect(a->renderer,clipped?&outer:NULL);
}
