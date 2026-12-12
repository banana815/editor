/* Named filters store only criteria. Membership is resolved against today's
 * article list, including files created after a filter was saved. */
static bool filter_name_valid(const char *name) {
    if(!name) return false;
    size_t bytes=strlen(name),offset=0;
    if(!bytes || bytes>CE_SAVED_FILTER_NAME_BYTES) return false;
    bool visible=false;
    while(offset<bytes) {
        uint32_t cp;
        if(ce_csl_unicode_next(name,bytes,&offset,&cp)!=CE_CSL_UNICODE_OK ||
           cp<0x20 || (cp>=0x7f && cp<=0x9f) || cp==0x2028 || cp==0x2029) return false;
        if(!ce_csl_unicode_is_space(cp)) visible=true;
    }
    return visible;
}
static bool filter_label(const char *value,size_t capacity,bool folder) {
    return value && (folder ? valid_folder_path(value) : valid_label(value,capacity)) &&
        ce_csl_unicode_validate(value,strlen(value),NULL)==CE_CSL_UNICODE_OK;
}
static bool filter_decode(const cJSON *entry,CeWritingFilter *out) {
    const cJSON *version=cJSON_GetObjectItemCaseSensitive(entry,"version");
    if(!cJSON_IsObject(entry) || !integer(version,2) || !version->valueint) return false;
    CeSmartFilter smart={0};
    if(version->valueint==2 && !smart_filter_decode(cJSON_GetObjectItemCaseSensitive(entry,"smart"),&smart)) return false;
    const cJSON *status=cJSON_GetObjectItemCaseSensitive(entry,"status");
    const cJSON *material=cJSON_GetObjectItemCaseSensitive(entry,"material");
    const char *folder=str(entry,"folder"),*tag=str(entry,"tag");
    if(!integer(status,3) || !integer(material,2) ||
       !filter_label(folder,sizeof out->folder,true) || !filter_label(tag,sizeof out->tag,false)) return false;
    if(out) {
        *out=(CeWritingFilter){.smart=smart,.status=(unsigned)status->valueint,.material=(unsigned)material->valueint};
        memcpy(out->folder,folder,strlen(folder)+1);
        memcpy(out->tag,tag,strlen(tag)+1);
    }
    return true;
}
static bool filters_map(CeWritingStore *s,const cJSON **out) {
    const cJSON *map=cJSON_GetObjectItemCaseSensitive(s->catalog,"savedFilters");
    if(map && !cJSON_IsObject(map)) return fail(s,"无法识别资料库已有的常用筛选目录");
    *out=map;
    return true;
}
static int filter_name_order(const void *left,const void *right) {
    const CeSavedFilter *a=left,*b=right;
    return strcmp(a->name,b->name);
}
void ce_writing_filters_free(CeWritingFilterList *list) {
    if(!list) return;
    for(size_t i=0;i<list->count;i++) free(list->entries[i].name);
    free(list->entries); *list=(CeWritingFilterList){0};
}
bool ce_writing_filters_list(CeWritingStore *s,CeWritingFilterList *out) {
    if(!s || !s->ready || !out) return false;
    const cJSON *map,*entry;
    if(!filters_map(s,&map)) return false;
    CeWritingFilterList next={0};
    size_t capacity=0;
    cJSON_ArrayForEach(entry,map) {
        CeWritingFilter filter;
        if(!filter_name_valid(entry->string) || !filter_decode(entry,&filter)) { next.skipped++; continue; }
        if(next.count==capacity) {
            size_t new_capacity=capacity?2*capacity:4;
            if(new_capacity<capacity || new_capacity>SIZE_MAX/sizeof *next.entries) goto no_memory;
            CeSavedFilter *items=realloc(next.entries,new_capacity*sizeof *items);
            if(!items) goto no_memory;
            next.entries=items; capacity=new_capacity;
        }
        CeSavedFilter *item=&next.entries[next.count];
        item->name=duplicate(entry->string);
        if(!item->name) goto no_memory;
        item->filter=filter; next.count++;
    }
    if(next.count>1) qsort(next.entries,next.count,sizeof *next.entries,filter_name_order);
    ce_writing_filters_free(out); *out=next;
    return true;
no_memory:
    ce_writing_filters_free(&next);
    return fail(s,"内存不足，无法读取常用筛选");
}
static bool change_filter(CeWritingStore *s,const char *name,const CeWritingFilter *filter,bool replace) {
    if(!filter_name_valid(name)) return fail(s,"筛选名称须为非空单行，最多 96 个 UTF-8 字节");
    const cJSON *current;
    if(!filters_map(s,&current)) return false;
    const cJSON *old=cJSON_GetObjectItemCaseSensitive(current,name);
    if(old && !filter_decode(old,NULL)) return fail(s,"无法识别这个名称已有的筛选，已保留原数据");
    if(old && !replace) return fail(s,"已有同名筛选，请更换名称");
    if(!old && replace) return fail(s,"此筛选已不存在");
    cJSON *next=cJSON_Duplicate(s->catalog,true);
    cJSON *map=cJSON_GetObjectItemCaseSensitive(next,"savedFilters");
    if(next && !map) map=cJSON_AddObjectToObject(next,"savedFilters");
    bool prepared=map!=NULL;
    if(prepared && filter) {
        cJSON *entry=cJSON_GetObjectItemCaseSensitive(map,name);
        if(!entry) entry=cJSON_AddObjectToObject(map,name);
        const CeSmartFilter *smart=&filter->smart;
        bool advanced=*smart->folder || *smart->keyword || *smart->include_tags || *smart->exclude_tags ||
                      smart->material_mode || smart->status;
        if(advanced) {
            CeSmartFilter copy=*smart;
            snprintf(copy.name,sizeof copy.name,"%s",name);
            cJSON *criteria=cJSON_GetObjectItemCaseSensitive(entry,"smart");
            /* Do not claim a legacy extension when upgrading an old filter. */
            if(criteria && cJSON_GetObjectItemCaseSensitive(old,"version")->valueint==1) {
                cJSON_Delete(next); return fail(s,"常用筛选含有未知条件，已保留原数据");
            }
            if(!criteria && entry) criteria=cJSON_AddObjectToObject(entry,"smart");
            prepared=smart_filter_valid(&copy) && set_smart_filter(criteria,&copy);
        } else if(entry && old && cJSON_GetObjectItemCaseSensitive(old,"version")->valueint==2) {
            cJSON_DeleteItemFromObjectCaseSensitive(entry,"smart");
        }
        prepared=prepared && entry && set_field(entry,"version",cJSON_CreateNumber(advanced?2:1)) &&
            set_field(entry,"folder",cJSON_CreateString(filter->folder)) &&
            set_field(entry,"tag",cJSON_CreateString(filter->tag)) &&
            set_field(entry,"status",cJSON_CreateNumber(filter->status)) &&
            set_field(entry,"material",cJSON_CreateNumber(filter->material));
    } else if(prepared) {
        cJSON_DeleteItemFromObjectCaseSensitive(map,name);
        if(!map->child) cJSON_DeleteItemFromObjectCaseSensitive(next,"savedFilters");
    }
    if(!prepared) { cJSON_Delete(next); return fail(s,"内存不足，无法修改常用筛选"); }
    return save_catalog(s,next);
}
bool ce_writing_filter_save(CeWritingStore *s,const char *name,const CeWritingFilter *filter,bool replace) {
    if(!s || !s->ready) return false;
    if(!filter || !memchr(filter->folder,0,sizeof filter->folder) || !memchr(filter->tag,0,sizeof filter->tag) ||
       !filter_label(filter->folder,sizeof filter->folder,true) || !filter_label(filter->tag,sizeof filter->tag,false) ||
       filter->status>3 || filter->material>2) return fail(s,"常用筛选条件无效");
    return change_filter(s,name,filter,replace);
}
bool ce_writing_filter_remove(CeWritingStore *s,const char *name) {
    return s && s->ready && change_filter(s,name,NULL,true);
}
