#include "text_raster.h"
#include <SDL3_ttf/SDL_textengine.h>
#include <stdlib.h>

/* Keep SDL_ttf's shaped positions, fill rectangles and fallback choices.
 * Only the glyph masks change resolution. The same atlas serves the editor,
 * labels and IME, with pages allocated on the first visible use. */
enum { PAGE_SIZE=512, PAGES=4, SLOTS=512, FACES=2, MAX_QUADS=16384 };
static const char raster_property[]="notelab.text.raster";
typedef struct {
    SDL_PropertiesID source;
    Uint32 generation;
    int scale;
} FaceKey;
typedef struct {
    FaceKey face;
    Uint32 index;
    SDL_Rect pixels;
    float sx, sy;
    bool colored;
} Glyph;
typedef struct {
    SDL_Texture *texture;
    SDL_PixelFormat format;
    Glyph slots[SLOTS];
    int x, y, shelf, count;
    Uint64 used;
} Page;
typedef struct {
    FaceKey key;
    TTF_Font *copy;
    int loads;
    Uint64 used;
} Face;
typedef struct {
    SDL_Texture *texture;
    SDL_FRect src, dst;
    bool colored;
} Quad;
typedef struct {
    Page page[PAGES];
    Face face[FACES];
    Uint64 stamp;
    Quad *quads;
    int capacity;
} Raster;

float ce_text_pixel_density(SDL_Renderer *renderer) {
    float sx,sy;
    int w,h;
    SDL_RendererLogicalPresentation mode;
    if(!renderer || !SDL_GetRenderScale(renderer,&sx,&sy) ||
       !SDL_GetRenderLogicalPresentation(renderer,&w,&h,&mode)) return 1;
    if(mode!=SDL_LOGICAL_PRESENTATION_DISABLED && w>0 && h>0) {
        SDL_FRect pixels;
        if(!SDL_GetRenderLogicalPresentationRect(renderer,&pixels)) return 1;
        sx*=pixels.w/w;
        sy*=pixels.h/h;
    }
    /* Fractional desktop scaling can round the backbuffer by one pixel as
     * the window resizes. Keep equivalent raster sizes in the same cache. */
    return SDL_roundf(SDL_clamp(SDL_max(sx,sy),1,3)*64)/64;
}

static void SDLCALL free_raster(void *unused,void *value) {
    (void)unused;
    Raster *r=value;
    /* SDL owns the page textures and releases them before disposing of the
     * renderer properties. Font copies independently retain their streams. */
    for(int i=0;i<FACES;i++) if(r->face[i].copy) TTF_CloseFont(r->face[i].copy);
    free(r->quads);
    free(r);
}
static Raster *renderer_raster(SDL_Renderer *renderer) {
    SDL_PropertiesID props=SDL_GetRendererProperties(renderer);
    Raster *r=SDL_GetPointerProperty(props,raster_property,NULL);
    if(!r) {
        r=calloc(1,sizeof *r);
        if(!r || !SDL_SetPointerPropertyWithCleanup(props,raster_property,r,free_raster,NULL)) return NULL;
    }
    return r;
}
void ce_text_raster_reset(SDL_Renderer *renderer) {
    SDL_PropertiesID props=SDL_GetRendererProperties(renderer);
    Raster *r=SDL_GetPointerProperty(props,raster_property,NULL);
    if(!r) return;
    for(int i=0;i<PAGES;i++) SDL_DestroyTexture(r->page[i].texture);
    SDL_ClearProperty(props,raster_property);
}

static bool same_face(FaceKey a,FaceKey b) {
    return a.source==b.source && a.generation==b.generation && a.scale==b.scale;
}
/* Keep the uploaded glyphs independently of the scratch faces used to
 * produce them. Switching styles does not retain another FreeType face. */
static Face *raster_face(Raster *r,FaceKey key) {
    Face *oldest=r->face;
    for(int i=0;i<FACES;i++) {
        Face *f=&r->face[i];
        if(same_face(f->key,key)) {
            f->used=r->stamp;
            return f;
        }
        if(f->used<oldest->used) oldest=f;
    }
    if(oldest->copy) TTF_CloseFont(oldest->copy);
    *oldest=(Face){.key=key,.used=r->stamp};
    return oldest;
}

/* A copied font also has an internal SDL_ttf bitmap cache. Periodically
 * release it after uploads; already packed glyphs live on their pages. */
static TTF_Font *raster_font(Face *f,TTF_Font *font) {
    if(f->copy && f->loads>=128) { TTF_CloseFont(f->copy); f->copy=NULL; }
    if(!f->copy) {
        TTF_Font *copy=TTF_CopyFont(font);
        if(!copy) return NULL;
        float scale=f->key.scale/64.0f;
        int hdpi,vdpi;
        if(!TTF_GetFontDPI(font,&hdpi,&vdpi) ||
           !TTF_SetFontSizeDPI(copy,TTF_GetFontSize(font)*scale,hdpi,vdpi) ||
           (TTF_GetFontOutline(font) && !TTF_SetFontOutline(copy,(int)SDL_lroundf(TTF_GetFontOutline(font)*scale)))) {
            TTF_CloseFont(copy);
            return NULL;
        }
        f->copy=copy;
        f->loads=0;
    }
    ++f->loads;
    return f->copy;
}

static Glyph *glyph_slot(Page *p,FaceKey face,Uint32 index) {
    unsigned slot=(face.generation*2654435761u+index*2246822519u+face.scale)&(SLOTS-1);
    while(p->slots[slot].face.source && (!same_face(p->slots[slot].face,face) || p->slots[slot].index!=index))
        slot=(slot+1)&(SLOTS-1);
    return &p->slots[slot];
}
static bool reset_page(Page *p,SDL_Renderer *renderer) {
    if(!p->texture) {
        const SDL_PixelFormat *formats=SDL_GetPointerProperty(SDL_GetRendererProperties(renderer),
            SDL_PROP_RENDERER_TEXTURE_FORMATS_POINTER,NULL);
        p->format=SDL_PIXELFORMAT_ARGB8888;
        if(formats) for(const SDL_PixelFormat *it=formats;*it;it++) {
            if(*it==SDL_PIXELFORMAT_ARGB8888 || *it==SDL_PIXELFORMAT_RGBA32) { p->format=*it; break; }
        }
        p->texture=SDL_CreateTexture(renderer,p->format,SDL_TEXTUREACCESS_STATIC,PAGE_SIZE,PAGE_SIZE);
        if(!p->texture) return false;
    }
    if(!SDL_SetTextureBlendMode(p->texture,SDL_BLENDMODE_BLEND) ||
       !SDL_SetTextureScaleMode(p->texture,SDL_SCALEMODE_LINEAR)) return false;
    SDL_zero(p->slots);
    p->x=p->y=1; p->shelf=p->count=0;
    return true;
}
static bool page_position(const Page *p,int w,int h,SDL_Rect *rect) {
    int x=p->x,y=p->y;
    if(x+w>=PAGE_SIZE) { x=1; y+=p->shelf; }
    if(y+h>=PAGE_SIZE || p->count>=SLOTS*3/4) return false;
    *rect=(SDL_Rect){x,y,w,h};
    return true;
}
static Page *room(Raster *r,SDL_Renderer *renderer,int w,int h,SDL_Rect *rect) {
    if(w>PAGE_SIZE-2 || h>PAGE_SIZE-2) return NULL;
    Page *cold=NULL;
    for(int i=0;i<PAGES;i++) {
        Page *p=&r->page[i];
        if(p->texture && p->x && page_position(p,w,h,rect)) return p;
        if(p->used!=r->stamp && (!cold || p->used<cold->used)) cold=p;
    }
    if(!cold || !reset_page(cold,renderer) || !page_position(cold,w,h,rect)) return NULL;
    return cold;
}
static Glyph *resolve(Raster *r,SDL_Renderer *renderer,FaceKey key,const TTF_CopyOperation *op,SDL_Texture **texture) {
    for(int i=0;i<PAGES;i++) {
        Page *p=&r->page[i];
        if(!p->count) continue;
        Glyph *g=glyph_slot(p,key,op->glyph_index);
        if(g->face.source) {
            p->used=r->stamp; *texture=p->texture;
            return g;
        }
    }
    TTF_Font *large=raster_font(raster_face(r,key),op->glyph_font);
    if(!large) return NULL;
    /* The logical bitmap dimensions let us honor cropped SDL copy operations
     * even when FreeType rounds the new bearing differently at this density. */
    TTF_ImageType type;
    SDL_Surface *img=TTF_GetGlyphImageForIndex(large,op->glyph_index,&type);
    SDL_Surface *logical=NULL,*padded=NULL;
    Glyph *g=NULL;
    if(!img || (type!=TTF_IMAGE_ALPHA && type!=TTF_IMAGE_COLOR)) goto done;
    logical=TTF_GetGlyphImageForIndex(op->glyph_font,op->glyph_index,NULL);
    if(!logical || logical->w<=0 || logical->h<=0) goto done;
    SDL_Rect rect;
    Page *p=room(r,renderer,img->w,img->h,&rect);
    if(!p) goto done;
    /* Linear sampling needs one transparent texel at each edge. Upload just
     * the glyph and its border; static pages need no full-size CPU shadow. */
    SDL_Rect upload={rect.x-1,rect.y-1,rect.w+2,rect.h+2},inset={1,1,img->w,img->h};
    padded=SDL_CreateSurface(upload.w,upload.h,p->format);
    if(!padded || !SDL_FillSurfaceRect(padded,NULL,SDL_MapSurfaceRGBA(padded,255,255,255,0)) ||
       !SDL_SetSurfaceBlendMode(img,SDL_BLENDMODE_NONE) || !SDL_BlitSurface(img,NULL,padded,&inset) ||
       !SDL_UpdateTexture(p->texture,&upload,padded->pixels,padded->pitch)) goto done;
    if(rect.y!=p->y) { p->y=rect.y; p->shelf=0; }
    p->x=rect.x+rect.w+2;
    p->shelf=SDL_max(p->shelf,rect.h+2);
    p->used=r->stamp;
    ++p->count;
    g=glyph_slot(p,key,op->glyph_index);
    *g=(Glyph){key,op->glyph_index,rect,(float)img->w/logical->w,(float)img->h/logical->h,type==TTF_IMAGE_COLOR};
    *texture=p->texture;
done:
    SDL_DestroySurface(logical);
    SDL_DestroySurface(padded);
    SDL_DestroySurface(img);
    return g;
}

static int submit(SDL_Renderer *renderer,const Quad *quads,int count,SDL_FColor color) {
    SDL_FColor old_color;
    SDL_BlendMode old_blend;
    bool filling=false,ok=true;
    for(int i=0;ok && i<count;i++) {
        const Quad *q=&quads[i];
        if(q->texture) {
            float red=q->colored?1:color.r,green=q->colored?1:color.g,blue=q->colored?1:color.b;
            ok=SDL_SetTextureColorModFloat(q->texture,red,green,blue) &&
                SDL_SetTextureAlphaModFloat(q->texture,color.a) &&
                SDL_RenderTexture(renderer,q->texture,&q->src,&q->dst);
        } else {
            if(!filling) {
                if(!SDL_GetRenderDrawColorFloat(renderer,&old_color.r,&old_color.g,&old_color.b,&old_color.a) ||
                   !SDL_GetRenderDrawBlendMode(renderer,&old_blend)) return -1;
                filling=true;
                ok=SDL_SetRenderDrawBlendMode(renderer,SDL_BLENDMODE_BLEND) &&
                    SDL_SetRenderDrawColorFloat(renderer,color.r,color.g,color.b,color.a);
            }
            ok=ok && SDL_RenderFillRect(renderer,&q->dst);
        }
    }
    if(filling) {
        SDL_SetRenderDrawColorFloat(renderer,old_color.r,old_color.g,old_color.b,old_color.a);
        SDL_SetRenderDrawBlendMode(renderer,old_blend);
    }
    return ok?1:-1;
}
int ce_draw_text_sharp(SDL_Renderer *renderer,TTF_Text *text,float x,float y) {
    int scale=(int)(ce_text_pixel_density(renderer)*64);
    if(scale<=64 || !text || !TTF_UpdateText(text)) return 0;
    SDL_Rect bounds;
    if(SDL_RenderClipEnabled(renderer)) {
        if(!SDL_GetRenderClipRect(renderer,&bounds)) return 0;
    } else {
        if(!SDL_GetRenderViewport(renderer,&bounds)) return 0;
        bounds.x=bounds.y=0;
    }
    SDL_FRect visible={(float)bounds.x,(float)bounds.y,(float)bounds.w,(float)bounds.h};
    Raster *r=renderer_raster(renderer);
    if(!r) return 0;
    ++r->stamp;
    /* Resolve every visible glyph before drawing. Pages used by this run
     * stay pinned, so a failed upload can fall back without double painting. */
    int count=0;
    FaceKey key={0};
    TTF_Font *font=NULL;
    TTF_TextData *data=text->internal;
    for(int i=0;i<data->num_ops;i++) {
        const TTF_DrawOperation *op=&data->ops[i];
        if(op->cmd==TTF_DRAW_COMMAND_NOOP) continue;
        bool glyph=op->cmd==TTF_DRAW_COMMAND_COPY;
        if(!glyph && op->cmd!=TTF_DRAW_COMMAND_FILL) return 0;
        SDL_Rect dest=glyph?op->copy.dst:op->fill.rect;
        Quad quad={.dst={x+dest.x,y+dest.y,(float)dest.w,(float)dest.h}};
        if(!SDL_HasRectIntersectionFloat(&quad.dst,&visible)) continue;
        if(glyph) {
            if(op->copy.glyph_font!=font) {
                font=op->copy.glyph_font;
                if(!font || !TTF_FontIsScalable(font) || TTF_GetFontSDF(font)) return 0;
                key=(FaceKey){TTF_GetFontProperties(font),TTF_GetFontGeneration(font),scale};
                if(!key.source || !key.generation) return 0;
            }
            Glyph *g=resolve(r,renderer,key,&op->copy,&quad.texture);
            if(!g) return 0;
            SDL_Rect src=op->copy.src;
            if(src.w<=0 || src.h<=0) continue;
            quad.src=(SDL_FRect){g->pixels.x+src.x*g->sx,g->pixels.y+src.y*g->sy,
                SDL_min(src.w*g->sx,g->pixels.w-src.x*g->sx),SDL_min(src.h*g->sy,g->pixels.h-src.y*g->sy)};
            quad.colored=g->colored;
            if(quad.src.w<=0 || quad.src.h<=0) continue;
            /* Synthetic italic bounds may reserve more than the bitmap. An
             * omitted transparent region must not stretch the remaining ink. */
            quad.dst.w*=quad.src.w/(src.w*g->sx);
            quad.dst.h*=quad.src.h/(src.h*g->sy);
        }
        if(count==r->capacity) {
            if(count>=MAX_QUADS) return 0;
            int capacity=count?count*2:64;
            Quad *more=realloc(r->quads,(size_t)capacity*sizeof *more);
            if(!more) return 0;
            r->quads=more; r->capacity=capacity;
        }
        r->quads[count++]=quad;
    }
    return submit(renderer,r->quads,count,data->color);
}
bool ce_draw_text(SDL_Renderer *renderer,TTF_Text *text,float x,float y) {
    int result=ce_draw_text_sharp(renderer,text,x,y);
    return result?result>0:TTF_DrawRendererText(text,x,y);
}
