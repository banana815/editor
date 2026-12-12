/* A reference owns its imported document, citation session and display. Its
 * only connection to the editor is the choice of sheet, theme and type size. */
static void split_ref_dispose(SplitReference *r) {
    ce_rich_layout_destroy(r->rich);
    if(r->plain) TTF_DestroyText(r->plain);
    writing_fonts_release(r->plain_fonts);
    ce_citation_session_free(r->citations); ce_document_free(r->doc); free(r->name);
    *r=(SplitReference){0};
}
static void split_ref_reset(App *a) {
    if(a->split_ref.dragging) SDL_CaptureMouse(false);
    split_ref_dispose(&a->split_ref);
}
static void split_ref_geometry(App *a,SplitReference *r,float top) {
    float sidebar=a->sidebar?SDL_min(a->sidebar_width,a->width*.72f):0;
    float width=a->width>=860?SDL_clamp((a->width-sidebar)*.5f,304.0f,a->prefs.column_width+32.0f):(float)a->width;
    r->area=(SDL_FRect){a->width-width,top,width,SDL_max(1.0f,a->height-top-58)};
    float slot=SDL_min(112.0f,(width-24)/3);
    for(size_t i=0;i<3;i++) r->buttons[i]=(SDL_FRect){r->area.x+8+i*(slot+4),top+40,slot,34};
    float column=SDL_max(1.0f,SDL_min(width-32,(float)a->prefs.column_width));
    r->body=(SDL_FRect){r->area.x+(width-column)/2,top+86,column,SDL_max(1.0f,r->area.h-98)};
}
static float split_ref_layout(App *a,float top) {
    SplitReference *r=&a->split_ref;
    if(!r->name) return 0;
    if(!a->manager_open && !a->search_open && !a->library_open && a->prompt_mode==PROMPT_NONE)
        EditBox_SetFocus(a->edit,a->focus || a->width>=860);
    if(a->focus) { r->area=(SDL_FRect){0}; return 0; }
    split_ref_geometry(a,r,top);
    return a->width>=860?r->area.w:0;
}
static bool split_ref_at_window(App *a,float x,float y) {
    if(!a->split_ref.area.w) return false;
    float rx,ry;
    return SDL_RenderCoordinatesFromWindow(a->renderer,x,y,&rx,&ry) && contains(a->split_ref.area,rx,ry);
}

/* Plain bibliography rows come from the reference's own generated cache.
 * Unknown or stale managed entries must never contribute imported HTML. */
static bool split_ref_atom_text(void *context,const cJSON *atom,char **out,char *error,size_t size) {
    const CeCitationCache *cache=NULL;
    if(strcmp(json_string(atom,"type"),"zoteroEndnoteSection") || ce_bibliography_archive_eligible(atom)) {
        if(!clipboard_atom_text(context,atom,out,error,size)) return false;
        const char *note=json_string(cJSON_GetObjectItemCaseSensitive(atom,"attrs"),"note");
        if(*out && *note && !strcmp(json_string(atom,"type"),"zoteroCitationBlock")) {
            size_t length=strlen(*out);
            return publish_append(out,&length,"\n") && publish_append(out,&length,note);
        }
        return true;
    }
    bool valid=citation_resolve(context,atom,&cache,error,size)==CE_RICH_CITATION_VALID;
    char *text=NULL; size_t length=0;
    bool ok=publish_append(&text,&length,valid?"[参考文献]":"[参考文献未生成]");
    for(size_t i=0;valid && ok && i<ce_citation_cache_entry_count(cache);i++) {
        const CeCitationCacheEntry *entry=ce_citation_cache_entry(cache,i);
        if(!entry->visible) continue;
        for(size_t j=0;ok && j<entry->row_count;j++) {
            const CeCitationCacheRow *row=&entry->rows[j];
            CeCslOutputString left={0},body={0};
            ok=publish_append(&text,&length,"\n") &&
                (!row->left || (ce_csl_output_plain(row->left,&left,error,size) &&
                    publish_append(&text,&length,left.data) && publish_append(&text,&length,"\t"))) &&
                ce_csl_output_plain(row->body,&body,error,size) && publish_append(&text,&length,body.data);
            ce_csl_output_string_free(&left); ce_csl_output_string_free(&body);
        }
    }
    if(!ok) { free(text); return false; }
    *out=text; return true;
}
static char *split_ref_plain(SplitReference *r,char *error,size_t size) {
    const char *text=ce_document_text(r->doc);
    if(!strstr(text,"\xEF\xBF\xBC")) return copy_string(text);
    CeDocumentSlice *slice=NULL; char *plain=NULL;
    if(ce_document_slice_capture(r->doc,0,ce_document_length(r->doc),&slice,NULL,error,size))
        ce_document_slice_plain(slice,split_ref_atom_text,r->citations,&plain,error,size);
    ce_document_slice_free(slice); return plain;
}
static bool split_ref_prepare(App *a,SplitReference *r,char *error,size_t size) {
    if(r->shaped_width==r->body.w && writing_prefs_equal(r->shaped_prefs,a->prefs) &&
       r->images_revision==a->images.store.revision) return true;
    CeRichTheme theme=ce_rich_theme_for_paper(a->prefs.theme);
    if(r->rich) {
        ce_rich_layout_set_font_size(r->rich,(float)a->prefs.font_size);
        ce_rich_layout_set_line_height(r->rich,a->prefs.line_height_pct/100.0f);
        images_attach(a,r->rich);
        CeRichCitationSource citations={0,r->citations,citation_resolve};
        if(!ce_rich_layout_update_citations(r->rich,r->doc,r->body.w,&theme,&citations)) {
            SDL_strlcpy(error,ce_rich_layout_error(r->rich),size); return false;
        }
        r->height=ce_rich_layout_height(r->rich);
    } else {
        /* The editor also uses SDL_ttf's plain layout for bidi scripts. */
        char *content=split_ref_plain(r,error,size);
        TTF_Text *plain=content?TTF_CreateText(a->engine,a->edit->font,content,0):NULL;
        free(content); int height;
        if(!plain || !TTF_SetTextWrapWidth(plain,(int)r->body.w) ||
           !TTF_SetTextColor(plain,theme.text.r,theme.text.g,theme.text.b,255) || !TTF_GetTextSize(plain,NULL,&height)) {
            if(plain) TTF_DestroyText(plain);
            SDL_strlcpy(error,"无法准备参考文章排版",size); return false;
        }
        if(r->plain) TTF_DestroyText(r->plain);
        writing_fonts_assign(&r->plain_fonts,a->writing_fonts); r->plain=plain; r->height=(float)height;
    }
    r->shaped_width=r->body.w; r->shaped_prefs=a->prefs; r->images_revision=a->images.store.revision;
    return true;
}
static bool split_ref_load(App *a,const char *name,char *error,size_t size) {
    SplitReference next={0};
    next.doc=ce_manuscript_read_sheet(&a->store,name,error,size);
    if(!next.doc) return false;
    CeArticleInfo info;
    bool ok=ce_writing_article_get(&a->writing_store,name,&info);
    if(ok) { next.material=info.material; next.name=copy_string(name); ok=next.name!=NULL; }
    SDL_strlcpy(error,"无法准备参考文章",size);
    for(size_t i=0;ok && i<ce_document_block_count(next.doc);i++) {
        CeBlockInfo b; ce_document_block_info(next.doc,i,&b);
        if(b.kind!=CE_BLOCK_CITATION && b.kind!=CE_BLOCK_ENDNOTES) continue;
        /* As in the editor, unsupported sources retain their prose and show
         * controlled placeholders or explicitly archived references. */
        if(ce_citation_session_build(next.doc,&a->library.library,NULL,&next.citations,error,size))
            ok=ce_document_import(next.doc,ce_citation_prepared_json(ce_citation_session_prepared(next.citations)),
                                  CE_FORMAT_JSON,error,size);
        break;
    }
    if(ok && ce_rich_layout_supports_text(ce_document_text(next.doc))) {
        next.rich=ce_rich_layout_create(a->renderer,a->font);
        ok=next.rich!=NULL;
        if(ok) ce_rich_layout_set_fallback(next.rich,a->emoji_font);
    }
    split_ref_geometry(a,&next,a->editor_area.y-30);
    if(!ok || !split_ref_prepare(a,&next,error,size)) { split_ref_dispose(&next); return false; }
    split_ref_reset(a); a->split_ref=next; return true;
}
/* Prefer a local material sheet even when the sidebar excludes materials.
 * Otherwise start at the next visible sheet. Cycling uses the complete
 * writing order so every other sheet remains reachable under a filter. */
static size_t split_ref_first(App *a,const size_t *order,size_t count,const char *preferred) {
    const char *current=a->split_ref.name;
    if(!preferred && !current) {
        for(size_t i=0;i<count;i++) {
            const char *name=a->files.names[order[i]]; CeArticleInfo info;
            if(strcmp(name,a->active) && ce_writing_article_get(&a->writing_store,name,&info) &&
               info.material && !strcmp(info.folder,a->article_info.folder)) return i;
        }
        if(a->visible_count) {
            size_t row=0;
            while(row<a->visible_count && strcmp(a->active,a->files.names[a->visible_files[row].file])) ++row;
            size_t next=row<a->visible_count?(row+1)%a->visible_count:0;
            preferred=a->files.names[a->visible_files[next].file];
        }
    }
    for(size_t i=0;i<count;i++) {
        const char *name=a->files.names[order[i]];
        if(preferred && !strcmp(name,preferred)) return i;
        if(!preferred && current && !strcmp(name,current)) return (i+1)%count;
    }
    return 0;
}
static bool split_ref_choose(App *a,const char *preferred) {
    size_t *order=NULL,count=0;
    if(!manager_collect_files(&a->writing_store,&a->files,NULL,NULL,NULL,&order,&count)) {
        message(a,"无法读取参考文章列表"); return false;
    }
    size_t start=split_ref_first(a,order,count,preferred);
    char error[512]="没有其他可对照的文章"; bool loaded=false;
    for(size_t i=0;i<count;i++) {
        const char *name=a->files.names[order[(start+i)%count]];
        if(!strcmp(name,a->active) || (a->split_ref.name && !strcmp(name,a->split_ref.name))) continue;
        if(split_ref_load(a,name,error,sizeof error)) { loaded=true; break; }
    }
    free(order); if(!loaded) message(a,error);
    return loaded;
}
static void split_ref_toggle(App *a) {
    if(a->edit->composition_length || a->edit->composition_snapshot) return;
    if(a->split_ref.name && !a->focus) {
        split_ref_reset(a); EditBox_SetFocus(a->edit,true);
    } else {
        if(!a->split_ref.name && !split_ref_choose(a,NULL)) return;
        a->focus=false; a->dashboard_open=a->dashboard.navigating=a->dashboard.pressed=false;
        a->preview.open=a->preview.pointer=false;
        a->touch_menu_visible=false;
    }
    layout(a); reveal_cursor(a);
    if(a->edit->has_focus) platform_web_input_request_focus();
}
#ifdef __EMSCRIPTEN__
static void split_ref_copied(bool ok,const char *plain,const char *html,const char *typed,const char *error,void *context) {
    (void)plain; (void)html; (void)typed;
    message(context,ok?"已复制参考文章全文":error?error:"无法复制参考文章");
}
#endif
static void split_ref_copy(App *a) {
    char error[256]="无法复制参考文章";
    char *plain=split_ref_plain(&a->split_ref,error,sizeof error);
    if(!plain) { message(a,error); return; }
#ifdef __EMSCRIPTEN__
    if(!platform_web_clipboard_write(plain,NULL,NULL,split_ref_copied,a)) message(a,"浏览器未允许复制，请点击重试");
#else
    message(a,SDL_SetClipboardText(plain)?"已复制参考文章全文":"无法写入剪贴板");
#endif
    free(plain);
}
static void split_ref_scroll(SplitReference *r,float position) {
    if(!SDL_isnanf(position) && !SDL_isinff(position))
        r->scroll=SDL_clamp(position,0,SDL_max(0,r->height-r->body.h));
}
static void split_ref_draw(App *a) {
    SplitReference *r=&a->split_ref;
    CeRichTheme theme=ce_rich_theme_for_paper(a->prefs.theme);
    fill(a,r->area,paper(a));
    fill(a,(SDL_FRect){r->area.x,r->area.y,1,r->area.h},theme.atom_border);
    float badge=r->material?82.0f:0;
    clipped_label(a,r->name,(SDL_FRect){r->area.x+12,r->area.y+7,r->area.w-badge-24,28},theme.text);
    if(r->material) label(a,"[素材页]",r->area.x+r->area.w-badge,r->area.y+7,theme.link);
    const char *labels[]={"换一篇","复制全文","关闭"};
    for(size_t i=0;i<3;i++) {
        SDL_FRect box=r->buttons[i]; fill(a,box,chrome(a));
        clipped_label(a,labels[i],(SDL_FRect){box.x+7,box.y+5,box.w-10,25},theme.text);
    }
    char error[256]="无法更新参考文章排版";
    if(!split_ref_prepare(a,r,error,sizeof error)) { clipped_label(a,error,r->body,theme.text); return; }
    split_ref_scroll(r,r->scroll);
    if(r->rich) ce_rich_layout_draw(r->rich,r->body.x,r->body.y-r->scroll,&r->body,0,0);
    else {
        SDL_Rect clip={(int)r->body.x,(int)r->body.y,(int)r->body.w,(int)r->body.h};
        SDL_SetRenderClipRect(a->renderer,&clip); TTF_DrawRendererText(r->plain,r->body.x,r->body.y-r->scroll);
        SDL_SetRenderClipRect(a->renderer,NULL);
    }
    if(r->height>r->body.h) {
        float scale=r->body.h/r->height;
        fill(a,(SDL_FRect){r->area.x+r->area.w-5,r->body.y+r->scroll*scale,2,r->body.h*scale},theme.atom_border);
    }
}
static bool split_ref_event(App *a,SDL_Event *e) {
    SplitReference *r=&a->split_ref;
    if(!r->area.w) return false;
    if(e->type==SDL_EVENT_KEY_DOWN && e->key.key==SDLK_ESCAPE &&
       !a->edit->composition_length && !a->edit->composition_snapshot) { split_ref_toggle(a); return true; }
    if(e->type==SDL_EVENT_WINDOW_FOCUS_LOST && r->dragging) { r->dragging=false; SDL_CaptureMouse(false); }
    if(e->type==SDL_EVENT_MOUSE_WHEEL && contains(r->area,e->wheel.mouse_x,e->wheel.mouse_y)) {
        split_ref_scroll(r,r->scroll-e->wheel.y*48); return true;
    }
    if(r->dragging && e->type==SDL_EVENT_MOUSE_MOTION) {
        split_ref_scroll(r,r->origin+r->down_y-e->motion.y); return true;
    }
    if(r->dragging && e->type==SDL_EVENT_MOUSE_BUTTON_UP && e->button.button==SDL_BUTTON_LEFT) {
        r->dragging=false; SDL_CaptureMouse(false); return true;
    }
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN && contains(r->area,e->button.x,e->button.y)) {
        float x=e->button.x,y=e->button.y;
        if(e->button.button!=SDL_BUTTON_LEFT) return true;
        if(a->edit->has_focus && !a->touch_ui_active) platform_web_input_request_focus();
        if(contains(r->buttons[0],x,y)) split_ref_choose(a,NULL);
        else if(contains(r->buttons[1],x,y)) split_ref_copy(a);
        else if(contains(r->buttons[2],x,y)) split_ref_toggle(a);
        else if(contains(r->body,x,y)) {
            r->dragging=true; r->down_y=y; r->origin=r->scroll; SDL_CaptureMouse(true);
        }
        return true;
    }
    return a->width<860 && (e->type==SDL_EVENT_KEY_DOWN || e->type==SDL_EVENT_TEXT_INPUT || e->type==SDL_EVENT_TEXT_EDITING);
}
