#ifndef CE_CSS_COLOR_H
#define CE_CSS_COLOR_H
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

static inline int ce_hex_digit(unsigned char c) {
    if(c>='0' && c<='9') return c-'0';
    if(c>='a' && c<='f') return c-'a'+10;
    if(c>='A' && c<='F') return c-'A'+10;
    return -1;
}
/* Numeric CSS colors shared by screen layout and Word publication. Each
 * caller supplies its own named colors and treatment of the alpha channel. */
static inline bool ce_css_color_channels(const char *s,unsigned char rgba[4]) {
    unsigned char channels[4]={0,0,0,255};
    if(!strncmp(s,"rgb(",4) || !strncmp(s,"rgba(",5)) {
        unsigned count=s[3]=='a'?4:3;
        const char *p=s+count+1;
        for(unsigned i=0;i<count;i++) {
            char *end;
            double value=strtod(p,&end);
            if(end==p || !isfinite(value)) return false;
            p=end+strspn(end," \t");
            if(*p=='%') { value=value/100*(i==3?1:255); ++p; }
            if(i==3) value*=255;
            if(value<0 || value>255) return false;
            channels[i]=(unsigned char)floor(value+0.5);
            p+=strspn(p," \t");
            if(*p++!=(i+1<count?',':')')) return false;
        }
        if(p[strspn(p," \t")]) return false;
    } else {
        size_t n=strlen(s);
        if(*s!='#' || (n!=4 && n!=5 && n!=7 && n!=9)) return false;
        size_t digits=n<=5?1:2;
        for(size_t i=0;i<(n-1)/digits;i++) {
            size_t at=1+i*digits;
            int hi=ce_hex_digit((unsigned char)s[at]),lo=ce_hex_digit((unsigned char)s[at+digits-1]);
            if(hi<0 || lo<0) return false;
            channels[i]=(unsigned char)(hi*16+lo);
        }
    }
    memcpy(rgba,channels,sizeof channels);
    return true;
}
#endif
