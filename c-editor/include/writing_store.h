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
} CeArticleInfo;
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
bool ce_writing_folder_add(CeWritingStore *store,const char *folder);
size_t ce_writing_folder_count(const CeWritingStore *store);
const char *ce_writing_folder_at(const CeWritingStore *store,size_t index);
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
