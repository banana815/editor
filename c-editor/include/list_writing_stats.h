#ifndef CE_LIST_WRITING_STATS_H
#define CE_LIST_WRITING_STATS_H
#include "note_store.h"
#include "writing_stats.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct { const char *name; bool material; } CeStatsArticle;
typedef enum { CE_STATS_SKIP_NONE, CE_STATS_UNREADABLE, CE_STATS_BINARY, CE_STATS_INVALID } CeStatsSkip;
typedef struct {
    uint64_t articles,skipped,characters,words,paragraphs,reading_minutes;
    char first_skipped[256];
    CeStatsSkip first_skip_reason;
} CeStatsTotals;
typedef struct { CeStatsTotals manuscripts,materials,all; } CeListStatsReport;
typedef struct { void *state; size_t processed,count; } CeListStatsScan;
typedef enum { CE_STATS_MORE, CE_STATS_DONE, CE_STATS_ERROR } CeStatsStep;

/* Zero-initialize the scan. Start freezes the ordered filenames, material flags,
 * and active manuscript's in-memory statistics. Pass NULL for both active
 * arguments when there is no current manuscript. Failed start preserves scan. */
bool ce_list_stats_start(CeListStatsScan *scan,const CeStatsArticle *articles,size_t count,
                         const char *active_name,const CeWritingStats *active_stats,char *error,size_t capacity);
/* Process one row. An empty scan is already done. Individual unreadable,
 * binary and invalid manuscripts contribute only to skipped. Fatal errors
 * leave no publishable report. A live store is required for on-disk rows. */
CeStatsStep ce_list_stats_step(CeListStatsScan *scan,NoteStore *store,char *error,size_t capacity);
const CeListStatsReport *ce_list_stats_result(const CeListStatsScan *scan);
const CeStatsTotals *ce_list_stats_totals(const CeListStatsReport *report,bool include_material);
void ce_list_stats_cancel(CeListStatsScan *scan);
#endif
