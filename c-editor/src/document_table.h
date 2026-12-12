#ifndef CE_DOCUMENT_TABLE_H
#define CE_DOCUMENT_TABLE_H
#include "cJSON.h"
#include <stdbool.h>
#define CE_TABLE_ROW_GROUP "notelabRowGroup"

/* The same row grouping and cell semantics serve archival HTML, publishing
 * and the visible clipboard fragment. Each consumer owns its inline policy. */
typedef struct {
    void *context;
    bool (*write)(void *context, const char *text);
    bool (*attributes)(void *context, const cJSON *node);
    bool (*paragraph)(void *context, const cJSON *paragraph, bool compact);
} CeTableHtml;
bool ce_table_header_row(const cJSON *row);
bool ce_table_write_html(const cJSON *table, const CeTableHtml *writer);
#endif
