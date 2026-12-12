#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "workspace_backup.h"
#include "bundle_archive.h"
#include "note_store.h"
#include "publish_styles.h"
#include "writing_store.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif
static void create(const char *root,const char *name,const char *value){NoteStore s={0};assert(note_store_init(&s,root)==NOTE_OK);assert(note_store_create(&s,name,value,strlen(value))==NOTE_OK);note_store_destroy(&s);}
static void equal(const char *root,const char *name,const char *expected){NoteStore s={0};char *data=NULL;size_t size=0;assert(note_store_init(&s,root)==NOTE_OK);assert(note_store_read(&s,name,&data,&size)==NOTE_OK&&size==strlen(expected)&&!memcmp(data,expected,size));free(data);note_store_destroy(&s);}
static const char catalog[]="{\"version\":1,\"folders\":[\"书稿\",\"书稿/卷一\"],\"groupGoals\":{\"书稿\":{\"goal\":50,\"extra\":true}},"
    "\"articles\":{\"article.json\":{\"folder\":\"书稿/卷一\",\"order\":-42,\"tags\":\"写作\",\"synopsis\":\"一行\\nRésumé\","
    "\"material\":true,\"goal\":20,\"goalUnit\":1,\"goalMode\":2,\"goalDeadline\":1888888888,\"future\":[1,2]}}}";
static const char sessions[]="{ \"version\":1,\"days\":{\"1970-01-01\":{\"chars\":5,\"words\":2,\"sessions\":1}},\"extra\":true }";
static const char prefs[]="{\"version\":1,\"fontSize\":21,\"lineHeightPct\":160,\"columnWidth\":700,\"theme\":2,\"inlineMarkdown\":false,\"customStyle\":\"proof\",\"extra\":42}";
static const char stylesheet[]="/* 校样 */\r\nh1 { color: navy; }\n";
static const char filters[]="{ \"version\":1,\"future\":4503599627370501,\"filters\":[{\"name\":\"参考资料\",\"folder\":\"书稿\","
    "\"includeTags\":\"#写作\",\"excludeTags\":\"归档\",\"materialMode\":2,\"status\":1,\"keyword\":\"résumé\",\"future\":[true]}] }";
static void check_writing_data(const char *restored) {
    char path[2400]; snprintf(path,sizeof path,"%s/.notelab-writing",restored);
    equal(path,"catalog.json",catalog); equal(path,"sessions.json",sessions); equal(path,"preferences.json",prefs);
    equal(path,"filters.json",filters);
    CeWritingStore store={0}; CeArticleInfo info; CeWritingPrefs p; CeWritingHistorySummary h;
    assert(ce_writing_store_open(&store,restored) && ce_writing_article_get(&store,"article.json",&info));
    assert(info.material && info.goal==20 && info.goal_unit==1 && info.goal_mode==2 && info.goal_deadline==1888888888);
    assert(!strcmp(info.synopsis,"一行\nRésumé") && info.order==-42);
    CeGroupGoal goal; CeSmartFilter f;
    assert(ce_writing_dashboard_goal_get(&store,"书稿",&goal) && goal.goal==50);
    assert(ce_writing_filter_count(&store)==1 && ce_writing_filter_get(&store,0,&f) && !strcmp(f.name,"参考资料"));
    assert(ce_writing_filter_matches(&f,"article.json",&info));
    assert(ce_writing_prefs_get(&store,&p) && p.font_size==21 && p.theme==CE_PAPER_THEME_SAGE && !p.inline_markdown);
    char *css=NULL;
    assert(!strcmp(p.custom_style,"proof") && ce_publish_style_load(restored,p.custom_style,&css,NULL,0));
    assert(css && !strcmp(css,stylesheet)); free(css);
    assert(ce_writing_session_summary(&store,0,&h) && h.today_chars==5 && h.today_words==2 && h.current_streak==1);
    ce_writing_store_close(&store);
}
static void reject_member(const char *root,const char *active,const char *member,const char *bytes,size_t length) {
    const char marker[]="{\"format\":\"NoteLab workspace\",\"version\":1}";
    CeBundleEntry entries[]={{"notelab-backup.json",(const unsigned char *)marker,sizeof marker-1},
                             {member,(const unsigned char *)bytes,length}};
    char error[256],*relative=NULL,*stage=NULL,*selected=NULL;
    unsigned char *zip=NULL; size_t size=0;
    assert(ce_bundle_write(entries,2,&zip,&size,error,sizeof error));
    assert(!ce_workspace_restore_stage(root,zip,size,&relative,&stage,error,sizeof error) && *error && !relative && !stage);
    assert(ce_workspace_resolve(root,&selected,error,sizeof error) && !strcmp(selected,active));
    free(selected); free(zip);
}
static void test_invalid_writing_data(const char *root,const char *valid_active) {
    const char *names[]={"catalog.json","preferences.json","sessions.json","filters.json","filters.json","preferences.json"};
    const char *valid[]={catalog,prefs,sessions,filters,filters,prefs};
    const char *invalid[]={"{\"version\":1,\"folders\":[],\"articles\":{\"article.json\":{\"goalUnit\":3}}}",
        "{\"fontSize\":100}", "{\"version\":1,\"days\":[]}","{broken","{\"version\":1,\"filters\":[{\"name\":\"x\",\"materialMode\":3}]}",
        "{\"customStyle\":\"../outside\"}"};
    char path[2400],error[256]; snprintf(path,sizeof path,"%s/.notelab-writing",root);
    NoteStore files={0}; assert(note_store_init(&files,path)==NOTE_OK);
    for(size_t i=0;i<sizeof names/sizeof *names;i++) {
        assert(note_store_save(&files,names[i],invalid[i],strlen(invalid[i]))==NOTE_OK);
        unsigned char *zip=NULL; size_t size=0;
        assert(!ce_workspace_backup(root,&zip,&size,error,sizeof error) && !zip && !size);
        equal(path,names[i],invalid[i]);
        assert(note_store_save(&files,names[i],valid[i],strlen(valid[i]))==NOTE_OK);
        char member[100]; snprintf(member,sizeof member,"workspace/.notelab-writing/%s",names[i]);
        reject_member(root,valid_active,member,invalid[i],strlen(invalid[i]));
    }
    note_store_destroy(&files);
}
static void test_invalid_styles(const char *root,const char *active) {
    const char *member="workspace/.notelab-writing/styles/unselected.css";
    char path[2400],error[256];
    snprintf(path,sizeof path,"%s/.notelab-writing/styles",root);
    NoteStore styles={0}; assert(note_store_open_existing(&styles,path)==NOTE_OK);
    char *large=malloc(CE_PUBLISH_CSS_MAX_BYTES+1); assert(large);
    memset(large,' ',CE_PUBLISH_CSS_MAX_BYTES+1);
    const char *bad[]={"@import 'x.css';","a\0b",large};
    size_t lengths[]={strlen(bad[0]),3,CE_PUBLISH_CSS_MAX_BYTES+1};
    for(size_t i=0;i<3;i++) {
        assert(note_store_write_css(&styles,"unselected.css",bad[i],lengths[i])==NOTE_OK);
        unsigned char sentinel,*zip=&sentinel; size_t size=9;
        assert(!ce_workspace_backup(root,&zip,&size,error,sizeof error) && strstr(error,"unselected.css") && zip==&sentinel && size==9);
        reject_member(root,active,member,bad[i],lengths[i]);
    }
    free(large); note_store_destroy(&styles);
    assert(ce_publish_style_save(root,"unselected","",error,sizeof error));
    reject_member(root,active,"workspace/.notelab-writing/styles/.css","p{}",3);
    reject_member(root,active,"workspace/.NOTELAB-WRITING/STYLES/proof.CSS",bad[0],lengths[0]);
}
static void test_legacy_backup(const char *base) {
    const char *marker="{\"format\":\"NoteLab workspace\",\"version\":1}";
    const char *flat="{\"version\":1,\"folders\":[\"草稿\"],\"articles\":{\"old.md\":{\"folder\":\"草稿\"}}}";
    CeBundleEntry members[]={{"notelab-backup.json",(unsigned char *)marker,strlen(marker)},
        {"workspace/old.md",(unsigned char *)"legacy",6},{"workspace/.notelab-writing/catalog.json",(unsigned char *)flat,strlen(flat)}};
    unsigned char *zip=NULL; size_t size=0; char error[256],*relative=NULL,*root=NULL;
    assert(ce_bundle_write(members,3,&zip,&size,error,sizeof error));
    assert(ce_workspace_restore_stage(base,zip,size,&relative,&root,error,sizeof error));
    CeWritingStore s={0}; CeArticleInfo info;
    assert(ce_writing_store_open(&s,root) && ce_writing_article_get(&s,"old.md",&info) && !info.order && !strcmp(info.folder,"草稿"));
    assert(!ce_writing_filter_count(&s) && ce_writing_folder_count(&s)==1);
    char *missing=NULL; assert(note_store_read(&s.catalog_store,"filters.json",&missing,&size)==NOTE_NOT_FOUND);
    ce_writing_store_close(&s); free(zip); free(relative); free(root);
}
int main(int argc,char **argv){assert(argc>=2);char root[2048],child[2300],error[256]={0};
#ifdef _WIN32
    unsigned long pid=GetCurrentProcessId();
#else
    unsigned long pid=(unsigned long)getpid();
#endif
    snprintf(root,sizeof root,"%s/recovery-%lu-%lld",argv[1],pid,(long long)time(NULL));create(root,"article.json","{\"type\":\"doc\",\"content\":[]}");snprintf(child,sizeof child,"%s/.notelab-writing/versions",root);create(child,"first.json","{\"unknown\":\"retained\"}");snprintf(child,sizeof child,"%s/.notelab-writing/trash",root);create(child,"deleted.json","exact deleted bytes");snprintf(child,sizeof child,"%s/.notelab-library",root);create(child,"cache.json","library bytes");
    const char *asset="0000000000000000000000000000000000000000000000000000000000000000.png";const unsigned char pixels[]={0,1,255,0,42};NoteStore assets={0};snprintf(child,sizeof child,"%s/.notelab-writing/assets",root);assert(note_store_init(&assets,child)==NOTE_OK);assert(note_store_create_asset(&assets,asset,pixels,sizeof pixels)==NOTE_OK);note_store_destroy(&assets);
    snprintf(child,sizeof child,"%s/private/.notelab-restored",root);create(child,"unknown.json","unknown nested data");
    snprintf(child,sizeof child,"%s/.notelab-writing",root);
    create(child,"catalog.json",catalog); create(child,"sessions.json",sessions); create(child,"preferences.json",prefs);
    create(child,"filters.json",filters); test_legacy_backup(root);
    assert(ce_publish_style_save(root,"proof",stylesheet,error,sizeof error));
    assert(ce_publish_style_save(root,"unselected","",error,sizeof error));
    unsigned char *zip=NULL;size_t size=0;assert(ce_workspace_backup(root,&zip,&size,error,sizeof error));CeBundle b={0};assert(ce_bundle_read(zip,size,&b,error,sizeof error)&&b.count==13);ce_bundle_free(&b);
    char *selected=NULL;assert(ce_workspace_resolve(root,&selected,error,sizeof error)&&!strcmp(selected,root));free(selected);
    char *relative=NULL,*restored=NULL;assert(ce_workspace_restore_stage(root,zip,size,&relative,&restored,error,sizeof error));equal(restored,"article.json","{\"type\":\"doc\",\"content\":[]}");snprintf(child,sizeof child,"%s/.notelab-writing/versions",restored);equal(child,"first.json","{\"unknown\":\"retained\"}");snprintf(child,sizeof child,"%s/.notelab-writing/trash",restored);equal(child,"deleted.json","exact deleted bytes");snprintf(child,sizeof child,"%s/.notelab-library",restored);equal(child,"cache.json","library bytes");
    snprintf(child,sizeof child,"%s/.notelab-writing/assets",restored);assert(note_store_init(&assets,child)==NOTE_OK);char *asset_data=NULL;size_t asset_size=0;assert(note_store_read_asset(&assets,asset,&asset_data,&asset_size)==NOTE_OK&&asset_size==sizeof pixels&&!memcmp(asset_data,pixels,sizeof pixels));free(asset_data);note_store_destroy(&assets);snprintf(child,sizeof child,"%s/private/.notelab-restored",restored);equal(child,"unknown.json","unknown nested data");
    assert(ce_workspace_activate(root,relative,error,sizeof error));assert(ce_workspace_resolve(root,&selected,error,sizeof error)&&!strcmp(selected,restored));free(selected);
    check_writing_data(restored);
    test_invalid_writing_data(root,restored);
    test_invalid_styles(root,restored);
    assert(!ce_workspace_activate(root,"../bad",error,sizeof error));assert(ce_workspace_resolve(root,&selected,error,sizeof error)&&!strcmp(selected,restored));free(selected);
    zip[40]^=1;char *r=NULL,*p=NULL;assert(!ce_workspace_restore_stage(root,zip,size,&r,&p,error,sizeof error)&&!r&&!p);assert(ce_workspace_resolve(root,&selected,error,sizeof error)&&!strcmp(selected,restored));free(selected);zip[40]^=1;
    unsigned char *again=NULL;size_t again_size=0;assert(ce_workspace_backup(root,&again,&again_size,error,sizeof error));assert(ce_bundle_read(again,again_size,&b,error,sizeof error)&&b.count==13);ce_bundle_free(&b);free(again);
    assert(ce_workspace_activate(root,"",error,sizeof error));assert(ce_workspace_resolve(root,&selected,error,sizeof error)&&!strcmp(selected,root));free(selected);equal(root,"article.json","{\"type\":\"doc\",\"content\":[]}");
    assert(!ce_workspace_activate(root,".notelab-restored/missing",error,sizeof error));assert(ce_workspace_resolve(root,&selected,error,sizeof error)&&!strcmp(selected,root));free(selected);
    /* A file cannot be treated as a parent directory; validation precedes any
     * restoration writes and preserves the original root selection. */
    CeBundleEntry invalid[]={{"notelab-backup.json",(const unsigned char *)"wrong manifest",14}};unsigned char *bad=NULL;size_t bad_size=0;assert(ce_bundle_write(invalid,1,&bad,&bad_size,error,sizeof error));r=p=NULL;assert(!ce_workspace_restore_stage(root,bad,bad_size,&r,&p,error,sizeof error)&&!r&&!p);free(bad);
    snprintf(child,sizeof child,"%s/link.json",root);
#ifdef _WIN32
    char target[2300];snprintf(target,sizeof target,"%s/article.json",root);bool linked=CreateSymbolicLinkA(child,target,2)!=0;
#else
    bool linked=symlink("article.json",child)==0;
#endif
    if(linked){again=(unsigned char *)1;again_size=9;assert(!ce_workspace_backup(root,&again,&again_size,error,sizeof error)&&again==(void *)1&&again_size==9);
#ifdef _WIN32
        assert(DeleteFileA(child));
#else
        assert(unlink(child)==0);
#endif
    }else puts("Symlink creation unavailable on this host; POSIX CI covers no-follow rejection");
    /* Binary assets and empty files preserve NULs exactly through the core ZIP. */
    free(relative);free(restored);free(zip);puts("Workspace snapshot, staged recovery, persistent activation and failure preservation passed");return 0;}
