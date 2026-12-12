/* Wrapping still measures the complete current segment. An OpenType font can
 * change clusters or advances across a soft break. Only reuse the separately
 * shaped line once the new measurement has proposed its exact byte range. */
typedef struct { size_t old_first,new_first,count; } SharedTextRun;
typedef struct { SharedTextRun *runs; size_t count,capacity; } SharedLines;
typedef struct { size_t row,fragment,cluster; } LineCursor;
typedef struct {
    const CeRichLayout *old;
    SharedLines *shared;
    LineCursor left,right;
    size_t limit,next_row,old_start,old_end,new_start,new_end;
} OldLines;

static OldLines old_lines(const CeRichLayout *old,size_t i,const CeBlockInfo *b,SharedLines *shared) {
    OldLines lines={0};
    if(!old || b->end-b->start<1024) return lines;
    const BlockLayout *block=&old->blocks[i];
    LineCursor first={0};
    if(i) {
        const BlockLayout *before=&old->blocks[i-1];
        first=(LineCursor){before->rows,before->fragments,before->clusters+1};
    }
    if(block->kind!=b->kind || block->depth!=b->depth || block->rows-first.row<4) return lines;
    lines=(OldLines){old,shared,first,first,block->rows,first.row,
                     old->rows[first.row].start,old->rows[block->rows-1].end,b->start,b->end};
    return lines;
}
static bool seek_old_line(OldLines *lines,LineCursor *cursor,size_t start,size_t length) {
    const CeRichLayout *old=lines->old;
    while(cursor->row<lines->limit) {
        const Row *r=&old->rows[cursor->row];
        if(r->start>=start)
            return cursor->row>=lines->next_row && r->start==start && r->end-r->start==length;
        cursor->fragment+=r->text_fragments;
        ++cursor->row;
    }
    return false;
}
static bool share_text_run(SharedLines *shared,size_t old_first,size_t new_first,size_t n) {
    if(shared->count) {
        SharedTextRun *previous=&shared->runs[shared->count-1];
        if(old_first==previous->old_first+previous->count && new_first==previous->new_first+previous->count) {
            previous->count+=n;
            return true;
        }
    }
    if(!reserve((void**)&shared->runs,&shared->capacity,shared->count+1,sizeof *shared->runs)) return false;
    shared->runs[shared->count++]=(SharedTextRun){old_first,new_first,n};
    return true;
}
/* Match the growth of one-by-one cluster insertion on a freshly shaped
 * line. Using the first row's length as the initial capacity can waste a
 * large fraction of a book-length array after repeated doubling. */
static bool reserve_line_clusters(CeRichLayout *l,size_t count) {
    if(count<=l->cluster_cap) return true;
    size_t capacity=l->cluster_cap?l->cluster_cap:32;
    while(capacity<count) {
        if(capacity>SIZE_MAX/2) return false;
        capacity*=2;
    }
    return reserve((void**)&l->clusters,&l->cluster_cap,capacity,sizeof(Cluster));
}
static bool reuse_text_line(CeRichLayout *l,OldLines *lines,LineCursor *cursor,const char *s,
                            const Unit *u,size_t first,size_t end,float indent,float available,
                            const char *alignment,bool justify,float *y,bool *copied) {
    const CeRichLayout *old=lines->old;
    const Row *row=&old->rows[cursor->row];
    size_t fstart=cursor->fragment,parts=0;
    float width=0;
    for(size_t i=first;i<end;) {
        size_t j=i+1;
        while(j<end && same_unit(&u[i],&u[j]) && (!justify || s[u[j-1].end-1]!=' ')) j++;
        if(parts==row->text_fragments) return true;
        const Fragment *f=&old->fragments[fstart+parts++];
        size_t length=u[j-1].end-u[i].start;
        if(TTF_GetTextFont(f->text)!=old->fonts[u[i].font] || !color_eq(f->foreground,u[i].color) ||
           f->strike!=u[i].strike || f->comment!=u[i].comment ||
           f->highlighted!=u[i].highlight || !color_eq(f->background,u[i].background) ||
           strlen(f->text->text)!=length || memcmp(f->text->text,s+u[i].start,length)) return true;
        width+=f->rect.w;
        if(width>available && end>first+1) return true; /* The fresh line would retry with fewer units. */
        if(!font_for(l,u[i].font)) return false;
        i=j;
    }
    if(parts!=row->text_fragments) return true;
    float shift=0;
    if(!strcmp(alignment,"center")) shift=fmaxf(0,(available-width)/2);
    else if(!strcmp(alignment,"right")) shift=fmaxf(0,available-width);
    if(row->rect.x!=indent+shift) return true;
    while(cursor->cluster<old->cluster_count && old->clusters[cursor->cluster].row<cursor->row)
        ++cursor->cluster;
    size_t cstart=cursor->cluster,clusters=0,at=u[first].start;
    /* A hard break or paragraph separator shares its preceding row. The
     * caller emits that document boundary separately after the segment. */
    while(cstart+clusters<old->cluster_count) {
        const Cluster *c=&old->clusters[cstart+clusters];
        if(c->row!=cursor->row || c->start>=row->end) break;
        if(justify && c->end==c->start+1 && s[at+(c->start-row->start)]==' ') width=fmaxf(width,available);
        ++clusters;
    }
    if(row->rect.w!=width) return true;
    if(!reserve((void**)&l->fragments,&l->fragment_cap,l->fragment_count+parts,sizeof(Fragment)) ||
       !reserve_line_clusters(l,l->cluster_count+clusters) ||
       !reserve((void**)&l->rows,&l->row_cap,l->row_count+1,sizeof(Row)) ||
       !share_text_run(lines->shared,fstart,l->fragment_count,parts)) return false;
    memcpy(l->fragments+l->fragment_count,old->fragments+fstart,parts*sizeof(Fragment));
    if(*y!=row->rect.y) for(size_t i=0;i<parts;i++) {
        Fragment *f=&l->fragments[l->fragment_count+i];
        f->rect.y=*y+row->ascent-(float)TTF_GetFontAscent(TTF_GetTextFont(f->text));
    }
    memcpy(l->clusters+l->cluster_count,old->clusters+cstart,clusters*sizeof(Cluster));
    if(at!=row->start || l->row_count!=cursor->row || *y!=row->rect.y) for(size_t i=0;i<clusters;i++) {
        Cluster *c=&l->clusters[l->cluster_count+i];
        c->start=at+(c->start-row->start); c->end=at+(c->end-row->start);
        c->row=l->row_count; c->rect.y=*y;
    }
    Row replacement=*row; replacement.start=at; replacement.end=u[end-1].end; replacement.rect.y=*y;
    l->rows[l->row_count++]=replacement;
    l->fragment_count+=parts; l->cluster_count+=clusters;
    *y+=row->rect.h;
    lines->next_row=cursor->row+1; *copied=true;
    return true;
}
static bool find_text_line(CeRichLayout *l,OldLines *lines,const char *s,const Unit *u,
                           size_t first,size_t end,float indent,float available,const char *alignment,
                           bool justify,float *y,bool *copied) {
    *copied=false;
    if(!lines->old) return true;
    size_t start=u[first].start,length=u[end-1].end-start;
    size_t left=start-lines->new_start,right=lines->new_end-start;
    if(left<=lines->old_end-lines->old_start &&
       seek_old_line(lines,&lines->left,lines->old_start+left,length)) {
        if(!reuse_text_line(l,lines,&lines->left,s,u,first,end,indent,available,alignment,justify,y,copied)) return false;
        if(*copied) return true;
    }
    if(lines->new_end-lines->new_start!=lines->old_end-lines->old_start &&
       right<=lines->old_end-lines->old_start && seek_old_line(lines,&lines->right,lines->old_end-right,length))
        return reuse_text_line(l,lines,&lines->right,s,u,first,end,indent,available,alignment,justify,y,copied);
    return true;
}
/* Do not touch the original until commit. SDL_ttf's DestroyText does not
 * retain a TTF_Text by its public refcount member. Each reused object has a
 * single owner in the surviving layout. */
static void settle_shared_lines(CeRichLayout *old,CeRichLayout *next,SharedLines *shared,bool commit) {
    for(size_t i=0;i<shared->count;i++) {
        const SharedTextRun *r=&shared->runs[i];
        Fragment *f=commit?old->fragments+r->old_first:next->fragments+r->new_first;
        for(size_t j=0;j<r->count;j++) f[j].text=NULL;
    }
    free(shared->runs);
}
