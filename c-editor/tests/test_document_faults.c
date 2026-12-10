/* Test-only allocation interposition, including document index malloc/realloc.
 * Compiling the same implementation here avoids linker-specific --wrap tricks
 * and does not add process-global allocator configuration to the product. */
#include "document.h"
#include "cJSON.h"
#include <assert.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef union FaultAllocation {
    long double alignment;
    void *pointer;
    size_t size;
    unsigned char padding[32];
} FaultAllocation;
static size_t fault_calls, fault_at, fault_rejected, fault_live, fault_bytes, fault_reallocs;
static bool reject_allocation(void) {
    ++fault_calls;
    if (fault_at && fault_calls >= fault_at) { ++fault_rejected; return true; }
    return false;
}
static void *fault_malloc(size_t size) {
    if (reject_allocation() || size > SIZE_MAX - sizeof(FaultAllocation)) return NULL;
    FaultAllocation *p = malloc(sizeof *p + size);
    if (!p) return NULL;
    p->size = size; ++fault_live; fault_bytes += size; return p + 1;
}
static void fault_free(void *memory) {
    if (!memory) return;
    FaultAllocation *p = (FaultAllocation *)memory - 1;
    assert(fault_live && fault_bytes >= p->size);
    --fault_live; fault_bytes -= p->size; free(p);
}
static void *fault_calloc(size_t count, size_t size) {
    if (count && size > SIZE_MAX / count) return NULL;
    void *p = fault_malloc(count * size); if (p) memset(p, 0, count * size); return p;
}
static void *fault_realloc(void *memory, size_t size) {
    ++fault_reallocs;
    if (!memory) return fault_malloc(size);
    if (!size) { fault_free(memory); return NULL; }
    if (reject_allocation() || size > SIZE_MAX - sizeof(FaultAllocation)) return NULL;
    FaultAllocation *old = (FaultAllocation *)memory - 1;
    size_t before = old->size;
    FaultAllocation *p = realloc(old, sizeof *old + size); if (!p) return NULL;
    p->size = size; fault_bytes = fault_bytes - before + size; return p + 1;
}
#define malloc fault_malloc
#define calloc fault_calloc
#define realloc fault_realloc
#define free fault_free
#include "../src/document.c"
#undef malloc
#undef calloc
#undef realloc
#undef free

typedef enum Operation { APPLY, APPLY_EMPTY, UNDO, REDO, IMPORT_METADATA, TYPE_IN_RUN } Operation;
static const char *metadata_html =
    "<div data-type=\"notelabDocument\" data-citation-profile=\"apa\" data-citation-locale=\"zh-CN\">"
    "<div data-type=\"zoteroCitationBlock\" citationid=\"c1\" data-library-id=\"9007199254740993\" "
    "data-csl-json=\"{&quot;id&quot;:&quot;a&quot;}\" data-csl-render-json=\"{&quot;html&quot;:&quot;&lt;em&gt;x&lt;/em&gt;&quot;}\"></div>"
    "<div data-type=\"zoteroEndnoteSection\" style=\"apa\" entriesjson=\"[]\" data-csl-render-json=\"{}\" data-bibliography-mode=\"citations\"></div></div>";
static const char *replacement =
    "{\"type\":\"doc\",\"content\":[{\"type\":\"heading\",\"attrs\":{\"level\":2},"
    "\"content\":[{\"type\":\"text\",\"text\":\"Replacement text\",\"marks\":[{\"type\":\"bold\"}]}]},"
    "{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"citationId\":\"c1\",\"endnoteNumber\":7}}]}";
static CeDocument *prepared(void) {
    CeDocument *d = ce_document_new(); char error[256]; assert(d);
    assert(ce_document_import(d,"<p><em>Original</em></p>",CE_FORMAT_HTML,error,sizeof error));
    assert(ce_document_insert(d,ce_document_length(d)," saved")); ce_document_mark_saved(d);
    assert(ce_document_insert(d,ce_document_length(d)," redo")); assert(ce_document_undo(d));
    assert(!ce_document_is_modified(d) && ce_document_can_undo(d) && ce_document_can_redo(d));
    return d;
}
static CeDocument *prepared_large_undo(void) {
    char html[8192], error[256]; size_t used=0;
    for(size_t i=0;i<24;++i) {
        int n=snprintf(html+used,sizeof html-used,
            "<p>Long historical paragraph %zu: abcdefghijklmnopqrstuvwxyz "
            "ABCDEFGHIJKLMNOPQRSTUVWXYZ 0123456789 abcdefghijklmnopqrstuvwxyz.</p>",i);
        assert(n>0 && (size_t)n<sizeof html-used);used+=(size_t)n;
    }
    CeDocument *d=ce_document_new(),*small=prepared();assert(d);
    assert(ce_document_import(d,html,CE_FORMAT_HTML,error,sizeof error));
    char *json=ce_document_export_json(small);assert(json);ce_document_free(small);
    assert(ce_document_apply_json(d,json));fault_free(json);ce_document_mark_saved(d);
    assert(ce_document_insert(d,ce_document_length(d)," redo"));assert(ce_document_undo(d));
    /* Applying a small document replaces its caches as well. Restoring the
     * larger undo target must grow text, block and span storage even in the
     * former implementation that reused the current document's indexes. */
    assert(d->cblocks<24 && d->cspans<24 && d->text.cap<2048);
    return d;
}
static bool invoke(CeDocument *d, Operation operation) {
    switch(operation) {
        case APPLY: return ce_document_apply_json(d,replacement);
        case APPLY_EMPTY: return ce_document_apply_json(d,"{\"doc\":{\"type\":\"doc\"}}");
        case UNDO: return ce_document_undo(d);
        case REDO: return ce_document_redo(d);
        case IMPORT_METADATA: return ce_document_import(d,metadata_html,CE_FORMAT_HTML,NULL,0);
        case TYPE_IN_RUN: {
            CeDocument *candidate=ce_document_copy(d);
            bool ok=candidate && ce_document_insert(candidate,3,"潮🌊") && ce_document_commit_candidate(d,candidate);
            ce_document_free(candidate); return ok;
        }
    }
    return false;
}
static void sweep(Operation operation, bool large_undo) {
    CeDocument *d=large_undo?prepared_large_undo():prepared(); fault_calls=fault_reallocs=0;
    assert(invoke(d,operation)); size_t calls=fault_calls,reallocs=fault_reallocs;
    ce_document_free(d); assert(!fault_live && !fault_bytes);
    assert(reallocs); /* The candidate's text/spans/block indexes were exercised. */
    size_t repeated=0,failed_realloc=0;
    for(size_t failure=1;failure<=calls;++failure) {
        d=large_undo?prepared_large_undo():prepared(); char *json=ce_document_export_json(d),*html=ce_document_export_html(d);
        assert(json && html);
        const char *text=ce_document_text(d); CeStyle style=ce_document_style_at(d,1);
        size_t blocks=ce_document_block_count(d),spans=ce_document_span_count(d);
        uint64_t revision=ce_document_revision(d);
        size_t live=fault_live,bytes=fault_bytes;
        fault_calls=fault_rejected=fault_reallocs=0;fault_at=failure;
        bool ok=invoke(d,operation);fault_at=0;
        if(ok) fprintf(stderr,"operation %d unexpectedly succeeded at allocation %zu/%zu\n",operation,failure,calls);
        /* A failed private edit leaves even the live document's error alone. */
        assert(!ok && (operation==TYPE_IN_RUN || *ce_document_error(d)));
        assert(ce_document_revision(d)==revision);
        repeated+=fault_rejected>1;failed_realloc+=fault_reallocs!=0;
        assert(fault_live==live && fault_bytes==bytes);
        assert(ce_document_text(d)==text && ce_document_block_count(d)==blocks && ce_document_span_count(d)==spans);
        assert(ce_document_style_at(d,1).marks==style.marks);
        char *after=ce_document_export_json(d),*after_html=ce_document_export_html(d);
        assert(after && after_html && !strcmp(json,after) && !strcmp(html,after_html));
        assert(!ce_document_is_modified(d) && ce_document_can_undo(d) && ce_document_can_redo(d));
        assert(ce_document_redo(d) && !strcmp(ce_document_text(d),"Original saved redo"));
        assert(ce_document_undo(d) && !ce_document_is_modified(d));
        assert(ce_document_undo(d));
        if(large_undo) assert(ce_document_block_count(d)==24 && ce_document_length(d)>2048);
        else assert(!strcmp(ce_document_text(d),"Original"));
        fault_free(json);fault_free(html);fault_free(after);fault_free(after_html);ce_document_free(d);
        assert(!fault_live && !fault_bytes);
    }
    printf("document operation %d%s: %zu sticky allocation failures, %zu repeated failures, %zu paths reaching index allocation passed\n",
        operation,large_undo?" (large history)":"",calls,repeated,failed_realloc);
}
static void sweep_metadata_export(void) {
    char error[256]; CeDocument *d=ce_document_new(); assert(d);
    assert(ce_document_import(d,metadata_html,CE_FORMAT_HTML,error,sizeof(error)));
    char *before=ce_document_export_json(d); assert(before); const char *text=ce_document_text(d);
    fault_calls=0; char *expected=ce_document_export_html(d); assert(expected); size_t calls=fault_calls;
    for(size_t failure=1;failure<=calls;++failure) {
        size_t live=fault_live,bytes=fault_bytes; fault_calls=fault_rejected=0; fault_at=failure;
        char *result=ce_document_export_html(d); fault_at=0;
        assert(!result && fault_rejected && fault_live==live && fault_bytes==bytes);
        assert(ce_document_text(d)==text && !ce_document_is_modified(d));
        char *after=ce_document_export_json(d),*html=ce_document_export_html(d);
        assert(after && html && !strcmp(before,after) && !strcmp(expected,html)); fault_free(after); fault_free(html);
    }
    fault_free(before); fault_free(expected); ce_document_free(d); assert(!fault_live && !fault_bytes);
    printf("document metadata HTML export: %zu sticky allocation failures passed\n",calls);
}
static void sweep_exact_json_export(void) {
    const char *source="{\"type\":\"doc\",\"custom\":4503599627370501,"
        "\"content\":[{\"type\":\"paragraph\",\"attrs\":{\"custom\":-4503599627370501},"
        "\"content\":[{\"type\":\"text\",\"text\":\"Original\"}]}]}";
    CeDocument *d=ce_document_new(); assert(d);
    assert(ce_document_import(d,source,CE_FORMAT_JSON,NULL,0));
    fault_calls=0; char *before=ce_document_export_json(d); assert(before);
    size_t calls=fault_calls; const char *text=ce_document_text(d);
    assert(strstr(before,"\"custom\":4503599627370501") && strstr(before,"\"custom\":-4503599627370501"));
    for(size_t failure=1;failure<=calls;++failure) {
        size_t live=fault_live,bytes=fault_bytes;
        fault_calls=fault_rejected=0; fault_at=failure;
        char *result=ce_document_export_json(d); fault_at=0;
        assert(!result && fault_rejected && fault_live==live && fault_bytes==bytes);
        assert(ce_document_text(d)==text && !ce_document_is_modified(d));
        assert(!ce_document_can_undo(d) && !ce_document_can_redo(d));
        char *after=ce_document_export_json(d); assert(after && !strcmp(before,after)); fault_free(after);
    }
    fault_free(before); ce_document_free(d); assert(!fault_live && !fault_bytes);
    printf("document exact-integer JSON export: %zu sticky allocation failures passed\n",calls);
}
static void check_idle_dirty(CeDocument *d,bool expected) {
    size_t calls=fault_calls,rejected=fault_rejected,bytes=fault_bytes;
    fault_at=calls+1;
    for(int i=0;i<1000;i++) assert(ce_document_is_modified(d)==expected);
    fault_at=0;
    assert(fault_calls==calls && fault_rejected==rejected && fault_bytes==bytes);
}
/* Print the tree and each original block separately. Neither reference uses
 * the JSON offsets returned to the layout. */
static void check_indexed_json(CeDocument *d,const char *snapshot,const CeJsonRange *ranges) {
    char *root=ce_csl_json_print_exact_with_limit(d->root,CE_JSON_OUTPUT_LIMIT);
    assert(root && snapshot && !strcmp(root,snapshot));
    size_t previous=0,length=strlen(root);
    for(size_t i=0;i<ce_document_block_count(d);i++) {
        char *block=ce_csl_json_print_exact_with_limit(ce_document_block_node(d,i),CE_JSON_OUTPUT_LIMIT);
        char *exported=ce_document_block_json(d,i);
        assert(block && ranges && previous<=ranges[i].start && ranges[i].start<ranges[i].end && ranges[i].end<=length);
        assert(exported && !strcmp(block,exported));
        assert(strlen(block)==ranges[i].end-ranges[i].start && !memcmp(snapshot+ranges[i].start,block,strlen(block)));
        fault_free(exported); cJSON_free(block); previous=ranges[i].end;
    }
    cJSON_free(root);
}
static void check_current_ranges(CeDocument *d) {
    CeJsonRange *ranges=NULL;
    char *snapshot=ce_document_export_indexed_json(d,&ranges);
    check_indexed_json(d,snapshot,ranges);
    fault_free(snapshot); fault_free(ranges);
}
static size_t sweep_indexed_export(CeDocument *d) {
    CeJsonRange *ranges=NULL;
    fault_calls=0;
    char *indexed=ce_document_export_indexed_json(d,&ranges);
    size_t calls=fault_calls;
    check_indexed_json(d,indexed,ranges);
    fault_free(indexed); fault_free(ranges);
    for(size_t failure=1;failure<=calls;failure++) {
        size_t live=fault_live,bytes=fault_bytes;
        CeJsonRange sentinel={0}; ranges=&sentinel;
        fault_calls=fault_rejected=0; fault_at=failure;
        indexed=ce_document_export_indexed_json(d,&ranges); fault_at=0;
        assert(!indexed && ranges==&sentinel && fault_rejected && fault_live==live && fault_bytes==bytes);
        check_current_ranges(d);
    }
    return calls;
}
static void test_dirty_savepoint(void) {
    const char *saved="{\"type\":\"doc\",\"legacy\":4503599627370501,"
        "\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"same\"}]}]}";
    const char *other="{\"type\":\"doc\",\"legacy\":4503599627370502,"
        "\"content\":[{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"same\"}]}]}";
    CeDocument *d=ce_document_new(); assert(d && ce_document_import(d,saved,CE_FORMAT_JSON,NULL,0));
    check_idle_dirty(d,false);
    assert(ce_document_insert(d,4,"文")); check_idle_dirty(d,true);
    assert(ce_document_delete(d,4,7)); check_idle_dirty(d,false);
    assert(ce_document_undo(d)); check_idle_dirty(d,true);
    assert(ce_document_redo(d)); check_idle_dirty(d,false);
    assert(ce_document_apply_json(d,other) && !strcmp(ce_document_text(d),"same")); check_idle_dirty(d,true);
    assert(ce_document_undo(d)); check_idle_dirty(d,false);
    assert(ce_document_redo(d)); check_idle_dirty(d,true);
    ce_document_mark_saved(d); check_idle_dirty(d,false);
    assert(ce_document_apply_json(d,saved)); check_idle_dirty(d,true);
    assert(ce_document_undo(d)); check_idle_dirty(d,false);
    ce_document_free(d); assert(!fault_live && !fault_bytes);

    /* Fail the final export allocation after an in-place style change. The
     * same persistent OOM also prevents reconstruction of the original tree. */
    d=ce_document_new(); assert(d);
    fault_calls=0; assert(ce_document_set_alignment(d,0,0,"center")); size_t last=fault_calls;
    ce_document_free(d); d=ce_document_new(); assert(d);
    fault_calls=fault_rejected=0; fault_at=last;
    assert(!ce_document_set_alignment(d,0,0,"center")); fault_at=0;
    assert(fault_rejected>=2); check_idle_dirty(d,true);
    char *actual=ce_document_export_json(d); assert(actual && strstr(actual,"center"));
    /* The failed reconstruction also exercises indexed export from a tree
     * without a completed snapshot, including OOM and successful retries. */
    sweep_indexed_export(d);
    /* No snapshot survived the failed edit. Preparing a new savepoint may
     * still fail, and must leave the previous one and its revision intact. */
    uint64_t revision=ce_document_revision(d);
    fault_at=fault_calls+1; ce_document_mark_saved(d); fault_at=0;
    assert(ce_document_revision(d)==revision); check_idle_dirty(d,true);
    fault_free(actual); ce_document_free(d); assert(!fault_live && !fault_bytes);
}
static void sweep_constructor(void) {
    fault_calls=0;
    CeDocument *d=ce_document_new(); assert(d);
    size_t calls=fault_calls;
    assert(ce_document_block_count(d)==1 && !ce_document_length(d));
    assert(!ce_document_is_modified(d) && !ce_document_can_undo(d));
    ce_document_free(d); assert(!fault_live && !fault_bytes);
    for(size_t failure=1;failure<=calls;++failure) {
        fault_calls=fault_rejected=0; fault_at=failure;
        d=ce_document_new(); fault_at=0;
        if(d || !fault_rejected || fault_live || fault_bytes)
            fprintf(stderr,"constructor failure %zu/%zu: returned=%d rejected=%zu live=%zu bytes=%zu\n",failure,calls,d!=NULL,fault_rejected,fault_live,fault_bytes);
        assert(!d && fault_rejected && !fault_live && !fault_bytes);
    }
    printf("document constructor: %zu sticky allocation failures leave no live allocations\n",calls);
}
static void sweep_copy_and_ranges(bool dirty) {
    const char *source="{\"type\":\"doc\",\"custom\":4503599627370501,\"content\":["
        "{\"type\":\"blockquote\",\"content\":[{\"type\":\"paragraph\",\"content\":["
        "{\"type\":\"text\",\"text\":\"潮\\\"\",\"marks\":[{\"type\":\"italic\"}]}]}]},"
        "{\"type\":\"futureWidget\",\"attrs\":{\"type\":\"paragraph\",\"n\":71}}]}";
    CeDocument *d=ce_document_new();
    assert(d && ce_document_import(d,source,CE_FORMAT_JSON,NULL,0));
    if(dirty) assert(ce_document_insert(d,0,"A"));
    char *expected=ce_document_export_json(d);
    assert(expected);
    fault_calls=0;
    CeDocument *clone=ce_document_copy(d);
    size_t copies=fault_calls;
    assert(clone && !ce_document_is_modified(clone) && !ce_document_can_undo(clone));
    assert(ce_document_style_at(clone,0).marks==CE_MARK_ITALIC);
    assert(ce_document_insert(clone,0,"B") && ce_document_undo(clone) && !ce_document_is_modified(clone));
    char *actual=ce_document_export_json(clone); assert(actual && !strcmp(expected,actual));
    fault_free(actual); ce_document_free(clone);

    size_t exports=sweep_indexed_export(d);
    const char *text=ce_document_text(d);
    size_t live=fault_live,bytes=fault_bytes;
    for(size_t failure=1;failure<=copies;++failure) {
        fault_calls=0; fault_at=failure;
        clone=ce_document_copy(d); fault_at=0;
        assert(!clone && fault_live==live && fault_bytes==bytes);
    }
    assert(text==ce_document_text(d) && ce_document_is_modified(d)==dirty && ce_document_can_undo(d)==dirty);
    actual=ce_document_export_json(d); assert(actual && !strcmp(expected,actual));
    fault_free(expected); fault_free(actual); ce_document_free(d);
    assert(!fault_live && !fault_bytes);
    printf("document copy and indexed export (%s): %zu allocation failures passed\n",dirty?"dirty":"saved",copies+exports);
}
static void check_snapshot(CeDocument *d,const char *expected) {
    char *exported=ce_document_export_json(d),*fresh=print_owned(d->root);
    assert(exported && fresh && !strcmp(exported,fresh) && !strcmp(fresh,expected));
    fault_free(exported); fault_free(fresh);
    check_current_ranges(d);
}
static void test_nested_snapshot_ranges(void) {
    const char *source=" { \"type\" : \"doc\", \"legacy\":{\"type\":\"paragraph\",\"n\":4503599627370501,"
        "\"}\\\"{\":[true,null,[],[[{},[{},false]]],\"\\\\\\\"}{\"]},\n"
        "\"content\" : [ {\"type\":\"orderedList\",\"attrs\":{\"start\":9},\"content\":[{\"type\":\"listItem\",\"content\":["
        "{\"type\":\"paragraph\",\"content\":[{\"type\":\"text\",\"text\":\"潮\\\"\\t}\\\\side\"}]},"
        "{\"type\":\"bulletList\",\"content\":[{\"type\":\"listItem\",\"content\":[{\"type\":\"paragraph\"}]}]}]}]},"
        "{\"type\":\"zoteroCitationBlock\",\"attrs\":{\"citationId\":\"c1\",\"note\":\"[\\\"key\\\"]\\n河\"}},"
        "{\"type\":\"image\",\"attrs\":{\"src\":\"notelab-asset:a.png\",\"future\":[{\"type\":\"paragraph\"}]}},"
        "{\"type\":\"futureWidget\",\"attrs\":{\"text\":\"{\\\"content\\\":[]}\"}} ] } ";
    CeDocument *doc=ce_document_new();
    assert(doc && ce_document_apply_json(doc,source) && ce_document_block_count(doc)==5);
    char *original=ce_document_export_json(doc);
    assert(original && strcmp(original,source) && strstr(original,"4503599627370501"));
    check_snapshot(doc,original); ce_document_mark_saved(doc); check_snapshot(doc,original);
    CeDocument *clone=ce_document_copy(doc); assert(clone);
    check_snapshot(clone,original);
    CeJsonRange *ranges=NULL;
    char *held=ce_document_export_indexed_json(doc,&ranges); assert(held && ranges);
    assert(ce_document_move_block(doc,4,2));
    CeBlockInfo block;
    assert(ce_document_block_info(doc,2,&block) && block.kind==CE_BLOCK_UNKNOWN);
    check_current_ranges(doc);
    assert(ce_document_undo(doc) && doc->indexed_snapshot); check_snapshot(doc,original);
    assert(ce_document_redo(doc) && doc->indexed_snapshot); check_current_ranges(doc);
    /* The previously exported allocations remain usable after the source dies. */
    ce_document_free(doc); check_indexed_json(clone,held,ranges);
    fault_free(held); fault_free(ranges);
    CeDocument *live=prepared();
    ce_document_take_import(live,clone); ce_document_free(clone);
    check_snapshot(live,original);
    fault_free(original); ce_document_free(live);
    assert(!fault_live && !fault_bytes);
}
static void test_candidate_commit(void) {
    CeDocument *live=prepared(),*candidate=ce_document_copy(live);
    char *original=ce_document_export_json(live);
    assert(original && candidate && ce_document_insert(candidate,0,"潮"));
    char *first=ce_document_export_json(candidate);
    const char *text=ce_document_text(live);
    uint64_t revision=ce_document_revision(live);
    size_t allocations=fault_live,bytes=fault_bytes;
    /* A clean live note still needs independent bytes for its undo record. */
    fault_at=fault_calls+1;
    assert(!ce_document_commit_candidate(live,candidate));
    fault_at=0;
    assert(ce_document_text(live)==text && ce_document_revision(live)==revision);
    assert(ce_document_can_undo(live) && ce_document_can_redo(live));
    assert(allocations==fault_live && bytes==fault_bytes);
    check_snapshot(live,original); check_snapshot(candidate,first);
    assert(ce_document_commit_candidate(live,candidate)); ce_document_free(candidate);
    assert(!ce_document_can_redo(live)); check_snapshot(live,first);

    candidate=ce_document_copy(live);
    assert(candidate && ce_document_insert(candidate,0,"汐"));
    char *second=ce_document_export_json(candidate);
    text=ce_document_text(candidate);
    /* All storage needed for this dirty-to-dirty commit already exists. */
    size_t calls=fault_calls; fault_at=calls+1;
    assert(ce_document_commit_candidate(live,candidate) && fault_calls==calls);
    fault_at=0; ce_document_free(candidate);
    assert(ce_document_text(live)==text); check_snapshot(live,second);
    assert(ce_document_undo(live)); check_snapshot(live,first);

    candidate=ce_document_new();
    assert(candidate && ce_document_apply_json(candidate,first));
    text=ce_document_text(live); revision=ce_document_revision(live);
    assert(ce_document_commit_candidate(live,candidate)); ce_document_free(candidate);
    assert(ce_document_text(live)==text && ce_document_revision(live)==revision && ce_document_can_redo(live));
    assert(ce_document_redo(live)); check_snapshot(live,second);
    assert(ce_document_undo(live) && ce_document_undo(live) && !ce_document_is_modified(live));
    check_snapshot(live,original);
    assert(ce_document_redo(live) && ce_document_is_modified(live));
    char *snapshot=live->current;
    calls=fault_calls; fault_at=calls+1;
    ce_document_mark_saved(live); fault_at=0;
    assert(fault_calls==calls && live->saved==snapshot);
    check_snapshot(live,first);
    assert(!ce_document_is_modified(live) && !live->current);
    fault_free(first); fault_free(second); fault_free(original); ce_document_free(live);
    assert(!fault_live && !fault_bytes);
}
int main(void) {
    cJSON_Hooks hooks={fault_malloc,fault_free};cJSON_InitHooks(&hooks);
    sweep_constructor(); test_dirty_savepoint(); test_candidate_commit(); test_nested_snapshot_ranges();
    sweep_copy_and_ranges(false); sweep_copy_and_ranges(true);
    sweep(APPLY,false);sweep(APPLY_EMPTY,false);sweep(UNDO,false);sweep(REDO,false);sweep(UNDO,true);
    sweep(IMPORT_METADATA,false);sweep(TYPE_IN_RUN,false);sweep_metadata_export();sweep_exact_json_export();
    cJSON_InitHooks(NULL);
    puts("document apply/undo/redo retain content, borrowed indexes, histories and savepoint under persistent OOM");return 0;
}
