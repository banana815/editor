#include "article_history.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check(const CeArticleHistory *h,const char *back,const char *forward) {
    const char *previous=ce_history_peek(h,-1),*next=ce_history_peek(h,1);
    assert(back?(previous && !strcmp(previous,back)):!previous);
    assert(forward?(next && !strcmp(next,forward)):!next);
    assert(h->count<=CE_ARTICLE_HISTORY_LIMIT && (h->current?h->cursor<h->count:h->cursor<=h->count));
    for(size_t i=1;i<h->count;i++) assert(strcmp(h->names[i-1],h->names[i]));
}
static void move(CeArticleHistory *h,int step,const char *expected) {
    const char *name=ce_history_peek(h,step);
    assert(name && !strcmp(name,expected) && ce_history_commit(h,step,name));
}
static void visits(CeArticleHistory *h) {
    ce_history_reset(h);
    assert(ce_history_visit(h,"甲.md") && ce_history_visit(h,"B.txt") && ce_history_visit(h,"甲.md"));
    assert(ce_history_visit(h,"C.json") && ce_history_visit(h,"D.md"));
}

static void test_visits(void) {
    CeArticleHistory h={0};
    check(&h,NULL,NULL); assert(!ce_history_commit(&h,-1,"A.md"));
    char name[]="甲.md";
    assert(ce_history_visit(&h,name)); name[0]='x';
    assert(ce_history_visit(&h,"B.txt"));
    check(&h,"甲.md",NULL);
    assert(!ce_history_peek(&h,0) && !ce_history_commit(&h,2,"B.txt") && !ce_history_visit(&h,"../无效.md"));
    assert(!ce_history_commit(&h,-1,"stale.md") && !ce_history_commit(&h,-1,NULL));
    check(&h,"甲.md",NULL); /* Failed opens leave both directions intact. */
    visits(&h);
    move(&h,-1,"C.json"); move(&h,-1,"甲.md");
    check(&h,"B.txt","C.json");
    assert(ce_history_visit(&h,"甲.md") && h.count==5);
    check(&h,"B.txt","C.json");
    move(&h,1,"C.json"); move(&h,1,"D.md"); move(&h,-1,"C.json");
    assert(ce_history_visit(&h,"E.txt") && h.count==5);
    check(&h,"C.json",NULL); move(&h,-1,"C.json"); check(&h,"甲.md","E.txt");
    /* A borrowed forward target is safe as a new ordinary visit. */
    assert(ce_history_visit(&h,ce_history_peek(&h,1)));
    check(&h,"C.json",NULL);
}

static void test_forget(void) {
    CeArticleHistory h={0};
    visits(&h); move(&h,-1,"C.json"); move(&h,-1,"甲.md");
    assert(ce_history_forget(&h,"B.txt") && h.count==3);
    check(&h,NULL,"C.json"); /* The selected second 甲 coalesced into the first. */
    assert(!ce_history_forget(&h,"B.txt"));
    visits(&h); move(&h,-1,"C.json"); move(&h,-1,"甲.md"); move(&h,-1,"B.txt");
    assert(ce_history_forget(&h,"B.txt") && !h.current);
    check(&h,"甲.md","C.json"); move(&h,1,"C.json"); check(&h,"甲.md","D.md");
    assert(ce_history_forget(&h,ce_history_peek(&h,-1)));
    check(&h,NULL,"D.md");
    assert(ce_history_forget(&h,"C.json")); check(&h,NULL,"D.md");
    move(&h,1,"D.md"); assert(ce_history_forget(&h,"D.md"));
    check(&h,NULL,NULL); assert(!h.count);
    visits(&h);
    assert(ce_history_forget(&h,"甲.md") && h.count==3);
    check(&h,"C.json",NULL);
    assert(ce_history_forget(&h,"D.md") && ce_history_visit(&h,"C.json") && h.count==2);
    check(&h,"B.txt",NULL);
    ce_history_reset(&h); check(&h,NULL,NULL); assert(!h.count);
    /* B overwrites the borrowed first X slot before the second X is seen.
     * Removing both X visits also makes both neighboring pairs equal. */
    const char *sequence[]={"A.md","X.md","A.md","B.md","X.md","B.md"};
    for(size_t i=0;i<6;i++) assert(ce_history_visit(&h,sequence[i]));
    for(size_t i=5;i>0;i--) move(&h,-1,sequence[i-1]);
    assert(ce_history_forget(&h,ce_history_peek(&h,1)) && h.count==2);
    check(&h,NULL,"B.md"); move(&h,1,"B.md"); check(&h,"A.md",NULL);
}

static void test_bounds(void) {
    CeArticleHistory h={0};
    char name[256]; memset(name,'a',251); memcpy(name+251,".txt",5);
    assert(ce_history_visit(&h,name));
    for(int i=0;i<40;i++) {
        snprintf(name,sizeof name,"稿 %d.md",i);
        assert(ce_history_visit(&h,name));
    }
    for(int i=38;i>=8;i--) { snprintf(name,sizeof name,"稿 %d.md",i); move(&h,-1,name); }
    check(&h,NULL,"稿 9.md"); assert(h.count==32);
    for(int i=9;i<40;i++) { snprintf(name,sizeof name,"稿 %d.md",i); move(&h,1,name); }
    /* The borrowed oldest visit is overwritten when it is appended at capacity. */
    assert(ce_history_visit(&h,h.names[0]) && h.count==32);
    check(&h,"稿 39.md",NULL); assert(!strcmp(h.names[h.cursor],"稿 8.md"));
}

int main(void) {
    test_visits(); test_forget(); test_bounds();
    puts("Article navigation history, branch, deletion, ownership and capacity passed");
    return 0;
}
