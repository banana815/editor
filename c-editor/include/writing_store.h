#ifndef CE_WRITING_STORE_H
#define CE_WRITING_STORE_H
#include "note_store.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    char folder[256], tags[512];
    unsigned status; /* 0 draft, 1 revision, 2 published */
    bool pinned;
    size_t goal;
    bool goal_words; /* Absent goalUnit in older catalogs means characters. */
    bool material; /* Private article property. Only a boolean true marks source material. */
    char synopsis[1024];
    unsigned goal_unit, goal_mode; /* CeGoalUnit and CeGoalMode */
    int64_t goal_deadline;
    int32_t order; /* -1000000..1000000, zero in legacy catalogs */
} CeArticleInfo;
typedef struct {
    size_t goal;
    unsigned goal_unit, goal_mode;
    int64_t goal_deadline;
} CeGroupGoal;
typedef enum {
    CE_MATERIAL_ANY, CE_MATERIAL_EXCLUDE, CE_MATERIAL_ONLY
} CeMaterialFilter;
typedef struct {
    char name[128], folder[256], include_tags[256], exclude_tags[256];
    unsigned status; /* 0 any, 1 draft, 2 revision, 3 published */
    unsigned material_mode; /* CeMaterialFilter */
    char keyword[128];
} CeSmartFilter;
typedef enum {
    CE_PAPER_THEME_WARM, CE_PAPER_THEME_PARCHMENT, CE_PAPER_THEME_SAGE, CE_PAPER_THEME_MIDNIGHT
} CePaperTheme;
typedef enum {
    CE_FOCUS_SCOPE_OFF, CE_FOCUS_SCOPE_PARAGRAPH, CE_FOCUS_SCOPE_SENTENCE, CE_FOCUS_SCOPE_LINE
} CeFocusScope;
typedef struct {
    unsigned font_size, line_height_pct, column_width, theme;
    bool inline_markdown;
    unsigned export_style; /* CeExportStyle; zero in legacy preferences */
    CeFocusScope focus_scope;
    bool smart_typography;
    char custom_style[128]; /* Optional portable CSS stem, empty for the built-in preset alone. */
} CeWritingPrefs;
typedef struct { char date[16]; size_t chars, words; unsigned sessions; } CeWritingDay;
typedef struct {
    size_t today_chars, today_words, week_chars, week_words;
    unsigned current_streak, best_streak;
    CeWritingDay recent[7];
    size_t recent_count;
} CeWritingHistorySummary;
typedef struct {
    NoteStore catalog_store, versions, trash;
    void *catalog;
    unsigned sequence;
    bool ready;
    char error[256];
} CeWritingStore;
typedef struct { char *id, *name; int64_t timestamp; } CeArchiveEntry;
typedef struct { CeArchiveEntry *entries; size_t count; } CeArchiveList;

/* Owned sidecars only, rooted in the explicitly supplied notes directory.
 * Catalog updates clone, validate and atomically save before swapping state.
 * Catalog JSON is bounded at 16 MiB; recovery envelopes allow worst-case JSON
 * escaping of a 16 MiB article plus catalog metadata (113 MiB encoded maximum).
 * Unknown catalog/article fields survive known-field updates. */
bool ce_writing_store_open(CeWritingStore *store,const char *notes_root);
void ce_writing_store_close(CeWritingStore *store);
bool ce_writing_article_get(CeWritingStore *store,const char *name,CeArticleInfo *out);
enum { CE_SYNOPSIS_MAX_CHARACTERS=160 };
/* Borrowed until the catalog changes. An article without a synopsis returns
 * an empty string. Setting an empty line removes this optional property. */
const char *ce_writing_article_synopsis(const CeWritingStore *store,const char *name);
bool ce_writing_article_set_synopsis(CeWritingStore *store,const char *name,const char *text);
/* Visit a strcmp-sorted note_store_list in order, including default
 * properties for unlisted names. A NULL store supplies only defaults. */
typedef bool (*CeWritingArticleVisitor)(size_t file,const CeArticleInfo *info,void *context);
bool ce_writing_visit_articles(CeWritingStore *store,const NoteList *files,
                               CeWritingArticleVisitor visit,void *context);
bool ce_writing_article_set(CeWritingStore *store,const char *name,const CeArticleInfo *info);
typedef struct { size_t target; bool words; } CeWritingGroupGoal;
/* Empty scope denotes the whole workspace. An exact folder name is independent
 * of other scopes. Missing targets return zero. Unknown scope formats reject
 * reads and edits while preserving the catalog and the caller's result. */
bool ce_writing_group_goal_get(CeWritingStore *store,const char *folder,CeWritingGroupGoal *out);
/* A zero target clears this goal. Keep unknown catalog, scope and goal data. */
bool ce_writing_group_goal_set(CeWritingStore *store,const char *folder,const CeWritingGroupGoal *goal);
typedef struct {
    char folder[256],tag[512];
    unsigned status,material; /* 0 all; status 1–3, material 1 manuscript or 2 material. */
    CeSmartFilter smart; /* Additional exact-token and nested folder criteria. */
} CeWritingFilter;
typedef struct { char *name; CeWritingFilter filter; } CeSavedFilter;
typedef struct { CeSavedFilter *entries; size_t count,skipped; } CeWritingFilterList;
enum { CE_SAVED_FILTER_NAME_BYTES=96 };
/* Sorted, owned names and live filter criteria. Malformed or future entries
 * are omitted and counted. Initialize out to zero. Failure preserves out. */
bool ce_writing_filters_list(CeWritingStore *store,CeWritingFilterList *out);
void ce_writing_filters_free(CeWritingFilterList *list);
/* replace=false creates exclusively. replace=true updates only a recognized
 * existing definition. All other catalog fields survive either operation. */
bool ce_writing_filter_save(CeWritingStore *store,const char *name,const CeWritingFilter *filter,bool replace);
bool ce_writing_filter_remove(CeWritingStore *store,const char *name);
/* Store a prepared JSON excerpt as a new article, inheriting only the source
 * article's folder, tags and material flag. An existing filename remains intact. */
bool ce_writing_create_excerpt(CeWritingStore *store,NoteStore *notes,const char *source,
                               const char *name,const char *json);
/* Only listed sheets receive new positions. A sheet without metadata may be listed. */
bool ce_writing_article_reorder(CeWritingStore *store,const char *const *names,size_t count);
/* UTC calendar deadlines. An empty string and timestamp zero clear the date. */
bool ce_writing_deadline_parse(const char *date,int64_t *out);
bool ce_writing_deadline_format(int64_t seconds,char date[16]);
CeWritingPrefs ce_writing_prefs_default(void);
bool ce_writing_prefs_get(const CeWritingStore *store,CeWritingPrefs *out);
bool ce_writing_prefs_set(CeWritingStore *store,const CeWritingPrefs *prefs);
/* One positive save contributes one session. Dates and the seven-day window
 * use UTC. Missing files yield empty history and default preferences. */
bool ce_writing_session_record(CeWritingStore *store,int64_t now_utc,size_t added_chars,size_t added_words);
bool ce_writing_session_summary(const CeWritingStore *store,int64_t now_utc,CeWritingHistorySummary *out);
bool ce_writing_folder_add(CeWritingStore *store,const char *folder);
size_t ce_writing_folder_count(const CeWritingStore *store);
const char *ce_writing_folder_at(const CeWritingStore *store,size_t index);
bool ce_writing_folder_matches(const char *article_folder,const char *filter_folder);
/* An absent goal returns false and leaves out untouched. Setting one ensures the group exists. */
bool ce_writing_dashboard_goal_get(const CeWritingStore *store,const char *folder,CeGroupGoal *out);
bool ce_writing_dashboard_goal_set(CeWritingStore *store,const char *folder,const CeGroupGoal *goal);
/* All include tokens and no exclude token must match a complete article tag. */
bool ce_writing_tags_match(const char *article_tags,const char *include_tags,const char *exclude_tags);
/* filters.json v1 holds a "filters" array, upserted by exact name. An absent
 * sidecar is an empty list. A failed lookup leaves out untouched. */
size_t ce_writing_filter_count(const CeWritingStore *store);
bool ce_writing_filter_get(const CeWritingStore *store,size_t index,CeSmartFilter *out);
bool ce_writing_smart_filter_save(CeWritingStore *store,const CeSmartFilter *filter);
bool ce_writing_filter_delete(CeWritingStore *store,const char *name);
bool ce_writing_filter_matches(const CeSmartFilter *filter,const char *filename,const CeArticleInfo *info);
bool ce_writing_archive_list(CeWritingStore *store,bool trash,const char *name,CeArchiveList *out);
void ce_writing_archive_list_free(CeArchiveList *list);
/* Caller gets exact original bytes and name; preview/restore must validate the
 * document before mutation. History is deduplicated, never pruned silently. */
bool ce_writing_archive_read(CeWritingStore *store,bool trash,const char *id,char **name,char **data);
bool ce_writing_snapshot(CeWritingStore *store,const char *name,const char *data,int64_t now);
/* Archive is written first. Failed deletion leaves original and recovery copy.
 * Restore never overwrites an existing note; caller chooses a new valid name.
 * Metadata is prepared before creating the note. Catalog write failure removes
 * the just-created note; if that removal also fails, error explicitly reports
 * a partial restore. The recovery record is retained in all cases. */
bool ce_writing_trash_note(CeWritingStore *store,NoteStore *notes,const char *name,int64_t now);
bool ce_writing_trash_restore(CeWritingStore *store,NoteStore *notes,const char *id,const char *new_name);
#endif
