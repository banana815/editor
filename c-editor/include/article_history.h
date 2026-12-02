#ifndef CE_ARTICLE_HISTORY_H
#define CE_ARTICLE_HISTORY_H
#include <stdbool.h>
#include <stddef.h>

enum { CE_ARTICLE_HISTORY_LIMIT=32 };
typedef struct {
    char names[CE_ARTICLE_HISTORY_LIMIT][256];
    size_t count,cursor;
    bool current; /* Without a current entry, cursor is the gap after the last preceding visit. */
} CeArticleHistory;

/* Session-local navigation. Zero initialization is an empty history.
 * Visit only after a manuscript has opened successfully. The current name
 * is a no-op. Any other visit discards the forward branch and owns a copy. */
void ce_history_reset(CeArticleHistory *history);
bool ce_history_visit(CeArticleHistory *history,const char *name);
/* step is -1 for back or +1 for forward. The borrowed name is valid until
 * visit, forget or reset. Commit moves only if this is still the target. */
const char *ce_history_peek(const CeArticleHistory *history,int step);
bool ce_history_commit(CeArticleHistory *history,int step,const char *opened_name);
/* Forget all occurrences. Coalesce visits that become adjacent. If the
 * current manuscript disappears, either direction can reach its near neighbor. */
bool ce_history_forget(CeArticleHistory *history,const char *name);
#endif
