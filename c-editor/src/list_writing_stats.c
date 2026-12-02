#include "list_writing_stats.h"
#include "document.h"
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char *name; bool active,material; } StatsRow;
typedef struct {
    StatsRow *rows;
    CeWritingStats active;
    CeListStatsReport report;
    bool failed;
} StatsState;

static bool problem(char *error,size_t capacity,const char *message) {
    if(error && capacity) snprintf(error,capacity,"%s",message);
    return false;
}
void ce_list_stats_cancel(CeListStatsScan *scan) {
    if(!scan) return;
    StatsState *s=scan->state;
    if(s) {
        for(size_t i=0;i<scan->count;i++) free(s->rows[i].name);
        free(s->rows);
        free(s);
    }
    *scan=(CeListStatsScan){0};
}

bool ce_list_stats_start(CeListStatsScan *scan,const CeStatsArticle *articles,size_t count,
                         const char *active_name,const CeWritingStats *active_stats,char *error,size_t capacity) {
    if(error && capacity) *error=0;
    if(!scan || (count && !articles) || (!!active_name!=!!active_stats) || count>SIZE_MAX/sizeof(StatsRow))
        return problem(error,capacity,"文章统计范围无效");
    StatsState *s=calloc(1,sizeof *s);
    if(!s) return problem(error,capacity,"内存不足，无法准备列表统计");
    CeListStatsScan next={.state=s};
    if(count && !(s->rows=calloc(count,sizeof *s->rows))) {
        ce_list_stats_cancel(&next);
        return problem(error,capacity,"内存不足，无法准备列表统计");
    }
    if(active_stats) s->active=*active_stats;
    for(size_t i=0;i<count;i++) {
        const char *name=articles[i].name;
        if(!note_store_valid_name(name)) {
            ce_list_stats_cancel(&next);
            return problem(error,capacity,"统计列表包含无效的文章名");
        }
        size_t length=strlen(name)+1;
        StatsRow *row=&s->rows[i];
        if(!(row->name=malloc(length))) {
            ce_list_stats_cancel(&next);
            return problem(error,capacity,"内存不足，无法准备列表统计");
        }
        memcpy(row->name,name,length);
        row->material=articles[i].material;
        row->active=active_name && !strcmp(name,active_name);
        next.count++;
    }
    ce_list_stats_cancel(scan);
    *scan=next;
    return true;
}

/* Every sum is bounded independently, including the all-articles report.
 * Reading minutes derives from total words, so each article does not add
 * another rounding step and a total close to UINT64_MAX cannot wrap. */
static bool contribute(CeStatsTotals *t,const CeWritingStats *v) {
    if(v->characters>UINT64_MAX-t->characters || v->words>UINT64_MAX-t->words ||
       v->paragraphs>UINT64_MAX-t->paragraphs || t->articles==UINT64_MAX) return false;
    t->characters+=v->characters; t->words+=v->words; t->paragraphs+=v->paragraphs;
    t->articles++;
    t->reading_minutes=t->words/200+(t->words%200!=0);
    return true;
}
static void skipped(CeStatsTotals *t,const char *name,CeStatsSkip reason) {
    if(!t->skipped) {
        memcpy(t->first_skipped,name,strlen(name)+1);
        t->first_skip_reason=reason;
    }
    t->skipped++;
}

static bool read_article(NoteStore *store,const char *name,CeWritingStats *out,CeStatsSkip *reason,
                         char *error,size_t capacity) {
    if(!store || !store->internal) return problem(error,capacity,"文章目录尚未打开");
    char *bytes=NULL;
    size_t length=0;
    errno=0;
    NoteResult read=note_store_read_limited(store,name,INT_MAX,&bytes,&length);
    if(read!=NOTE_OK) {
        if(read==NOTE_NO_MEMORY || errno==ENOMEM) return problem(error,capacity,"内存不足，无法读取文章");
        *reason=CE_STATS_UNREADABLE; return true;
    }
    if(memchr(bytes,0,length)) {
        note_store_free(bytes);
        *reason=CE_STATS_BINARY; return true;
    }
    CeDocument *doc=ce_document_new();
    if(!doc) { note_store_free(bytes); return problem(error,capacity,"内存不足，无法统计文章"); }
    char detail[256]={0};
    errno=0;
    bool imported=ce_document_import(doc,bytes,CE_FORMAT_AUTO,detail,sizeof detail);
    bool resource=!imported && (errno==ENOMEM || strstr(detail,"Out of memory") ||
        strstr(detail,"Unable to build document index") || strstr(detail,"Unable to prepare imported document savepoint"));
    note_store_free(bytes);
    if(imported) *out=ce_writing_stats(ce_document_text(doc),ce_document_length(doc));
    else *reason=CE_STATS_INVALID;
    ce_document_free(doc);
    return !resource || problem(error,capacity,"无法分配文稿或建立文稿索引，统计已停止");
}

CeStatsStep ce_list_stats_step(CeListStatsScan *scan,NoteStore *store,char *error,size_t capacity) {
    if(error && capacity) *error=0;
    StatsState *s=scan?scan->state:NULL;
    if(!s || s->failed) { problem(error,capacity,"列表统计未运行"); return CE_STATS_ERROR; }
    if(scan->processed==scan->count) return CE_STATS_DONE;
    const StatsRow *row=&s->rows[scan->processed];
    CeWritingStats v=s->active;
    CeStatsSkip reason=CE_STATS_SKIP_NONE;
    if(!row->active && !read_article(store,row->name,&v,&reason,error,capacity)) {
        s->failed=true;
        return CE_STATS_ERROR;
    }
    CeStatsTotals *group=row->material?&s->report.materials:&s->report.manuscripts;
    if(reason!=CE_STATS_SKIP_NONE) {
        skipped(group,row->name,reason);
        skipped(&s->report.all,row->name,reason);
    } else if(!contribute(group,&v) || !contribute(&s->report.all,&v)) {
        s->failed=true;
        problem(error,capacity,"文章统计总量超过范围");
        return CE_STATS_ERROR;
    }
    return ++scan->processed==scan->count?CE_STATS_DONE:CE_STATS_MORE;
}

const CeListStatsReport *ce_list_stats_result(const CeListStatsScan *scan) {
    const StatsState *s=scan?scan->state:NULL;
    return s && !s->failed && scan->processed==scan->count?&s->report:NULL;
}
const CeStatsTotals *ce_list_stats_totals(const CeListStatsReport *report,bool include_material) {
    if(!report) return NULL;
    return include_material?&report->all:&report->manuscripts;
}
