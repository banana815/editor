/* The renderer only borrows strings. File indices are stable until the next
 * successful refresh or workspace activation, both of which reset this cache. */
static void article_excerpt_reset(App *a) {
    SDL_zero(a->excerpts);
}
static void article_excerpt_invalidate(App *a,const char *name,bool metadata_changed) {
    ArticleExcerpts *s=&a->excerpts;
    for(size_t i=0;i<SDL_arraysize(s->slots);i++) {
        ArticleExcerpt *e=&s->slots[i];
        if(e->file_key && !strcmp(a->files.names[e->file_key-1],name) &&
           (metadata_changed || !e->live || e->revision!=ce_document_revision(a->doc))) e->file_key=0;
    }
    for(size_t i=0;i<SDL_arraysize(s->unavailable);i++) {
        size_t key=s->unavailable[i];
        if(key && !strcmp(a->files.names[key-1],name)) s->unavailable[i]=0;
    }
    s->complete=false;
}
static const char *article_excerpt(App *a,size_t row) {
    if(row>=a->visible_count) return "";
    size_t file=a->visible_files[row].file;
    const ArticleExcerpt *e=&a->excerpts.slots[row%EXCERPT_ROWS];
    if(e->file_key!=file+1) return "";
    if(!e->synopsis && a->active && !strcmp(a->active,a->files.names[file]) &&
       (!e->live || e->revision!=ce_document_revision(a->doc))) return "";
    return e->text;
}

/* A committed model has valid UTF-8 and byte-indexed blocks. Bound the work
 * even if the live manuscript starts with thousands of spaces or empty atoms. */
static void excerpt_from_model(const CeDocument *doc,const char *name,char out[EXCERPT_TEXT_BYTES]) {
    char title[256]; article_title(name,title);
    char first_heading[EXCERPT_TEXT_BYTES]="";
    const char *text=ce_document_text(doc);
    size_t budget=2048,blocks=SDL_min((size_t)48,ce_document_block_count(doc));
    out[0]=0;
    for(size_t i=0;i<blocks && budget;i++) {
        CeBlockInfo b;
        if(!ce_document_block_info(doc,i,&b)) break;
        if(b.kind==CE_BLOCK_UNKNOWN || b.kind==CE_BLOCK_IMAGE || b.kind==CE_BLOCK_CITATION ||
           b.kind==CE_BLOCK_ENDNOTES || b.kind==CE_BLOCK_RULE) continue;
        const char *p=text+b.start,*end=text+b.end;
        size_t used=0;
        bool space=false;
        while(p<end && budget) {
            const char *begin=p;
            Uint32 cp=SDL_StepUTF8(&p,NULL);
            size_t bytes=(size_t)(p-begin);
            budget-=SDL_min(budget,bytes);
            if(cp<=0x20 || (cp>=0x7f && cp<=0xa0) || cp==0x3000 ||
               cp==0x2028 || cp==0x2029 || cp==0xfffc) {
                space=used>0; continue;
            }
            if(cp==0xfeff || cp==0x200b || (cp>=0x202a && cp<=0x202e) ||
               (cp>=0x2066 && cp<=0x2069)) continue;
            if(used+(size_t)space+bytes>=EXCERPT_TEXT_BYTES) break;
            if(space) out[used++]=' ';
            memcpy(out+used,begin,bytes); used+=bytes; space=false;
        }
        out[used]=0;
        if(!used) continue;
        if(SDL_strcasestr(out,"data:image/") ||
           (used>=96 && strspn(out,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/_=-")==used)) continue;
        const char *heading=out;
        while(*heading=='#' && heading-out<6) heading++;
        if(heading==out || *heading!=' ') heading=out; else heading++;
        if(p>=end && !SDL_strcasecmp(heading,title)) continue;
        if(b.kind==CE_BLOCK_HEADING || heading!=out) {
            if(!*first_heading) memcpy(first_heading,out,used+1);
            continue;
        }
        return;
    }
    SDL_strlcpy(out,first_heading,EXCERPT_TEXT_BYTES);
}

/* For an oversized canonical note, retain only complete leading top-level
 * nodes. The normal importer still validates this prefix and interprets all
 * marks/atoms; arbitrary legacy wrappers and truncated HTML stay unpreviewed. */
static bool excerpt_json_prefix(char *p,size_t bytes) {
    static const char start[]="{\"type\":\"doc\",\"content\":[";
    if(bytes<sizeof start || memcmp(p,start,sizeof start-1)) return false;
    char *end=p+bytes,*q=p+sizeof start-1,*complete=NULL;
    unsigned depth=0;
    bool string=false;
    for(;q<end;q++) {
        if(string) {
            if(*q=='\\') { if(q+1==end) break; ++q; }
            else if(*q=='"') string=false;
        } else if(*q=='"') string=true;
        else if(*q=='{' || *q=='[') ++depth;
        else if(*q=='}' || *q==']') {
            if(!depth) break;
            if(!--depth && *q=='}' && end-q>=3 && (q[1]==',' || q[1]==']')) complete=q+1;
        }
    }
    if(!complete) return false;
    memcpy(complete,"]}",3);
    return true;
}
static void excerpt_from_file(App *a,const char *name,char out[EXCERPT_TEXT_BYTES]) {
    /* Share the directory handle, keep the writer's diagnostic untouched. */
    NoteStore reader={.internal=a->store.internal};
    char *data=NULL; size_t bytes=0; int truncated=0;
    if(note_store_read_prefix(&reader,name,EXCERPT_FILE_BYTES,&data,&bytes,&truncated)!=NOTE_OK) return;
    bool usable=!memchr(data,0,bytes);
    if(usable && truncated) {
        char *p=data+strspn(data," \t\r\n\f\v");
        if(*p=='{') usable=excerpt_json_prefix(p,bytes-(size_t)(p-data));
        else if(!*p || *p=='[' || *p=='<' || !strncmp(p,"\xef\xbb\xbf",3)) usable=false;
        else {
            /* The end of the sampled text can bisect a multi-byte character.
             * Drop the last character, then validate the whole sampled prefix
             * with the editor's plain-text importer. */
            size_t cut=SDL_min(bytes,(size_t)2048);
            while(cut && ((unsigned char)data[cut]&0xc0)==0x80) --cut;
            data[cut]=0;
        }
    }
    if(usable) {
        CeDocument *doc=ce_document_new();
        if(doc && ce_document_import(doc,data,CE_FORMAT_AUTO,NULL,0)) excerpt_from_model(doc,name,out);
        ce_document_free(doc);
    }
    note_store_free(data);
}

static void article_excerpt_tick(App *a) {
    ArticleExcerpts *s=&a->excerpts;
    float h=a->sidebar_area.h-SIDEBAR_LIST_TOP;
    if(!article_list_visible(a) || h<=0 ||
       a->manager_open || a->search_open || a->library_open || a->tools ||
       a->prompt_mode!=PROMPT_NONE || a->recovery.busy || !a->visible_count) {
        s->seen=false; return;
    }
    size_t first=(size_t)(a->sidebar_scroll/ARTICLE_ROW_HEIGHT);
    size_t end=SDL_min(a->visible_count,(size_t)SDL_ceilf((a->sidebar_scroll+h)/ARTICLE_ROW_HEIGHT));
    end=SDL_min(end,first+EXCERPT_ROWS);
    uint64_t revision=ce_document_revision(a->doc);
    if(s->seen && s->complete && s->first==first && s->end==end && s->revision==revision) return;
    Uint64 now=SDL_GetTicks();
    if(!s->seen) s->settle_until=0;
    else if(s->first!=first) s->settle_until=now+70;
    s->first=first; s->end=end; s->revision=revision; s->seen=true; s->complete=false;
    bool disk_work=false,pending=false;
    for(size_t row=first;row<end;row++) {
        size_t file=a->visible_files[row].file,key=file+1;
        const char *name=a->files.names[file];
        bool live=a->active && !strcmp(name,a->active);
        ArticleExcerpt *e=&s->slots[row%EXCERPT_ROWS];
        bool same_file=e->file_key==key;
        if(same_file && (e->synopsis || !live || (e->live && e->revision==revision))) continue;
        bool unavailable=false;
        if(!live) {
            for(size_t i=0;i<SDL_arraysize(s->unavailable);i++)
                if(s->unavailable[i]==key) { unavailable=true; break; }
            if(!unavailable && (disk_work || now<s->settle_until)) { pending=true; continue; }
            if(!unavailable) disk_work=true;
        }
        /* Look up the optional catalog text once per visible file. Manuscript
         * edits only change the automatic excerpt. */
        const char *synopsis=(same_file || unavailable)?"":ce_writing_article_synopsis(&a->writing_store,name);
        e->synopsis=*synopsis!=0;
        if(e->synopsis) SDL_utf8strlcpy(e->text,synopsis,sizeof e->text);
        else if(live) excerpt_from_model(a->doc,name,e->text);
        else {
            e->text[0]=0;
            if(!unavailable) {
                excerpt_from_file(a,name,e->text);
                if(!*e->text) {
                    s->unavailable[s->next_unavailable]=key;
                    s->next_unavailable=(s->next_unavailable+1)%SDL_arraysize(s->unavailable);
                }
            }
        }
        e->file_key=key; e->live=live; e->revision=revision;
        a->redraw=true;
    }
    s->complete=!pending;
}
