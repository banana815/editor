static void list_stats_cancel(App *a) {
    ce_list_stats_cancel(&a->list_scan);
    a->list_scanning=false;
    a->list_error[0]=0;
    a->list_goal_available=false;
    a->list_goal=(CeWritingGroupGoal){0};
    a->list_goal_folder[0]=a->list_goal_error[0]=0;
}

static bool list_stats_running(const App *a) {
    return a->list_scanning;
}

static void list_stats_start(App *a) {
    list_stats_cancel(a);
    a->redraw=true;
    if(!manager_ready(a) || !refresh_files(a)) {
        SDL_strlcpy(a->list_error,*a->status?a->status:"无法读取文章列表",sizeof a->list_error);
        return;
    }
    const CeSmartFilter *smart=&a->sidebar_filter;
    a->list_goal_available=!*a->tag_filter && !a->status_filter && a->material_filter!=2 &&
        !*smart->keyword && !*smart->include_tags && !*smart->exclude_tags && !smart->status &&
        smart->material_mode!=CE_MATERIAL_ONLY;
    if(a->list_goal_available) {
        SDL_strlcpy(a->list_goal_folder,*smart->folder?smart->folder:a->folder_filter,sizeof a->list_goal_folder);
        if(!ce_writing_group_goal_get(&a->writing_store,a->list_goal_folder,&a->list_goal))
            SDL_strlcpy(a->list_goal_error,"此范围的目标无法读取，原数据已保留",sizeof a->list_goal_error);
    }
    CeStatsArticle *articles=calloc(a->visible_count,sizeof *articles);
    if(a->visible_count && !articles) {
        SDL_strlcpy(a->list_error,"内存不足，无法统计当前列表",sizeof a->list_error);
        return;
    }
    const char *active=NULL;
    for(size_t i=0;i<a->visible_count;i++) {
        const ArticleRow *row=&a->visible_files[i];
        const char *name=a->files.names[row->file];
        articles[i]=(CeStatsArticle){name,row->material};
        if(a->active && !strcmp(name,a->active)) active=name;
    }
    CeWritingStats current={0};
    if(active) current=ce_writing_stats(ce_document_text(a->doc),ce_document_length(a->doc));
    if(ce_list_stats_start(&a->list_scan,articles,a->visible_count,active,active?&current:NULL,
                           a->list_error,sizeof a->list_error))
        a->list_scanning=a->visible_count!=0;
    free(articles);
}

static CeListStatsView list_stats_view(const App *a,bool include_material) {
    CeListStatsView v={.checked=a->list_scan.processed,.total=a->list_scan.count,.error=a->list_error};
    const CeListStatsReport *report=ce_list_stats_result(&a->list_scan);
    const CeStatsTotals *t=ce_list_stats_totals(report,include_material);
    v.goal_available=a->list_goal_available;
    v.goal_error=a->list_goal_error;
    v.goal_target=a->list_goal.target;
    v.goal_words=a->list_goal.words;
    if(report && v.goal_available) {
        v.goal_progress=v.goal_words?report->manuscripts.words:report->manuscripts.characters;
        v.goal_skipped=report->manuscripts.skipped;
    }
    if(t) {
        v.included=t->articles; v.skipped=t->skipped;
        v.characters=t->characters; v.words=t->words; v.paragraphs=t->paragraphs;
        v.reading_minutes=t->reading_minutes; v.skipped_name=t->first_skipped;
        switch(t->first_skip_reason) {
            case CE_STATS_UNREADABLE: v.skipped_reason="无法读取"; break;
            case CE_STATS_BINARY: v.skipped_reason="含二进制内容"; break;
            case CE_STATS_INVALID: v.skipped_reason="文稿格式无效"; break;
            default: break;
        }
    }
    return v;
}

static void list_stats_edit_goal(App *a) {
    if(!a->list_goal_available || a->list_scanning || *a->list_error || *a->list_goal_error ||
       !a->manager_open || a->manager_mode!=MANAGER_LIST_STATS) return;
    show_prompt(a,PROMPT_GROUP_GOAL);
    if(a->prompt_mode!=PROMPT_GROUP_GOAL) return;
    char value[32];
    SDL_snprintf(value,sizeof value,"%zu",a->list_goal.target);
    EditBox_SetText(a->prompt,value);
    a->prompt->highlight1=0;
    a->prompt->highlight2=a->prompt->cursor=(int)strlen(value);
    a->prompt_goal_words=a->list_goal.words;
    layout(a); platform_web_input_request_focus();
}

static void list_stats_tick(App *a) {
    if(!a->list_scanning) return;
    if(!a->manager_open || a->manager_mode!=MANAGER_LIST_STATS) { list_stats_cancel(a); return; }
    Uint64 start=SDL_GetTicks();
    for(unsigned batch=0;batch<8;batch++) {
        CeStatsStep step=ce_list_stats_step(&a->list_scan,&a->store,a->list_error,sizeof a->list_error);
        if(step!=CE_STATS_MORE) { a->list_scanning=false; break; }
        if(SDL_GetTicks()-start>=4) break;
    }
    a->redraw=true;
}
