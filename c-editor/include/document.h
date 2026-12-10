#ifndef CE_DOCUMENT_H
#define CE_DOCUMENT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct CeDocument CeDocument;
typedef enum { CE_FORMAT_AUTO, CE_FORMAT_TEXT, CE_FORMAT_HTML, CE_FORMAT_JSON } CeFormat;
typedef enum {
    CE_BLOCK_PARAGRAPH,
    CE_BLOCK_HEADING,
    CE_BLOCK_BULLET,
    CE_BLOCK_ORDERED,
    CE_BLOCK_CITATION,
    CE_BLOCK_ENDNOTES,
    CE_BLOCK_UNKNOWN,
    CE_BLOCK_QUOTE, CE_BLOCK_CODE, CE_BLOCK_RULE, CE_BLOCK_IMAGE
} CeBlockKind;
typedef enum {
    CE_MARK_BOLD = 1,
    CE_MARK_ITALIC = 2,
    CE_MARK_UNDERLINE = 4,
    CE_MARK_HIGHLIGHT = 8,
    CE_MARK_COLOR = 16,
    CE_MARK_LINK = 32
} CeMark;
typedef struct {
    unsigned marks;
    const char *color;
    const char *highlight;
    const char *link;
} CeStyle;
typedef struct {
    size_t start, end;
    CeBlockKind kind;
    unsigned level, depth;
    const char *alignment;
} CeBlockInfo;
typedef struct {
    size_t start, end;
    CeStyle style;
} CeStyleSpan;

CeDocument *ce_document_new(void);
/* Independent copy of current content, including legacy metadata. The copy
 * starts at a clean savepoint with empty undo and redo stacks. */
CeDocument *ce_document_copy(const CeDocument *doc);
void ce_document_free(CeDocument *doc);
/* Import is transactional. Unknown JSON nodes are retained; unsupported HTML fails explicitly.
 * Plain-text offsets are UTF-8 byte offsets. Blocks are separated by LF; atoms use U+FFFC.
 * Returned borrowed pointers remain valid until the next mutation. Export buffers use free(). */
bool ce_document_import(CeDocument *doc, const char *data, CeFormat format, char *error,
                        size_t error_size);
/* Apply a validated document JSON transformation as one undoable edit. Unlike
 * import, this preserves the savepoint and existing undo history. */
bool ce_document_apply_json(CeDocument *doc, const char *json);
const char *ce_document_text(const CeDocument *doc);
size_t ce_document_length(const CeDocument *doc);
const char *ce_document_error(const CeDocument *doc);
bool ce_document_insert(CeDocument *doc, size_t offset, const char *utf8);
/* Override the masked insertion marks. Other marks are inherited at the caret. */
bool ce_document_insert_styled(CeDocument *doc, size_t offset, const char *utf8,
                               unsigned mask, const CeStyle *style);
bool ce_document_delete(CeDocument *doc, size_t start, size_t end);
bool ce_document_replace(CeDocument *doc, size_t start, size_t end, const char *utf8);
bool ce_document_style(CeDocument *doc, size_t start, size_t end, CeMark mark, const char *value,
                       bool enabled);
/* Clear text marks only; node attributes and text are preserved. */
bool ce_document_clear_formatting(CeDocument *doc, size_t start, size_t end);
/* Change selected list items by one level: direction +1 indents under the
 * preceding item, -1 lifts. Ranges are half-open; a caret selects its item.
 * Ancestor/descendant selections act on their common list, once. Non-list
 * blocks and first items that cannot indent are unchanged. Optional changed
 * is written only on success. Text offsets remain unchanged. Each call is
 * atomic and creates at most one undo step, preserving the savepoint.
 * Matches ProseMirror list numbering: a new nested list starts at 1, split
 * suffix lists retain the original start; joining an existing trailing list
 * retains that destination's start. Unknown wrapper metadata that
 * would be discarded causes explicit failure. Limits: 16 MiB JSON, 250,000
 * JSON values, 128 container levels and bounded traversal work. */
bool ce_document_adjust_list_depth(CeDocument *doc, size_t start, size_t end,
                                   int direction, bool *changed);
/* Clear selected text marks, convert selected headings to paragraphs, remove
 * known level/textAlign attributes and lift selected list items out of known
 * list wrappers. Citation/unknown subtrees and other block attributes survive.
 * A caret changes only block structure, not unselected text marks. Unknown
 * wrapper metadata cannot be silently discarded. Same atomicity/limits as
 * adjust_list_depth; existing clear_formatting remains marks-only. */
bool ce_document_clear_block_formatting(CeDocument *doc, size_t start, size_t end);
/* Align paragraph/heading blocks intersecting [start,end), or the caret block.
 * Atomic blocks are skipped. Each call is one undo transaction. */
bool ce_document_set_alignment(CeDocument *doc, size_t start, size_t end,
                               const char *alignment);
/* List kinds change the containing list's kind (including its sibling items).
 * Paragraph/heading lifts selected list items out of their list containers,
 * retaining descendant content in order. Ranges are half-open. */
bool ce_document_set_block(CeDocument *doc, size_t start, size_t end, CeBlockKind kind,
                           unsigned level);
/* Convert a single editable block to quote/code/rule, or set a list start.
 * New writing transformations prepare a private tree and commit atomically.
 * Rule conversion requires empty text. language is ASCII [A-Za-z0-9_+-]. */
bool ce_document_set_writing_block(CeDocument *doc, size_t offset, CeBlockKind kind,
                                    const char *language, unsigned list_start);
/* Exit code or quote into a following paragraph. Empty quoted paragraphs are
 * lifted only when their wrapper has no metadata that would be discarded. */
bool ce_document_exit_writing_block(CeDocument *doc, size_t offset, size_t *new_offset);
/* Replace an image atom's JSON at its exact container position as one atomic
 * undoable change. Other block types are rejected. */
bool ce_document_replace_block_json(CeDocument *doc, size_t index, const char *node_json);
size_t ce_document_block_count(const CeDocument *doc);
bool ce_document_block_info(const CeDocument *doc, size_t index, CeBlockInfo *out);
bool ce_document_block_at(const CeDocument *doc, size_t offset, CeBlockInfo *out);
size_t ce_document_span_count(const CeDocument *doc);
bool ce_document_span(const CeDocument *doc, size_t index, CeStyleSpan *out);
CeStyle ce_document_style_at(const CeDocument *doc, size_t offset);
/* The text run that supplies marks to an insertion. At a shared boundary
 * prefer the text on the left, limited to the caret's block. */
CeStyle ce_document_insertion_style(const CeDocument *doc, size_t offset);
/* Summarize editable text intersecting [start,end). any contains marks seen
 * anywhere; uniform contains marks with the same value over all text runs.
 * With color set, CE_MARK_COLOR reports use of that color (ASCII
 * case-insensitive). Atoms, paragraph separators and hard breaks are skipped. */
bool ce_document_range_marks(const CeDocument *doc, size_t start, size_t end,
                             const char *color, unsigned *any, unsigned *uniform);
char *ce_document_block_json(const CeDocument *doc, size_t index);
/* Computes FNV-1a 64 over the exact block JSON without allocating a string.
 * Failure leaves *hash unchanged. */
bool ce_document_block_json_hash(const CeDocument *doc, size_t index, uint64_t *hash);
/* At an interior text offset, split that paragraph/heading around the new node.
 * Text insertion at an atomic block boundary creates an adjacent paragraph. */
bool ce_document_insert_node(CeDocument *doc, size_t offset, const char *node_json);
/* Moves a whole list item, including descendants, when both indices address
 * leading paragraphs of sibling items. Other cross-container moves fail. */
bool ce_document_move_block(CeDocument *doc, size_t from, size_t to);
/* As above, returning the moved block's new byte offset after rebuilding.
 * Useful when a moved list item carries descendants and flat indices change. */
bool ce_document_move_block_ex(CeDocument *doc, size_t from, size_t to,
                               size_t *new_offset);
bool ce_document_undo(CeDocument *doc);
bool ce_document_redo(CeDocument *doc);
bool ce_document_can_undo(const CeDocument *doc);
bool ce_document_can_redo(const CeDocument *doc);
/* Monotonic history/savepoint identity. A failed transaction does not advance it.
 * join_undo merges only two immediately adjacent edits, never across import,
 * undo/redo or a savepoint. It allocates nothing and leaves document data intact.
 * The controller decides whether timing, caret and input origin permit joining. */
uint64_t ce_document_revision(const CeDocument *doc);
/* Changes on edits, undo, redo and imports. Completing a save only advances
 * the editing-history revision above. */
uint64_t ce_document_content_revision(const CeDocument *doc);
bool ce_document_join_undo(CeDocument *doc, uint64_t previous_revision);
void ce_document_mark_saved(CeDocument *doc);
bool ce_document_is_modified(const CeDocument *doc);
/* Case-insensitive ASCII search, exact UTF-8 matching otherwise; wraps at document ends. */
bool ce_document_find(const CeDocument *doc, const char *keyword, size_t from, bool backward,
                      size_t *start, size_t *end);
char *ce_document_export_json(const CeDocument *doc);
typedef struct { size_t start, end; } CeJsonRange;
/* Same JSON, plus the exact half-open range of each indexed document block.
 * Free both returned allocations. Zero blocks produces a NULL range array.
 * On failure returns NULL and leaves *ranges untouched. */
char *ce_document_export_indexed_json(const CeDocument *doc, CeJsonRange **ranges);
char *ce_document_export_html(CeDocument *doc);
#ifdef __cplusplus
}
#endif
#endif
