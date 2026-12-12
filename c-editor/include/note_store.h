#ifndef NOTE_STORE_H
#define NOTE_STORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum NoteResult {
    NOTE_OK = 0,
    NOTE_INVALID_NAME,
    NOTE_EXISTS,
    NOTE_NOT_FOUND,
    NOTE_IO_ERROR,
    NOTE_NO_MEMORY,
    NOTE_UNSUPPORTED
} NoteResult;

typedef struct NoteStore {
    void *internal;
    char error[256];
} NoteStore;

typedef struct NoteList {
    char **names;
    size_t count;
    int64_t *modified_ms; /* Unix milliseconds in the same filename order. */
} NoteList;

/* Zero-initialize before init; destroy before reinitializing. The caller chooses
 * an application-owned or explicitly selected UTF-8 root. No home directory is
 * accessed implicitly. Calls on one store must be serialized by the caller. */
NoteResult note_store_init(NoteStore *store, const char *root);
/* Open an existing storage root without creating any directories. */
NoteResult note_store_open_existing(NoteStore *store, const char *root);
/* Open one real subdirectory relative to an open parent, optionally creating it. */
NoteResult note_store_open_child(NoteStore *child, const NoteStore *parent, const char *name, int create);
void note_store_destroy(NoteStore *store);

/* Flat, portable UTF-8 names only; .md/.txt/.json extensions are case-insensitive.
 * Control characters, path separators and Windows device names are rejected. */
int note_store_valid_name(const char *name);
int note_store_valid_json_name(const char *name);
NoteResult note_store_normalize_name(const char *input, char **name);

NoteResult note_store_list(NoteStore *store, NoteList *list);
void note_store_list_free(NoteList *list);
/* Inspect a regular note without following links; failure preserves *modified_ms. */
NoteResult note_store_modified_ms(NoteStore *store, const char *name, int64_t *modified_ms);

/* Returned bytes are NUL-terminated, but size excludes the extra terminator.
 * Content is not transformed or interpreted. Embedded NULs are preserved.
 * Release returned strings/data with note_store_free(). */
NoteResult note_store_read(NoteStore *store, const char *name,
                           char **data, size_t *size);
/* Refuse excess content before growing the read buffer past limit+2 bytes. */
NoteResult note_store_read_limited(NoteStore *store,const char *name,size_t limit,char **data,size_t *size);
/* Read at most limit bytes plus one probe byte using the same regular-file
 * checks. The returned buffer contains <=limit bytes and a NUL terminator.
 * Supply truncated to accept a prefix; NULL retains the strict limit. */
NoteResult note_store_read_prefix(NoteStore *store,const char *name,size_t limit,char **data,size_t *size,int *truncated);
/* Install a complete private state file atomically, creating or replacing it. */
NoteResult note_store_upsert(NoteStore *store,const char *name,const void *data,size_t size);
NoteResult note_store_read_bounded(NoteStore *store, const char *name, size_t max_bytes,
                                   char **data, size_t *size);
NoteResult note_store_create(NoteStore *store, const char *name,
                             const void *data, size_t size);
/* Save replaces an existing regular file atomically; it will not create a
 * missing note. A failed write never truncates the previous file. */
NoteResult note_store_save(NoteStore *store, const char *name,
                           const void *data, size_t size);
/* Atomically publish a complete new file or replace an existing regular file. */
NoteResult note_store_write_atomic(NoteStore *store, const char *name, const void *data, size_t size);
/* Explicitly selected publication output only. Same portable flat-name and
 * regular-file checks, adding .html/.zip/.epub/.docx to the note extensions. Create exclusively
 * or atomically replace an existing file; a failed write never truncates an
 * existing destination. This does not add HTML to note listing/read/create/save
 * or normalization contracts. No implicit output location is selected. */
int note_store_valid_export_name(const char *name);
/* Private managed assets: SHA-256 lowercase names + .png/.jpg/.bmp only;
 * no listing as notes, no replacement. 16 MiB bounded reads/creates. */
int note_store_valid_asset_name(const char *name);
NoteResult note_store_read_asset(NoteStore *,const char *,char **,size_t *);
/* Regular-file operations within an explicitly opened styles directory. */
typedef NoteResult (*NoteFileVisitor)(const char *name, void *context);
NoteResult note_store_visit_css(NoteStore *, NoteFileVisitor visit, void *context);
NoteResult note_store_read_css(NoteStore *,const char *name,size_t max_bytes,char **data,size_t *size);
NoteResult note_store_write_css(NoteStore *,const char *name,const void *data,size_t size);
NoteResult note_store_create_asset(NoteStore *,const char *,const void *,size_t);
NoteResult note_store_export(NoteStore *store, const char *name,
                             const void *data, size_t size);
NoteResult note_store_delete(NoteStore *store, const char *name);
void note_store_free(void *allocation);

/* Native writes are flushed before returning. Emscripten's virtual filesystem
 * additionally needs platform-level IDBFS sync to persist across page reloads. */

#ifdef __cplusplus
}
#endif
#endif
