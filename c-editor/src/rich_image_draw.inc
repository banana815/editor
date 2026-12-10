/* SDL's software renderer scales an off-screen copy into a surface the size
 * of the entire destination before clipping and blending it. For a long
 * scrolling image, sample the visible pixels at their original positions.
 * A normal texture copy still handles hardware and small or unusual blits. */
enum { IMAGE_SCALE_UNKNOWN, IMAGE_SCALE_NATIVE, IMAGE_SCALE_FULL, IMAGE_SCALE_STAGED };
#define IMAGE_TILE_PIXELS (2u * 1024u * 1024u)
typedef struct {
    int64_t step,first;
    int source;
} ImageAxis;
typedef struct { int first,last; unsigned weight; } ImageSample;
static ImageAxis image_axis(int source,int destination) {
    int64_t step=((int64_t)source<<16)/destination;
    return (ImageAxis){step,(step+1)/2-32768,source};
}
static ImageSample image_sample(ImageAxis axis,int64_t position) {
    if(position<0) return (ImageSample){0,0,0};
    int i=(int)(position>>16);
    if(i>=axis.source-1) return (ImageSample){axis.source-1,axis.source-1,0};
    return (ImageSample){i,i+1,(unsigned)(position>>9)&127u};
}
static SDL_Rect image_source_rect(ImageAxis x,ImageAxis y,SDL_Rect tile) {
    int left=image_sample(x,x.first+tile.x*x.step).first;
    int top=image_sample(y,y.first+tile.y*y.step).first;
    int right=image_sample(x,x.first+(tile.x+tile.w-1)*x.step).last;
    int bottom=image_sample(y,y.first+(tile.y+tile.h-1)*y.step).last;
    return (SDL_Rect){left,top,right-left+1,bottom-top+1};
}
static void sample_image(const SDL_Surface *source,SDL_Rect src,ImageAxis x,ImageAxis y,
                         SDL_Rect tile,Uint8 *pixels,int pitch,int mode) {
    int64_t py=y.first+tile.y*y.step;
    for(int row=0;row<tile.h;row++,py+=y.step,pixels+=pitch) {
        ImageSample vertical=image_sample(y,py);
        const Uint8 *a=(const Uint8*)source->pixels+(size_t)(vertical.first-src.y)*source->pitch;
        const Uint8 *b=(const Uint8*)source->pixels+(size_t)(vertical.last-src.y)*source->pitch;
        int64_t px=x.first+tile.x*x.step;
        for(int col=0;col<tile.w;col++,px+=x.step) {
            ImageSample horizontal=image_sample(x,px);
            int p=4*(horizontal.first-src.x),q=4*(horizontal.last-src.x);
            unsigned wy=vertical.weight,wx=horizontal.weight;
            for(int ch=0;ch<4;ch++) {
                unsigned left=a[p+ch]*(128-wy)+b[p+ch]*wy;
                unsigned right=a[q+ch]*(128-wy)+b[q+ch]*wy;
                if(mode==IMAGE_SCALE_STAGED) { left&=~127u; right&=~127u; }
                pixels[col*4+ch]=(Uint8)((left*(128-wx)+right*wx)>>14);
            }
        }
    }
}
/* SDL 3.2/3.4 uses 16.16 pixel centers and seven fractional bits. Some
 * builds round between the two axes. Check the linked software scaler once
 * per renderer instead of inferring its implementation from the host CPU. */
static int image_scale_mode(SDL_Renderer *renderer) {
    const char *key="notelab.software_image_scaler";
    SDL_PropertiesID props=SDL_GetRendererProperties(renderer);
    int mode=(int)SDL_GetNumberProperty(props,key,IMAGE_SCALE_UNKNOWN);
    if(mode!=IMAGE_SCALE_UNKNOWN) return mode;
    int version=SDL_GetVersion();
    mode=IMAGE_SCALE_NATIVE;
    if(SDL_VERSIONNUM_MAJOR(version)==3 &&
       (SDL_VERSIONNUM_MINOR(version)==2 || SDL_VERSIONNUM_MINOR(version)==4)) {
        Uint32 original[20],reference[77],sample[77];
        for(size_t i=0;i<SDL_arraysize(original);i++) original[i]=(Uint32)(2654435761u*(i+1));
        SDL_Surface *s=SDL_CreateSurfaceFrom(5,4,SDL_PIXELFORMAT_ARGB8888,original,5*4);
        SDL_Surface *d=SDL_CreateSurfaceFrom(11,7,SDL_PIXELFORMAT_ARGB8888,reference,11*4);
        bool measured=s && d && SDL_SetSurfaceBlendMode(s,SDL_BLENDMODE_NONE) &&
                      SDL_BlitSurfaceScaled(s,NULL,d,NULL,SDL_SCALEMODE_LINEAR);
        if(measured) {
            for(int candidate=IMAGE_SCALE_FULL;candidate<=IMAGE_SCALE_STAGED;candidate++) {
                sample_image(s,(SDL_Rect){0,0,5,4},image_axis(5,11),image_axis(4,7),
                             (SDL_Rect){0,0,11,7},(Uint8*)sample,11*4,candidate);
                if(!memcmp(reference,sample,sizeof sample)) { mode=candidate; break; }
            }
        }
        SDL_DestroySurface(d); SDL_DestroySurface(s);
        if(!measured) return IMAGE_SCALE_NATIVE;
    }
    SDL_SetNumberProperty(props,key,mode);
    return mode;
}
/* Keep the stock texture as the single owned image. A 1:1 copy with blending
 * disabled exposes its decoded source texels, including transparent RGB.
 * Render targets have independent viewport, scale, clip and presentation. */
static SDL_Surface *read_image_tile(SDL_Renderer *renderer,SDL_Texture *image,SDL_BlendMode blend,SDL_Rect src) {
    SDL_Texture *saved=SDL_GetRenderTarget(renderer);
    SDL_Texture *tile=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_TARGET,src.w,src.h);
    if(!tile) return NULL;
    SDL_FRect rect; SDL_RectToFRect(&src,&rect);
    bool ok=SDL_SetRenderTarget(renderer,tile) && SDL_SetTextureBlendMode(image,SDL_BLENDMODE_NONE) &&
            SDL_RenderTexture(renderer,image,&rect,NULL);
    SDL_Surface *pixels=ok?SDL_RenderReadPixels(renderer,NULL):NULL;
    if(!SDL_SetTextureBlendMode(image,blend)) { SDL_SetTextureBlendMode(image,blend); ok=false; }
    if(!SDL_SetRenderTarget(renderer,saved)) { SDL_SetRenderTarget(renderer,saved); ok=false; }
    SDL_DestroyTexture(tile);
    if(!ok || (pixels && (pixels->format!=SDL_PIXELFORMAT_ARGB8888 || pixels->w!=src.w || pixels->h!=src.h))) {
        SDL_DestroySurface(pixels); return NULL;
    }
    return pixels;
}
static bool draw_image_tile(SDL_Renderer *renderer,SDL_Texture *image,SDL_BlendMode blend,int mode,
                            ImageAxis x,ImageAxis y,SDL_Rect tile,SDL_Rect src,const SDL_FRect *dest) {
    SDL_Surface *pixels=read_image_tile(renderer,image,blend,src);
    if(!pixels) return false;
    /* A streaming surface uses the same SDL blitter as the original scaled
     * intermediate. Static textures may enable RLE and blend differently. */
    SDL_Texture *part=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_STREAMING,tile.w,tile.h);
    void *out=NULL; int pitch=0;
    bool ok=part && SDL_SetTextureBlendMode(part,blend) && SDL_LockTexture(part,NULL,&out,&pitch);
    if(ok) {
        sample_image(pixels,src,x,y,tile,out,pitch,mode);
        SDL_UnlockTexture(part);
        ok=SDL_RenderTexture(renderer,part,NULL,dest);
    }
    SDL_DestroySurface(pixels); SDL_DestroyTexture(part);
    return ok;
}
static bool draw_image(SDL_Renderer *renderer,SDL_Texture *image,const SDL_FRect *dest,const SDL_FRect *visible) {
    if(!SDL_HasRectIntersectionFloat(visible,dest)) return true;
    const char *driver=SDL_GetRendererName(renderer);
    if(!driver || strcmp(driver,"software")) return SDL_RenderTexture(renderer,image,NULL,dest);
    float sx,sy;
    int lw,lh,ow,oh;
    SDL_RendererLogicalPresentation presentation;
    if(!SDL_GetRenderScale(renderer,&sx,&sy) || !SDL_GetRenderLogicalPresentation(renderer,&lw,&lh,&presentation) ||
       !SDL_GetCurrentRenderOutputSize(renderer,&ow,&oh)) return false;
    SDL_FRect logical={0};
    if(presentation!=SDL_LOGICAL_PRESENTATION_DISABLED && lw>0 && lh>0) {
        if(!SDL_GetRenderLogicalPresentationRect(renderer,&logical)) return false;
        sx*=logical.w/lw; sy*=logical.h/lh;
    }
    float dw=dest->w*sx,dh=dest->h*sy,dx=dest->x*sx,dy=dest->y*sy;
    if((sx!=1 && sx!=2) || (sy!=1 && sy!=2) ||
       !(dw>=1 && dh>=1 && dw<=65535 && dh<=65535) || !(fabsf(dx)<0x1p29f && fabsf(dy)<0x1p29f) ||
       (dw<=ow && dh<=oh)) return SDL_RenderTexture(renderer,image,NULL,dest);
    /* SDL truncates the scaled copy rectangle and offsets it by the integer
     * pixel viewport. Using an integer render scale keeps the 1:1 return
     * copy and the current clip on those same physical pixels. */
    SDL_Rect vp;
    if(!SDL_GetRenderViewport(renderer,&vp)) return false;
    float vx=floorf(vp.x*sx+logical.x),vy=floorf(vp.y*sy+logical.y);
    if(!(fabsf(vx)<0x1p29f && fabsf(vy)<0x1p29f)) return SDL_RenderTexture(renderer,image,NULL,dest);
    SDL_FRect physical={0,0,(float)ow,(float)oh};
    SDL_FRect clip={visible->x*sx+vx,visible->y*sy+vy,visible->w*sx,visible->h*sy};
    if(!SDL_GetRectIntersectionFloat(&clip,&physical,&clip)) return true;
    SDL_Rect window={(int)clip.x,(int)clip.y,(int)clip.w,(int)clip.h};
    SDL_Rect full={(int)dx+(int)vx,(int)dy+(int)vy,(int)dw,(int)dh},area;
    if(!SDL_GetRectIntersection(&full,&window,&area)) return true;
    if((full.w==image->w && full.h==image->h) || (uint64_t)full.w*full.h<4*(uint64_t)area.w*area.h ||
       ((uint64_t)image->w<<16)/full.w>INT_MAX || ((uint64_t)image->h<<16)/full.h>INT_MAX)
        return SDL_RenderTexture(renderer,image,NULL,dest);
    SDL_ScaleMode filter; SDL_BlendMode blend; Uint8 r,g,b,a;
    if(!SDL_GetTextureScaleMode(image,&filter) || !SDL_GetTextureBlendMode(image,&blend) ||
       !SDL_GetTextureColorMod(image,&r,&g,&b) || !SDL_GetTextureAlphaMod(image,&a)) return false;
    SDL_PropertiesID props=SDL_GetTextureProperties(image);
    SDL_Texture *target=SDL_GetRenderTarget(renderer);
    SDL_Colorspace output=(SDL_Colorspace)(target?
        SDL_GetNumberProperty(SDL_GetTextureProperties(target),SDL_PROP_TEXTURE_COLORSPACE_NUMBER,SDL_COLORSPACE_UNKNOWN):
        SDL_GetNumberProperty(SDL_GetRendererProperties(renderer),SDL_PROP_RENDERER_OUTPUT_COLORSPACE_NUMBER,SDL_COLORSPACE_UNKNOWN));
    if(filter!=SDL_SCALEMODE_LINEAR || (blend!=SDL_BLENDMODE_BLEND && blend!=SDL_BLENDMODE_NONE) ||
       r!=255 || g!=255 || b!=255 || a!=255 || image->w<=1 || image->h<=1 || image->w>65535 || image->h>65535 ||
       !SDL_ISPIXELFORMAT_ALPHA(image->format) || SDL_BYTESPERPIXEL(image->format)!=4 ||
       SDL_ISPIXELFORMAT_10BIT(image->format) || output!=SDL_COLORSPACE_SRGB ||
       SDL_GetNumberProperty(props,SDL_PROP_TEXTURE_COLORSPACE_NUMBER,SDL_COLORSPACE_UNKNOWN)!=SDL_COLORSPACE_SRGB)
        return SDL_RenderTexture(renderer,image,NULL,dest);
    int mode=image_scale_mode(renderer);
    if(mode==IMAGE_SCALE_NATIVE) return SDL_RenderTexture(renderer,image,NULL,dest);
    ImageAxis x=image_axis(image->w,full.w),y=image_axis(image->h,full.h);
    SDL_Rect tile={area.x-full.x,area.y-full.y,area.w,0};
    int end=tile.y+area.h;
    while(tile.y<end) {
        tile.h=SDL_min(end-tile.y,(int)(IMAGE_TILE_PIXELS/tile.w));
        SDL_Rect src=image_source_rect(x,y,tile);
        while((uint64_t)src.w*src.h>IMAGE_TILE_PIXELS && tile.h>1) {
            tile.h/=2; src=image_source_rect(x,y,tile);
        }
        SDL_FRect target={(float)(full.x+tile.x-(int)vx)/sx,(float)(full.y+tile.y-(int)vy)/sy,
                          (float)tile.w/sx,(float)tile.h/sy};
        if(!draw_image_tile(renderer,image,blend,mode,x,y,tile,src,&target)) return false;
        tile.y+=tile.h;
    }
    return true;
}
