#ifndef CE_WRITING_REVISION_H
#define CE_WRITING_REVISION_H
#include "document.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CE_REV_COMMENT_LEFT = 1,
    CE_REV_UNSAFE_LINK = 2,
    CE_REV_MISSING_ALT = 3,
    CE_REV_EMPTY_HEADING = 4,
    CE_REV_REPEATED_WORD = 5,
    CE_REV_UNPAIRED_BRACKET = 6,
    CE_REV_DOUBLE_SPACE = 7,
    CE_REV_LONG_PARAGRAPH = 8,
    CE_REV_MIXED_PUNCT = 9
} CeRevisionKind;
typedef enum { CE_REV_INFO = 0, CE_REV_WARN = 1, CE_REV_ERROR = 2 } CeRevisionSeverity;
typedef struct {
    CeRevisionKind kind;
    CeRevisionSeverity severity;
    size_t start, end; /* Half-open UTF-8 byte range in ce_document_text(doc). */
    char message[160];
} CeRevisionIssue;

#define CE_REV_MAX_ISSUES 500u
typedef struct {
    CeRevisionIssue *items;
    size_t count;
    bool truncated; /* At least one further issue was omitted. */
} CeRevisionReport;

/* Read-only, offline scan in document order. Initialize out to zero before
 * first use. Success replaces its contents. Failure preserves the old report.
 * Repeated words select the second occurrence. Empty headings may produce
 * a zero-width caret range. Prose excludes code, draft comments and atomic blocks.
 * The default paragraph limits are 400 non-CJK words and 800 Han/kana/Hangul scalars.
 * Allocation failure or bracket nesting beyond 65,536 levels returns false. */
bool ce_writing_revision_check(const CeDocument *doc, CeRevisionReport *out);
/* A zero limit disables that particular long-paragraph threshold. */
bool ce_writing_revision_check_with_limits(const CeDocument *doc, size_t max_words,
                                           size_t max_cjk_chars, CeRevisionReport *out);
void ce_writing_revision_free(CeRevisionReport *report);

#ifdef __cplusplus
}
#endif
#endif
