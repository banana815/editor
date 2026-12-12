static void stats_scope_part(char *scope,size_t size,const char *label,const char *value) {
    if(!value || !*value) return;
    if(*scope) SDL_strlcat(scope," · ",size);
    SDL_strlcat(scope,label,size); SDL_strlcat(scope,value,size);
}
/* A stored filter names the current four criteria. Applying it reuses the
 * normal article list so edits, new notes and restored notes stay live. */
static CeWritingFilter saved_filters_current(const App *a) {
    CeWritingFilter f={.smart=a->sidebar_filter,.status=(unsigned)a->status_filter,.material=(unsigned)a->material_filter};
    SDL_strlcpy(f.folder,a->folder_filter,sizeof f.folder);
    SDL_strlcpy(f.tag,a->tag_filter,sizeof f.tag);
    /* Keep simple combinations readable by existing saved-filter clients. */
    if(!*f.folder && !*f.tag && !f.material && !f.status && !*f.smart.keyword &&
       !*f.smart.exclude_tags && !strchr(f.smart.include_tags,',')) {
        SDL_strlcpy(f.folder,f.smart.folder,sizeof f.folder);
        SDL_strlcpy(f.tag,f.smart.include_tags,sizeof f.tag);
        f.status=f.smart.status;
        f.material=f.smart.material_mode;
        f.smart=(CeSmartFilter){0};
    }
    return f;
}

static void saved_filters_set_current(App *a,const CeWritingFilter *f) {
    a->sidebar_filter=f->smart; *a->sidebar_filter.name=0;
    SDL_strlcpy(a->folder_filter,f->folder,sizeof a->folder_filter);
    SDL_strlcpy(a->tag_filter,f->tag,sizeof a->tag_filter);
    a->status_filter=(int)f->status; a->material_filter=(int)f->material;
}

static void saved_filters_summary(const CeWritingFilter *f,char *scope,size_t capacity) {
    static const char *const states[]={"","草稿","待修改","已发布"};
    *scope=0;
    stats_scope_part(scope,capacity,"文件夹：",f->folder);
    stats_scope_part(scope,capacity,"标签：",f->tag);
    if(f->status<SDL_arraysize(states)) stats_scope_part(scope,capacity,"状态：",states[f->status]);
    stats_scope_part(scope,capacity,"类型：",f->material==1?"正文":f->material==2?"素材":"");
    char smart[1536]; manager_filter_summary(&f->smart,smart);
    stats_scope_part(scope,capacity,"",smart);
    if(!*scope) SDL_strlcpy(scope,"全部文章",capacity);
}

static bool saved_filters_prepare(App *a) {
    SavedFiltersPanel *p=&a->saved_filters;
    CeWritingFilterList list={0};
    if(!ce_writing_filters_list(&a->writing_store,&list)) {
        message(a,a->writing_store.error); return false;
    }
    p->list=list; p->selected=list.count?0:SIZE_MAX;
    p->return_manager=a->manager_open && a->manager_mode==0;
    p->previous_scroll=a->manager_scroll;
    CeWritingFilter current=saved_filters_current(a);
    for(size_t i=0;i<list.count;i++) {
        const CeWritingFilter *f=&list.entries[i].filter;
        if(f->status==current.status && f->material==current.material &&
           f->smart.status==current.smart.status && f->smart.material_mode==current.smart.material_mode &&
           !strcmp(f->smart.folder,current.smart.folder) && !strcmp(f->smart.keyword,current.smart.keyword) &&
           !strcmp(f->smart.include_tags,current.smart.include_tags) && !strcmp(f->smart.exclude_tags,current.smart.exclude_tags) &&
           !strcmp(f->folder,current.folder) && !strcmp(f->tag,current.tag)) { p->selected=i; break; }
    }
    return true;
}

static void saved_filters_close(App *a,bool applied) {
    bool back=a->saved_filters.return_manager && !applied;
    float previous=a->saved_filters.previous_scroll;
    manager_close(a);
    if(back) {
        manager_show(a,0); a->manager_scroll=previous;
    } else if(applied && !a->focus) {
        a->outline=false; a->sidebar=true; a->sidebar_manual=true;
    }
    layout(a); platform_web_input_request_focus(); a->redraw=true;
}

static void saved_filters_apply(App *a) {
    SavedFiltersPanel *p=&a->saved_filters;
    if(p->selected>=p->list.count) return;
    CeWritingFilter before=saved_filters_current(a);
    CeSmartFilter previous=a->sidebar_filter;
    SDL_strlcpy(before.folder,a->folder_filter,sizeof before.folder);
    SDL_strlcpy(before.tag,a->tag_filter,sizeof before.tag);
    before.status=(unsigned)a->status_filter; before.material=(unsigned)a->material_filter;
    saved_filters_set_current(a,&p->list.entries[p->selected].filter);
    if(!manager_filter_files(a)) { saved_filters_set_current(a,&before); a->sidebar_filter=previous; return; }
    saved_filters_close(a,true);
    char result[96]; SDL_snprintf(result,sizeof result,"已应用筛选 · %zu 篇",a->visible_count);
    passive_message(a,result);
}

static void saved_filters_add(App *a) {
    show_prompt(a,PROMPT_SAVED_FILTER_NAME);
    if(a->prompt_mode==PROMPT_SAVED_FILTER_NAME) { layout(a); platform_web_input_request_focus(); }
}

static void saved_filters_submit(App *a,const char *value) {
    SavedFiltersPanel *p=&a->saved_filters;
    if(!a->manager_open || a->manager_mode!=MANAGER_SAVED_FILTERS) { close_prompt(a); return; }
    /* Reserve display storage before the durable create so even a failed
     * allocation leaves the existing catalog and visible list in agreement. */
    if(!*value || strlen(value)>CE_SAVED_FILTER_NAME_BYTES) {
        message(a,"请输入筛选名称，最多 96 个 UTF-8 字节"); return;
    }
    char *name=copy_string(value);
    if(!name) { message(a,"内存不足，无法保存筛选"); return; }
    CeSavedFilter *entries=realloc(p->list.entries,(p->list.count+1)*sizeof *entries);
    if(!entries) { free(name); message(a,"内存不足，无法保存筛选"); return; }
    p->list.entries=entries;
    CeWritingFilter current=saved_filters_current(a);
    if(!ce_writing_filter_save(&a->writing_store,name,&current,false)) {
        free(name); message(a,a->writing_store.error); return;
    }
    size_t at=0;
    while(at<p->list.count && strcmp(entries[at].name,name)<0) at++;
    memmove(entries+at+1,entries+at,(p->list.count-at)*sizeof *entries);
    entries[at]=(CeSavedFilter){.name=name,.filter=current}; p->list.count++; p->selected=at;
    p->focus=FILTER_LIST; p->detail_scroll=0;
    platform_persist(structure_persisted,a);
    close_prompt(a); passive_message(a,"已保存当前筛选"); a->redraw=true;
}

static void saved_filters_update(App *a) {
    SavedFiltersPanel *p=&a->saved_filters;
    if(p->selected>=p->list.count) return;
    CeSavedFilter *entry=p->list.entries+p->selected;
    CeWritingFilter current=saved_filters_current(a);
    if(!ce_writing_filter_save(&a->writing_store,entry->name,&current,true)) {
        message(a,a->writing_store.error); return;
    }
    entry->filter=current; platform_persist(structure_persisted,a);
    passive_message(a,"已更新常用筛选"); a->redraw=true;
}

static void saved_filters_delete(App *a) {
    SavedFiltersPanel *p=&a->saved_filters;
    if(p->selected>=p->list.count) return;
    size_t at=p->selected;
    CeSavedFilter *entry=p->list.entries+at;
    if(!ce_writing_filter_remove(&a->writing_store,entry->name)) { message(a,a->writing_store.error); return; }
    free(entry->name); p->list.count--;
    memmove(entry,entry+1,(p->list.count-at)*sizeof *entry);
    p->selected=p->list.count?SDL_min(at,p->list.count-1):SIZE_MAX;
    platform_persist(structure_persisted,a);
    passive_message(a,"已删除常用筛选"); a->redraw=true;
}
