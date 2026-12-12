/* Article organization is a sidecar workspace. History and trash retain exact
 * source bytes; previewing never touches the active model or its savepoint. */
static const char *const manager_states[]={"全部状态","草稿","待修改","已发布"};
static const char *const manager_materials[]={"全部类型","仅正文","仅素材"};
static bool manager_ready(App *a) {
    if(a->writing_store.ready) return true;
    if(ce_writing_store_open(&a->writing_store,a->notes_root)) {
        CeWritingPrefs prefs;
        if(ce_writing_prefs_get(&a->writing_store,&prefs)) writing_change_prefs(a,prefs,false);
        else message(a,"无法读取写作偏好");
        return true;
    }
    message(a,a->writing_store.error); return false;
}
static void manager_load_article(App *a) {
    a->dashboard.group_loaded=false;
    memset(&a->article_info,0,sizeof a->article_info); a->history_at=0;
    if(a->active && manager_ready(a) && !ce_writing_article_get(&a->writing_store,a->active,&a->article_info)) message(a,a->writing_store.error);
}
static void article_rows_free(ArticleRow *rows,size_t count) {
    if(!rows) return;
    for(size_t i=0;i<count;i++) free(rows[i].folder);
    free(rows);
}
typedef struct {
    ArticleRow *rows;
    const NoteList *files;
    const CeSmartFilter *filter;
    const char *edited_name;
    const CeArticleInfo *edited;
    const char *folder,*tag;
    int status,material_filter;
    size_t pinned,back;
} ArticleRowBuilder;
static bool article_collect_row(size_t file,const CeArticleInfo *info,void *context) {
    ArticleRowBuilder *b=context;
    const char *name=b->files->names[file];
    if(b->edited && !strcmp(name,b->edited_name)) info=b->edited;
    if(b->filter && !ce_writing_filter_matches(b->filter,name,info)) return true;
    if((*b->folder && strcmp(info->folder,b->folder)) || (*b->tag && !strstr(info->tags,b->tag)) ||
       (b->status && info->status!=(unsigned)b->status-1) ||
       (b->material_filter && b->material_filter!=(info->material?2:1))) return true;
    char *folder=*info->folder?copy_string(info->folder):NULL;
    if(*info->folder && !folder) return false;
    size_t row=info->pinned?b->pinned++:--b->back;
    b->rows[row]=(ArticleRow){file,folder,(unsigned char)info->status,info->pinned,info->material,0,info->order};
    return true;
}
static int article_recent_order(const void *left,const void *right) {
    const ArticleRow *a=left,*b=right;
    if(a->pinned!=b->pinned) return a->pinned?-1:1;
    if(a->modified_ms!=b->modified_ms) return a->modified_ms>b->modified_ms?-1:1;
    /* NoteStore indices are already in stable filename order. */
    return a->file<b->file?-1:a->file>b->file;
}
static void article_sort_recent(const NoteList *files,ArticleRow *rows,size_t count) {
    if(!files->modified_ms) return;
    for(size_t i=0;i<count;i++) rows[i].modified_ms=files->modified_ms[rows[i].file];
    if(count>1) qsort(rows,count,sizeof *rows,article_recent_order);
}
static int article_manual_order(const void *left,const void *right) {
    const ArticleRow *a=left,*b=right;
    WritingArticleRow x={a->file,a->order,a->pinned},y={b->file,b->order,b->pinned};
    return ce_writing_compare_rows(&x,&y);
}
static bool article_rows(const NoteList *files,CeWritingStore *store,const char *folder,
                         const char *tag,int status,int material_filter,bool recent,
                         const CeSmartFilter *filter,const char *edited_name,const CeArticleInfo *edited,ArticleRow **rows,size_t *count) {
    ArticleRow *next=calloc(files->count?files->count:1,sizeof *next);
    if(!next) return false;
    ArticleRowBuilder b={next,files,filter,edited_name,edited,folder,tag,status,material_filter,0,files->count};
    if(!ce_writing_visit_articles(store,files,article_collect_row,&b)) {
        article_rows_free(next,files->count);
        return false;
    }
    /* Restore filename order in the unpinned suffix, then compact the result. */
    size_t ordinary=files->count-b.back;
    for(size_t i=0;i<ordinary/2;i++) {
        size_t left=b.back+i,right=files->count-1-i;
        ArticleRow saved=next[left]; next[left]=next[right]; next[right]=saved;
    }
    memmove(next+b.pinned,next+b.back,ordinary*sizeof *next);
    size_t used=b.pinned+ordinary;
    if(recent) article_sort_recent(files,next,used);
    else if(used>1) qsort(next,used,sizeof *next,article_manual_order);
    *rows=next; *count=used; return true;
}
static size_t article_find_row(const NoteList *files,const ArticleRow *rows,size_t count,const char *name) {
    if(name) for(size_t i=0;i<count;i++) if(!strcmp(files->names[rows[i].file],name)) return i;
    return SIZE_MAX;
}
static float *article_scroll_position(App *a) {
    if(a->focus && a->outline_keyboard) return &a->outline_focus_scroll;
    if(!a->focus && a->outline) return &a->outline_article_scroll;
    return &a->sidebar_scroll;
}
static bool manager_filter_rows(App *a,const NoteList *previous) {
    ArticleRow *next=NULL; size_t count=0;
    CeWritingStore *store=manager_ready(a)?&a->writing_store:NULL;
    if(!article_rows(&a->files,store,a->folder_filter,a->tag_filter,a->status_filter,a->material_filter,a->sort_modified,&a->sidebar_filter,NULL,NULL,&next,&count)) {
        message(a,"无法更新文章列表"); return false;
    }
    ArticleNavigation *nav=&a->article_nav;
    float *scroll=article_scroll_position(a);
    size_t first=(size_t)(SDL_max(0,*scroll)/ARTICLE_ROW_HEIGHT);
    if(first<a->visible_count) {
        const char *name=previous->names[a->visible_files[first].file];
        size_t row=article_find_row(&a->files,next,count,name);
        *scroll=row==SIZE_MAX?0:(float)row*ARTICLE_ROW_HEIGHT+(*scroll-(float)first*ARTICLE_ROW_HEIGHT);
    } else *scroll=0;
    if(nav->keyboard) {
        const char *name=nav->selected<a->visible_count?previous->names[a->visible_files[nav->selected].file]:NULL;
        size_t row=article_find_row(&a->files,next,count,name);
        if(row==SIZE_MAX) { nav->pending=false; row=count?SDL_min(nav->selected,count-1):0; }
        nav->selected=row;
    }
    article_rows_free(a->visible_files,a->visible_count);
    a->excerpts.seen=false;
    a->visible_files=next; a->visible_count=count;
    return true;
}
static bool manager_filter_files(App *a) {
    return manager_filter_rows(a,&a->files);
}
static void manager_toggle_sort(App *a) {
    a->sort_modified=!a->sort_modified;
    /* Enabling the date view also picks up files changed outside this window. */
    bool ok=a->sort_modified?refresh_files(a):manager_filter_files(a);
    if(!ok) { a->sort_modified=!a->sort_modified; return; }
    *article_scroll_position(a)=0;
    appearance_save(a); a->redraw=true;
}

static size_t article_row_after_move(size_t row,size_t from,size_t to) {
    if(row==from) return to;
    if(from<row && row<=to) return row-1;
    if(to<=row && row<from) return row+1;
    return row;
}

static void manager_note_saved(App *a,const char *name) {
    if(!a->sort_modified || !a->files.modified_ms) return;
    size_t lo=0,hi=a->files.count;
    while(lo<hi) {
        size_t mid=lo+(hi-lo)/2;
        if(strcmp(a->files.names[mid],name)<0) lo=mid+1; else hi=mid;
    }
    int64_t stamp;
    if(lo==a->files.count || strcmp(a->files.names[lo],name) ||
       note_store_modified_ms(&a->store,name,&stamp)!=NOTE_OK || a->files.modified_ms[lo]==stamp) return;
    a->files.modified_ms[lo]=stamp;
    size_t from=0;
    ArticleRow *rows=a->visible_files;
    while(from<a->visible_count && rows[from].file!=lo) ++from;
    if(from==a->visible_count) return;
    rows[from].modified_ms=stamp;
    ArticleRow saved=rows[from];
    size_t to=from;
    while(to && article_recent_order(&saved,&rows[to-1])<0) --to;
    if(to==from) {
        while(to+1<a->visible_count && article_recent_order(&saved,&rows[to+1])>0) ++to;
        if(to==from) return;
        memmove(rows+from,rows+from+1,(to-from)*sizeof *rows);
    } else memmove(rows+to+1,rows+to,(from-to)*sizeof *rows);
    rows[to]=saved;
    /* Keep the keyboard candidate and any scrolled reading position attached
     * to their filenames while a background save moves one row. */
    if(a->article_nav.keyboard)
        a->article_nav.selected=article_row_after_move(a->article_nav.selected,from,to);
    float *scroll=article_scroll_position(a);
    size_t first=(size_t)(SDL_max(0,*scroll)/ARTICLE_ROW_HEIGHT);
    if(first && first<a->visible_count) {
        size_t next=article_row_after_move(first,from,to);
        *scroll+=((float)next-(float)first)*ARTICLE_ROW_HEIGHT;
    }
    a->excerpts.seen=false; a->redraw=true;
}
/* Keep the two tag lists separate in sidebar state. Signs only have meaning
 * in the input control, so a saved literal tag starting with '-' survives. */
static bool manager_append_tag(char *out,size_t capacity,WritingTag tag,const char *prefix) {
    size_t used=strlen(out),mark=strlen(prefix);
    if(used+(used!=0)+mark+tag.length>=capacity) return false;
    if(used) out[used++]=',';
    memcpy(out+used,prefix,mark); used+=mark;
    memcpy(out+used,tag.text,tag.length); out[used+tag.length]=0; return true;
}
static bool manager_parse_tags(CeSmartFilter *filter,const char *query) {
    *filter->include_tags=*filter->exclude_tags=0;
    WritingTag tag;
    while(ce_writing_next_tag(&query,&tag)) {
        bool exclude=*tag.text=='-';
        if(exclude) {
            do { ++tag.text; --tag.length; } while(tag.length && *tag.text==' ');
        }
        if(!tag.length) continue;
        if(!manager_append_tag(exclude?filter->exclude_tags:filter->include_tags,sizeof filter->include_tags,tag,"")) return false;
    }
    return true;
}
/* At most two 255-byte lists plus one prefix per token fit in 1024 bytes. */
static void manager_tag_query(const CeSmartFilter *filter,char query[1024]) {
    const char *include=filter->include_tags,*exclude=filter->exclude_tags;
    WritingTag tag; *query=0;
    while(ce_writing_next_tag(&include,&tag)) manager_append_tag(query,1024,tag,*tag.text=='-'?"#":"");
    while(ce_writing_next_tag(&exclude,&tag)) manager_append_tag(query,1024,tag,"-");
}
static void manager_filter_summary(const CeSmartFilter *f,char summary[1536]) {
    char tags[1024]; manager_tag_query(f,tags);
    const struct { const char *label,*value; } parts[]={
        {"",f->folder},{"标签 ",tags},{"",f->status?manager_states[f->status]:""},
        {"",f->material_mode?manager_materials[f->material_mode]:""},{"关键词 ",f->keyword}
    };
    *summary=0;
    for(size_t i=0;i<SDL_arraysize(parts);i++) if(*parts[i].value) {
        if(*summary) SDL_strlcat(summary," · ",1536);
        SDL_strlcat(summary,parts[i].label,1536);
        SDL_strlcat(summary,parts[i].value,1536);
    }
}
static bool manager_collect_files(CeWritingStore *store,const NoteList *files,const CeSmartFilter *filter,
                                  const char *edited_name,const CeArticleInfo *edited,size_t **visible,size_t *visible_count) {
    WritingArticleRow *rows=files->count?calloc(files->count,sizeof *rows):NULL;
    if(files->count && !rows) return false;
    size_t count=0;
    for(size_t i=0;i<files->count;i++) {
        const char *name=files->names[i];
        CeArticleInfo info={0};
        if(edited && !strcmp(name,edited_name)) info=*edited;
        else if(store && !ce_writing_article_get(store,name,&info)) { free(rows); return false; }
        if(!filter || ce_writing_filter_matches(filter,name,&info)) rows[count++]=(WritingArticleRow){i,info.order,info.pinned};
    }
    if(count>1) qsort(rows,count,sizeof *rows,ce_writing_compare_rows);
    size_t *next=count?malloc(count*sizeof *next):NULL;
    if(count && !next) { free(rows); return false; }
    for(size_t i=0;i<count;i++) next[i]=rows[i].index;
    free(rows); *visible=next; *visible_count=count; return true;
}
static void manager_replace_visible(App *a,ArticleRow *next,size_t count) {
    article_rows_free(a->visible_files,a->visible_count); a->excerpts.seen=false; a->visible_files=next; a->visible_count=count; a->sidebar_scroll=0;
    a->dashboard.group_loaded=false;
    if(a->split_ref.name) {
        size_t i=0;
        while(i<a->files.count && strcmp(a->split_ref.name,a->files.names[i])) ++i;
        if(i==a->files.count) {
            split_ref_reset(a);
            EditBox_SetFocus(a->edit,a->active && !a->manager_open && !a->library_open && !a->search_open && a->prompt_mode==PROMPT_NONE);
        }
    }
}
static bool manager_update_visible(App *a,const CeSmartFilter *filter) {
    ArticleRow *next; size_t count;
    if(!article_rows(&a->files,&a->writing_store,"","",0,0,a->sort_modified,filter,NULL,NULL,&next,&count)) {
        message(a,"无法更新文章列表"); return false;
    }
    manager_replace_visible(a,next,count);
    *a->tag_filter=*a->folder_filter=0; a->status_filter=a->material_filter=0;
    return true;
}
static bool manager_apply_filter(App *a,const CeSmartFilter *filter) {
    if(!manager_update_visible(a,filter)) return false;
    a->sidebar_filter=*filter;
    char summary[1536],status[1792]; manager_filter_summary(filter,summary);
    SDL_snprintf(status,sizeof status,"%zu 篇 · %s%s%s",a->visible_count,*filter->name?filter->name:"",
                 *filter->name && *summary?" · ":"",*summary?summary:(*filter->name?"":"全部文章"));
    SDL_utf8strlcpy(a->status,status,sizeof a->status); return true;
}
static bool manager_move_article(App *a,int delta) {
    if(!a->active || (delta!=-1 && delta!=1) || !manager_ready(a)) return false;
    if(a->sort_modified) { message(a,"请切换到文章顺序后移动文章"); return false; }
    size_t pos=0;
    while(pos<a->visible_count && strcmp(a->files.names[a->visible_files[pos].file],a->active)) ++pos;
    if(pos==a->visible_count) { message(a,"当前文章不在筛选结果中"); return false; }
    if((delta<0 && !pos) || (delta>0 && pos+1==a->visible_count)) { message(a,"文章已在列表边界"); return false; }
    size_t target=delta<0?pos-1:pos+1;
    CeArticleInfo neighbor;
    if(!ce_writing_article_get(&a->writing_store,a->files.names[a->visible_files[target].file],&neighbor)) return false;
    if(neighbor.pinned!=a->article_info.pinned) { message(a,"置顶文章与普通文章分别排序"); return false; }
    const char **names=malloc(a->visible_count*sizeof *names);
    if(!names) { message(a,"内存不足，无法移动文章"); return false; }
    for(size_t i=0;i<a->visible_count;i++) names[i]=a->files.names[a->visible_files[i].file];
    names[pos]=names[target]; names[target]=a->active;
    bool ok=ce_writing_article_reorder(&a->writing_store,names,a->visible_count);
    free(names);
    if(!ok) { message(a,a->writing_store.error); return false; }
    ArticleRow index=a->visible_files[pos]; a->visible_files[pos]=a->visible_files[target]; a->visible_files[target]=index;
    for(size_t i=0;i<a->visible_count;i++) a->visible_files[i].order=(int32_t)(i+1);
    a->article_info.order=(int32_t)(target+1);
    message(a,delta<0?"文章已上移":"文章已下移"); platform_persist(structure_persisted,a); return true;
}
static bool manager_checkpoint(App *a,bool force) {
    if(!a->active) return true;
    if(!force && a->history_at && SDL_GetTicks()-a->history_at<60000) return true;
    if(!manager_ready(a)) return false;
    char *data=NULL; size_t length=0;
    if(note_store_read(&a->store,a->active,&data,&length)!=NOTE_OK) { message(a,a->store.error); return false; }
    bool ok=!memchr(data,0,length) && ce_writing_snapshot(&a->writing_store,a->active,data,(int64_t)time(NULL));
    note_store_free(data);
    if(!ok) { message(a,a->writing_store.error); return false; }
    a->history_at=SDL_GetTicks()?SDL_GetTicks():1; return true;
}
static void manager_view_clear(App *a) {
    free(a->manager_filters); a->manager_filters=NULL; a->manager_filter_count=0;
    free(a->manager_preview_text); free(a->manager_archive_data); free(a->manager_archive_name);
    a->manager_preview_text=a->manager_archive_data=a->manager_archive_name=NULL;
    a->manager_selected=-1; a->manager_preview_scroll=0;
}
#include "app_saved_filters.inc"
#include "app_list_stats_panel.inc"
#include "app_saved_filters_panel.inc"
static void saved_filters_dispose(App *a) {
    saved_filters_panel_clear(a);
    ce_writing_filters_free(&a->saved_filters.list);
    a->saved_filters=(SavedFiltersPanel){0};
}
static void manager_close(App *a) {
    if(a->manager_mode==MANAGER_SAVED_FILTERS) saved_filters_dispose(a);
    if(a->manager_mode==MANAGER_LIST_STATS && a->manager_open) {
        bool restore=a->list_panel.restore_input;
        list_stats_cancel(a); list_panel_clear(&a->list_panel);
        a->manager_open=a->manager_pointer=false;
        EditBox_SetFocus(a->edit,restore && a->active); layout(a); platform_web_input_request_focus();
        a->redraw=true;
        return;
    }
    a->pending_sheet_action=0;
    a->manager_open=false; a->manager_pointer=false;
    if(a->manager_mode==4) manager_view_clear(a);
    EditBox_SetFocus(a->edit,a->active && !a->library_open && !a->search_open);
}
static void manager_show(App *a,int mode) {
    if(mode==MANAGER_SAVED_FILTERS && a->manager_open && a->manager_mode==mode) return;
    if(a->article_nav.keyboard) article_list_leave(a);
    if(mode!=MANAGER_LIST_STATS && !manager_ready(a)) return;
    if(mode==1 && !a->active) { message(a,"请先打开文章查看历史版本"); return; }
    if(a->edit->composition_length || a->edit->composition_snapshot) { message(a,"请先完成输入法选词"); return; }
    if(mode==MANAGER_SAVED_FILTERS && !saved_filters_prepare(a)) return;

    CeSmartFilter *filters=NULL; size_t count=0;
    if(mode==4 && !ce_writing_filter_list(&a->writing_store,&filters,&count)) {
        message(a,"无法读取智能筛选，请检查 filters.json"); return;
    }
    if((mode==1 || mode==2) && !ce_writing_archive_list(&a->writing_store,mode==2,mode==1?a->active:NULL,&a->manager_archives)) {
        message(a,a->writing_store.error); return;
    }
    if(a->library_open) library_close(a);
    if(a->search_open) search_close(a);
    if(a->manager_open && (a->manager_mode==MANAGER_LIST_STATS || a->manager_mode==MANAGER_SAVED_FILTERS)) manager_close(a);
    if(mode==MANAGER_LIST_STATS) a->list_panel.restore_input=a->edit->has_focus;
    editing_break(a); a->manager_pointer=false; a->manager_mode=mode; a->manager_scroll=0; manager_view_clear(a);
    a->manager_filters=filters; a->manager_filter_count=count;
    a->manager_open=true; a->touch_menu_visible=false; EditBox_SetFocus(a->edit,false);
    if(mode==MANAGER_LIST_STATS) {
        list_stats_start(a); layout(a); platform_web_input_request_focus(); a->redraw=true;
    } else if(mode==MANAGER_SAVED_FILTERS) { layout(a); platform_web_input_request_focus(); a->redraw=true; }
}
static bool writing_save_article(App *a,const CeArticleInfo *next) {
    if(!a->active || !manager_ready(a)) return false;
    ArticleRow *visible; size_t count;
    if(!article_rows(&a->files,&a->writing_store,a->folder_filter,a->tag_filter,a->status_filter,a->material_filter,a->sort_modified,&a->sidebar_filter,a->active,next,&visible,&count)) {
        message(a,"无法更新文章列表"); return false;
    }
    if(!ce_writing_article_set(&a->writing_store,a->active,next)) {
        article_rows_free(visible,count); message(a,a->writing_store.error); return false;
    }
    ce_writing_article_get(&a->writing_store,a->active,&a->article_info); manager_replace_visible(a,visible,count);
    message(a,"文章属性已保存"); platform_persist(structure_persisted,a); return true;
}
static bool manager_save_info(App *a) {
    if(!writing_save_article(a,&a->article_info)) { manager_load_article(a); return false; }
    return true;
}
static CeGroupGoal writing_group_goal(App *a) {
    CeGroupGoal goal={0};
    ce_writing_dashboard_goal_get(&a->writing_store,a->article_info.folder,&goal);
    return goal;
}
static bool writing_save_group_goal(App *a,const CeGroupGoal *goal) {
    if(!a->active || !*a->article_info.folder || !manager_ready(a)) return false;
    if(!ce_writing_dashboard_goal_set(&a->writing_store,a->article_info.folder,goal)) {
        message(a,a->writing_store.error); return false;
    }
    message(a,"分组目标已保存");
    platform_persist(structure_persisted,a);
    return true;
}
static bool manager_select_archive(App *a,size_t index) {
    if(index>=a->manager_archives.count) return false;
    char *name=NULL,*data=NULL,*preview=NULL,error[256];
    if(!ce_writing_archive_read(&a->writing_store,a->manager_mode==2,a->manager_archives.entries[index].id,&name,&data)) { message(a,a->writing_store.error); return false; }
    CeDocument *doc=ce_document_new();
    bool ok=doc && ce_document_import(doc,data,CE_FORMAT_AUTO,error,sizeof error);
    if(ok) preview=a->manager_mode==1 && a->manager_diff?
        ce_document_diff(doc,a->doc,error,sizeof error):copy_string(ce_document_text(doc));
    ce_document_free(doc);
    if(!ok || !preview) { free(name); free(data); message(a,"这个版本无法预览，原文件和当前文章均保留"); return false; }
    manager_view_clear(a); a->manager_selected=(int)index;
    a->manager_archive_name=name; a->manager_archive_data=data; a->manager_preview_text=preview;
    return true;
}
static void manager_restore(App *a,const char *name) {
    if(a->manager_selected<0 || !a->manager_archive_data) { message(a,"请先选择并预览一个版本"); return; }
    if(!save_document(a)) return;
    if(a->manager_mode==2) {
        if(!ce_writing_trash_restore(&a->writing_store,&a->store,
            a->manager_archives.entries[a->manager_selected].id,name)) { message(a,a->writing_store.error); return; }
        ce_positions_forget(&a->positions,name);
        refresh_files(a); manager_close(a); open_note(a,name); platform_persist(structure_persisted,a);
        message(a,"文章已恢复，回收站副本继续保留"); return;
    }
    if(!manager_checkpoint(a,true)) return;
    CeDocument *candidate=ce_document_new();
    bool ok=candidate && ce_document_import(candidate,a->manager_archive_data,CE_FORMAT_AUTO,a->edit_error,sizeof a->edit_error);
    if(!edit_commit(a,candidate,ok,NULL,false)) { message(a,a->edit_error); return; }
    manager_close(a); sync_view(a); reset_session_baseline(a); mark_changed(a); reveal_cursor(a);
    message(a,"历史版本已恢复 · 可撤销 · 恢复前内容已留存");
}
static bool manager_parse_goal(App *a,const char *value,size_t *out) {
    char *end=NULL;
    unsigned long goal=strtoul(value,&end,10);
    if(!*value || *value=='-' || *end || goal>10000000) {
        message(a,"请输入 0 至 10000000 的整数；0 表示关闭目标"); return false;
    }
    *out=(size_t)goal;
    return true;
}
static bool manager_prompt_accept(App *a,const char *value) {
    Prompt mode=a->prompt_mode;
    if(mode<PROMPT_FOLDER || mode>PROMPT_RESTORE_NAME) return false;
    if(mode==PROMPT_RESTORE_NAME) {
        char *name=NULL;
        if(note_store_normalize_name(value,&name)!=NOTE_OK) { message(a,"请输入有效文件名；同名文章不会被覆盖"); return true; }
        manager_restore(a,name); note_store_free(name);
        if(!a->manager_open) close_prompt(a);
        return true;
    }
    if(goal_prompt(mode)) {
        char *end=NULL; unsigned long target=strtoul(value,&end,10);
        if(!*value || *value=='-' || !end || *end || target>10000000) {
            message(a,"请输入 0 至 10000000 的整数，0 表示关闭目标"); return true;
        }
        if(mode==PROMPT_GROUP_GOAL) {
            CeWritingGroupGoal goal={.target=(size_t)target,.words=target && a->prompt_goal_words};
            if(!ce_writing_group_goal_set(&a->writing_store,a->list_goal_folder,&goal)) {
                message(a,a->writing_store.error); return true;
            }
            a->list_goal=goal;
            platform_persist(structure_persisted,a);
        } else {
            a->article_info.goal=(size_t)target; a->article_info.goal_words=a->prompt_goal_words;
            a->article_info.goal_unit=a->prompt_goal_words?CE_GOAL_UNIT_WORDS:CE_GOAL_UNIT_CHARS;
            if(!manager_save_info(a)) return true;
        }
    } else if(mode==PROMPT_NEW_FOLDER) {
        if(!ce_writing_folder_add(&a->writing_store,value)) { message(a,a->writing_store.error); return true; }
        platform_persist(structure_persisted,a);
    } else if(mode==PROMPT_SAVE_FILTER) {
        CeSmartFilter next=a->sidebar_filter;
        if(!*value || strlen(value)>=sizeof next.name) { message(a,"请输入 127 字节以内的筛选名称"); return true; }
        SDL_strlcpy(next.name,value,sizeof next.name);
        if(!ce_writing_smart_filter_save(&a->writing_store,&next)) { message(a,a->writing_store.error); return true; }
        a->sidebar_filter=next;
        message(a,"智能筛选已保存"); platform_persist(structure_persisted,a);
    } else if(mode==PROMPT_TAG_FILTER || mode==PROMPT_FILTER_KEYWORD) {
        CeSmartFilter next=a->sidebar_filter; *next.name=0;
        if(mode==PROMPT_TAG_FILTER) {
            if(!manager_parse_tags(&next,value)) { message(a,"包含或排除的标签过长"); return true; }
        } else {
            if(strlen(value)>=sizeof next.keyword) { message(a,"关键词过长"); return true; }
            SDL_strlcpy(next.keyword,value,sizeof next.keyword);
        }
        if(!manager_apply_filter(a,&next)) return true;
    } else {
        CeArticleInfo next=a->article_info;
        if(mode==PROMPT_FOLDER || mode==PROMPT_TAGS) {
            char *target=mode==PROMPT_FOLDER?next.folder:next.tags;
            size_t size=mode==PROMPT_FOLDER?sizeof next.folder:sizeof next.tags;
            if(strlen(value)>=size) { message(a,"输入过长，请缩短后重试"); return true; }
            SDL_strlcpy(target,value,size);
        } else if(!manager_parse_goal(a,value,&next.goal)) return true;
        if(!writing_save_article(a,&next)) return true;
    }
    close_prompt(a); return true;
}
static void manager_prompt(App *a,Prompt mode,const char *value) {
    show_prompt(a,mode);
    if(a->prompt_mode!=mode) return;
    if(mode==PROMPT_GOAL) a->prompt_goal_words=a->article_info.goal_words;
    if(!EditBox_SetText(a->prompt,value)) { close_prompt(a); message(a,"内存不足，无法打开输入框"); return; }
    a->prompt->cursor=(int)strlen(value);
    if(mode==PROMPT_GOAL || mode==PROMPT_DEADLINE || mode==PROMPT_GROUP_GOAL ||
       mode==PROMPT_GROUP_DEADLINE || mode==PROMPT_SAVE_FILTER) EditBox_SelectAll(a->prompt);
    layout(a); platform_web_input_request_focus();
}
typedef struct {
    App *app;
    const char *absorbed,*second_json;
    char sibling[256];
    NoteList files;
    ArticleRow *visible; size_t visible_count;
    int32_t active_order;
    EditBox *edit;
} ManagerSheetChange;

static size_t manager_name_position(const NoteList *files,const char *name) {
    size_t low=0,high=files->count;
    while(low<high) {
        size_t mid=low+(high-low)/2;
        if(strcmp(files->names[mid],name)<0) low=mid+1; else high=mid;
    }
    return low;
}
static NoteResult manager_position_sibling(ManagerSheetChange *change,size_t child) {
    App *a=change->app;
    CeArticleInfo sibling={.pinned=a->article_info.pinned,.order=a->article_info.order,
                           .material=a->article_info.material,.status=a->article_info.status};
    SDL_strlcpy(sibling.folder,a->article_info.folder,sizeof sibling.folder);
    SDL_strlcpy(sibling.tags,a->article_info.tags,sizeof sibling.tags);
    size_t *sorted=NULL,count=0;
    if(!manager_collect_files(&a->writing_store,&change->files,NULL,change->sibling,&sibling,&sorted,&count))
        return NOTE_NO_MEMORY;
    const char **order=calloc(count,sizeof *order);
    change->visible=calloc(count,sizeof *change->visible);
    bool ok=order && change->visible;
    size_t used=0;
    for(size_t i=0;ok && i<count;i++) {
        size_t index=sorted[i];
        if(index==child) continue;
        const char *name=change->files.names[index];
        CeArticleInfo info;
        if(!ce_writing_article_get(&a->writing_store,name,&info)) { ok=false; break; }
        order[used++]=name;
        if(ce_writing_filter_matches(&a->sidebar_filter,name,&info)) {
            char *folder=*info.folder?copy_string(info.folder):NULL;
            if(*info.folder && !folder) { ok=false; break; }
            change->visible[change->visible_count++]=(ArticleRow){index,folder,info.status,info.pinned,info.material,0,(int32_t)used};
        }
        if(!strcmp(name,a->active)) {
            change->active_order=(int32_t)used;
            order[used++]=change->sibling;
            if(ce_writing_filter_matches(&a->sidebar_filter,change->sibling,&sibling))
                {
                    char *folder=*sibling.folder?copy_string(sibling.folder):NULL;
                    if(*sibling.folder && !folder) { ok=false; break; }
                    change->visible[change->visible_count++]=(ArticleRow){child,folder,sibling.status,sibling.pinned,sibling.material,0,(int32_t)used};
                }
        }
    }
    NoteResult r=NOTE_NO_MEMORY;
    if(ok && used==count && change->active_order)
        r=ce_writing_create_sibling(&a->writing_store,&a->store,change->sibling,change->second_json,&sibling,order,count);
    free(order); free(sorted); return r;
}
static bool manager_create_part(ManagerSheetChange *change,char *error,size_t size) {
    App *a=change->app;
    NoteList *files=&change->files;
    const size_t stem=(size_t)(strrchr(a->active,'.')-a->active);
    for(unsigned i=2;i<UINT_MAX;i++) {
        if(!files->names && note_store_list(&a->store,files)!=NOTE_OK) { SDL_strlcpy(error,a->store.error,size); return false; }
        char suffix[32]; SDL_snprintf(suffix,sizeof suffix,"-part%u.json",i);
        size_t n=SDL_min(stem,sizeof change->sibling-1-strlen(suffix));
        while(n && ((unsigned char)a->active[n]&0xc0)==0x80) --n;
        SDL_snprintf(change->sibling,sizeof change->sibling,"%.*s%s",(int)n,a->active,suffix);
        size_t pos=manager_name_position(files,change->sibling);
        if(pos<files->count && !strcmp(files->names[pos],change->sibling)) continue;
        char **names=realloc(files->names,(files->count+1)*sizeof *names);
        if(!names) return false;
        files->names=names;
        char *copy=copy_string(change->sibling);
        if(!copy) return false;
        int64_t *times=realloc(files->modified_ms,(files->count+1)*sizeof *times);
        if(!times) { free(copy); return false; }
        files->modified_ms=times;
        memmove(times+pos+1,times+pos,(files->count-pos)*sizeof *times);
        times[pos]=(int64_t)time(NULL)*1000;
        memmove(names+pos+1,names+pos,(files->count-pos)*sizeof *names);
        names[pos]=copy; ++files->count;
        NoteResult r=manager_position_sibling(change,pos);
        if(r==NOTE_OK) return true;
        if(r!=NOTE_EXISTS) {
            if(r!=NOTE_NO_MEMORY && *a->writing_store.error) SDL_strlcpy(error,a->writing_store.error,size);
            return false;
        }
        /* A concurrent creator won this name. Rebuild against the new list. */
        note_store_list_free(files); article_rows_free(change->visible,change->visible_count); change->visible=NULL;
        change->visible_count=0; change->active_order=0;
    }
    SDL_strlcpy(error,"找不到可用的拆篇文件名",size); return false;
}
static bool manager_store_sheet(void *context,CeDocument *prepared,char *error,size_t size) {
    ManagerSheetChange *change=context; App *a=change->app;
    /* The existing .md/.txt writer uses lossless legacy HTML. Verify it can
     * represent the entire new active sheet before changing the workspace. */
    if(SDL_strcasecmp(strrchr(a->active,'.'),".json")) {
        char *html=ce_document_export_html(prepared);
        if(!html) { SDL_strlcpy(error,ce_document_error(prepared),size); return false; }
        bool fits=strlen(html)<=CE_DOCUMENT_SLICE_MAX_BYTES;
        free(html);
        if(!fits) { SDL_strlcpy(error,"文章超过 16 MiB，无法保存版本",size); return false; }
    }
    SDL_strlcpy(error,"无法准备文章和侧栏列表",size);
    change->edit=EditBox_Create(a->window,a->renderer,a->engine,a->edit->font,&a->edit->rect);
    if(!change->edit || !EditBox_SetText(change->edit,ce_document_text(prepared))) return false;
    EditBox_SetLayout(change->edit,a->edit->layout,a->edit->layout_userdata);
    change->edit->cursor=(int)SDL_min((size_t)a->edit->cursor,ce_document_length(prepared));
    if(change->second_json) return manager_create_part(change,error,size);
    if(note_store_list(&a->store,&change->files)!=NOTE_OK) { SDL_strlcpy(error,a->store.error,size); return false; }
    size_t index=0;
    while(index<change->files.count && strcmp(change->files.names[index],change->absorbed)) ++index;
    if(index==change->files.count) { SDL_strlcpy(error,"下一篇文章已移动",size); return false; }
    free(change->files.names[index]); --change->files.count;
    memmove(change->files.names+index,change->files.names+index+1,(change->files.count-index)*sizeof(char *));
    if(change->files.modified_ms)
        memmove(change->files.modified_ms+index,change->files.modified_ms+index+1,
                (change->files.count-index)*sizeof *change->files.modified_ms);
    if(!article_rows(&change->files,&a->writing_store,a->folder_filter,a->tag_filter,a->status_filter,a->material_filter,a->sort_modified,&a->sidebar_filter,NULL,NULL,
                              &change->visible,&change->visible_count)) return false;
    if(!ce_writing_trash_note(&a->writing_store,&a->store,change->absorbed,(int64_t)time(NULL))) {
        SDL_strlcpy(error,a->writing_store.error,size); return false;
    }
    return true;
}
static void manager_change_sheet(App *a,ManagerAction action) {
    if(!a->active) { message(a,"请先打开文章"); return; }
    if(a->edit->composition_length || a->edit->composition_snapshot) { message(a,"请先完成输入法选词"); return; }
    ManagerSheetChange change={.app=a};
    if(action==MAN_SPLIT) {
        if(a->edit->cursor<=0 || (size_t)a->edit->cursor>=ce_document_length(a->doc)) {
            message(a,"请将光标放在文章内部"); return;
        }
    } else {
        size_t i=0;
        while(i<a->visible_count && strcmp(a->active,a->files.names[a->visible_files[i].file])) ++i;
        if(i==a->visible_count || i+1==a->visible_count) { message(a,"当前列表中没有可合并的下一篇"); return; }
        change.absorbed=a->files.names[a->visible_files[i+1].file];
    }
    if(!save_document(a)) {
        if(a->saving || platform_persist_pending()) {
            a->pending_sheet_action=action; a->pending_sheet_revision=a->citation_revision;
            a->pending_sheet_cursor=a->edit->cursor;
        }
        return;
    }
    if(!manager_checkpoint(a,true)) return;
    CeDocument *candidate=NULL,*other=NULL;
    CeCitationSession *second_session=NULL;
    bool ok;
    if(action==MAN_SPLIT) {
        ok=ce_manuscript_split(a->doc,(size_t)a->edit->cursor,&candidate,&other,a->edit_error,sizeof a->edit_error) &&
           ce_citation_session_build(other,&a->library.library,NULL,&second_session,a->edit_error,sizeof a->edit_error);
        if(ok) change.second_json=ce_citation_prepared_json(ce_citation_session_prepared(second_session));
    } else {
        other=ce_manuscript_read_sheet(&a->store,change.absorbed,a->edit_error,sizeof a->edit_error);
        CeManuscriptPart parts[]={{a->doc,a->active},{other,change.absorbed}};
        ok=other && ce_manuscript_merge(parts,2,false,&candidate,a->edit_error,sizeof a->edit_error);
    }
    ce_document_free(other);
    if(ok) {
        CeDocumentCommitHook hook={manager_store_sheet,&change};
        ok=edit_commit_with_storage(a,candidate,true,NULL,true,&hook);
    } else ce_document_free(candidate);
    ce_citation_session_free(second_session);
    if(!ok) {
        note_store_list_free(&change.files); article_rows_free(change.visible,change.visible_count); EditBox_Destroy(change.edit);
        message(a,a->edit_error); return;
    }
    char status[512];
    if(action==MAN_SPLIT) {
        if(a->sort_modified) article_sort_recent(&change.files,change.visible,change.visible_count);
        a->article_info.order=change.active_order;
        SDL_snprintf(status,sizeof status,"已拆篇并创建 %s · 可撤销",change.sibling);
    } else SDL_snprintf(status,sizeof status,"已合并 %s · 原篇已移入回收站 · 可撤销",change.absorbed);
    note_store_list_free(&a->files); a->files=change.files;
    manager_replace_visible(a,change.visible,change.visible_count);
    free(a->quick.query); a->quick.query=NULL;
    EditBox_Destroy(a->edit); a->edit=change.edit;
    a->stats_valid=a->full_stats_valid=false; a->typing_mask=0;
    platform_web_input_cancel(); manager_close(a); reset_session_baseline(a); mark_changed(a); reveal_cursor(a);
    message(a,status); platform_persist(structure_persisted,a);
}
static void manager_finish_pending_sheet(App *a) {
    if(!a->pending_sheet_action || a->saving || platform_persist_pending()) return;
    ManagerAction action=a->pending_sheet_action; a->pending_sheet_action=0;
    if(a->manager_open && !a->persistence_error && a->citation_revision==a->pending_sheet_revision &&
       a->edit->cursor==a->pending_sheet_cursor) manager_change_sheet(a,action);
}
static void manager_compile_export(App *a,PlatformExportKind kind) {
    if(a->export_job) { message(a,"正在导出，请先完成文件选择"); return; }
    if(!publish_input_ready(a)) { message(a,a->edit_error); return; }
    if(!manager_ready(a)) return;
    const char *folder=*a->folder_filter?a->folder_filter:*a->sidebar_filter.folder?a->sidebar_filter.folder:a->article_info.folder;
    if(!*folder && !a->active) { message(a,"请先选择文件夹或打开文章"); return; }
    CeCompiledManuscript group={0};
    CeManuscriptDivider divider=kind==PLATFORM_EXPORT_DOCX?CE_DIVIDER_PAGE:CE_DIVIDER_RULE;
    if(!ce_manuscript_compile_divided_group(&a->store,&a->writing_store,folder,*folder!=0,divider,a->active,a->doc,
                                           &group,a->edit_error,sizeof a->edit_error)) { message(a,a->edit_error); return; }
    const char *leaf=strrchr(folder,'/');
    const char *name=leaf?leaf+1:*folder?folder:"未分类";
    if(group.included_sheets) publish_export(a,group.doc,name,kind);
    else message(a,"分组中没有可导出的正文");
    ce_manuscript_compiled_free(&group);
}
static void manager_action(App *a,int action) {
    a->pending_sheet_action=0;
    if(action==MAN_SPLIT || action==MAN_MERGE_NEXT) { manager_change_sheet(a,(ManagerAction)action); return; }
    switch(action) {
    case MAN_COMPILE_MD: manager_compile_export(a,PLATFORM_EXPORT_MARKDOWN); return;
    case MAN_COMPILE_HTML: manager_compile_export(a,PLATFORM_EXPORT_HTML); return;
    case MAN_COMPILE_EPUB: manager_compile_export(a,PLATFORM_EXPORT_EPUB); return;
    case MAN_COMPILE_DOCX: manager_compile_export(a,PLATFORM_EXPORT_DOCX); return;
    }
    if(action==MAN_BACKUP) { recovery_backup(a); return; }
    if(action==MAN_RECOVER) { recovery_import(a); return; }
    if(action==MAN_DIFF) {
        a->manager_diff=!a->manager_diff;
        if(a->manager_selected>=0&&!manager_select_archive(a,(size_t)a->manager_selected))a->manager_diff=!a->manager_diff;
        return;
    }
    if(action==MAN_HISTORY) { manager_show(a,1); return; }
    if(action==MAN_TRASH) { manager_show(a,2); return; }
    if(action==MAN_SORT) { manager_toggle_sort(a); return; }
    if(action==MAN_SAVED_FILTERS) { manager_show(a,MANAGER_SAVED_FILTERS); return; }
    if(action==MAN_FOLDERS) { manager_show(a,3); return; }
    if(action==MAN_FILTERS) { manager_show(a,4); return; }
    if(action==MAN_SAVE_FILTER) { manager_prompt(a,PROMPT_SAVE_FILTER,a->sidebar_filter.name); return; }
    if(action==MAN_NEW_FOLDER) { manager_prompt(a,PROMPT_NEW_FOLDER,""); return; }
    if(action==MAN_TAG_FILTER) { char query[1024]; manager_tag_query(&a->sidebar_filter,query); manager_prompt(a,PROMPT_TAG_FILTER,query); return; }
    if(action==MAN_KEYWORD_FILTER) { manager_prompt(a,PROMPT_FILTER_KEYWORD,a->sidebar_filter.keyword); return; }
    if((action==MAN_STATUS_FILTER || action==MAN_MATERIAL_FILTER) &&
       (*a->folder_filter || *a->tag_filter || a->status_filter || a->material_filter)) {
        int *criterion=action==MAN_STATUS_FILTER?&a->status_filter:&a->material_filter;
        int before=*criterion;
        *criterion=(before+1)%(action==MAN_STATUS_FILTER?4:3);
        if(!manager_filter_files(a)) *criterion=before;
        return;
    }
    if(action==MAN_STATUS_FILTER || action==MAN_MATERIAL_FILTER) {
        CeSmartFilter next=a->sidebar_filter; *next.name=0;
        if(action==MAN_STATUS_FILTER) next.status=(next.status+1)%4;
        else next.material_mode=(next.material_mode+1)%3;
        manager_apply_filter(a,&next); return;
    }
    if(action==MAN_CLEAR_FILTER) { CeSmartFilter all={0}; manager_apply_filter(a,&all); return; }
    if(action==MAN_PARAGRAPH) { writing_cycle_focus(a); return; }
    if(action==MAN_RESTORE) {
        if(a->manager_selected<0) { message(a,"请选择左侧版本进行预览"); return; }
        if(a->manager_mode==2) manager_prompt(a,PROMPT_RESTORE_NAME,a->manager_archive_name);
        else manager_restore(a,NULL);
        return;
    }
    if(!a->active) { message(a,"请先打开文章设置属性"); return; }
    if(action==MAN_MOVE_UP || action==MAN_MOVE_DOWN) manager_move_article(a,action==MAN_MOVE_UP?-1:1);
    else if(action==MAN_FOLDER) manager_prompt(a,PROMPT_FOLDER,a->article_info.folder);
    else if(action==MAN_TAGS) manager_prompt(a,PROMPT_TAGS,a->article_info.tags);
    else if(action==MAN_GOAL) { char value[32]; SDL_snprintf(value,sizeof value,"%zu",a->article_info.goal); manager_prompt(a,PROMPT_GOAL,value); }
    else if(action==MAN_PIN) { a->article_info.pinned=!a->article_info.pinned; manager_save_info(a); }
    else if(action==MAN_STATUS) { a->article_info.status=(a->article_info.status+1)%3; manager_save_info(a); }
}
static size_t manager_row_count(const App *a) {
    if(a->manager_mode==3) return ce_writing_folder_count(&a->writing_store)+1;
    if(a->manager_mode==4) return a->manager_filter_count;
    return a->manager_archives.count;
}
static SDL_FRect manager_delete_box(const App *a,size_t index) {
    SDL_FRect rows=a->manager_rows;
    return (SDL_FRect){rows.x+rows.w-76,rows.y+index*64.0f-a->manager_scroll+8,68,44};
}
static void manager_layout(App *a) {
    if(a->manager_mode==MANAGER_SAVED_FILTERS) return;
    if(a->manager_mode==MANAGER_LIST_STATS) { list_panel_layout(a); return; }
    float width=SDL_min(900.0f,a->width-16.0f),height=SDL_max(80.0f,a->height-64.0f);
    a->manager_area=(SDL_FRect){(a->width-width)/2,8,width,height};
    float x=a->manager_area.x;
    a->manager_close=(SDL_FRect){x+width-80,18,68,36};
    for(size_t i=0;i<SDL_arraysize(a->manager_buttons);i++) a->manager_buttons[i]=(SDL_FRect){0};
    if(!a->manager_mode) {
        float cell=(width-36)/2;
        a->manager_scroll=SDL_clamp(a->manager_scroll,0,SDL_max(0,((MAN_HOME_COUNT+1)/2)*60-height+86));
        static const ManagerAction order[]={
            MAN_FOLDER,MAN_TAGS,MAN_PIN,MAN_STATUS,MAN_GOAL,MAN_PARAGRAPH,MAN_HISTORY,MAN_TRASH,
            MAN_NEW_FOLDER,MAN_FOLDERS,MAN_TAG_FILTER,MAN_STATUS_FILTER,MAN_CLEAR_FILTER,MAN_BACKUP,
            MAN_RECOVER,MAN_MATERIAL_FILTER,MAN_SAVED_FILTERS,MAN_SORT,MAN_MOVE_UP,MAN_MOVE_DOWN,
            MAN_KEYWORD_FILTER,MAN_SAVE_FILTER,MAN_FILTERS,MAN_SPLIT,MAN_MERGE_NEXT,
            MAN_COMPILE_MD,MAN_COMPILE_HTML,MAN_COMPILE_EPUB,MAN_COMPILE_DOCX
        };
        _Static_assert(SDL_arraysize(order)==MAN_HOME_COUNT,"Missing article control");
        for(size_t i=0;i<MAN_HOME_COUNT;i++)
            a->manager_buttons[order[i]]=(SDL_FRect){x+12+(i%2)*(cell+12),84+(i/2)*60-a->manager_scroll,cell,52};
    } else {
        a->manager_rows=(SDL_FRect){x+12,70,width-24,height-76};
        a->manager_preview=(SDL_FRect){0};
        if(a->manager_mode<=2) {
            float restore_width=width<360?100.0f:116.0f;
            a->manager_buttons[MAN_RESTORE]=(SDL_FRect){x+12,18,restore_width,36};
            if(a->manager_mode==1) a->manager_buttons[MAN_DIFF]=(SDL_FRect){x+20+restore_width,18,width<360?84.0f:100.0f,36};
            if(width<600) {
                a->manager_rows.h=160;
                a->manager_preview=(SDL_FRect){x+12,246,width-24,SDL_max(20,height-252)};
            } else {
                a->manager_rows.w=270;
                a->manager_preview=(SDL_FRect){x+300,70,width-312,height-76};
            }
        }
        size_t rows=manager_row_count(a);
        a->manager_scroll=SDL_clamp(a->manager_scroll,0,SDL_max(0,rows*64.0f-a->manager_rows.h));
    }
}
static const char *manager_button_label(const App *a,ManagerAction action,char buf[1200]) {
    const CeArticleInfo *info=&a->article_info;
    const CeSmartFilter *f=&a->sidebar_filter;
    switch(action) {
    case MAN_FOLDER: SDL_snprintf(buf,1200,"文件夹：%s",*info->folder?info->folder:"未分类"); break;
    case MAN_TAGS: SDL_snprintf(buf,1200,"标签：%s",*info->tags?info->tags:"未设置"); break;
    case MAN_PIN: return info->pinned?"取消置顶文章":"置顶文章";
    case MAN_STATUS: SDL_snprintf(buf,1200,"状态：%s",manager_states[info->status+1]); break;
    case MAN_GOAL: SDL_snprintf(buf,1200,"目标：%zu %s",info->goal,goal_unit_label(info->goal_unit)); break;
    case MAN_SORT: return a->sort_modified?"排序 · 最近修改":"排序 · 文章顺序";
    case MAN_SAVED_FILTERS: return "常用筛选";
    case MAN_PARAGRAPH: return writing_focus_label(a->prefs.focus_scope);
    case MAN_HISTORY: return "历史版本";
    case MAN_TRASH: return "回收站";
    case MAN_NEW_FOLDER: return "新建文件夹";
    case MAN_FOLDERS: return "按文件夹筛选";
    case MAN_TAG_FILTER: {
        char tags[1024]; manager_tag_query(f,tags);
        SDL_snprintf(buf,1200,"标签筛选：%s",*tags?tags:"全部"); break;
    }
    case MAN_STATUS_FILTER: SDL_snprintf(buf,1200,"状态筛选：%s",manager_states[a->status_filter?(unsigned)a->status_filter:f->status]); break;
    case MAN_CLEAR_FILTER: return "清除文章筛选";
    case MAN_BACKUP: return "备份整个资料库";
    case MAN_RECOVER: return "恢复资料库副本";
    case MAN_MOVE_UP: return "上移文章";
    case MAN_MOVE_DOWN: return "下移文章";
    case MAN_MATERIAL_FILTER: SDL_snprintf(buf,1200,"类型筛选：%s",manager_materials[a->material_filter?(unsigned)a->material_filter:f->material_mode]); break;
    case MAN_KEYWORD_FILTER: SDL_snprintf(buf,1200,"关键词：%s",*f->keyword?f->keyword:"全部"); break;
    case MAN_SAVE_FILTER: return "保存为智能筛选";
    case MAN_FILTERS: return "智能筛选";
    case MAN_SPLIT: return "光标处拆篇";
    case MAN_MERGE_NEXT: return "合并下一篇";
    case MAN_COMPILE_MD: return "整组导出 MD";
    case MAN_COMPILE_HTML: return "整组导出 HTML";
    case MAN_COMPILE_EPUB: return "整组导出 EPUB";
    case MAN_COMPILE_DOCX: return "整组导出 DOCX";
    default: return "";
    }
    return buf;
}
static void manager_draw(App *a) {
    if(!a->manager_open) return;
    if(a->manager_mode==MANAGER_SAVED_FILTERS) { saved_filters_draw(a); return; }
    if(a->manager_mode==MANAGER_LIST_STATS) { list_panel_draw(a); return; }
    manager_layout(a);
    SDL_Color text=ink(a),surface=a->dark?(SDL_Color){44,51,58,255}:(SDL_Color){237,242,238,255};
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_BLEND);
    fill(a,(SDL_FRect){0,0,(float)a->width,(float)a->height},(SDL_Color){0,0,0,100}); SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_NONE);
    fill(a,a->manager_area,paper(a)); fill(a,a->manager_close,surface); label(a,"关闭",a->manager_close.x+16,25,text);
    const char *titles[]={"文章管理","历史版本 · 选择后预览","回收站 · 恢复为新文件","文件夹 · 点击筛选文章","智能筛选 · 点击应用"};
    float title_x=a->manager_mode==1?a->manager_buttons[MAN_DIFF].x+a->manager_buttons[MAN_DIFF].w+8:
        a->manager_mode==2?a->manager_buttons[MAN_RESTORE].x+a->manager_buttons[MAN_RESTORE].w+8:a->manager_area.x+12;
    clipped_label(a,titles[a->manager_mode],(SDL_FRect){title_x,25,a->manager_close.x-title_x-8,28},text);
    if(!a->manager_mode) {
        SDL_Rect clip={(int)a->manager_area.x+8,76,(int)a->manager_area.w-16,(int)a->manager_area.h-72}; SDL_SetRenderClipRect(a->renderer,&clip);
        for(int i=0;i<MAN_HOME_COUNT;i++) {
            char buf[1200]; SDL_FRect box=a->manager_buttons[i]; fill(a,box,surface);
            clipped_label(a,manager_button_label(a,(ManagerAction)i,buf),(SDL_FRect){box.x+8,box.y+12,box.w-16,30},text);
        }
        SDL_SetRenderClipRect(a->renderer,NULL);
    } else {
        if(a->manager_buttons[MAN_RESTORE].w) { fill(a,a->manager_buttons[MAN_RESTORE],surface); label(a,"恢复此版本",a->manager_buttons[MAN_RESTORE].x+9,25,text); }
        if(a->manager_buttons[MAN_DIFF].w) {fill(a,a->manager_buttons[MAN_DIFF],surface);label(a,a->manager_diff?"查看原文":"对比当前",a->manager_buttons[MAN_DIFF].x+8,25,text);}
        SDL_FRect rows=a->manager_rows;
        SDL_Rect clip={(int)rows.x,(int)rows.y,(int)rows.w,(int)rows.h}; SDL_SetRenderClipRect(a->renderer,&clip);
        size_t count=manager_row_count(a);
        if(!count) label(a,a->manager_mode==4?"暂无智能筛选":"暂无历史记录",rows.x+8,rows.y+16,text);
        for(size_t i=(size_t)(a->manager_scroll/64);i<count;i++) {
            float y=rows.y+i*64.0f-a->manager_scroll; if(y>rows.y+rows.h) break;
            fill(a,(SDL_FRect){rows.x,y,rows.w,60},(int)i==a->manager_selected?(SDL_Color){163,193,176,255}:surface);
            if(a->manager_mode==3) {
                const char *path=i?ce_writing_folder_at(&a->writing_store,i-1):"全部文件夹";
                const char *leaf=path; float indent=0;
                for(const char *p=path;*p;p++) if(*p=='/') { leaf=p+1; indent+=14; }
                float x=rows.x+8+indent,width=rows.w-16-indent;
                clipped_label(a,leaf,(SDL_FRect){x,y+(indent?3:14),width,30},text);
                if(indent) clipped_label(a,path,(SDL_FRect){x,y+31,width,26},text);
            } else if(a->manager_mode==4) {
                const CeSmartFilter *f=&a->manager_filters[i];
                char summary[1536]; manager_filter_summary(f,summary);
                SDL_FRect del=manager_delete_box(a,i);
                clipped_label(a,f->name,(SDL_FRect){rows.x+8,y+3,rows.w-92,28},text);
                clipped_label(a,*summary?summary:"全部文章",(SDL_FRect){rows.x+8,y+31,rows.w-92,26},text);
                fill(a,del,paper(a)); label(a,"删除",del.x+12,del.y+8,text);
            } else {
                CeArchiveEntry *entry=&a->manager_archives.entries[i]; char stamp[64];
                time_t seconds=(time_t)entry->timestamp;
#ifdef _MSC_VER
                struct tm local_time;
                struct tm *local=localtime_s(&local_time,&seconds)==0?&local_time:NULL;
#else
                struct tm *local=localtime(&seconds);
#endif
                if(!local || !strftime(stamp,sizeof stamp,"%Y-%m-%d %H:%M:%S",local))
                    SDL_strlcpy(stamp,"历史版本",sizeof stamp);
                clipped_label(a,stamp,(SDL_FRect){rows.x+8,y+3,rows.w-16,26},text);
                clipped_label(a,entry->name,(SDL_FRect){rows.x+8,y+30,rows.w-16,26},text);
            }
        }
        SDL_SetRenderClipRect(a->renderer,NULL);
        if(a->manager_mode<=2) {
            SDL_FRect box=a->manager_preview; fill(a,box,surface);
            TTF_Text *preview=TTF_CreateText(a->engine,a->ui_font,a->manager_preview_text?a->manager_preview_text:"选择一个版本预览。\n恢复前会保留当前文章，回收站副本不会自动删除。",0);
            if(preview) {
                TTF_SetTextWrapWidth(preview,(int)SDL_max(1,box.w-20)); TTF_SetTextColor(preview,text.r,text.g,text.b,255);
                int w,h; TTF_GetTextSize(preview,&w,&h); a->manager_preview_height=(float)h;
                a->manager_preview_scroll=SDL_clamp(a->manager_preview_scroll,0,SDL_max(0,h-box.h+20));
                SDL_Rect area={(int)box.x,(int)box.y,(int)box.w,(int)box.h}; SDL_SetRenderClipRect(a->renderer,&area);
                ce_draw_text(a->renderer,preview,box.x+10,box.y+10-a->manager_preview_scroll); TTF_DestroyText(preview); SDL_SetRenderClipRect(a->renderer,NULL);
            }
        }
    }
}
static void manager_choose_row(App *a,size_t index,float x,float y) {
    if(index>=manager_row_count(a)) return;
    CeSmartFilter next;
    if(a->manager_mode==3) {
        next=a->sidebar_filter; *next.name=0;
        SDL_strlcpy(next.folder,index?ce_writing_folder_at(&a->writing_store,index-1):"",sizeof next.folder);
    } else if(a->manager_mode==4) {
        next=a->manager_filters[index];
        if(contains(manager_delete_box(a,index),x,y)) {
            if(!ce_writing_filter_delete(&a->writing_store,next.name)) { message(a,a->writing_store.error); return; }
            if(!strcmp(a->sidebar_filter.name,next.name)) *a->sidebar_filter.name=0;
            --a->manager_filter_count;
            memmove(a->manager_filters+index,a->manager_filters+index+1,(a->manager_filter_count-index)*sizeof next);
            message(a,"智能筛选已删除"); platform_persist(structure_persisted,a); return;
        }
    } else {
        manager_select_archive(a,index); return;
    }
    if(manager_apply_filter(a,&next)) {
        a->outline=false; a->sidebar=true; a->sidebar_manual=true; manager_close(a);
    }
}
static bool manager_event(App *a,SDL_Event *event) {
    if(!a->manager_open) return false;
    if(a->manager_mode==MANAGER_SAVED_FILTERS) { saved_filters_event(a,event); return true; }
    if(a->manager_mode==MANAGER_LIST_STATS) { list_panel_event(a,event); return true; }
    manager_layout(a);
    if(event->type==SDL_EVENT_WINDOW_FOCUS_LOST) a->manager_pointer=false;
    if(event->type==SDL_EVENT_KEY_DOWN && event->key.key==SDLK_ESCAPE) manager_close(a);
    else if(!a->manager_mode && event->type==SDL_EVENT_KEY_DOWN && (event->key.key==SDLK_M || event->key.key==SDLK_S) &&
            !(event->key.mod&(SDL_KMOD_ALT|SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_SHIFT))) {
        if(!event->key.repeat) manager_action(a,event->key.key==SDLK_S?MAN_SORT:MAN_MATERIAL_FILTER);
    } else if(event->type==SDL_EVENT_MOUSE_WHEEL) {
        if(a->manager_mode && contains(a->manager_preview,event->wheel.mouse_x,event->wheel.mouse_y)) a->manager_preview_scroll-=event->wheel.y*40;
        else a->manager_scroll-=event->wheel.y*40;
        manager_layout(a);
    } else if(event->type==SDL_EVENT_MOUSE_MOTION && a->manager_pointer) {
        float y=event->motion.y;
        if(SDL_fabsf(y-a->manager_pointer_y)>8 || SDL_fabsf(event->motion.x-a->manager_pointer_x)>8) a->manager_moved=true;
        if(a->manager_moved) {
            if(a->manager_preview_drag) a->manager_preview_scroll=SDL_clamp(a->manager_preview_scroll+a->manager_pointer_last_y-y,0,SDL_max(0,a->manager_preview_height-a->manager_preview.h+20));
            else a->manager_scroll+=a->manager_pointer_last_y-y;
            manager_layout(a);
        }
        a->manager_pointer_last_y=y;
    } else if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.button==SDL_BUTTON_LEFT) {
        a->manager_pointer=true; a->manager_moved=false;
        a->manager_pointer_x=event->button.x; a->manager_pointer_y=a->manager_pointer_last_y=event->button.y;
        a->manager_preview_drag=a->manager_mode && contains(a->manager_preview,event->button.x,event->button.y);
    } else if(event->type==SDL_EVENT_MOUSE_BUTTON_UP && a->manager_pointer) {
        a->manager_pointer=false;
        if(a->manager_moved) return true;
        float x=event->button.x,y=event->button.y;
        if(contains(a->manager_close,x,y)) manager_close(a);
        else if(!a->manager_mode && y>=76 && y<a->manager_area.y+a->manager_area.h) {
            for(int i=0;i<MAN_HOME_COUNT;i++) if(contains(a->manager_buttons[i],x,y)) { manager_action(a,i); break; }
        } else if(contains(a->manager_buttons[MAN_RESTORE],x,y)) manager_action(a,MAN_RESTORE);
        else if(contains(a->manager_buttons[MAN_DIFF],x,y)) manager_action(a,MAN_DIFF);
        else if(a->manager_mode && contains(a->manager_rows,x,y)) {
            size_t index=(size_t)((y-a->manager_rows.y+a->manager_scroll)/64);
            manager_choose_row(a,index,x,y);
        }
    }
    return true;
}
