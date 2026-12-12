#include "bundle_archive.h"
#include "document.h"
#include "document_diff.h"
#include "document_publish.h"
#include "document_slice.h"
#include "publish_docx.h"
#include "publish_epub.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static CeDocument *load(const char *source, CeFormat format) {
    CeDocument *doc = ce_document_new();
    char error[256] = {0};
    assert(doc && ce_document_import(doc, source, format, error, sizeof error));
    return doc;
}

static bool bundle_contains(const CeBundle *bundle, const char *name, const char *needle) {
    for (size_t i = 0; i < bundle->count; ++i) {
        if (strcmp(bundle->entries[i].name, name) != 0) continue;
        char *text = malloc(bundle->entries[i].size + 1);
        assert(text);
        memcpy(text, bundle->entries[i].data, bundle->entries[i].size);
        text[bundle->entries[i].size] = '\0';
        bool found = strstr(text, needle) != NULL;
        free(text);
        return found;
    }
    return false;
}

static void test_core_and_toggle(void) {
    CeDocument *doc = load("alpha\nbeta", CE_FORMAT_TEXT);
    assert(ce_document_toggle_task(doc, 0, 0));
    CeBlockInfo info;
    assert(ce_document_block_info(doc, 0, &info) && info.kind == CE_BLOCK_TASK && !info.checked);
    assert(ce_document_block_info(doc, 1, &info) && info.kind == CE_BLOCK_PARAGRAPH && !info.checked);

    assert(ce_document_toggle_task(doc, 0, 0));
    assert(ce_document_block_info(doc, 0, &info) && info.kind == CE_BLOCK_TASK && info.checked);

    assert(ce_document_toggle_task(doc, 0, 0));
    assert(ce_document_block_info(doc, 0, &info) && info.kind == CE_BLOCK_TASK && !info.checked);

    assert(ce_document_undo(doc));
    assert(ce_document_block_info(doc, 0, &info) && info.kind == CE_BLOCK_TASK && info.checked);
    assert(ce_document_undo(doc));
    assert(ce_document_block_info(doc, 0, &info) && info.kind == CE_BLOCK_TASK && !info.checked);
    assert(ce_document_undo(doc));
    assert(ce_document_block_info(doc, 0, &info) && info.kind == CE_BLOCK_PARAGRAPH);

    /* Multi-block conversion and nesting. */
    assert(ce_document_set_block(doc, 0, ce_document_length(doc), CE_BLOCK_TASK, 0));
    assert(ce_document_block_info(doc, 0, &info) && info.kind == CE_BLOCK_TASK && !info.checked && info.depth == 1);
    assert(ce_document_block_info(doc, 1, &info) && info.kind == CE_BLOCK_TASK && !info.checked && info.depth == 1);

    bool changed = false;
    assert(ce_document_adjust_list_depth(doc, info.start, info.start, 1, &changed) && changed);
    assert(ce_document_block_info(doc, 1, &info) && info.kind == CE_BLOCK_TASK && info.depth == 2);
    assert(ce_document_adjust_list_depth(doc, info.start, info.start, -1, &changed) && changed);
    assert(ce_document_block_info(doc, 1, &info) && info.kind == CE_BLOCK_TASK && info.depth == 1);

    /* Enter continues a task item unchecked; Enter on empty exits to paragraph. */
    assert(ce_document_insert(doc, ce_document_length(doc), "\n"));
    assert(ce_document_block_count(doc) == 3);
    assert(ce_document_block_info(doc, 2, &info) && info.kind == CE_BLOCK_TASK && !info.checked);
    assert(ce_document_insert(doc, info.start, "\n"));
    assert(ce_document_block_info(doc, 2, &info) && info.kind == CE_BLOCK_PARAGRAPH);

    assert(ce_document_clear_block_formatting(doc, 0, ce_document_length(doc)));
    for (size_t i = 0; i < ce_document_block_count(doc); ++i) {
        assert(ce_document_block_info(doc, i, &info) && info.kind == CE_BLOCK_PARAGRAPH && !info.checked);
    }
    ce_document_free(doc);
}

static void test_formats_diff_slice_and_exports(void) {
    const char *md = "- [ ] Buy milk\n  - [x] **Organic**\n- [x] Ship release\n";
    CeDocument *doc = load(md, CE_FORMAT_MARKDOWN);
    CeBlockInfo b0, b1, b2;
    assert(ce_document_block_count(doc) == 3);
    assert(ce_document_block_info(doc, 0, &b0) && b0.kind == CE_BLOCK_TASK && !b0.checked && b0.depth == 1);
    assert(ce_document_block_info(doc, 1, &b1) && b1.kind == CE_BLOCK_TASK && b1.checked && b1.depth == 2);
    assert(ce_document_block_info(doc, 2, &b2) && b2.kind == CE_BLOCK_TASK && b2.checked && b2.depth == 1);

    /* HTML & JSON round-trip. */
    char *html = ce_document_export_html(doc);
    char *json = ce_document_export_json(doc);
    assert(html && json && strstr(html, "data-type=\"taskList\"") && strstr(html, "data-checked=\"true\""));
    CeDocument *from_html = load(html, CE_FORMAT_HTML);
    CeDocument *from_json = load(json, CE_FORMAT_JSON);
    assert(ce_document_block_count(from_html) == 3 && ce_document_block_count(from_json) == 3);
    assert(ce_document_block_info(from_html, 1, &b1) && b1.kind == CE_BLOCK_TASK && b1.checked && b1.depth == 2);
    assert(ce_document_block_info(from_json, 2, &b2) && b2.kind == CE_BLOCK_TASK && b2.checked);

    /* Diff detects checked-state change even with identical text. */
    char error[256] = {0};
    assert(ce_document_toggle_task(from_json, 0, 0));
    char *diff = ce_document_diff(doc, from_json, error, sizeof error);
    assert(diff && strstr(diff, "Buy milk"));
    free(diff);

    /* Clipboard slice preserves taskItem checked state across HTML envelope round-trip. */
    CeDocumentSlice *slice = NULL;
    assert(ce_document_slice_capture(doc, 0, ce_document_length(doc), &slice, NULL, error, sizeof error));
    char *slice_html = NULL;
    assert(ce_document_slice_html(slice, NULL, NULL, &slice_html, error, sizeof error));
    assert(slice_html && strstr(slice_html, "data-notelab-slice"));
    CeDocumentSlice *decoded = NULL;
    bool found = false;
    assert(ce_document_slice_from_html(slice_html, strlen(slice_html), &decoded, &found, error, sizeof error));
    assert(found && decoded);
    CeDocument *empty = load("", CE_FORMAT_TEXT);
    CeDocument *pasted = NULL;
    assert(ce_document_slice_prepare_replace(empty, 0, 0, decoded, &pasted, NULL, error, sizeof error));
    assert(pasted && ce_document_block_info(pasted, 1, &b1) && b1.kind == CE_BLOCK_TASK && b1.checked);
    ce_document_free(pasted);
    ce_document_free(empty);
    ce_document_slice_free(decoded);
    free(slice_html);
    ce_document_slice_free(slice);

    /* Publish Markdown & HTML. */
    char *pub_md = ce_document_publish(doc, CE_PUBLISH_MARKDOWN, NULL, NULL, error, sizeof error);
    char *pub_html = ce_document_publish(doc, CE_PUBLISH_HTML, NULL, NULL, error, sizeof error);
    assert(pub_md && strstr(pub_md, "- [ ] Buy milk") && strstr(pub_md, "- [x] **Organic**") &&
           strstr(pub_md, "- [x] Ship release"));
    assert(pub_html && strstr(pub_html, "class=\"task-list\"") && strstr(pub_html, "class=\"task-item\"") &&
           strstr(pub_html, "checked=\"checked\""));
    free(pub_md);
    free(pub_html);

    /* EPUB 3 export contains self-closing XHTML checkbox input. */
    CePublishEpubChapter chapter = {"Tasks", doc};
    CeEpubOptions epub_opts = {.title = "Tasks", .language = "en", .style = CE_EXPORT_STYLE_BLOG};
    unsigned char *epub_bytes = NULL;
    size_t epub_size = 0;
    assert(ce_publish_epub(&chapter, 1, &epub_opts, NULL, NULL, NULL, &epub_bytes, &epub_size, error, sizeof error));
    CeBundle epub_bundle = {0};
    assert(ce_bundle_read(epub_bytes, epub_size, &epub_bundle, error, sizeof error));
    assert(bundle_contains(&epub_bundle, "OEBPS/chapter-001.xhtml", "class=\"task-list\""));
    assert(bundle_contains(&epub_bundle, "OEBPS/chapter-001.xhtml", "checked=\"checked\"/>"));
    ce_bundle_free(&epub_bundle);
    free(epub_bytes);

    /* DOCX export contains ballot box markers. */
    CeDocxSection section = {"Tasks", doc};
    CeDocxOptions docx_opts = {.title = "Tasks"};
    unsigned char *docx_bytes = NULL;
    size_t docx_size = 0;
    assert(ce_publish_docx(&section, 1, &docx_opts, NULL, NULL, NULL, &docx_bytes, &docx_size, error, sizeof error));
    CeBundle docx_bundle = {0};
    assert(ce_bundle_read(docx_bytes, docx_size, &docx_bundle, error, sizeof error));
    assert(bundle_contains(&docx_bundle, "word/document.xml", "\xE2\x98\x90 "));
    assert(bundle_contains(&docx_bundle, "word/document.xml", "\xE2\x98\x91 "));
    ce_bundle_free(&docx_bundle);
    free(docx_bytes);

    free(html);
    free(json);
    ce_document_free(from_html);
    ce_document_free(from_json);
    ce_document_free(doc);
}

int main(void) {
    assert(CE_BLOCK_TASK > CE_BLOCK_TABLE);
    test_core_and_toggle();
    test_formats_diff_slice_and_exports();
    puts("Document task lists, toggles, Markdown/HTML/EPUB/DOCX exports and slices passed");
    return 0;
}
