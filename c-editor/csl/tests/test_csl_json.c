#include "csl_json.h"
#include <assert.h>
#include <float.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char error[256];
static size_t cases;
static void accepted(cJSON **out,const char *text,size_t size) {
    if(!ce_csl_json_parse_strict(text,size,out,error,sizeof(error))) { fprintf(stderr,"strict JSON: %s\n",error); assert(0); }
    assert(ce_csl_json_validate_tree_strict(*out)); ++cases;
}
static void rejected(cJSON **out,const char *text,size_t size) {
    cJSON *old=*out;
    char *before=cJSON_PrintUnformatted(old); assert(before);
    assert(!ce_csl_json_parse_strict(text,size,out,error,sizeof(error)) && error[0] && *out==old);
    char *after=cJSON_PrintUnformatted(*out); assert(after && !strcmp(before,after));
    cJSON_free(before); cJSON_free(after); ++cases;
}
static void test_values(void) {
    cJSON *out=NULL;
    const char *good[]={"null","true","false","0","-0","12.5e+2","1e-999","[]","{}","\"\"",
        " \t{\"空\":\"中文🙂\",\"escaped\":\"\\b\\f\\n\\r\\t\\/\\\\\\\"\",\"pair\":\"\\ud83d\\ude42\"}\r\n",
        "{\"a\":1,\"A\":2}","{\"é\":1,\"é\":2}","[{},null,{\"nested\":[true,0]}]"};
    for(size_t i=0;i<sizeof(good)/sizeof(*good);++i) accepted(&out,good[i],strlen(good[i]));
    accepted(&out,"12.5e+2",7); assert(cJSON_IsNumber(out) && out->valuedouble==1250);
    const char *bad[]={""," ","{","[1,]","{\"a\":1,}","[1 2]","true false","//comment\n0","/*x*/0",
        "NaN","Infinity","-Infinity","+1","01","-01",".1","1.","1e","1e+","0x10","1e309","-1e9999",
        "{\"x\":1,\"x\":2}","{\"a\":1,\"\\u0061\":2}","[{\"x\":1,\"x\":2}]",
        "{\"\":1,\"\":2}","\"\\u0000\"","\"\\ud800\"","\"\\udc00\"","\"\\ud800\\u0061\"",
        "\"\\x41\"","\"line\nbreak\"","\"unterminated","\"bad\\","\xef\xbb\xbf{}"};
    for(size_t i=0;i<sizeof(bad)/sizeof(*bad);++i) rejected(&out,bad[i],strlen(bad[i]));
    const unsigned char invalid[][7]={{'"',0xc0,0x80,'"',0},{'"',0xed,0xa0,0x80,'"',0},
        {'"',0xf4,0x90,0x80,0x80,'"',0},{'"',0x80,'"',0},{'"',0xc2,'"',0},{'"',0xf0,0x9f,0,'"',0}};
    const size_t lengths[]={4,5,6,3,3,5};
    for(size_t i=0;i<sizeof(lengths)/sizeof(*lengths);++i) rejected(&out,(const char *)invalid[i],lengths[i]);
    const char nul[]={'{','}',0,'x'}; rejected(&out,nul,sizeof(nul));
    /* The counted buffer is deliberately not NUL-terminated, with forbidden
     * bytes outside its declared region. No strlen or implicit lookahead. */
    const char bounded[]={'[','1',']','x',0}; accepted(&out,bounded,3); assert(cJSON_GetArraySize(out)==1);
    char *exact=malloc(3); assert(exact); memcpy(exact,"123",3); accepted(&out,exact,3); free(exact);
    assert(cJSON_IsNumber(out) && out->valuedouble==123);
    cJSON *old=out; assert(!ce_csl_json_parse_strict(NULL,0,&out,NULL,0) && out==old);
    assert(!ce_csl_json_parse_strict("{}",2,NULL,error,sizeof(error)) && error[0]);
    cJSON_Delete(out);
}
static void test_limits(void) {
    cJSON *out=NULL; accepted(&out,"null",4);
    char nesting[259];
    for(size_t depth=128;depth<=129;++depth) {
        memset(nesting,'[',depth); nesting[depth]='0'; memset(nesting+depth+1,']',depth);
        if(depth==128) accepted(&out,nesting,2*depth+1); else rejected(&out,nesting,2*depth+1);
        cJSON *tree=cJSON_ParseWithLength(nesting,2*depth+1); assert(tree);
        assert(ce_csl_json_validate_tree_strict(tree)==(depth==128)); cJSON_Delete(tree);
    }
    size_t max=CE_CSL_INPUT_MAX_BYTES;
    char *large=malloc(max+1); assert(large); memset(large,'x',max+1); large[0]='"'; large[max-1]='"';
    accepted(&out,large,max); assert(cJSON_IsString(out) && strlen(out->valuestring)==max-2);
    /* Do not serialize a 16 MiB old tree for each subsequent failure. */
    large[max-1]='x'; large[max]='"';
    cJSON *tree=cJSON_ParseWithLength(large,max+1); assert(tree);
    assert(!ce_csl_json_validate_tree_strict(tree)); cJSON_Delete(tree);
    accepted(&out,"null",4); rejected(&out,large,max+1); free(large);
    size_t elements=CE_CSL_INPUT_MAX_NODES-1,bytes=elements*2+1;
    char *nodes=malloc(bytes+2); assert(nodes); nodes[0]='[';
    for(size_t i=0;i<elements;++i) { nodes[1+2*i]='0'; nodes[2+2*i]=','; }
    nodes[bytes-1]=']'; accepted(&out,nodes,bytes); assert((size_t)cJSON_GetArraySize(out)==elements);
    accepted(&out,"null",4); nodes[bytes-1]=','; nodes[bytes]='0'; nodes[bytes+1]=']'; rejected(&out,nodes,bytes+2);
    tree=cJSON_ParseWithLength(nodes,bytes+2); assert(tree);
    assert(!ce_csl_json_validate_tree_strict(tree)); cJSON_Delete(tree);
    free(nodes); cJSON_Delete(out);
}
static void test_number_fidelity(void) {
    const char *exact[]={"{}","[null,true,\"1.5\"]","0","-0.0","0e-9999","1.00","12.5e2",
        "9007199254740991","-9007199254740991","900719925474099100e-2"};
    const char *inexact[]={"1.5","1.0000000000000001","0.9999999999999999999","1e-9999",
        "-1e-9999","9007199254740992","9007199254740993","-9007199254740992",
        "9007199254740991.1","[1,{\"unknown\":1.0000000000000001}]"};
    cJSON *tree=NULL;
    for(size_t group=0;group<2;group++) {
        const char *const *values=group?inexact:exact;
        size_t count=group?sizeof inexact/sizeof *inexact:sizeof exact/sizeof *exact;
        for(size_t i=0;i<count;i++) {
            bool result=group==0?false:true;
            assert(ce_csl_json_parse_strict_with_numbers(values[i],strlen(values[i]),&tree,&result,error,sizeof error));
            assert(result==(group==0)); ++cases;
        }
    }
    for(size_t i=0;i<2;i++) {
        bool result=i!=0,prior=result; cJSON *old=tree;
        assert(!ce_csl_json_parse_strict_with_numbers("[1,]",4,&tree,&result,error,sizeof error));
        assert(result==prior && tree==old); ++cases;
    }
    cJSON_Delete(tree);
}
static void test_extended_limit(void) {
    size_t length=CE_CSL_INPUT_MAX_BYTES+2;
    char *json=malloc(length); assert(json); memset(json,'x',length); json[0]=json[length-1]='"';
    cJSON *tree=NULL; accepted(&tree,"null",4); cJSON *original=tree;
    assert(!ce_csl_json_parse_strict(json,length,&tree,error,sizeof error) && tree==original);
    assert(!ce_csl_json_parse_strict_with_limit(json,length,length-1,&tree,error,sizeof error) && tree==original);
    assert(!ce_csl_json_parse_strict_with_limit("{}",2,0,&tree,error,sizeof error) && tree==original);
    assert(!ce_csl_json_parse_strict_with_limit("{}",2,128u*1024u*1024u+1u,&tree,error,sizeof error) && tree==original);
    assert(ce_csl_json_parse_strict_with_limit(json,length,length,&tree,error,sizeof error));
    assert(strlen(tree->valuestring)==CE_CSL_INPUT_MAX_BYTES); cJSON_Delete(tree); tree=NULL;
    const char *bad[]={"{\"x\":1,\"x\":2}","\"\\u0000\"","{} trailing","\"\\ud800\""};
    for(size_t i=0;i<sizeof bad/sizeof *bad;i++)
        assert(!ce_csl_json_parse_strict_with_limit(bad[i],strlen(bad[i]),128u*1024u*1024u,&tree,error,sizeof error) && !tree);
    free(json); cases+=9;
}
static void *deny_allocation(size_t bytes) { (void)bytes; return NULL; }
typedef struct {
    const cJSON *node[2];
    size_t start[2],end[2],count;
} ObjectRanges;
static void save_object_range(void *context,const cJSON *node,size_t start,size_t end) {
    ObjectRanges *r=context; assert(r->count<2);
    r->node[r->count]=node; r->start[r->count]=start; r->end[r->count]=end; r->count++;
}
static void test_utf8_object_ranges(void) {
    const char prefix[]="{\"中文\\\\\\\"\":[";
    const char child[]="{\"字\":\"河\\t岸\\u0001🙂\"}";
    char canonical[128]; snprintf(canonical,sizeof canonical,"%s%s]}",prefix,child);
    cJSON *tree=cJSON_Parse(canonical); assert(tree);
    ObjectRanges ranges={0}; size_t size=strlen(canonical);
    char *out=ce_csl_json_print_object_ranges(tree,size,save_object_range,&ranges);
    assert(out && !strcmp(out,canonical) && ranges.count==2);
    assert(ranges.node[0]==cJSON_GetArrayItem(tree->child,0) && ranges.start[0]==strlen(prefix));
    assert(ranges.end[0]-ranges.start[0]==strlen(child) && !memcmp(out+ranges.start[0],child,strlen(child)));
    assert(ranges.node[1]==tree && ranges.start[1]==0 && ranges.end[1]==size);
    cJSON_free(out); cJSON_Delete(tree); ++cases;

    const char *invalid[]={"\xc0\x80","\xed\xa0\x80","\xf4\x90\x80\x80","尾\xe4\xb8"};
    for(size_t i=0;i<sizeof invalid/sizeof *invalid;i++) for(int key=0;key<=1;key++) {
        tree=cJSON_CreateObject(); assert(tree && cJSON_AddObjectToObject(tree,"earlier"));
        assert(cJSON_AddStringToObject(tree,key?invalid[i]:"value",key?"value":invalid[i]));
        uint64_t hash=123; ranges.count=0;
        assert(!ce_csl_json_print_exact(tree));
        assert(!ce_csl_json_print_object_ranges(tree,256,save_object_range,&ranges) && ranges.count==0);
        assert(!ce_csl_json_hash_exact_with_limit(tree,256,&hash) && hash==123);
        assert(!ce_csl_json_validate_tree_strict(tree));
        cJSON_Delete(tree); ++cases;
    }
}
static void test_exact_hash(void) {
    const char *input="{\"key\\\"\\\\\\u0001\":[null,true,false,-0.0,1.0000000000000002,"
        "4503599627370501,\"\\b\\f\\n\\r\\t中🙂\"],\"extra\":{\"z\":1,\"a\":2}}";
    cJSON *tree=cJSON_Parse(input); assert(tree);
    char *json=ce_csl_json_print_exact(tree); assert(json);
    uint64_t expected=UINT64_C(14695981039346656037);
    for(const unsigned char *p=(const unsigned char *)json;*p;p++)
        expected=(expected^*p)*UINT64_C(1099511628211);
    size_t size=strlen(json); uint64_t hash=0;
    cJSON_Hooks hooks={deny_allocation,free}; cJSON_InitHooks(&hooks);
    assert(ce_csl_json_hash_exact_with_limit(tree,size,&hash) && hash==expected);
    cJSON_InitHooks(NULL);
    assert(!ce_csl_json_hash_exact_with_limit(tree,size-1,&hash) && hash==expected);
    assert(!ce_csl_json_hash_exact_with_limit(tree,0,&hash) && hash==expected);
    assert(!ce_csl_json_hash_exact_with_limit(tree,SIZE_MAX,&hash) && hash==expected);
    assert(!ce_csl_json_hash_exact_with_limit(tree,size,NULL));
    assert(!ce_csl_json_hash_exact_with_limit(NULL,size,&hash) && hash==expected);
    cJSON_free(json); cJSON_Delete(tree);
    const char invalid[]={(char)0xc0,(char)0x80,0};
    tree=cJSON_CreateString(invalid); assert(tree);
    assert(!ce_csl_json_hash_exact_with_limit(tree,size,&hash) && hash==expected);
    cJSON_Delete(tree); cases+=7;
}
static void test_exact_print(void) {
    const double numbers[]={4503599627370496.0,4503599627370497.0,4503599627370501.0,
        9007199254740991.0,-9007199254740991.0,-4503599627370501.0,0.0,-0.0,
        0.1,1.2345678901234567,DBL_MIN,DBL_MAX,0x1p-1074,9007199254740992.0};
    for(size_t i=0;i<sizeof numbers/sizeof *numbers;i++) {
        cJSON *node=cJSON_CreateNumber(numbers[i]); assert(node);
        char *printed=ce_csl_json_print_exact(node); assert(printed);
        cJSON *copy=cJSON_Parse(printed); assert(cJSON_IsNumber(copy));
        assert(copy->valuedouble==numbers[i]);
        if(numbers[i]==0) assert(!!signbit(copy->valuedouble)==!!signbit(numbers[i]));
        if(i==2) assert(!strcmp(printed,"4503599627370501"));
        cJSON_Delete(copy); cJSON_free(printed); cJSON_Delete(node); ++cases;
    }
    const char *json="{\"中文🙂\":[null,true,false,\"\\\"\\\\\\b\\f\\n\\r\\t\\u0001\"],\"a\":4503599627370501}";
    cJSON *tree=cJSON_Parse(json); assert(tree);
    char *printed=ce_csl_json_print_exact(tree); assert(printed && !strcmp(printed,json));
    size_t size=strlen(printed);
    char *exact=ce_csl_json_print_exact_with_limit(tree,size); assert(exact && !strcmp(exact,printed));
    assert(!ce_csl_json_print_exact_with_limit(tree,size-1));
    assert(!ce_csl_json_print_exact_with_limit(tree,0));
    assert(!ce_csl_json_print_exact_with_limit(tree,SIZE_MAX));
    cJSON_Hooks hooks={deny_allocation,free}; cJSON_InitHooks(&hooks);
    assert(!ce_csl_json_print_exact(tree)); cJSON_InitHooks(NULL);
    char *after=ce_csl_json_print_exact(tree); assert(after && !strcmp(after,printed));
    cJSON_free(after); cJSON_free(exact); cJSON_free(printed); cJSON_Delete(tree); cases+=7;
    cJSON *bad=cJSON_CreateNumber(INFINITY); assert(bad && !ce_csl_json_print_exact(bad) && !ce_csl_json_validate_tree_strict(bad));
    bad->valuedouble=NAN; assert(!ce_csl_json_print_exact(bad)); cJSON_Delete(bad);
    bad=cJSON_CreateRaw("{\"unsafe\":1}"); assert(bad && !ce_csl_json_print_exact(bad)); cJSON_Delete(bad);
    bad=cJSON_CreateString("\xc0\x80"); assert(bad && !ce_csl_json_print_exact(bad) && !ce_csl_json_validate_tree_strict(bad)); cJSON_Delete(bad); cases+=4;
    const char *duplicate="{\"extra\":{\"a\":0,\"b\":1,\"c\":2,\"d\":3,\"e\":4,\"f\":5,\"g\":6,\"h\":7,\"a\":8}}";
    bad=cJSON_Parse(duplicate); assert(bad && !ce_csl_json_validate_tree_strict(bad)); cJSON_Delete(bad);
    /* snprintf's locale must not leak a decimal comma into exported JSON. */
    const char *current=setlocale(LC_NUMERIC,NULL); char saved[128];
    assert(current && strlen(current)<sizeof saved); strcpy(saved,current);
    const char *locales[]={"de_DE.UTF-8","de_DE.utf8","fr_FR.UTF-8","German_Germany.1252"};
    for(size_t i=0;i<sizeof locales/sizeof *locales;i++) if(setlocale(LC_NUMERIC,locales[i])) {
        cJSON *number=cJSON_CreateNumber(1.25); char *text=ce_csl_json_print_exact(number);
        assert(text && !strcmp(text,"1.25")); cJSON_free(text); cJSON_Delete(number); ++cases; break;
    }
    assert(setlocale(LC_NUMERIC,saved));
}
int main(void) {
    test_values(); test_limits(); test_number_fidelity(); test_exact_print(); test_exact_hash(); test_utf8_object_ranges(); test_extended_limit();
    printf("Shared strict JSON passed (%zu cases)\n",cases); return 0;
}
