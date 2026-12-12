#include "text_raster.h"
#include <float.h>

static bool preview_finite(float value) { return !SDL_isnanf(value) && !SDL_isinff(value); }
static void preview_release_content(BlogPreview *p) {
    ce_rich_layout_destroy(p->layout); ce_document_free(p->document); ce_citation_prepared_free(p->snapshot);
    p->layout=NULL; p->document=NULL; p->snapshot=NULL;
    p->base_font=p->fallback_font=NULL;
    p->width=0; p->valid=p->paint_valid=p->anchor_valid=false;
    p->images=p->links=p->code=0;
}
static void preview_dispose(BlogPreview *p) {
    preview_release_content(p);
    SDL_DestroyTexture(p->texture); p->texture=NULL;
    TTF_DestroyText(p->error_detail); p->error_detail=NULL; p->error_scroll=0;
    free(p->notes_root); p->notes_root=NULL;
    free(p->article); p->article=NULL;
    p->texture_width=p->texture_height=0; p->model=NULL;
    p->scroll=0; p->error[0]=0;
}
static void preview_reset(App *a) {
    preview_dispose(&a->preview);
    a->preview.open=a->preview.focus_visible=a->preview.keyboard=a->preview.pointer=false;
}
static CeRichCitationStatus preview_citation(void *context,const cJSON *atom,
    const CeCitationCache **cache,char *error,size_t capacity) {
    (void)error; (void)capacity;
    const CeCitationPrepared *snapshot=context;
    const cJSON *type=cJSON_GetObjectItemCaseSensitive(atom,"type");
    const cJSON *id=cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(atom,"attrs"),"citationId");
    *cache=cJSON_IsString(type) && !strcmp(type->valuestring,"zoteroEndnoteSection")?
        ce_citation_prepared_bibliography(snapshot):cJSON_IsString(id)?ce_citation_prepared_citation(snapshot,id->valuestring):NULL;
    return *cache?CE_RICH_CITATION_VALID:CE_RICH_CITATION_UNSUPPORTED;
}
/* Validation uses a bounded asset URL, not base64. Otherwise a valid 13 MiB
 * image alone exceeds the publication serializer's 16 MiB text budget. */
static char *preview_image_url(void *context,const cJSON *node,char *error,size_t capacity) {
    CeImageStore *store=context;
    const cJSON *src=cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(node,"attrs"),"src");
    const char *name=cJSON_IsString(src)?ce_image_asset_name(src->valuestring):NULL;
    unsigned char *bytes=NULL; size_t size=0;
    if(!name || !ce_image_store_read(store,src->valuestring,&bytes,&size)) {
        SDL_snprintf(error,capacity,"%s",name?store->error:"图片不是本地受管资源"); return NULL;
    }
    free(bytes);
    char path[80]; SDL_snprintf(path,sizeof path,"assets/%s",name);
    char *url=copy_string(path);
    if(!url) SDL_strlcpy(error,"内存不足，无法校验图片",capacity);
    return url;
}
static SDL_Surface *preview_image_surface(void *context,const cJSON *node,char *error,size_t capacity) {
    App *a=context; SDL_Surface *surface=images_resolve(a,node,error,capacity);
    if(!surface) SDL_strlcpy(a->preview.error,*error?error:"图片无法解码，不能预览发布效果",sizeof a->preview.error);
    return surface;
}
#include "app_preview_content.inc"
static void preview_take_keyboard(App *a) {
    BlogPreview *p=&a->preview;
    if(!p->keyboard) {
        p->restore_input=a->edit->has_focus;
        p->keyboard=true; p->keyboard_control=0;
    }
    if(a->edit->has_focus) EditBox_SetFocus(a->edit,false);
    a->touch_menu_visible=false;
}
static void preview_release_keyboard(App *a) {
    BlogPreview *p=&a->preview;
    if(p->keyboard && p->restore_input && a->active) EditBox_SetFocus(a->edit,true);
    p->keyboard=false; p->restore_input=false; p->keyboard_control=0;
    p->pointer=false; p->pressed_control=0;
}
static void preview_close(App *a) {
    BlogPreview *p=&a->preview;
    preview_release_keyboard(a);
    if(a->focus) p->focus_visible=false; else p->open=false;
    if(!p->open && !p->focus_visible) preview_dispose(p);
    layout(a);
    if(a->edit->has_focus) platform_web_input_request_focus();
}
static void preview_return_to_writer(App *a) {
    if(!preview_visible(a)) return;
    if(a->preview.area.w>=a->width) preview_close(a);
    else preview_release_keyboard(a);
    EditBox_SetFocus(a->edit,true);
    layout(a);
}
static void preview_toggle(App *a) {
    split_ref_reset(a); a->dashboard_open=false; a->dashboard.navigating=false;
    BlogPreview *p=&a->preview;
    if(preview_visible(a)) { preview_close(a); return; }
    if(!a->active || a->edit->composition_length || a->edit->composition_snapshot) {
        message(a,"请先打开文章并完成输入，再预览发布效果"); return;
    }
    if(a->manager_open) manager_close(a);
    if(a->search_open) search_close(a);
    if(a->library_open) library_close(a);
    if(!p->open) { p->choose_initial=true; p->scroll=0; }
    if(a->focus) p->focus_visible=true; else p->open=true;
    preview_take_keyboard(a);
    passive_message(a,"发布预览");
    layout(a);
}
static void preview_scroll(App *a,float delta);
#include "app_preview_chrome.inc"
static void preview_scroll(App *a,float delta) {
    BlogPreview *p=&a->preview;
    if(!(p->scale>0) || !preview_finite(p->scale) || !preview_finite(delta)) return;
    if(!preview_prepare(a)) return;
    p->scroll=preview_clamped_scroll(p,p->scroll+delta);
}
static void preview_draw(App *a) {
    BlogPreview *p=&a->preview; if(!preview_visible(a)) return;
    bool ready=preview_prepare(a);
    preview_draw_chrome(a,ready);
    if(!ready) { preview_draw_error(a); return; }
    float logical_height=p->scale>0?SDL_ceilf(p->viewport.h/p->scale):0;
    if(!preview_finite(logical_height) || logical_height<1 || logical_height>8192) {
        clipped_label(a,"调整窗口大小以查看预览",p->viewport,ink(a)); return;
    }
    int width=(int)p->width,height=(int)logical_height;
    /* Match physical pane pixels while keeping the existing 720 × 8192 canvas
     * budget, regardless of zoom, monitor density or window size. */
    float density=SDL_max(1.0f,ce_text_pixel_density(a->renderer)*p->scale);
    float max_pixels=720.0f*8192.0f;
    density=SDL_min(density,SDL_sqrtf(max_pixels/(width*(float)height)));
    int limit=(int)SDL_GetNumberProperty(SDL_GetRendererProperties(a->renderer),
        SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER,8192);
    if(limit>0) density=SDL_min(density,(float)limit/SDL_max(width,height));
    int target_width=SDL_max(1,(int)SDL_floorf(width*density));
    int target_height=SDL_max(1,(int)SDL_floorf(height*density));
    if(!p->texture || p->texture_width!=target_width || p->texture_height!=target_height) {
        SDL_Texture *texture=SDL_CreateTexture(a->renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,target_width,target_height);
        if(!texture && density>1)
            texture=SDL_CreateTexture(a->renderer,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,width,height);
        if(!texture) { message(a,"无法创建预览画布，文章保持不变"); return; }
        /* Cache the request, including a successful fallback, until it changes. */
        SDL_DestroyTexture(p->texture); p->texture=texture; p->texture_width=target_width; p->texture_height=target_height;
        p->paint_valid=false;
        SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_LINEAR);
    }
    if(!p->paint_valid || p->paint_scroll!=p->scroll || p->paint_height!=height) {
        SDL_Texture *previous=SDL_GetRenderTarget(a->renderer);
        p->paint_valid=false;
        if(!SDL_SetRenderTarget(a->renderer,p->texture)) return;
        SDL_FRect clip={0,0,(float)width,(float)height};
        bool drawn=SDL_SetRenderLogicalPresentation(a->renderer,width,height,SDL_LOGICAL_PRESENTATION_STRETCH) &&
            SDL_SetRenderDrawColor(a->renderer,255,255,253,255) && SDL_RenderClear(a->renderer) &&
            ce_rich_layout_draw(p->layout,24,24-p->scroll,&clip,0,0);
        if(!SDL_SetRenderTarget(a->renderer,previous) || !drawn) return;
        p->paint_height=height; p->paint_scroll=p->scroll; p->paint_valid=true;
    }
    SDL_RenderTexture(a->renderer,p->texture,NULL,&p->viewport);
}
typedef struct { float x,y; bool inside; } PreviewLinkHit;
static void preview_link_rect(const SDL_FRect *rect,void *context) {
    PreviewLinkHit *hit=context;
    if(hit->x>=rect->x && hit->x<rect->x+rect->w && hit->y>=rect->y && hit->y<rect->y+rect->h) hit->inside=true;
}
static bool preview_event(App *a,SDL_Event *event) {
    BlogPreview *p=&a->preview;
    if(!preview_visible(a)) return false;
    if(event->type==SDL_EVENT_WINDOW_FOCUS_LOST) { p->pointer=false; p->pressed_control=0; }
    if(event->type==SDL_EVENT_MOUSE_WHEEL && contains(p->area,event->wheel.mouse_x,event->wheel.mouse_y)) {
        float dy=event->wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-event->wheel.y:event->wheel.y;
        preview_scroll_by(a,-dy*48);
        return true;
    }
    if(p->pointer && (event->type==SDL_EVENT_MOUSE_MOTION || event->type==SDL_EVENT_MOUSE_BUTTON_UP)) {
        if(event->type==SDL_EVENT_MOUSE_BUTTON_UP && event->button.button!=SDL_BUTTON_LEFT) return true;
        float x=event->type==SDL_EVENT_MOUSE_MOTION?event->motion.x:event->button.x;
        float y=event->type==SDL_EVENT_MOUSE_MOTION?event->motion.y:event->button.y;
        if(SDL_fabsf(x-p->down_x)>=CE_TOUCH_SLOP || SDL_fabsf(y-p->down_y)>=CE_TOUCH_SLOP) p->moved=true;
        if(event->type==SDL_EVENT_MOUSE_MOTION) {
            if(!p->pressed_control && p->moved) preview_scroll_by(a,p->last_y-y);
            if(p->moved) p->last_y=y;
        } else {
            int control=p->pressed_control-1;
            p->pointer=false; p->pressed_control=0;
            if(!p->moved && control>=0 && contains(p->buttons[control],x,y)) preview_activate_control(a,control);
            else if(!p->moved && control<0 && p->valid && p->scale>0 && contains(p->viewport,x,y)) {
                PreviewLinkHit hit={(x-p->viewport.x)/p->scale-24,(y-p->viewport.y)/p->scale+p->scroll-24,false};
                for(size_t i=0;i<ce_document_span_count(p->document);i++) {
                    CeStyleSpan span; if(!ce_document_span(p->document,i,&span) || !(span.style.marks&CE_MARK_LINK) || !span.style.link || !*span.style.link) continue;
                    ce_rich_layout_selection_rects(p->layout,span.start,span.end,preview_link_rect,&hit);
                    if(hit.inside) { char text[512]; SDL_snprintf(text,sizeof text,"链接地址：%s",span.style.link); message(a,text); break; }
                }
            }
        }
        return true;
    }
    if(event->type!=SDL_EVENT_MOUSE_BUTTON_DOWN || !contains(p->area,event->button.x,event->button.y)) return false;
    if(event->button.button!=SDL_BUTTON_LEFT) return true;
    float x=event->button.x,y=event->button.y;
    preview_take_keyboard(a);
    p->keyboard_control=0; p->pressed_control=0;
    for(size_t i=0;i<SDL_arraysize(p->buttons);i++) if(contains(p->buttons[i],x,y)) p->pressed_control=(int)i+1;
    if(p->pressed_control || contains(p->viewport,x,y)) {
        p->pointer=true; p->moved=false; p->down_x=x; p->down_y=p->last_y=y;
    }
    return true;
}
