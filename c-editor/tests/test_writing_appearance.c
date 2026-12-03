#include "writing_appearance.h"
#include "workspace_backup.h"
#include "bundle_archive.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char filename[]="appearance.json";
static void expect_defaults(CeWritingAppearance v) {
    assert(v.font_points==20 && !v.typewriter_band && !v.typewriter && !v.paragraph_focus && !v.sentence_focus && !v.sort_modified && !v.dark && !v.line_marker &&
           !v.column_width && !v.line_spacing);
}
static void remove_file(NoteStore *s) {
    NoteResult r=note_store_delete(s,filename);
    assert(r==NOTE_OK || r==NOTE_NOT_FOUND);
}
static void expect_bytes(NoteStore *s,const char *expected,size_t length) {
    char *bytes=NULL; size_t size=0;
    assert(note_store_read(s,filename,&bytes,&size)==NOTE_OK);
    assert(size==length && !memcmp(bytes,expected,size));
    note_store_free(bytes);
}

static void invalid_file(const char *root,NoteStore *control,const char *input,size_t size) {
    assert(note_store_upsert(control,filename,input,size)==NOTE_OK);
    CeAppearanceStore prefs={0};
    assert(!ce_appearance_open(&prefs,root) && !prefs.writable);
    expect_defaults(prefs.value);
    CeWritingAppearance next=prefs.value; next.dark=true;
    assert(!ce_appearance_save(&prefs,&next));
    expect_bytes(control,input,size);
    ce_appearance_close(&prefs);
}

static void test_recovery(const char *base,CeAppearanceStore *prefs) {
    NoteStore notes={0};
    assert(note_store_init(&notes,base)==NOTE_OK && note_store_upsert(&notes,"book.md","chapter",7)==NOTE_OK);
    note_store_destroy(&notes);
    char error[256],*relative=NULL,*staged=NULL,*active=NULL;
    unsigned char *zip=NULL; size_t size=0;
    assert(ce_workspace_backup(base,&zip,&size,error,sizeof error));
    CeBundle archive={0};
    assert(ce_bundle_read(zip,size,&archive,error,sizeof error));
    for(size_t i=0;i<archive.count;i++) assert(!strstr(archive.entries[i].name,"appearance.json"));
    ce_bundle_free(&archive);
    assert(ce_workspace_restore_stage(base,zip,size,&relative,&staged,error,sizeof error));
    free(zip);
    assert(ce_workspace_activate(base,relative,error,sizeof error) &&
        ce_workspace_resolve(base,&active,error,sizeof error) && !strcmp(staged,active));
    /* The caller keeps the originally selected root across activation. */
    assert(ce_appearance_open(prefs,base) && prefs->value.font_points==36 && prefs->value.dark);
    CeWritingAppearance next=prefs->value; next.typewriter_band=1;
    assert(ce_appearance_save(prefs,&next));
    assert(ce_workspace_activate(base,"",error,sizeof error) && ce_appearance_open(prefs,base));
    assert(prefs->value.typewriter_band==1 && prefs->value.dark);
    free(relative); free(staged); free(active);
}

int main(int argc,char **argv) {
    assert(argc==2);
    CeAppearanceStore a={0},b={0};
    NoteStore control={0};
    char other[2048],recovery[2048];
    snprintf(other,sizeof other,"%s-other",argv[1]);
    snprintf(recovery,sizeof recovery,"%s/.notelab-recovery",argv[1]);
    assert(note_store_init(&control,recovery)==NOTE_OK);
    remove_file(&control);
    assert(ce_appearance_open(&a,argv[1]) && a.writable);
    expect_defaults(a.value);
    assert(ce_appearance_equal(&a.value,&a.value) && !ce_appearance_equal(&a.value,NULL));
    assert(ce_appearance_save(&a,&a.value));
    char *bytes=NULL; size_t size=0;
    assert(note_store_read(&control,filename,&bytes,&size)==NOTE_NOT_FOUND);

    CeWritingAppearance next={.font_points=36,.typewriter_band=-1,.typewriter=true,.paragraph_focus=true,.dark=true,.line_marker=true,.column_width=-1,.line_spacing=1};
    assert(ce_appearance_save(&a,&next));
    assert(ce_appearance_open(&a,argv[1]) && a.value.dark && a.value.typewriter && a.value.paragraph_focus);
    assert(a.value.typewriter_band==-1 && a.value.font_points==36 && a.value.line_marker && a.value.column_width==-1 && a.value.line_spacing==1);
    assert(ce_appearance_open(&b,other)); remove_file(&b.sidecar);
    assert(ce_appearance_open(&b,other)); expect_defaults(b.value);
    next=b.value; next.font_points=14; next.typewriter_band=1;
    assert(ce_appearance_save(&b,&next) && ce_appearance_open(&b,other));
    assert(b.value.font_points==14 && b.value.typewriter_band==1 && !b.value.dark);
    assert(ce_appearance_open(&a,argv[1]) && a.value.font_points==36 && a.value.dark);

    /* Two windows can independently change theme and focus. The latest explicit
     * choice of focus unit survives an unrelated setting from the older view. */
    assert(ce_appearance_open(&b,argv[1]));
    next=a.value; next.paragraph_focus=false; next.sentence_focus=true;
    assert(ce_appearance_save(&a,&next));
    next=b.value; next.line_spacing=0; next.sort_modified=true;
    assert(ce_appearance_save(&b,&next) && ce_appearance_open(&a,argv[1]));
    assert(a.value.sentence_focus && !a.value.paragraph_focus && !a.value.line_spacing && a.value.sort_modified);
    next=a.value; next.paragraph_focus=true;
    assert(!ce_appearance_save(&a,&next));
    next.sentence_focus=false;
    assert(ce_appearance_save(&a,&next) && ce_appearance_open(&a,argv[1]));
    assert(a.value.paragraph_focus && !a.value.sentence_focus);
    test_recovery(argv[1],&a);

    /* Preserve extension keys and raw JSON values, including escapes, nested
     * separators, and a number that exceeds double precision. */
    const char extension[]="\"plug\\u0069n\":{\"future\":[9007199254740993,{\"v\":\"a,}\\\"b\"}]}";
    char json[512]; snprintf(json,sizeof json," { \"version\":1, %s,\"fontPoints\":22 } ",extension);
    assert(note_store_upsert(&control,filename,json,strlen(json))==NOTE_OK);
    assert(ce_appearance_open(&a,argv[1]) && a.value.font_points==22 && !a.value.line_marker);
    next=a.value; next.dark=true; assert(ce_appearance_save(&a,&next));
    assert(note_store_read(&control,filename,&bytes,&size)==NOTE_OK && strstr(bytes,extension));
    note_store_free(bytes);
    next.font_points=37; assert(!ce_appearance_save(&a,&next) && a.value.font_points==22 && !a.value.line_marker);
    next.font_points=19; next.typewriter_band=-2; assert(!ce_appearance_save(&a,&next));
    next=a.value; next.column_width=2; assert(!ce_appearance_save(&a,&next));
    next=a.value; next.line_spacing=-2; assert(!ce_appearance_save(&a,&next));
    /* A second window's change to another field survives an intervening save. */
    assert(ce_appearance_open(&b,argv[1]));
    next=b.value; next.paragraph_focus=true; next.column_width=1; assert(ce_appearance_save(&b,&next));
    next=a.value; next.typewriter=true; next.line_spacing=-1; assert(ce_appearance_save(&a,&next));
    assert(ce_appearance_open(&a,argv[1]) && a.value.paragraph_focus && a.value.typewriter && a.value.dark &&
           a.value.column_width==1 && a.value.line_spacing==-1);

    const char future[]="{\"version\":2,\"future\":true}";
    assert(note_store_upsert(&control,filename,future,sizeof future-1)==NOTE_OK);
    next=a.value; next.dark=false;
    assert(!ce_appearance_save(&a,&next) && a.value.dark);
    expect_bytes(&control,future,sizeof future-1);
    const char *bad[]={future,"{\"version\":1,\"sortByModified\":2}","{\"version\":1,\"sentenceFocus\":0}","{\"version\":1.0000000000000001}","{\"version\":1,\"typewriterBand\":1e-9999}","[]","{","{}","{\"version\":1,\"fontPoints\":13}",
        "{\"version\":1,\"columnWidth\":2}","{\"version\":1,\"lineSpacing\":1.0000000000000001}",
        "{\"version\":1,\"typewriterBand\":0.5}","{\"version\":1,\"paragraphFocus\":null}",
        "{\"version\":1,\"dark\":true,\"dark\":false}","{\"version\":1,\"typewriter\":1}","{\"version\":1,\"lineMarker\":[]}"};
    for(size_t i=0;i<sizeof bad/sizeof *bad;i++) invalid_file(argv[1],&control,bad[i],strlen(bad[i]));
    const char nul[]="{\"version\":1}\0{}"; invalid_file(argv[1],&control,nul,sizeof nul-1);
    char *huge=malloc(16385); assert(huge); memset(huge,' ',16385);
    invalid_file(argv[1],&control,huge,16385); free(huge);

    /* A valid file can have too little space for the updated known fields.
     * Encoding failure leaves its opaque extension and the old settings intact. */
    size_t limit=16384;
    char *full=malloc(limit+1); assert(full);
    const char prefix[]="{\"version\":1,\"extension\":\"";
    memcpy(full,prefix,sizeof prefix-1);
    memset(full+sizeof prefix-1,'x',limit-(sizeof prefix-1)-2);
    memcpy(full+limit-2,"\"}",3);
    assert(note_store_upsert(&control,filename,full,limit)==NOTE_OK && ce_appearance_open(&a,argv[1]));
    next=a.value; next.dark=true;
    assert(!ce_appearance_save(&a,&next) && !a.value.dark);
    expect_bytes(&control,full,limit); free(full);

    /* A non-directory root cannot turn the previous writable store into an
     * implicit fallback. The standalone file remains byte-identical. */
    const char valid[]="{\"version\":1}";
    assert(note_store_upsert(&control,filename,valid,sizeof valid-1)==NOTE_OK);
    char blocked[2304]; snprintf(blocked,sizeof blocked,"%s/%s",recovery,filename);
    assert(!ce_appearance_open(&a,blocked));
    expect_defaults(a.value); assert(!ce_appearance_save(&a,&next));
    expect_bytes(&control,valid,sizeof valid-1);

    ce_appearance_close(&a); ce_appearance_close(&b); note_store_destroy(&control);
    puts("Writing appearance defaults, isolation, reopen and extension/error preservation passed");
    return 0;
}
