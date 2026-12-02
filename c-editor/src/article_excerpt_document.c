#include "article_excerpt_document.h"
#include "citation_session.h"
#include "document_slice.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool problem(char *error,size_t capacity,const char *message) {
    if(error && capacity) snprintf(error,capacity,"%s",message);
    return false;
}

bool ce_article_excerpt_document(const CeDocument *source,size_t start,size_t end,
    const CeZoteroLibrary *library,char **json,char *error,size_t capacity) {
    if(error && capacity) *error=0;
    if(!source || !json || start>=end) return problem(error,capacity,"请先选择要另存的正文");
    CeDocumentSlice *slice=NULL;
    if(!ce_document_slice_capture(source,start,end,&slice,NULL,error,capacity)) return false;
    CeCitationProfile profile;
    char locale[6];
    bool ok=ce_citation_document_settings(source,&profile,locale,error,capacity);
    CeDocument *empty=NULL,*candidate=NULL;
    CeCitationSession *session=NULL;
    if(ok) {
        /* Both interpolated values come from the settings resolver's pinned
         * profile and locale enumeration. No source-private root fields enter. */
        const CeCitationStyleInfo *info=ce_citation_style_info(profile);
        char root[256];
        int length;
        if(*locale) length=snprintf(root,sizeof root,
            "{\"type\":\"doc\",\"attrs\":{\"citationProfile\":\"%s\",\"citationLocale\":\"%s\"},\"content\":[]}",
            info->profile_id,locale);
        else length=snprintf(root,sizeof root,
            "{\"type\":\"doc\",\"attrs\":{\"citationProfile\":\"%s\"},\"content\":[]}",info->profile_id);
        empty=ce_document_new();
        ok=length>0 && (size_t)length<sizeof root && empty;
        if(!ok) problem(error,capacity,"无法为摘录准备独立文稿");
        else ok=ce_document_import(empty,root,CE_FORMAT_JSON,error,capacity);
    }
    if(ok) ok=ce_document_slice_prepare_blocks(empty,slice,&candidate,error,capacity);
    ce_document_slice_free(slice); ce_document_free(empty);
    if(ok) ok=ce_citation_session_build(candidate,library,NULL,&session,error,capacity);
    if(ok) {
        const char *prepared=ce_citation_prepared_json(ce_citation_session_prepared(session));
        size_t size=strlen(prepared)+1;
        char *copy=malloc(size);
        if(!copy) ok=problem(error,capacity,"内存不足，无法保存摘录");
        else { memcpy(copy,prepared,size); free(*json); *json=copy; }
    }
    ce_citation_session_free(session); ce_document_free(candidate);
    return ok;
}
