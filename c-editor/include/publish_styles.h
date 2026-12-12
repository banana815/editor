#ifndef CE_PUBLISH_STYLES_H
#define CE_PUBLISH_STYLES_H
#include <stdbool.h>
#include <stddef.h>

typedef enum {
    CE_EXPORT_STYLE_BLOG = 0, CE_EXPORT_STYLE_BOOK = 1, CE_EXPORT_STYLE_ACADEMIC = 2, CE_EXPORT_STYLE_PRINT = 3
} CeExportStyle;

#define CE_PUBLISH_CSS_MAX_BYTES ((size_t)64 * 1024)
#define CE_PUBLISH_STYLE_NAME_CAPACITY 128
#define CE_PUBLISH_STYLE_LIST_MAX 64
typedef struct {
    char (*names)[CE_PUBLISH_STYLE_NAME_CAPACITY]; /* Owned UTF-8 stems without .css */
    size_t count;
} CeStyleList;

/* Stable lowercase filenames (without .css) and borrowed offline stylesheets.
 * An unknown preset returns NULL. */
const char *ce_publish_style_name(CeExportStyle style);
const char *ce_publish_style_css(CeExportStyle style);
bool ce_publish_style_validate_css(const char *css, size_t size, char *error, size_t capacity);
bool ce_publish_style_valid_stem(const char *name, size_t length);
/* Return up to the first 64 portable regular-file stems in UTF-8 byte order.
 * A missing directory yields an empty list. Zero-initialize out before first
 * use. A successful call replaces its contents, a failure preserves them. */
bool ce_publish_style_list(const char *notes_root, CeStyleList *out, char *error, size_t capacity);
void ce_publish_style_list_free(CeStyleList *list);
/* Read .notelab-writing/styles/<name>.css under the specified workspace.
 * A missing override succeeds with NULL. Other failures preserve *out.
 * The caller frees the returned UTF-8 stylesheet. */
bool ce_publish_style_load(const char *notes_root, const char *name, char **out,
                           char *error, size_t capacity);
/* Validate before creating directories or atomically replacing a stylesheet. */
bool ce_publish_style_save(const char *notes_root, const char *name, const char *css,
                           char *error, size_t capacity);
/* Wrap a published HTML body. A NULL title omits the title element. Optional
 * validated CSS follows the preset so its rules can override the preset. */
char *ce_document_publish_html_page_styled(const char *body, const char *title,
                                           CeExportStyle style, const char *custom_css);
#endif
