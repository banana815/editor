#ifndef CE_MANUSCRIPT_COMPILE_H
#define CE_MANUSCRIPT_COMPILE_H
#include "document.h"
#include "writing_stats.h"
#include "writing_store.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Fresh outputs, NULL on failure. Either edge of a block separator splits
 * between the blocks. An endpoint gives one empty sheet with the same root
 * metadata. Inputs and their undo histories are borrowed and never changed. */
bool ce_manuscript_split(const CeDocument *doc, size_t offset,
                         CeDocument **first_out, CeDocument **second_out,
                         char *error, size_t error_size);

typedef struct {
    const CeDocument *doc;
    const char *title; /* Optional label. It does not become a manuscript block. */
} CeManuscriptPart;

/* Retains closed blocks in order. Compatible root fields are combined.
 * Ambiguous citation IDs, conflicting source snapshots or incompatible
 * metadata fail the whole operation. Zero parts produce an empty document. */
bool ce_manuscript_merge(const CeManuscriptPart *parts, size_t count,
                         bool insert_divider, CeDocument **merged_out,
                         char *error, size_t error_size);

typedef struct {
    CeDocument *doc;
    CeWritingStats stats;
    size_t included_sheets;
    size_t skipped_material_sheets;
} CeCompiledManuscript;

void ce_manuscript_compiled_free(CeCompiledManuscript *m);
/* Initialize out to zero or a previous result. Failure preserves it.
 * An empty folder with recursive=true includes the entire workspace. */
bool ce_manuscript_compile_group(NoteStore *notes, const CeWritingStore *store,
                                 const char *group_folder, bool recursive,
                                 bool insert_divider,
                                 const char *open_name, const CeDocument *open_doc,
                                 CeCompiledManuscript *out,
                                 char *error, size_t error_size);

#ifdef __cplusplus
}
#endif
#endif
