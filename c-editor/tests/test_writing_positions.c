#include "writing_positions.h"
#include "workspace_backup.h"
#include "bundle_archive.h"
#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void remove_state(NoteStore *control) {
    NoteResult r=note_store_delete(control,"positions.json");
    assert(r==NOTE_OK || r==NOTE_NOT_FOUND);
}
static void replace(NoteStore *control,const char *json) {
    assert(note_store_upsert(control,"positions.json",json,strlen(json))==NOTE_OK);
}
static void unchanged(NoteStore *control,const char *expected) {
    char *bytes=NULL; size_t size=0;
    assert(note_store_read_limited(control,"positions.json",32768,&bytes,&size)==NOTE_OK);
    assert(size==strlen(expected) && !memcmp(bytes,expected,size));
    note_store_free(bytes);
}
static CeWritingPosition example(void) {
    const char *text="Writing 笔记。"; size_t length=strlen(text);
    return (CeWritingPosition){.fingerprint=ce_positions_fingerprint(text,length),.length=length,
        .cursor=4,.highlight1=7,.highlight2=4,.anchor=0,.anchor_delta=-21.375f,
        .manual=true,.trailing=true,.caret_visible=false};
}
static void test_mru(CeWritingPositions *s,NoteStore *control,const char *root) {
    CeWritingPosition p=example(); remove_state(control);
    assert(ce_positions_open(s,root) && !ce_positions_active(s) && !s->dirty && ce_positions_flush(s));
    char *json=NULL; size_t size=0;
    assert(note_store_read(control,"positions.json",&json,&size)==NOTE_NOT_FOUND);
    for(int i=0;i<18;i++) {
        char name[32]; snprintf(name,sizeof name,"稿 %02d.json",i);
        p.anchor_delta=(float)i-4.5f; assert(ce_positions_remember(s,name,&p));
    }
    assert(s->count==16 && !ce_positions_find(s,"稿 00.json") && !ce_positions_find(s,"稿 01.json"));
    assert(!strcmp(ce_positions_active(s),"稿 17.json"));
    const CeWritingPosition *last=ce_positions_find(s,"稿 02.json"); assert(last);
    assert(ce_positions_remember(s,s->entries[15].name,last)); /* aliased arguments survive rotation */
    assert(!strcmp(ce_positions_active(s),"稿 02.json"));
    assert(s->entries[0].position.anchor_delta==-2.5f && ce_positions_flush(s) && !s->dirty);
    assert(!ce_positions_remember(s,ce_positions_active(s),&s->entries[0].position) && !s->dirty);
    ce_positions_close(s);
    assert(ce_positions_open(s,root) && s->count==16 && !strcmp(ce_positions_active(s),"稿 02.json"));
    const CeWritingPosition *saved=ce_positions_find(s,"稿 02.json");
    assert(saved && saved->manual && saved->trailing && !saved->caret_visible && saved->anchor_delta==-2.5f);
    assert(saved->cursor==p.cursor && saved->highlight1==p.highlight1 && saved->highlight2==p.highlight2);
    assert(saved->fingerprint==p.fingerprint && saved->fingerprint!=ce_positions_fingerprint("writing 笔记。",p.length));
    ce_positions_forget(s,"absent.md"); assert(!s->dirty);
    ce_positions_forget(s,ce_positions_active(s)); assert(s->count==15 && !strcmp(ce_positions_active(s),"稿 17.json"));
    assert(ce_positions_flush(s) && ce_positions_open(s,root) && !ce_positions_find(s,"稿 02.json"));
}
static void test_limits(CeWritingPositions *s,NoteStore *control,const char *root) {
    CeWritingPosition p=example(),bad=p;
    assert(!ce_positions_remember(s,"../foo.json",&p));
    bad.anchor_delta=NAN; assert(!ce_positions_remember(s,"foo.json",&bad));
    bad=p; bad.cursor=(int)p.length+1; assert(!ce_positions_remember(s,"foo.json",&bad));
    bad=p; bad.highlight2=-1;assert(!ce_positions_remember(s,"foo.json",&bad));
    bad=p; bad.length=(size_t)INT_MAX+1;assert(!ce_positions_remember(s,"foo.json",&bad));
    assert(!s->dirty);
    const char *future="{\"version\":2,\"unrecognized\":true}";
    replace(control,future);
    assert(!ce_positions_open(s,root) && !s->count && !s->writable);
    assert(ce_positions_remember(s,"local.json",&p) && !ce_positions_flush(s) && s->dirty);
    unchanged(control,future);

    const char *broken[]={"{","{\"version\":1,\"articles\":[{}]}","{\"version\":1,\"articles\":42}"};
    for(size_t i=0;i<sizeof broken/sizeof broken[0];i++) {
        replace(control,broken[i]); assert(!ce_positions_open(s,root) && !s->count && s->writable);
        unchanged(control,broken[i]);
        assert(ce_positions_remember(s,"local.json",&p) && ce_positions_flush(s));
        assert(ce_positions_open(s,root) && !strcmp(ce_positions_active(s),"local.json"));
    }
    char large[32769]; memset(large,'a',sizeof large);
    assert(note_store_upsert(control,"positions.json",large,sizeof large)==NOTE_OK);
    char *bytes=NULL; size_t size=0;
    assert(note_store_read_limited(control,"positions.json",32768,&bytes,&size)!=NOTE_OK && bytes==NULL && !size);
    assert(!ce_positions_open(s,root) && !s->writable && !s->count);
    assert(ce_positions_remember(s,"local.json",&p) && !ce_positions_flush(s));
    assert(note_store_read_limited(control,"positions.json",sizeof large,&bytes,&size)==NOTE_OK && size==sizeof large);
    note_store_free(bytes);
    remove_state(control);
}
static void test_malformed_entries(CeWritingPositions *s,NoteStore *control,const char *root) {
    const char *row="{\"name\":\"draft.md\",\"fingerprint\":\"0123456789abcdef\",\"length\":5,"
        "\"cursor\":5,\"highlight1\":-1,\"highlight2\":-1,\"anchor\":2,\"anchorDelta\":0.5,"
        "\"trailing\":false,\"manual\":true,\"caretVisible\":false}";
    char json[4096];
    snprintf(json,sizeof json,"{\"version\":1,\"articles\":[%s,%s]}",row,row);
    replace(control,json);
    assert(!ce_positions_open(s,root) && !s->count); unchanged(control,json);
    const char *invalid[]={"\"length\":5","\"fingerprint\":\"0","\"highlight2\":-1","\"anchorDelta\":0.5"};
    const char *replacements[]={"\"length\":2","\"fingerprint\":\"z","\"highlight2\":2","\"anchorDelta\":1e12"};
    for(size_t i=0;i<sizeof invalid/sizeof invalid[0];i++) {
        const char *value=strstr(row,invalid[i]); assert(value);
        snprintf(json,sizeof json,"{\"version\":1,\"articles\":[%.*s%s%s]}",
            (int)(value-row),row,replacements[i],value+strlen(invalid[i]));
        replace(control,json); assert(!ce_positions_open(s,root) && !s->count); unchanged(control,json);
    }
    remove_state(control);
}
static void test_write_failure(CeWritingPositions *s,NoteStore *control,const char *root,const char *control_path) {
    CeWritingPosition p=example(),q=p; q.cursor=2;
    assert(ce_positions_open(s,root) && ce_positions_remember(s,"draft.md",&p) && ce_positions_flush(s));
    char *original=NULL; size_t len=0;
    assert(note_store_read(control,"positions.json",&original,&len)==NOTE_OK);
    assert(ce_positions_remember(s,"draft.md",&q));
    /* Simulate losing the backing store between capture and explicit flush. */
    note_store_destroy(&s->sidecar);
    assert(!ce_positions_flush(s) && s->dirty && ce_positions_find(s,"draft.md")->cursor==2);
    unchanged(control,original); note_store_free(original);
    assert(note_store_init(&s->sidecar,control_path)==NOTE_OK && ce_positions_flush(s));
    assert(ce_positions_open(s,root) && ce_positions_find(s,"draft.md")->cursor==2);
}
static void test_backup(NoteStore *notes,CeWritingPositions *s,const char *root) {
    CeWritingPosition p=example(); assert(ce_positions_open(s,root));
    char dir[2048]; snprintf(dir,sizeof dir,"%s/.notelab-writing",root);
    const char *catalog="{\"version\":1,\"articles\":{},\"folders\":[],\"untouched\":true}"; NoteStore metadata={0};
    assert(note_store_init(&metadata,dir)==NOTE_OK);
    assert(note_store_upsert(&metadata,"catalog.json",catalog,strlen(catalog))==NOTE_OK);
    note_store_destroy(&metadata);
    assert(note_store_upsert(notes,"例子.json","draft",5)==NOTE_OK);
    assert(ce_positions_remember(s,"例子.json",&p) && ce_positions_flush(s));
    NoteList list={0}; assert(note_store_list(notes,&list)==NOTE_OK && list.count==1);
    assert(!strcmp(list.names[0],"例子.json")); note_store_list_free(&list);
    unsigned char *archive=NULL; size_t len=0; char error[256]; CeBundle bundle={0};
    assert(ce_workspace_backup(root,&archive,&len,error,sizeof error));
    assert(ce_bundle_read(archive,len,&bundle,error,sizeof error));
    bool found=false,catalog_found=false;
    for(size_t i=0;i<bundle.count;i++) {
        const CeBundleEntry *entry=&bundle.entries[i];
        assert(!strstr(entry->name,"positions.json"));
        if(!strcmp(entry->name,"workspace/例子.json")) found=entry->size==5 && !memcmp(entry->data,"draft",5);
        if(!strcmp(entry->name,"workspace/.notelab-writing/catalog.json"))
            catalog_found=entry->size==strlen(catalog) && !memcmp(entry->data,catalog,entry->size);
    }
    assert(found && catalog_found); ce_bundle_free(&bundle); free(archive);
}
int main(int argc,char **argv) {
    assert(argc==2);
    assert(ce_positions_fingerprint("",0)==UINT64_C(0xcbf29ce484222325));
    assert(ce_positions_fingerprint("hello",5)==UINT64_C(0xa430d84680aabd0b));
    char path[2048]; snprintf(path,sizeof path,"%s/.notelab-recovery",argv[1]);
    NoteStore notes={0},control={0}; CeWritingPositions s={0};
    assert(note_store_init(&notes,argv[1])==NOTE_OK && note_store_init(&control,path)==NOTE_OK);
    test_mru(&s,&control,argv[1]);
    test_limits(&s,&control,argv[1]);
    test_malformed_entries(&s,&control,argv[1]);
    test_write_failure(&s,&control,argv[1],path);
    test_backup(&notes,&s,argv[1]);
    /* A regular file cannot act as a workspace. Caret state remains usable. */
    snprintf(path,sizeof path,"%s/例子.json",argv[1]);
    CeWritingPosition p=example();
    assert(!ce_positions_open(&s,path) && ce_positions_remember(&s,"local.md",&p) && !ce_positions_flush(&s));
    ce_positions_close(&s); note_store_destroy(&control); note_store_destroy(&notes);
    puts("workspace writing positions passed"); return 0;
}
