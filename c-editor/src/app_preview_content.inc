/* A publication snapshot must pass the actual HTML serializer, including its
 * managed-image validation. Only this stage may publish a replacement model. */
static bool preview_validate_content(App *a) {
    BlogPreview *p=&a->preview;
    CeCitationSession *session=NULL;
    CeCitationPrepared *snapshot=NULL;
    CeDocument *doc=NULL;
    char *html=NULL;
    size_t images=0,links=0,code=0;
    if(!ce_citation_session_build(a->doc,&a->library.library,NULL,&session,p->error,sizeof p->error) ||
       !ce_citation_session_snapshot(session,a->doc,&a->library.library,&snapshot,p->error,sizeof p->error))
        goto done;
    doc=ce_document_new();
    if(!doc || !ce_document_import(doc,ce_citation_prepared_json(snapshot),CE_FORMAT_JSON,p->error,sizeof p->error))
        goto done;
    for(size_t i=0;i<ce_document_block_count(doc);i++) {
        CeBlockInfo block;
        if(ce_document_block_info(doc,i,&block)) {
            images+=block.kind==CE_BLOCK_IMAGE;
            code+=block.kind==CE_BLOCK_CODE;
        }
    }
    if(images && !images_ready(a)) {
        SDL_strlcpy(p->error,a->images.store.error,sizeof p->error);
        goto done;
    }
    html=ce_document_publish_images(doc,CE_PUBLISH_HTML,publish_atom_html,snapshot,preview_image_url,
                                    &a->images.store,p->error,sizeof p->error);
    if(!html) goto done;
    for(size_t i=0;i<ce_document_span_count(doc);i++) {
        CeStyleSpan span;
        if(ce_document_span(doc,i,&span) && (span.style.marks&CE_MARK_LINK)) links++;
    }
    p->images=images; p->links=links; p->code=code;
    p->document=doc; doc=NULL;
    p->snapshot=snapshot; snapshot=NULL;
done:
    ce_document_free(doc); ce_citation_prepared_free(snapshot); ce_citation_session_free(session); free(html);
    return p->document!=NULL;
}

static void preview_capture_anchor(BlogPreview *p) {
    if(!p->valid || (p->anchor_valid && p->scroll==p->anchor_scroll)) return;
    if(p->scroll<=0) { p->anchor_valid=false; return; }
    float y=p->scroll-24;
    size_t offset=ce_rich_layout_hit_test(p->layout,-FLT_MAX,y);
    SDL_FRect caret;
    p->anchor_valid=ce_rich_layout_caret(p->layout,offset,&caret);
    if(p->anchor_valid) {
        p->anchor_offset=offset; p->anchor_delta=y-caret.y;
        p->anchor_scroll=p->scroll;
    }
}

static float preview_clamped_scroll(const BlogPreview *p,float y) {
    if(!(p->scale>0) || !(p->viewport.h>0)) return SDL_max(0,y);
    float bottom=ce_rich_layout_height(p->layout)+48-p->viewport.h/p->scale;
    return SDL_clamp(y,0,SDL_max(0,bottom));
}

/* A committed edit on either side of the reading position leaves an exact
 * prefix or suffix. Map UTF-8 bytes directly, including an insertion exactly
 * at the anchor. If both sides changed, preserve the prior scroll height. */
static bool preview_map_anchor(const CeDocument *before,const CeDocument *after,size_t *offset) {
    size_t old_length=ce_document_length(before),length=ce_document_length(after);
    if(*offset>old_length) return false;
    const char *old=ce_document_text(before),*text=ce_document_text(after);
    size_t tail=old_length-*offset;
    if(tail<=length && !memcmp(old+*offset,text+length-tail,tail)) {
        *offset=length-tail;
        return true;
    }
    return *offset<=length && !memcmp(old,text,*offset);
}

static bool preview_prepare(App *a) {
    BlogPreview *p=&a->preview;
    if(!preview_visible(a) || !a->active) return false;
    uint64_t revision=ce_document_revision(a->doc);
    bool same_root=p->notes_root && !strcmp(p->notes_root,a->notes_root);
    bool same_article=same_root && p->model==a->doc && p->article && !strcmp(p->article,a->active);
    if(!same_article || p->revision!=revision || p->citation_revision!=a->citation_revision ||
       p->library_revision!=a->library.revision || p->images_revision!=a->images.store.revision) {
        if(same_article) preview_capture_anchor(p);
        size_t offset=p->anchor_offset;
        bool keep_anchor=same_article && p->document && p->anchor_valid &&
            preview_map_anchor(p->document,a->doc,&offset);
        preview_release_content(p); p->error[0]=0;
        if(!same_article) {
            p->scroll=0;
            char *root=copy_string(a->notes_root);
            char *article=copy_string(a->active);
            if(!root || !article) {
                free(root); free(article); p->model=NULL;
                SDL_strlcpy(p->error,"内存不足，未更新预览",sizeof p->error); return false;
            }
            free(p->notes_root); p->notes_root=root;
            free(p->article); p->article=article;
        }
        p->model=a->doc; p->revision=revision; p->citation_revision=a->citation_revision;
        p->library_revision=a->library.revision;
        bool valid=preview_validate_content(a);
        if(valid && keep_anchor && preview_map_anchor(a->doc,p->document,&offset)) {
            p->anchor_offset=offset;
            p->anchor_valid=true;
        }
        /* Opening the optional asset store may itself advance the revision. */
        p->images_revision=a->images.store.revision;
        if(!valid && !*p->error) SDL_strlcpy(p->error,"无法准备发布预览，正文保持不变",sizeof p->error);
    }
    if(!p->document) return false;
    float width=p->mobile?390:720, font_size=TTF_GetFontSize(a->font);
    Uint32 base_generation=TTF_GetFontGeneration(a->font);
    Uint32 fallback_generation=a->emoji_font?TTF_GetFontGeneration(a->emoji_font):0;
    if(p->width==width && p->font_size==font_size && p->base_font==a->font && p->fallback_font==a->emoji_font &&
       p->base_generation==base_generation && p->fallback_generation==fallback_generation) {
        if(p->valid) {
            bool anchored=p->anchor_valid && p->anchor_scroll==p->scroll;
            p->scroll=preview_clamped_scroll(p,p->scroll);
            if(anchored) p->anchor_scroll=p->scroll;
        }
        return p->valid;
    }
    preview_capture_anchor(p);
    p->paint_valid=p->valid=false; p->error[0]=0;
    if(p->base_font!=a->font) {
        ce_rich_layout_destroy(p->layout);
        p->layout=NULL;
    }
    p->base_font=a->font; p->fallback_font=a->emoji_font;
    p->base_generation=base_generation; p->fallback_generation=fallback_generation;
    p->width=width; p->font_size=font_size;
    if(!p->layout) p->layout=ce_rich_layout_create(a->renderer,a->font);
    if(!p->layout) { SDL_strlcpy(p->error,"无法创建预览排版",sizeof p->error); return false; }
    ce_rich_layout_set_fallback(p->layout,a->emoji_font);
    CeRichImageSource images={p->images_revision,a,preview_image_surface};
    ce_rich_layout_set_images(p->layout,&images);
    CeRichTheme theme=ce_rich_theme_default(false);
    CeRichCitationSource citations={p->citation_revision,p->snapshot,preview_citation};
    if(!ce_rich_layout_update_citations(p->layout,p->document,width-48,&theme,&citations)) {
        SDL_strlcpy(p->error,ce_rich_layout_error(p->layout),sizeof p->error); return false;
    }
    if(*p->error) return false; /* A missing or undecodable image may only render an error. */
    SDL_FRect caret;
    if(p->anchor_valid && ce_rich_layout_caret(p->layout,p->anchor_offset,&caret))
        p->scroll=24+caret.y+p->anchor_delta;
    p->scroll=preview_clamped_scroll(p,p->scroll);
    p->anchor_scroll=p->scroll;
    p->valid=true; return true;
}
