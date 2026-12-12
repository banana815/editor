#ifndef CE_MANUSCRIPT_INTERNAL_H
#define CE_MANUSCRIPT_INTERNAL_H
#include "manuscript_compile.h"

/* Same bounded legacy import for the Manager and workspace compiler. */
CeDocument *ce_manuscript_read_sheet(NoteStore *notes,const char *name,char *error,size_t size);
/* Publication dividers live only in the compiled snapshot, including during
 * whole-manuscript citation evaluation and bibliography consolidation. */
typedef enum { CE_DIVIDER_NONE, CE_DIVIDER_RULE, CE_DIVIDER_PAGE } CeManuscriptDivider;
bool ce_manuscript_compile_divided_group(NoteStore *notes,const CeWritingStore *store,
    const char *folder,bool recursive,CeManuscriptDivider divider,const char *open_name,
    const CeDocument *open_doc,CeCompiledManuscript *out,char *error,size_t size);
#endif
