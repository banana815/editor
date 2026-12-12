#include "../src/document_internal.h"
#include "document_publish.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char error[256];
static CeDocument *load(const char *md) {
    CeDocument *d = ce_document_new();
    assert(d);
    if (!ce_document_import(d, md, CE_FORMAT_MARKDOWN, error, sizeof error)) {
        fprintf(stderr, "Markdown import: %s\n", error); abort();
    }
    return d;
}
static const cJSON *get(const cJSON *n, const char *key) { return cJSON_GetObjectItemCaseSensitive(n, key); }
static const cJSON *child(const cJSON *n, int i, const char *type) {
    const cJSON *c = cJSON_GetArrayItem(get(n, "content"), i);
    assert(c && !strcmp(get(c, "type")->valuestring, type));
    return c;
}
static CeStyle style(const CeDocument *d, const char *word) {
    const char *s = ce_document_text(d), *p = strstr(s, word);
    assert(p);
    return ce_document_style_at(d, (size_t)(p - s));
}
static void headings_and_breaks(void) {
    CeDocument *d = load("\xef\xbb\xbf# one\r\n## **two** ##\r### three\n#### four\n##### five\n###### six\n\n"
                         "soft first\nwrapped  \r\nhard break\n\n####### literal\n#no-space");
    const cJSON *root = ce_document_root(d);
    for (int i = 0; i < 6; ++i)
        assert(get(get(child(root, i, "heading"), "attrs"), "level")->valueint == i + 1);
    assert(style(d, "two").marks == CE_MARK_BOLD);
    const cJSON *p = child(root, 6, "paragraph");
    assert(!strcmp(get(child(p, 0, "text"), "text")->valuestring, "soft first wrapped"));
    child(p, 1, "hardBreak");
    assert(!strcmp(get(child(p, 2, "text"), "text")->valuestring, "hard break"));
    assert(!strcmp(ce_document_text(d), "one\ntwo\nthree\nfour\nfive\nsix\nsoft first wrapped\nhard break\n####### literal #no-space"));
    ce_document_free(d);
    d = load("\r\n  \t\n");
    assert(!*ce_document_text(d) && ce_document_block_count(d) == 1);
    child(ce_document_root(d), 0, "paragraph");
    assert(ce_document_import(d, "# literal", CE_FORMAT_AUTO, error, sizeof error));
    assert(!strcmp(ce_document_text(d), "# literal"));
    assert(!ce_document_import(d, "[not JSON]", CE_FORMAT_AUTO, error, sizeof error));
    assert(!strcmp(ce_document_text(d), "# literal"));
    ce_document_free(d);
}
static void lists_and_quotes(void) {
    CeDocument *d = load("- **outer**\n  7) *inner*\n    + deep\n  8) second\n- last\n\n"
                         "12. dozen\n    * four\n      continued\n13. next\n\n"
                         "> a multi-line\n> ~~quote~~  \n> hard\n>\n> another paragraph\n\nend");
    const cJSON *root = ce_document_root(d), *bullets = child(root, 0, "bulletList");
    const cJSON *item = child(bullets, 0, "listItem");
    child(item, 0, "paragraph");
    const cJSON *inner = child(item, 1, "orderedList");
    assert(get(get(inner, "attrs"), "start")->valueint == 7);
    child(child(inner, 0, "listItem"), 1, "bulletList");
    child(inner, 1, "listItem"); child(bullets, 1, "listItem");
    const cJSON *ordered = child(root, 1, "orderedList");
    assert(get(get(ordered, "attrs"), "start")->valueint == 12);
    child(child(ordered, 0, "listItem"), 1, "bulletList");
    const cJSON *quote = child(root, 2, "blockquote");
    child(child(quote, 0, "paragraph"), 2, "hardBreak");
    child(quote, 1, "paragraph"); child(root, 3, "paragraph");
    assert(!strcmp(ce_document_text(d), "outer\ninner\ndeep\nsecond\nlast\ndozen\nfour continued\nnext\n"
                                        "a multi-line quote\nhard\nanother paragraph\nend"));
    assert(style(d, "outer").marks == CE_MARK_BOLD && style(d, "inner").marks == CE_MARK_ITALIC);
    assert(style(d, "quote").marks == CE_MARK_STRIKE);
    char *md = ce_document_publish(d, CE_PUBLISH_MARKDOWN, NULL, NULL, error, sizeof error);
    assert(md);
    CeDocument *again = load(md);
    assert(cJSON_Compare(root, ce_document_root(again), true));
    free(md); ce_document_free(again); ce_document_free(d);
}
static void fences_and_rules(void) {
    CeDocument *d = load("****\n- - -\n __ _ \n\n````c++\r\n  **bold**\r\n```\r\n"
                         "[^x]: literal  \r\n\r\n````\r\n"
                         "~~~js\nconst x = '`code`';\n  ~~~~  \nword[^x]\n\n~~~\nunterminated");
    const cJSON *root = ce_document_root(d);
    for (int i = 0; i < 3; ++i) child(root, i, "horizontalRule");
    const cJSON *code = child(root, 3, "codeBlock");
    assert(!strcmp(get(get(code, "attrs"), "language")->valuestring, "c++"));
    const cJSON *raw = child(code, 0, "text");
    assert(!get(raw, "marks") && !strcmp(get(raw, "text")->valuestring, "  **bold**\n```\n[^x]: literal  \n"));
    code = child(root, 4, "codeBlock");
    assert(!strcmp(get(get(code, "attrs"), "language")->valuestring, "js"));
    assert(!strcmp(get(child(code, 0, "text"), "text")->valuestring, "const x = '`code`';"));
    assert(!strcmp(get(child(child(root, 5, "paragraph"), 0, "text"), "text")->valuestring, "word[^x]"));
    assert(!strcmp(get(child(child(root, 6, "codeBlock"), 0, "text"), "text")->valuestring, "unterminated"));
    ce_document_free(d);
    d = load("> ~~~\n> raw\noutside\n\n- ~~~\n  raw\noutside again");
    root = ce_document_root(d);
    child(child(root, 0, "blockquote"), 0, "codeBlock"); child(root, 1, "paragraph");
    child(child(child(root, 2, "bulletList"), 0, "listItem"), 1, "codeBlock");
    child(root, 3, "paragraph"); ce_document_free(d);
}
static void inline_marks(void) {
    CeDocument *d = load("**bold** __strong__ *italic* _em_ ~~old~~ %% draft %% "
                         "`*a*` `` `tick` `` ***both*** **outer *inside*** snake_case_word\n\n"
                         "[**中文🙂**](https://example.com/a_(b)?x=1&amp;y=2) "
                         "[mail](mailto:a@example.com) [relative](../file.md) "
                         "[**raw**](JaVaScRiPt:alert(1)) [bad](data:text/html,x) "
                         "\\*escaped\\* \\` \\[ \\\\ &lt; `\\* &amp;`");
    assert(!strcmp(ce_document_text(d), "bold strong italic em old  draft  *a* `tick` both outer inside snake_case_word\n"
                                        "中文🙂 mail relative [**raw**](JaVaScRiPt:alert(1)) [bad](data:text/html,x) "
                                        "*escaped* ` [ \\ < \\* &amp;"));
    assert(style(d, "bold").marks == CE_MARK_BOLD && style(d, "strong").marks == CE_MARK_BOLD);
    assert(style(d, "italic").marks == CE_MARK_ITALIC && style(d, "em old").marks == CE_MARK_ITALIC);
    assert(style(d, "old  draft").marks == CE_MARK_STRIKE && style(d, "draft").marks == CE_MARK_COMMENT);
    assert(style(d, "*a*").marks == CE_MARK_CODE && style(d, "`tick`").marks == CE_MARK_CODE);
    assert(style(d, "both").marks == (CE_MARK_BOLD | CE_MARK_ITALIC));
    assert(style(d, "outer").marks == CE_MARK_BOLD && style(d, "inside").marks == (CE_MARK_BOLD | CE_MARK_ITALIC));
    assert(!style(d, "snake_case").marks && !style(d, "*escaped").marks);
    CeStyle link = style(d, "中文🙂");
    assert(link.marks == (CE_MARK_LINK | CE_MARK_BOLD) && !strcmp(link.link, "https://example.com/a_(b)?x=1&y=2"));
    assert(!strcmp(style(d, "mail").link, "mailto:a@example.com") && !strcmp(style(d, "relative").link, "../file.md"));
    assert(!style(d, "raw").marks && !style(d, "JaVaScRiPt").marks && !style(d, "[bad]").marks);
    ce_document_free(d);
}
static void footnotes(void) {
    const char *note = "Note [1] & <tag>\ncontinued *字🙂*";
    CeDocument *d = load("Before an*chor*[^1] then again[^1]. Undefined [^missing].\n\n"
                         "[^1]: Note \\[1\\] &amp; &lt;tag&gt;\n    continued \\*字🙂\\*\n\n"
                         "> quoted[^z]\n\n- list[^z]\n\n[^z]: later");
    assert(!strcmp(ce_document_text(d), "Before anchor then again. Undefined [^missing].\nquoted\nlist"));
    assert(!style(d, "Before").marks && !style(d, " then").marks && !style(d, "[^missing]").marks);
    assert(style(d, "anchor").marks == CE_MARK_FOOTNOTE && !strcmp(style(d, "anchor").footnote, note));
    assert(style(d, "chor").marks == (CE_MARK_FOOTNOTE | CE_MARK_ITALIC));
    assert(!strcmp(style(d, "again").footnote, note) && !strcmp(style(d, "quoted").footnote, "later"));
    assert(!strcmp(style(d, "list").footnote, "later"));
    char *md = ce_document_publish(d, CE_PUBLISH_MARKDOWN, NULL, NULL, error, sizeof error);
    assert(md && strstr(md, "an*chor*[^1]") && strstr(md, "[^1]: Note \\[1\\] &amp; &lt;tag&gt;\n    continued \\*字🙂\\*"));
    CeDocument *again = load(md);
    assert(cJSON_Compare(ce_document_root(d), ce_document_root(again), true));
    char *md2 = ce_document_publish(again, CE_PUBLISH_MARKDOWN, NULL, NULL, error, sizeof error);
    assert(md2 && !strcmp(md, md2));
    free(md2); free(md); ce_document_free(again); ce_document_free(d);
    d = load("[^solo] start & `[^solo]`\n\n[^solo]: first\n[^solo]: second");
    assert(!strcmp(ce_document_text(d), "[^solo] start & [^solo]"));
    assert(!strcmp(style(d, "[^solo]").footnote, "first"));
    assert(ce_document_style_at(d, ce_document_length(d) - 1).marks == CE_MARK_CODE);
    ce_document_free(d);
    d = load("[linked **word**](<https://example.com/book(2>)[^ref] \\%\\%visible\\%\\%\n\n"
             "[^ref]: first\n\n    second");
    assert(!strcmp(style(d, "word").footnote, "first\n\nsecond"));
    md = ce_document_publish(d, CE_PUBLISH_MARKDOWN, NULL, NULL, error, sizeof error);
    assert(md);
    again = load(md);
    assert(cJSON_Compare(ce_document_root(d), ce_document_root(again), true));
    assert(!strcmp(style(again, "word").link, "https://example.com/book(2"));
    free(md); ce_document_free(again); ce_document_free(d);
}

static CeDocument *original(void) {
    CeDocument *d = load("**original**");
    assert(ce_document_insert(d, 8, " saved")); ce_document_mark_saved(d);
    assert(ce_document_insert(d, ce_document_length(d), " redo") && ce_document_undo(d));
    return d;
}
static void rejected(CeDocument *d, const char *source, const char *why) {
    char *json = ce_document_export_json(d);
    const char *text = ce_document_text(d);
    uint64_t rev = ce_document_revision(d);
    assert(!ce_document_import(d, source, CE_FORMAT_MARKDOWN, error, sizeof error));
    assert(strstr(error, why));
    assert(ce_document_text(d) == text && ce_document_revision(d) == rev);
    char *after = ce_document_export_json(d);
    assert(json && after && !strcmp(json, after) && !ce_document_is_modified(d));
    assert(ce_document_can_undo(d) && ce_document_can_redo(d) && style(d, "original").marks == CE_MARK_BOLD);
    free(json); free(after);
}
static void bounds(void) {
    CeDocument *d = original();
    rejected(d, "bad\xed\xa0\x80", "UTF-8");
    rejected(d, "```\n\xf0\x9f", "UTF-8");
    char *large = malloc(CE_MARKDOWN_MAX_BYTES + 2);
    assert(large);
    memset(large, 'a', CE_MARKDOWN_MAX_BYTES); large[CE_MARKDOWN_MAX_BYTES] = 0;
    CeDocument *valid = load(large);
    assert(ce_document_length(valid) == CE_MARKDOWN_MAX_BYTES);
    ce_document_free(valid);
    memcpy(large + CE_MARKDOWN_MAX_BYTES, "x", 2);
    rejected(d, large, "16 MiB");
    /* Intraword underscores are plain text, independent of the JSON budget. */
    size_t plain = 2 * CE_MARKDOWN_MAX_VALUES;
    for (size_t i = 0; i < plain; i += 2) memcpy(large + i, "_x", 2);
    large[0] = 'x'; large[plain] = 0;
    valid = load(large);
    assert(ce_document_span_count(valid) == 1 && !strcmp(ce_document_text(valid), large));
    ce_document_free(valid); free(large);

    char quotes[130];
    memset(quotes, '>', sizeof quotes);
    quotes[30] = 0; /* doc + 30 quotes + paragraph, each with a content array */
    valid = load(quotes); ce_document_free(valid);
    quotes[30] = '>'; quotes[31] = 0; rejected(d, quotes, "nesting");
    quotes[31] = '>'; quotes[sizeof quotes - 1] = 0; rejected(d, quotes, "nesting");
    char nested_list[8192];
    size_t at = 0;
    for (size_t i = 0; i <= CE_MARKDOWN_MAX_DEPTH; ++i) {
        memset(nested_list + at, ' ', i * 2); at += i * 2;
        memcpy(nested_list + at, "- x\n", 4); at += 4;
    }
    nested_list[at] = 0; rejected(d, nested_list, "nesting");
    char long_note[CE_FOOTNOTE_MAX_BYTES + 16];
    memcpy(long_note, "[^n]: ", 6); memset(long_note + 6, 'n', CE_FOOTNOTE_MAX_BYTES + 1);
    long_note[CE_FOOTNOTE_MAX_BYTES + 7] = 0; rejected(d, long_note, "4096");

    /* doc = 3 values, empty heading with level = 5, rule = 2. */
    size_t headings = (CE_MARKDOWN_MAX_VALUES - 3) / 5, bytes = headings * 2;
    char *many = malloc(bytes + 9); assert(many);
    for (size_t i = 0; i < bytes; i += 2) memcpy(many + i, "#\n", 2);
    memcpy(many + bytes, "---\n", 5);
    valid = load(many);
    assert(ce_document_block_count(valid) == headings + 1);
    ce_document_free(valid);
    memcpy(many + bytes + 4, "---\n", 5); rejected(d, many, "250,000");
    free(many); ce_document_free(d);
}

typedef union { size_t size; long double alignment; void *pointer; } Allocation;
static size_t calls, fail_at, live, bytes_live;
static void *hook_malloc(size_t n) {
    if (++calls == fail_at) return NULL;
    Allocation *a = malloc(sizeof *a + n);
    if (!a) return NULL;
    a->size = n; bytes_live += n; ++live;
    return a + 1;
}
static void hook_free(void *p) {
    if (!p) return;
    Allocation *a = (Allocation *)p - 1;
    assert(live && bytes_live >= a->size);
    --live; bytes_live -= a->size; free(a);
}
static void allocation_failures(void) {
    const char *md = "# **head**\n\n> - 2) [*text*](https://example.com) and anchor[^1]  \n"
                     ">     wrap\n\n~~~c\n`x`\n~~~\n* * *\n\n%%draft%% ~~cut~~ `` ` ``\n\n"
                     "[^1]: first &amp; second\n    continued\n[^2]: extra";
    cJSON_Hooks hooks = {hook_malloc, hook_free}; cJSON_InitHooks(&hooks);
    CeDocument *d = original();
    calls = 0;
    assert(ce_document_import(d, md, CE_FORMAT_MARKDOWN, error, sizeof error));
    size_t allocations = calls;
    ce_document_free(d); assert(!live && !bytes_live);
    d = original();
    uint64_t revision = ce_document_revision(d);
    const char *text = ce_document_text(d);
    char *before = ce_document_export_json(d);
    size_t objects = live, bytes = bytes_live;
    for (size_t i = 1; i <= allocations; ++i) {
        calls = 0; fail_at = i;
        bool ok = ce_document_import(d, md, CE_FORMAT_MARKDOWN, error, sizeof error);
        fail_at = 0;
        if (ok || live != objects || bytes_live != bytes) fprintf(stderr, "allocation %zu/%zu\n", i, allocations);
        assert(!ok && *error && calls >= i && live == objects && bytes_live == bytes);
        assert(ce_document_revision(d) == revision && ce_document_text(d) == text);
        char *after = ce_document_export_json(d);
        assert(before && after && !strcmp(before, after)); free(after);
        assert(!ce_document_is_modified(d) && ce_document_can_undo(d) && ce_document_can_redo(d));
    }
    assert(ce_document_redo(d) && !strcmp(ce_document_text(d), "original saved redo"));
    free(before); ce_document_free(d); assert(!live && !bytes_live);
    cJSON_InitHooks(NULL);
    printf("Markdown import retained the document at all %zu allocation failures\n", allocations);
}
int main(void) {
    assert(CE_FORMAT_AUTO == 0 && CE_FORMAT_TEXT == 1 && CE_FORMAT_HTML == 2 && CE_FORMAT_JSON == 3);
    headings_and_breaks(); lists_and_quotes(); fences_and_rules(); inline_marks(); footnotes();
    bounds(); allocation_failures();
    return 0;
}
