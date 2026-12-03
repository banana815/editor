/* Prepare one manuscript per frame. Each chapter releases its document and
 * citation session before the next one begins. Only finished XHTML and a
 * single copy of each managed image survive until the ZIP is written. */
typedef struct BookExportJob {
    char *title;
    NoteList names;
    CeEpubChapter *chapters;
    CeBundle images;
    size_t done,bytes,active_index;
    uint64_t library_revision,active_revision;
} BookExportJob;

static void book_picker_export_done(App *a,bool success);

static void book_export_release(BookExportJob *job) {
    if(!job) return;
    for(size_t i=0;i<job->done;i++) {
        free((char *)job->chapters[i].title);
        free((char *)job->chapters[i].xhtml_body);
    }
    note_store_list_free(&job->names);
    ce_bundle_free(&job->images);
    free(job->chapters); free(job->title); free(job);
}

static void book_export_cancel(App *a) {
    book_export_release(a->book_export);
    a->book_export=NULL;
}

static size_t book_export_done_count(const App *a) {
    return a->book_export?a->book_export->done:0;
}

static bool book_export_error(App *a,const char *why) {
    SDL_strlcpy(a->edit_error,why,sizeof a->edit_error);
    return false;
}

static bool book_export_start(App *a,const char *title,char *const *names,size_t count) {
    if(a->book_export || a->export_job) return book_export_error(a,"请先完成正在进行的导出");
    if(a->recovery.busy) return book_export_error(a,"请在资料库恢复完成后再导出");
    if(a->edit->composition_length || a->edit->composition_snapshot)
        return book_export_error(a,"请先完成正文中的输入法输入");
    if(!title || !ce_writing_characters(title,strlen(title))) return book_export_error(a,"请输入书名");
    if(!names || !count) return book_export_error(a,"请选择要合订的文章");
    if(count>CE_BUNDLE_MAX_ENTRIES-4) return book_export_error(a,"所选文章超过 EPUB 文件数量上限");
    BookExportJob *job=calloc(1,sizeof *job);
    if(job) {
        job->title=copy_string(title);
        job->chapters=calloc(count,sizeof *job->chapters);
        job->names.names=calloc(count,sizeof *job->names.names);
    }
    if(!job || !job->title || !job->chapters || !job->names.names) {
        book_export_release(job);
        return book_export_error(a,"内存不足，无法准备合订稿");
    }
    job->active_index=SIZE_MAX;
    for(size_t i=0;i<count;i++) {
        if(!note_store_valid_name(names[i])) {
            book_export_release(job); return book_export_error(a,"所选文章文件名无效");
        }
        job->names.names[i]=copy_string(names[i]);
        if(!job->names.names[i]) {
            book_export_release(job); return book_export_error(a,"内存不足，无法准备合订稿");
        }
        ++job->names.count;
        if(a->active && !strcmp(a->active,names[i])) job->active_index=i;
    }
    job->active_revision=ce_document_content_revision(a->doc);
    job->library_revision=a->library.revision;
    a->edit_error[0]=0; a->book_export=job; a->redraw=true;
    return true;
}

static bool book_export_read(App *a,const char *name,PublishSource *source) {
    char *data=NULL; size_t length=0;
    if(note_store_read_limited(&a->store,name,CE_BUNDLE_MAX_BYTES,&data,&length)!=NOTE_OK)
        return book_export_error(a,a->store.error);
    CeDocument *draft=ce_document_new();
    bool ok=false;
    if(!draft) book_export_error(a,"内存不足，无法读取文章");
    else if(memchr(data,0,length)) book_export_error(a,"文章包含二进制内容");
    else ok=ce_document_import(draft,data,CE_FORMAT_AUTO,a->edit_error,sizeof a->edit_error);
    note_store_free(data);
    if(ok) ok=publish_source_document(a,draft,source);
    ce_document_free(draft);
    return ok;
}

static bool book_export_chapter(App *a,BookExportJob *job) {
    size_t index=job->done,first_image=job->images.count;
    const char *name=job->names.names[index];
    PublishSource source={0};
    bool ok=index==job->active_index?publish_source(a,&source):book_export_read(a,name,&source);
    char *body=NULL;
    if(ok) body=ce_image_publish_resources(source.document,CE_PUBLISH_XHTML,publish_atom_html,source.snapshot,
        &a->images.store,publish_encode_png,&job->images,a->edit_error,sizeof a->edit_error);
    publish_source_free(&source);
    char title[256]; article_title(name,title);
    char *owned_title=body?copy_string(title):NULL;
    ok=body && owned_title;
    if(ok) {
        size_t added=strlen(body)+strlen(title);
        for(size_t i=first_image;i<job->images.count;i++) added+=job->images.entries[i].size;
        if(added>CE_BUNDLE_MAX_BYTES-job->bytes) ok=book_export_error(a,"合订稿超过 EPUB 大小上限");
        else job->bytes+=added;
    }
    if(!ok) {
        char detail[sizeof a->edit_error];
        SDL_strlcpy(detail,*a->edit_error?a->edit_error:"内存不足，无法准备此文章",sizeof detail);
        SDL_snprintf(a->edit_error,sizeof a->edit_error,"%s：%s",name,detail);
        free(body); free(owned_title); return false;
    }
    job->chapters[job->done++]=(CeEpubChapter){.title=owned_title,.xhtml_body=body};
    return true;
}

static bool book_export_save(App *a,BookExportJob *job) {
    char modified[32];
    if(!epub_timestamp(modified)) return book_export_error(a,"无法读取 EPUB 出版时间");
    unsigned char *book=NULL; size_t size=0;
    if(!ce_epub_export_book(job->title,job->chapters,job->done,modified,job->images.entries,job->images.count,
                            &book,&size,a->edit_error,sizeof a->edit_error)) return false;
    a->export_job=publish_binary_save(a,job->title,book,size,PLATFORM_EXPORT_EPUB);
    free(book);
    return a->export_job || book_export_error(a,"无法保存合订 EPUB");
}

static void book_export_tick(App *a) {
    BookExportJob *job=a->book_export;
    if(!job) return;
    bool ok=false;
    if(a->library.revision!=job->library_revision || a->recovery.busy)
        book_export_error(a,"资料库已更改，请重新导出");
    else if(job->active_index!=SIZE_MAX && (!a->active || strcmp(a->active,job->names.names[job->active_index]) ||
            ce_document_content_revision(a->doc)!=job->active_revision))
        book_export_error(a,"当前文章已更改，请重新导出");
    else if(job->done==job->names.count) ok=book_export_save(a,job);
    else if(book_export_chapter(a,job)) { a->redraw=true; return; }
    book_export_cancel(a);
    book_picker_export_done(a,ok);
    a->redraw=true;
}
