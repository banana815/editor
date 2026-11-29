#include "manuscript_internal.h"
#include "document_internal.h"
#include "writing_internal.h"
#include "csl_json.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char *text; size_t size; } Diagnostic;
static bool problem(Diagnostic e,const char *message) {
    if(e.text && e.size) snprintf(e.text,e.size,"%s",message);
    return false;
}
static cJSON *field(const cJSON *n,const char *key) { return cJSON_GetObjectItemCaseSensitive(n,key); }
static bool kind(const cJSON *n,const char *type) {
    const cJSON *v=field(n,"type");
    return cJSON_IsString(v) && !strcmp(v->valuestring,type);
}
static bool attach(cJSON *parent,const char *key,cJSON *child,Diagnostic e) {
    if(child && (key?cJSON_AddItemToObject(parent,key,child):cJSON_AddItemToArray(parent,child))) return true;
    cJSON_Delete(child); return problem(e,"Out of memory assembling manuscript");
}
static cJSON *shell(const cJSON *source,Diagnostic e) {
    cJSON *result=cJSON_CreateObject();
    if(!result) { problem(e,"Out of memory copying block attributes"); return NULL; }
    const cJSON *v;
    cJSON_ArrayForEach(v,source) {
        cJSON *copy=!strcmp(v->string,"content")?cJSON_CreateArray():cJSON_Duplicate(v,true);
        if(!attach(result,v->string,copy,e)) { cJSON_Delete(result); return NULL; }
    }
    return result;
}
static char *bounded_json(const cJSON *root,Diagnostic e) {
    char *json=ce_csl_json_print_exact(root);
    if(!json) problem(e,"Manuscript exceeds 16 MiB or cannot be serialized");
    return json;
}
static cJSON *validated_tree(const CeDocument *doc,Diagnostic e) {
    char *json=bounded_json(ce_document_root(doc),e);
    cJSON *tree=NULL;
    if(json) ce_csl_json_parse_strict(json,strlen(json),&tree,e.text,e.size);
    cJSON_free(json); return tree;
}
static CeDocument *document_from_tree(const cJSON *tree,Diagnostic e) {
    char *json=bounded_json(tree,e);
    cJSON *checked=NULL;
    if(!json) return NULL;
    bool ok=ce_csl_json_parse_strict(json,strlen(json),&checked,e.text,e.size);
    cJSON_Delete(checked);
    CeDocument *doc=ok?ce_document_new():NULL;
    if(ok && !doc) problem(e,"Out of memory creating manuscript");
    if(doc && !ce_document_import(doc,json,CE_FORMAT_JSON,e.text,e.size)) { ce_document_free(doc); doc=NULL; }
    cJSON_free(json); return doc;
}

/* Only ancestors of the cut are split. Whole siblings, including invisible
 * extension nodes, move to exactly one side. The path uses content indexes
 * so the split can run on an independently validated copy of the source. */
typedef struct { size_t index[129],depth; } CutPath;
static bool find_cut(const cJSON *node,const cJSON *target,CutPath *path,size_t depth) {
    if(node==target) { path->depth=depth; return true; }
    if(depth>=sizeof path->index/sizeof path->index[0]) return false;
    size_t i=0;
    const cJSON *child;
    cJSON_ArrayForEach(child,field(node,"content")) {
        path->index[depth]=i++;
        if(find_cut(child,target,path,depth+1)) return true;
    }
    return false;
}
static bool continue_numbering(cJSON *list,size_t skipped,Diagnostic e) {
    if(!skipped || !kind(list,"orderedList")) return true;
    cJSON *attrs=field(list,"attrs");
    if(!attrs) attrs=cJSON_AddObjectToObject(list,"attrs");
    if(!attrs) return problem(e,"Out of memory retaining list numbering");
    cJSON *start=field(attrs,"start");
    double n=start?start->valuedouble:1;
    if((start && !cJSON_IsNumber(start)) || floor(n)!=n || fabs(n)>9007199254740991.0 ||
       n>9007199254740991.0-(double)skipped) return problem(e,"Cannot preserve ordered list numbering");
    cJSON_DeleteItemFromObjectCaseSensitive(attrs,"start");
    return attach(attrs,"start",cJSON_CreateNumber(n+(double)skipped),e);
}
/* left is private. Transfer existing siblings into right without cloning
 * subtrees. NULL on either side means the entire node belongs on the other. */
static bool partition(cJSON **left,cJSON **right,const CutPath *path,size_t depth,
                      size_t at,size_t length,Diagnostic e) {
    cJSON *node=*left;
    if(depth==path->depth) {
        if(!at) { *right=node; *left=NULL; return true; }
        if(at==length) return true;
        if(!kind(node,"text")) return problem(e,"Cannot split inside an atomic node");
        *right=cJSON_Duplicate(node,true);
        if(!*right) return problem(e,"Out of memory splitting marked text");
        char *suffix=field(*right,"text")->valuestring;
        memmove(suffix,suffix+at,length-at+1);
        field(node,"text")->valuestring[at]=0;
        return true;
    }
    *right=shell(node,e);
    if(!*right) return false;
    cJSON *a=field(node,"content"),*b=field(*right,"content");
    size_t index=path->index[depth];
    cJSON *pivot=cJSON_GetArrayItem(a,(int)index),*tail=NULL;
    if(!pivot) return problem(e,"Manuscript block index changed");
    cJSON *next=pivot->next,*head=pivot;
    if(!partition(&head,&tail,path,depth+1,at,length,e)) { cJSON_Delete(tail); return false; }
    if(!head) {
        cJSON_DetachItemViaPointer(a,pivot);
        if(tail!=pivot) cJSON_Delete(pivot);
    }
    if(tail && !attach(b,NULL,tail,e)) return false;
    size_t skipped=index+(tail==NULL);
    while(next) {
        cJSON *moving=next; next=next->next;
        if(!attach(b,NULL,cJSON_DetachItemViaPointer(a,moving),e)) return false;
    }
    if(b->child && !continue_numbering(*right,skipped,e)) return false;
    if(depth && !a->child) *left=NULL;
    else if(depth && !b->child) {
        cJSON_Delete(*right); *right=NULL;
    }
    return true;
}

bool ce_manuscript_split(const CeDocument *doc,size_t offset,CeDocument **first,CeDocument **second,
                         char *error,size_t size) {
    Diagnostic e={error,size};
    if(error && size) *error=0;
    if(first) *first=NULL;
    if(second) *second=NULL;
    if(!doc || !first || !second || first==second || offset>ce_document_length(doc))
        return problem(e,"Invalid manuscript split offset or outputs");
    cJSON *left=validated_tree(doc,e),*right=NULL;
    if(!left) return false;
    bool ok=true;
    if(!offset || offset==ce_document_length(doc)) {
        right=shell(left,e); ok=right!=NULL;
        if(!offset) { cJSON *tmp=left; left=right; right=tmp; }
    } else {
        size_t start=0,end=0;
        const cJSON *target=ce_document_cut_node(doc,offset,&start,&end);
        CutPath path={0};
        ok=target && find_cut(ce_document_root(doc),target,&path,0);
        if(!ok) problem(e,"Split requires a UTF-8 boundary outside an atomic block");
        else ok=partition(&left,&right,&path,0,offset-start,end-start,e);
    }
    CeDocument *a=ok?document_from_tree(left,e):NULL,*b=a?document_from_tree(right,e):NULL;
    cJSON_Delete(left); cJSON_Delete(right);
    if(!b) { ce_document_free(a); return false; }
    *first=a; *second=b; return true;
}

typedef struct {
    cJSON *root;
    size_t values,string_bytes,comparison_work;
} ManuscriptBuilder;
/* Bound the growing live tree as sheets arrive. The final strict serializer
 * also charges syntax, escaping and numbers against the exact byte budget. */
static bool charge(ManuscriptBuilder *m,const cJSON *node,Diagnostic e) {
    if(++m->values>CE_CSL_INPUT_MAX_NODES) return problem(e,"Manuscript exceeds 250,000 JSON values");
    size_t bytes=(node->string?strlen(node->string):0)+(cJSON_IsString(node)?strlen(node->valuestring):0);
    if(bytes>CE_CSL_INPUT_MAX_BYTES-m->string_bytes) return problem(e,"Manuscript exceeds 16 MiB");
    m->string_bytes+=bytes;
    const cJSON *child;
    cJSON_ArrayForEach(child,node) if(!charge(m,child,e)) return false;
    return true;
}
static bool merge_fields(ManuscriptBuilder *m,cJSON *to,cJSON *from,bool root,Diagnostic e) {
    for(cJSON *v=from->child;v;) {
        cJSON *next=v->next;
        if(!root || strcmp(v->string,"content")) {
            cJSON *existing=to->child;
            while(existing && strcmp(existing->string,v->string)) {
                if(++m->comparison_work>8000000) return problem(e,"Manuscript metadata comparison limit exceeded");
                existing=existing->next;
            }
            if(!existing) {
                if(!charge(m,v,e)) return false;
                cJSON_DetachItemViaPointer(from,v);
                if(!attach(to,v->string,v,e)) return false;
            } else if(cJSON_IsObject(v) && cJSON_IsObject(existing)) {
                if(!merge_fields(m,existing,v,false,e)) return false;
            } else if(!ce_document_json_equal(existing,v,&m->comparison_work)) {
                if(e.text && e.size) snprintf(e.text,e.size,"Incompatible manuscript metadata: %s",v->string);
                return false;
            }
        }
        v=next;
    }
    return true;
}
static bool append_sheet(ManuscriptBuilder *m,const CeDocument *doc,CeManuscriptDivider divider,Diagnostic e) {
    if(!doc) return problem(e,"Missing manuscript sheet");
    cJSON *tree=validated_tree(doc,e);
    if(!tree) return false;
    if(!m->root) { m->root=tree; return charge(m,tree,e); }
    cJSON *to=field(m->root,"content"),*from=field(tree,"content");
    bool ok=merge_fields(m,m->root,tree,true,e);
    if(ok && divider) {
        cJSON *rule=cJSON_CreateObject();
        ok=rule && cJSON_AddStringToObject(rule,"type",divider==CE_DIVIDER_PAGE?"pageBreak":"horizontalRule") && charge(m,rule,e);
        if(ok) ok=attach(to,NULL,rule,e);
        else { cJSON_Delete(rule); if(!e.text || !e.size || !*e.text) problem(e,"Cannot create sheet divider"); }
    }
    while(ok && from->child) {
        cJSON *block=from->child;
        ok=charge(m,block,e) && attach(to,NULL,cJSON_DetachItemViaPointer(from,block),e);
    }
    cJSON_Delete(tree); return ok;
}
static CeDocument *finish_manuscript(ManuscriptBuilder *m,Diagnostic e) {
    if(!m->root) {
        CeDocument *blank=ce_document_new();
        if(!blank) problem(e,"Out of memory creating an empty manuscript");
        return blank;
    }
    if(!ce_document_citations_unique(m->root,e.text,e.size)) return NULL;
    return document_from_tree(m->root,e);
}
bool ce_manuscript_merge(const CeManuscriptPart *parts,size_t count,bool divider,CeDocument **out,
                         char *error,size_t size) {
    Diagnostic e={error,size};
    if(error && size) *error=0;
    if(out) *out=NULL;
    if(!out || (count && !parts) || count>CE_CSL_INPUT_MAX_NODES) return problem(e,"Invalid manuscript parts");
    ManuscriptBuilder m={0};
    bool ok=true;
    for(size_t i=0;ok && i<count;i++) ok=append_sheet(&m,parts[i].doc,divider?CE_DIVIDER_RULE:CE_DIVIDER_NONE,e);
    if(ok) *out=finish_manuscript(&m,e);
    cJSON_Delete(m.root); return *out!=NULL;
}
CeDocument *ce_manuscript_read_sheet(NoteStore *notes,const char *name,char *error,size_t size) {
    char *data=NULL,detail[256]=""; size_t length=0;
    CeDocument *doc=NULL;
    if(note_store_read_bounded(notes,name,CE_CSL_INPUT_MAX_BYTES,&data,&length)!=NOTE_OK)
        snprintf(detail,sizeof detail,"%s",notes->error);
    else if(memchr(data,0,length)) snprintf(detail,sizeof detail,"Sheet contains binary NUL");
    else {
        /* Check the raw JSON envelope before a legacy import can unwrap it
         * or allocate an index for a sheet outside the manuscript bounds. */
        const char *p=data+strspn(data," \t\r\n");
        cJSON *checked=NULL;
        bool valid=(*p!='{' && *p!='[') || ce_csl_json_parse_strict(data,length,&checked,detail,sizeof detail);
        cJSON_Delete(checked);
        if(valid) {
            doc=ce_document_new();
            if(!doc) snprintf(detail,sizeof detail,"Out of memory reading sheet");
            else if(!ce_document_import(doc,data,CE_FORMAT_AUTO,detail,sizeof detail)) { ce_document_free(doc); doc=NULL; }
        }
    }
    note_store_free(data);
    if(!doc && error && size) snprintf(error,size,"%s: %s",name,detail);
    return doc;
}
void ce_manuscript_compiled_free(CeCompiledManuscript *m) {
    if(m) { ce_document_free(m->doc); *m=(CeCompiledManuscript){0}; }
}
bool ce_manuscript_compile_divided_group(NoteStore *notes,const CeWritingStore *store,const char *folder,bool recursive,
                                 CeManuscriptDivider divider,const char *open_name,const CeDocument *open_doc,
                                 CeCompiledManuscript *out,char *error,size_t size) {
    Diagnostic e={error,size};
    if(error && size) *error=0;
    if(!notes || !store || !store->ready || !folder || !out) return problem(e,"Invalid manuscript workspace");
    NoteList files={0};
    if(note_store_list(notes,&files)!=NOTE_OK) return problem(e,notes->error);
    WritingArticleRow *rows=files.count?calloc(files.count,sizeof *rows):NULL;
    bool ok=true;
    if(files.count && !rows) ok=problem(e,"Out of memory sorting sheets");
    CeCompiledManuscript result={0};
    CeWritingStore reader=*store; /* article_get writes only its diagnostic buffer */
    for(size_t i=0;ok && i<files.count;i++) {
        CeArticleInfo info;
        if(!ce_writing_article_get(&reader,files.names[i],&info)) { ok=problem(e,reader.error); break; }
        bool matches=recursive?ce_writing_folder_matches(info.folder,folder):!strcmp(info.folder,folder);
        if(!matches) continue;
        if(info.material) ++result.skipped_material_sheets;
        else rows[result.included_sheets++]=(WritingArticleRow){i,info.order,info.pinned};
    }
    if(result.included_sheets>1) qsort(rows,result.included_sheets,sizeof *rows,ce_writing_compare_rows);
    ManuscriptBuilder m={0};
    for(size_t i=0;ok && i<result.included_sheets;i++) {
        const char *name=files.names[rows[i].index];
        CeDocument *disk=NULL;
        const CeDocument *doc=open_doc;
        if(!open_name || !open_doc || strcmp(name,open_name)) doc=disk=ce_manuscript_read_sheet(notes,name,error,size);
        ok=doc && append_sheet(&m,doc,divider,e);
        ce_document_free(disk);
    }
    if(ok) result.doc=finish_manuscript(&m,e);
    cJSON_Delete(m.root); free(rows); note_store_list_free(&files);
    if(!result.doc) return false;
    result.stats=ce_writing_stats(ce_document_text(result.doc),ce_document_length(result.doc));
    ce_manuscript_compiled_free(out); *out=result; return true;
}
bool ce_manuscript_compile_group(NoteStore *notes,const CeWritingStore *store,const char *folder,bool recursive,
                                 bool divider,const char *open_name,const CeDocument *open_doc,
                                 CeCompiledManuscript *out,char *error,size_t size) {
    return ce_manuscript_compile_divided_group(notes,store,folder,recursive,divider?CE_DIVIDER_RULE:CE_DIVIDER_NONE,
                                              open_name,open_doc,out,error,size);
}
