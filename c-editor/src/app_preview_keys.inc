#include <float.h>
/* A publication owns its reader keys until the writer clicks the manuscript
 * in a split window. Workspace navigation is still available from the reader. */
static bool preview_key_event(App *a,const SDL_Event *e) {
    BlogPreview *p=&a->preview;
    if(!preview_visible(a) || !p->keyboard) return false;
    if(e->type!=SDL_EVENT_KEY_DOWN)
        return e->type==SDL_EVENT_KEY_UP || e->type==SDL_EVENT_TEXT_INPUT || e->type==SDL_EVENT_TEXT_EDITING;
    SDL_Keycode key=e->key.key;
    bool command=e->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI),shift=e->key.mod&SDL_KMOD_SHIFT;
    if(command || (e->key.mod&SDL_KMOD_ALT)) {
        if(command && !(e->key.mod&SDL_KMOD_ALT) && (key==SDLK_P ||
           (shift && (key==SDLK_F || key==SDLK_O || key==SDLK_T || key==SDLK_E || key==SDLK_M))))
            return false;
        return true;
    }
    float page=SDL_max(1,p->viewport.h-32);
    switch(key) {
        case SDLK_ESCAPE:
            if(!e->key.repeat) preview_close(a);
            break;
        case SDLK_TAB: {
            int control=p->keyboard_control;
            if(shift) control=control<=1?4:control-1;
            else control=control>=4?1:control+1;
            p->keyboard_control=control;
            break;
        }
        case SDLK_UP: preview_scroll_by(a,-40); break;
        case SDLK_DOWN: preview_scroll_by(a,40); break;
        case SDLK_PAGEUP: preview_scroll_by(a,-page); break;
        case SDLK_PAGEDOWN: preview_scroll_by(a,page); break;
        case SDLK_HOME: preview_scroll_by(a,-FLT_MAX); break;
        case SDLK_END: preview_scroll_by(a,FLT_MAX); break;
        case SDLK_SPACE: case SDLK_RETURN: case SDLK_KP_ENTER:
            if(p->keyboard_control && !e->key.repeat) preview_activate_control(a,p->keyboard_control-1);
            else if(key==SDLK_SPACE && !p->keyboard_control) preview_scroll_by(a,shift?-page:page);
            break;
    }
    return true;
}
