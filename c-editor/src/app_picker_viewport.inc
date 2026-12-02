#ifdef __EMSCRIPTEN__
/* The browser may pan or shrink its visual viewport without resizing SDL's
 * canvas. Keep normalized canvas edges so DPR and safe insets stay in SDL. */
static SDL_FRect picker_web_view={0,0,1,1};
EMSCRIPTEN_KEEPALIVE void note_picker_visible_canvas(float x,float y,float w,float h) {
    picker_web_view=(SDL_FRect){x,y,w,h};
    SDL_Event event; SDL_zero(event); event.type=SDL_EVENT_WINDOW_EXPOSED;
    SDL_PushEvent(&event);
}
EM_JS(void, picker_watch_viewport, (void), {
    const view=window.visualViewport, canvas=Module.canvas;
    if(!view || !canvas) return;
    let previous=[0,0,1,1], scheduled=false;
    function measure() {
        scheduled=false;
        const r=canvas.getBoundingClientRect();
        if(!r.width || !r.height) return;
        const clamp=n=>Math.min(1,Math.max(0,n));
        const x=clamp((view.offsetLeft-r.left)/r.width), y=clamp((view.offsetTop-r.top)/r.height);
        const right=clamp((view.offsetLeft+view.width-r.left)/r.width);
        const bottom=clamp((view.offsetTop+view.height-r.top)/r.height);
        const next=[x,y,right-x,bottom-y].map(Math.fround);
        if(next.every((v,i)=>v===previous[i])) return;
        previous=next;
        _note_picker_visible_canvas(next[0],next[1],next[2],next[3]);
    }
    function schedule() {
        if(!scheduled) { scheduled=true; requestAnimationFrame(measure); }
    }
    view.addEventListener('resize',schedule);
    view.addEventListener('scroll',schedule);
    window.addEventListener('resize',schedule);
    window.addEventListener('scroll',schedule);
    measure();
})
#endif

static SDL_FRect picker_visible_area(App *a) {
    SDL_FRect area={0,0,(float)a->width,(float)a->height};
#ifdef __EMSCRIPTEN__
    static bool watching;
    if(!watching) { watching=true; picker_watch_viewport(); }
    SDL_FRect v=picker_web_view;
    if(v.x!=0 || v.y!=0 || v.w!=1 || v.h!=1) {
        int w,h; float x,y,right,bottom;
        if(SDL_GetWindowSize(a->window,&w,&h) &&
           SDL_RenderCoordinatesFromWindow(a->renderer,v.x*w,v.y*h,&x,&y) &&
           SDL_RenderCoordinatesFromWindow(a->renderer,(v.x+v.w)*w,(v.y+v.h)*h,&right,&bottom)) {
            SDL_FRect visible={x,y,right-x,bottom-y},overlap;
            if(SDL_GetRectIntersectionFloat(&area,&visible,&overlap)) area=overlap;
        }
    }
#endif
    return area;
}
