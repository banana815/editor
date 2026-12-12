#include "image_codec.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* stb_image's temporary allocations are bounded as well as its final pixels. */
typedef union { size_t size; long double alignment; void *pointer; unsigned char reserved[16]; } ImageAllocation;
static size_t image_allocated;
#define IMAGE_MEMORY_LIMIT ((size_t)128*1024*1024)
static void *image_malloc(size_t size) {
    if(size>IMAGE_MEMORY_LIMIT-image_allocated || size>SIZE_MAX-sizeof(ImageAllocation)) return NULL;
    ImageAllocation *a=malloc(sizeof(*a)+size); if(!a) return NULL;
    a->size=size; image_allocated+=size; return a+1;
}
static void image_free(void *p) { if(p) { ImageAllocation *a=(ImageAllocation*)p-1; image_allocated-=a->size; free(a); } }
static void *image_realloc(void *p,size_t size) {
    if(!p) return image_malloc(size);
    ImageAllocation *a=(ImageAllocation*)p-1; size_t old=a->size;
    if(size>IMAGE_MEMORY_LIMIT-(image_allocated-old) || size>SIZE_MAX-sizeof(*a)) return NULL;
    a=realloc(a,sizeof(*a)+size); if(!a) return NULL;
    image_allocated=image_allocated-old+size; a->size=size; return a+1;
}
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_MAX_DIMENSIONS 16384
#define STBI_MALLOC image_malloc
#define STBI_REALLOC image_realloc
#define STBI_FREE image_free
#include "../vendor/stb_image.h"
static uint32_t image_be32(const unsigned char *p) { return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3]; }
static uint32_t image_crc32(const unsigned char *p,size_t n) {
    uint32_t crc=UINT32_MAX;
    while(n--) { crc^=*p++; for(unsigned bit=0;bit<8;bit++) crc=(crc>>1)^((0u-(crc&1u))&0xedb88320u); }
    return crc^UINT32_MAX;
}
static bool image_png_complete(const unsigned char *b,size_t size) {
    size_t at=8; bool first=true,content=false;
    while(at<size) {
        if(size-at<12) return false;
        uint32_t n=image_be32(b+at); if(n>size-at-12) return false;
        if(first && (n!=13 || memcmp(b+at+4,"IHDR",4))) return false;
        first=false;
        if(image_crc32(b+at+4,4+(size_t)n)!=image_be32(b+at+8+n)) return false;
        if(!memcmp(b+at+4,"IDAT",4)) content=true;
        if(!memcmp(b+at+4,"IEND",4)) return !n && content && at+12==size;
        at+=(size_t)n+12;
    }
    return false;
}
static void png_u32(unsigned char *at,uint32_t value) {
    at[0]=(unsigned char)(value>>24); at[1]=(unsigned char)(value>>16);
    at[2]=(unsigned char)(value>>8); at[3]=(unsigned char)value;
}
/* One zlib stream of uncompressed DEFLATE blocks. Each scanline uses PNG
 * filter zero. No compressor, OS codec, temporary file or second copy needed. */
bool ce_image_encode_png(const unsigned char *pixels,unsigned width,unsigned height,unsigned char **out,size_t *size) {
    if(!pixels || !width || !height || width>16384 || height>16384 ||
       width>CE_IMAGE_MAX_PIXELS/height || !out || !size) return false;
    size_t stride=4*(size_t)width,row=stride+1;
    size_t idat=6+(row+5*((row+65534)/65535))*height;
    unsigned char *png=calloc(57+idat,1);
    if(!png) return false;
    memcpy(png,"\x89PNG\r\n\x1a\n",8);
    png_u32(png+8,13); memcpy(png+12,"IHDR",4);
    png_u32(png+16,width); png_u32(png+20,height); png[24]=8; png[25]=6;
    png_u32(png+29,image_crc32(png+12,17));
    png_u32(png+33,(uint32_t)idat); memcpy(png+37,"IDAT",4);
    unsigned char *p=png+41;
    *p++=0x78; *p++=0x01;
    uint32_t a=1,b=0;
    for(unsigned y=0;y<height;y++) {
        for(size_t x=0;x<row;) {
            size_t n=row-x>65535?65535:row-x;
            *p++=(y+1==height && x+n==row)?1:0;
            *p++=(unsigned char)n; *p++=(unsigned char)(n>>8);
            *p++=(unsigned char)~n; *p++=(unsigned char)(~n>>8);
            if(!x) { p[0]=0; memcpy(p+1,pixels,n-1); }
            else memcpy(p,pixels+x-1,n);
            for(size_t j=0;j<n;j++) { a=(a+p[j])%65521; b=(b+a)%65521; }
            p+=n; x+=n;
        }
        pixels+=stride;
    }
    png_u32(p,b<<16|a); p+=4;
    png_u32(p,image_crc32(png+37,4+idat)); p+=4;
    memcpy(p+4,"IEND",4); png_u32(p+8,image_crc32(p+4,4));
    *out=png; *size=57+idat; return true;
}
bool ce_image_decode(const void *bytes,size_t size,CeImageInfo *info,unsigned char **pixels,char *error,size_t capacity) {
    const unsigned char *b=bytes; const char *extension=NULL; int w=0,h=0,n=0;
    if(bytes && size>=8 && !memcmp(b,"\x89PNG\r\n\x1a\n",8)) extension="png";
    else if(bytes && size>=3 && b[0]==255 && b[1]==216 && b[2]==255) extension="jpg";
    else if(bytes && size>=2 && b[0]=='B' && b[1]=='M') extension="bmp";
    if(!extension || size>CE_IMAGE_MAX_BYTES ||
       (!strcmp(extension,"png") && !image_png_complete(b,size)) ||
       (!strcmp(extension,"jpg") && (b[size-2]!=255 || b[size-1]!=217)) ||
       !stbi_info_from_memory(b,(int)size,&w,&h,&n) ||
       w<=0 || h<=0 || (size_t)w>CE_IMAGE_MAX_PIXELS/(size_t)h) goto failed;
    unsigned char *decoded=stbi_load_from_memory(b,(int)size,&w,&h,&n,4);
    if(!decoded) goto failed;
    unsigned char *copy=NULL;
    if(pixels) { size_t length=(size_t)w*(size_t)h*4; copy=malloc(length); if(copy) memcpy(copy,decoded,length); }
    stbi_image_free(decoded);
    if(pixels && !copy) goto failed;
    if(info) *info=(CeImageInfo){(unsigned)w,(unsigned)h,extension};
    if(pixels) *pixels=copy;
    if(error && capacity) *error=0;
    return true;
failed:
    if(error && capacity) snprintf(error,capacity,"图片无法解码或超出限制（PNG/JPEG/BMP，16 MiB、1600 万像素）");
    return false;
}
