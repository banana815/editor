static void excerpt_check_create(App *a,const char *name,const char *data) {
    assert(note_store_create(&a->store,name,data,strlen(data))==NOTE_OK);
}
static void excerpt_check_long_list(App *source,size_t count) {
    App *a=calloc(1,sizeof *a); assert(a);
    a->doc=source->doc; a->store.internal=source->store.internal; a->sidebar=true;
    a->sidebar_area=(SDL_FRect){0,0,260,SIDEBAR_LIST_TOP+12*ARTICLE_ROW_HEIGHT};
    a->files.names=calloc(count,sizeof *a->files.names);
    a->visible_files=calloc(count,sizeof *a->visible_files);
    assert(a->files.names && a->visible_files);
    a->files.count=a->visible_count=count;
    for(size_t i=0;i<count;i++) {
        a->files.names[i]="03-plain.txt"; a->visible_files[i].file=i;
    }
    size_t first=count-12;
    a->sidebar_scroll=(float)first*ARTICLE_ROW_HEIGHT;
    unsigned reads=excerpt_read_calls; size_t bytes=excerpt_read_bytes;
    Uint64 start=SDL_GetPerformanceCounter();
    for(size_t i=0;i<12;i++) article_excerpt_tick(a);
    double load_ms=(double)(SDL_GetPerformanceCounter()-start)*1000/SDL_GetPerformanceFrequency();
    assert(excerpt_read_calls-reads==12 && a->excerpts.complete);
    start=SDL_GetPerformanceCounter();
    volatile size_t observed=0;
    for(size_t i=0;i<100000;i++) {
        article_excerpt_tick(a);
        observed+=(unsigned char)*article_excerpt(a,first+i%12);
    }
    double idle_ms=(double)(SDL_GetPerformanceCounter()-start)*1000/SDL_GetPerformanceFrequency();
    assert(observed && excerpt_read_calls-reads==12);
    SDL_Log("Excerpt rows=%zu visible=12 reads=%u bytes=%zu cache=%zu cold=%.3fms idle100k=%.3fms",
        count,excerpt_read_calls-reads,excerpt_read_bytes-bytes,sizeof a->excerpts,load_ms,idle_ms);
    a->sidebar_scroll-=20*ARTICLE_ROW_HEIGHT;
    article_excerpt_tick(a);
    a->sidebar_scroll-=20*ARTICLE_ROW_HEIGHT;
    article_excerpt_tick(a);
    assert(excerpt_read_calls-reads==12);
    a->excerpts.settle_until=0; article_excerpt_tick(a);
    assert(excerpt_read_calls-reads==13);
    free(a->files.names); free(a->visible_files); free(a);
}
static void article_excerpt_checks(App *host) {
    App *a=calloc(1,sizeof *a); assert(a);
    char path[2048]; SDL_snprintf(path,sizeof path,"%s/excerpts-%llu",host->notes_root,
        (unsigned long long)SDL_GetPerformanceCounter());
    assert(note_store_init(&a->store,path)==NOTE_OK);
    a->notes_root=path; a->doc=ce_document_new(); assert(a->doc);
    char sample[EXCERPT_TEXT_BYTES];
    const char *field_notes[]={"<h1>田野笔记</h1><p>西岸起雾。</p>","<h1>田野笔记</h1><p>东岸晴朗。</p>"};
    for(size_t i=0;i<2;i++) {
        assert(ce_document_import(a->doc,field_notes[i],CE_FORMAT_AUTO,NULL,0));
        excerpt_from_model(a->doc,i?"十一月.json":"五月.json",sample);
        assert(!strcmp(sample,i?"东岸晴朗。":"西岸起雾。"));
    }
    assert(ce_document_import(a->doc,"<h1>田野笔记</h1>",CE_FORMAT_AUTO,NULL,0));
    excerpt_from_model(a->doc,"五月.json",sample); assert(!strcmp(sample,"田野笔记"));
    excerpt_from_model(a->doc,"田野笔记.md",sample); assert(!*sample);
    char encoded[301]; memset(encoded,'K',sizeof encoded-1); encoded[sizeof encoded-1]=0;
    assert(ce_document_import(a->doc,encoded,CE_FORMAT_AUTO,NULL,0));
    excerpt_from_model(a->doc,"encoded.txt",sample); assert(!*sample);
    a->sidebar=true;
    a->sidebar_area=(SDL_FRect){0,0,240,SIDEBAR_LIST_TOP+16*ARTICLE_ROW_HEIGHT};
    excerpt_check_create(a,"00-live.json","Saved, older words");
    const char *rich="{\"type\":\"doc\",\"content\":["
        "{\"type\":\"heading\",\"attrs\":{\"level\":1},\"content\":[{\"type\":\"text\",\"text\":\"01-rich\"}]},"
        "{\"type\":\"image\",\"attrs\":{\"src\":\"data:image/png;base64,NEVER_SHOWN\"}},"
        "{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"citation\":\"PRIVATE_CITATION_SOURCE\"}},"
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"庭院\"},"
        "{\"type\":\"hardBreak\"},{\"type\":\"text\",\"text\":\"  细雨\"}]}]}";
    excerpt_check_create(a,"01-rich.json",rich);
    excerpt_check_create(a,"02-legacy.md","<h1>02-legacy</h1><p>River &amp; <b>rain</b>.</p>");
    excerpt_check_create(a,"03-plain.txt","# 03-plain\r\n\n\t清晨\x01  鸟鸣。");
    excerpt_check_create(a,"04-bad.json","{\"doc\":{\"untrusted\":\"no\"}}");
    size_t n=EXCERPT_FILE_BYTES*8;
    char *large=malloc(n+128); assert(large);
    memcpy(large,"<p>",3); memset(large+3,'x',n); strcpy(large+3+n,"</p>");
    excerpt_check_create(a,"05-large-html.md",large);
    const char *begin="{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"河岸 }[ \\\"}\"}]},"
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"";
    size_t start=strlen(begin); large=realloc(large,n+start+16); assert(large);
    memcpy(large,begin,start); memset(large+start,'x',n); strcpy(large+start+n,"\"}]}]}");
    excerpt_check_create(a,"06-long.json",large);
    const char *intro="06/07: 漫长的下午。\n";
    strcpy(large,intro); memset(large+strlen(intro),'x',n); large[strlen(intro)+n]=0;
    excerpt_check_create(a,"07-long.txt",large); free(large);
    assert(note_store_create(&a->store,"08-binary.txt","bad\0bytes",9)==NOTE_OK);
    excerpt_check_create(a,"09-image.md","![图](data:image/png;base64,AAEXAMPLE)\n雨后青山");
    assert(refresh_files(a) && a->visible_count==10);
    a->active="00-live.json";
    assert(ce_document_import(a->doc,"<h1>00-live</h1><p>当前草稿</p>",CE_FORMAT_AUTO,NULL,0));
    strcpy(a->store.error,"keep this storage diagnostic");
    unsigned base=excerpt_read_calls;
    for(size_t i=0;i<a->visible_count;i++) assert(!*article_excerpt(a,i));
    assert(excerpt_read_calls==base);
    article_excerpt_tick(a);
    assert(excerpt_read_calls==base+1 && !strcmp(article_excerpt(a,0),"当前草稿"));
    for(size_t i=0;i<20;i++) article_excerpt_tick(a);
    const char *expected[]={"当前草稿","庭院 细雨","River & rain.","清晨 鸟鸣。","","","河岸 }[ \"}",
        "06/07: 漫长的下午。","","雨后青山"};
    for(size_t i=0;i<SDL_arraysize(expected);i++) assert(!strcmp(article_excerpt(a,i),expected[i]));
    assert(a->excerpts.complete && excerpt_read_calls==base+9 && !strcmp(a->store.error,"keep this storage diagnostic"));
    assert(ce_document_insert(a->doc,ce_document_length(a->doc),"！"));
    assert(!*article_excerpt(a,0)); article_excerpt_tick(a);
    assert(!strcmp(article_excerpt(a,0),"当前草稿！") && excerpt_read_calls==base+9);

    assert(note_store_save(&a->store,"02-legacy.md","New lines",9)==NOTE_OK);
    assert(refresh_files(a));
    a->focus=true; a->sidebar=false;
    article_excerpt_tick(a); assert(excerpt_read_calls==base+9);
    a->article_nav.keyboard=true;
    for(size_t i=0;i<12;i++) article_excerpt_tick(a);
    assert(!strcmp(article_excerpt(a,2),"New lines"));
    assert(note_store_delete(&a->store,"01-rich.json")==NOTE_OK && refresh_files(a));
    for(size_t i=0;i<12;i++) article_excerpt_tick(a);
    assert(!strcmp(article_excerpt(a,1),"New lines"));

    /* Failed files remain known after eviction of their visible-row slot. */
    unsigned before=excerpt_read_calls;
    a->excerpts.slots[3].file_key=0; a->excerpts.complete=false;
    article_excerpt_tick(a);
    assert(excerpt_read_calls==before && !*article_excerpt(a,3));
    excerpt_check_long_list(a,500); excerpt_check_long_list(a,50000);
    article_rows_free(a->visible_files,a->visible_count); note_store_list_free(&a->files);
    ce_writing_store_close(&a->writing_store); note_store_destroy(&a->store);
    ce_document_free(a->doc); free(a);
}
