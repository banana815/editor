#include "editbox.h"
#include "text_raster.h"
#include <SDL3_ttf/SDL_textengine.h>
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static const char *contents(EditBox *edit) { return edit->text->text ? edit->text->text : ""; }
static void expect(EditBox *edit, const char *value) { assert(!strcmp(contents(edit), value)); }
static void select_range(EditBox *edit, int start, int end) {
    edit->highlight1 = start;
    edit->highlight2 = end;
    edit->cursor = end;
}
static void preedit(EditBox *edit, const char *value) {
    SDL_Event event;
    SDL_zero(event);
    event.type = SDL_EVENT_TEXT_EDITING;
    event.edit.text = value;
    EditBox_HandleEvent(edit, &event);
}
static void commit(EditBox *edit, const char *value) {
    SDL_Event event;
    SDL_zero(event);
    event.type = SDL_EVENT_TEXT_INPUT;
    event.text.text = value;
    EditBox_HandleEvent(edit, &event);
}
static void key_mod(EditBox *edit, SDL_Keycode code, SDL_Keymod mod) {
    SDL_Event event;
    SDL_zero(event);
    event.type = SDL_EVENT_KEY_DOWN;
    event.key.key = code;
    event.key.mod = mod;
    EditBox_HandleEvent(edit, &event);
}
static void key(EditBox *edit, SDL_Keycode code) { key_mod(edit,code,SDL_KMOD_NONE); }

typedef struct { bool enabled; unsigned draws, selections; int step; unsigned prepares; } HookProbe;
static bool probe_prepare(void *p,EditBox *edit) {
    (void)edit;
    HookProbe *probe=p;
    ++probe->prepares;
    return probe->enabled;
}
static bool probe_caret(void *p,int offset,bool trailing,SDL_FRect *rect) {
    (void)p;
    bool second=offset>2 || (offset==2 && !trailing);
    *rect=(SDL_FRect){100+(float)(offset-(second?2:0))*10,second?50:0,1,40};
    return true;
}
static int probe_hit(void *p,float x,float y) {
    (void)p; int start=y>=40?2:0;
    return start+SDL_clamp((int)SDL_roundf((x-100)/10),0,2);
}
static int probe_step(void *p,int offset,int direction) {
    int stride=((HookProbe*)p)->step;
    return SDL_clamp(offset+direction*(stride?stride:1),0,4);
}
static void probe_selection(void *p,int start,int end,EditBoxRectCallback callback,void *context) {
    ((HookProbe*)p)->selections++;
    SDL_FRect rect={100,0,(float)(end-start)*10,40}; callback(&rect,context);
}
static bool probe_draw(void *p,float x,float y,int start,int end) {
    (void)x; (void)y; (void)start; (void)end; ((HookProbe*)p)->draws++; return true;
}
static const EditBoxLayout probe_hooks={probe_prepare,probe_caret,probe_hit,probe_step,probe_selection,probe_draw,NULL,NULL};
static void test_layout_hooks(EditBox *edit) {
    assert(EditBox_SetText(edit,"abcd"));
    HookProbe probe={.enabled=true}; EditBox_SetLayout(edit,&probe_hooks,&probe);
    edit->cursor=0;
    key(edit,SDLK_END); assert(edit->cursor==2 && edit->cursor_trailing);
    SDL_FRect rect; assert(EditBox_CaretRect(edit,2,&rect)); assert(rect.x==120 && rect.y==0);
    EditBox_MoveCursorDown(edit); assert(edit->cursor==4);
    key(edit,SDLK_HOME); assert(edit->cursor==2 && !edit->cursor_trailing);
    EditBox_MoveCursorUp(edit); assert(edit->cursor==0);
    EditBox_MoveCursorRight(edit); assert(edit->cursor==1);
    EditBox_MoveCursorLeft(edit); assert(edit->cursor==0);
    key_mod(edit,SDLK_END,SDL_KMOD_CTRL); assert(edit->cursor==4);
    key_mod(edit,SDLK_HOME,SDL_KMOD_CTRL); assert(edit->cursor==0);
    key_mod(edit,SDLK_END,SDL_KMOD_GUI); assert(edit->cursor==4);
    key_mod(edit,SDLK_HOME,SDL_KMOD_GUI|SDL_KMOD_CTRL); assert(edit->cursor==0);
    probe.step=2;
    edit->cursor=2; key(edit,SDLK_BACKSPACE); expect(edit,"cd");
    assert(EditBox_SetText(edit,"abcd")); edit->cursor=0;
    key(edit,SDLK_DELETE); expect(edit,"cd");
    assert(EditBox_SetText(edit,"abcd")); select_range(edit,1,2);
    key(edit,SDLK_BACKSPACE); expect(edit,"acd"); /* Selection wins over 2-byte cluster hook. */
    assert(EditBox_SetText(edit,"abcd")); probe.step=0;
    SDL_Event event; SDL_zero(event);
    event.type=SDL_EVENT_MOUSE_BUTTON_DOWN; event.button.button=SDL_BUTTON_LEFT; event.button.x=101; event.button.y=10;
    assert(EditBox_HandleEvent(edit,&event)); assert(edit->highlight1==0);
    event.type=SDL_EVENT_MOUSE_MOTION; event.motion.x=119; event.motion.y=60;
    assert(EditBox_HandleEvent(edit,&event)); assert(edit->highlight2==4);
    event.type=SDL_EVENT_MOUSE_BUTTON_UP; assert(EditBox_HandleEvent(edit,&event));
    EditBox_Draw(edit); assert(probe.draws==1);
    select_range(edit,0,2); preedit(edit,"ni"); EditBox_Draw(edit);
    assert(probe.selections && probe.draws==2);
    assert(EditBox_CancelComposition(edit)); expect(edit,"abcd");
    probe.enabled=false; assert(EditBox_CaretRect(edit,0,&rect)); assert(rect.x<100);
    EditBox_Draw(edit); assert(probe.draws==2);
    EditBox_SetLayout(edit,NULL,NULL);
}

static void test_keyboard_boundaries(EditBox *edit) {
    const char *clusters[]={"e\xcc\x81","中","🙂","👍🏽","👩‍💻","👨‍👩‍👧‍👦","🇨🇳"};
    for(size_t i=0;i<SDL_arraysize(clusters);i++) {
        char text[128]; SDL_snprintf(text,sizeof text,"L%sR",clusters[i]);
        assert(EditBox_SetText(edit,text)); edit->cursor=1+(int)SDL_strlen(clusters[i]);
        key(edit,SDLK_BACKSPACE); expect(edit,"LR"); assert(edit->cursor==1);
        assert(EditBox_SetText(edit,text)); edit->cursor=1;
        key(edit,SDLK_DELETE); expect(edit,"LR"); assert(edit->cursor==1);
    }
    assert(EditBox_SetText(edit,"Le\xcc\x81R")); select_range(edit,2,4);
    key(edit,SDLK_DELETE); expect(edit,"LeR"); /* Explicit partial selection remains authoritative. */
    assert(EditBox_SetText(edit,"aaaa\nbbbb\ncccc")); edit->cursor=12;
    key(edit,SDLK_HOME); assert(edit->cursor==10);
    key(edit,SDLK_UP); assert(edit->cursor==5);
    commit(edit,"Y"); key(edit,SDLK_END); assert(edit->cursor==10);
    commit(edit,"Z"); expect(edit,"aaaa\nYbbbbZ\ncccc");
    key_mod(edit,SDLK_HOME,SDL_KMOD_CTRL); assert(edit->cursor==0);
    key_mod(edit,SDLK_END,SDL_KMOD_GUI); assert(edit->cursor==16);
    const SDL_Keymod word_mods[]={SDL_KMOD_CTRL,SDL_KMOD_ALT};
    for(size_t i=0;i<SDL_arraysize(word_mods);i++) {
        SDL_Keymod mod=word_mods[i];
        assert(EditBox_SetText(edit,"one two\nthree four")); edit->cursor=18;
        key_mod(edit,SDLK_BACKSPACE,mod); expect(edit,"one two\nthree "); assert(edit->cursor==14);
        key_mod(edit,SDLK_LEFT,mod); assert(edit->cursor==8);
        key_mod(edit,SDLK_BACKSPACE,mod); expect(edit,"one two\nthree "); /* Never cross LF. */
        key_mod(edit,SDLK_RIGHT,mod); assert(edit->cursor==13);
        assert(EditBox_SetText(edit,"one two\nthree four")); edit->cursor=4;
        key_mod(edit,SDLK_DELETE,mod); expect(edit,"one \nthree four");
        key_mod(edit,SDLK_DELETE,mod); expect(edit,"one \nthree four");
        assert(EditBox_SetText(edit,"one two\nthree four")); edit->cursor=3;
        key_mod(edit,SDLK_DELETE,mod); expect(edit,"one\nthree four");
        assert(EditBox_SetText(edit,"one 🙂 two\nkeep")); edit->cursor=8;
        key_mod(edit,SDLK_BACKSPACE,mod); expect(edit,"one  two\nkeep");
        assert(EditBox_SetText(edit,"one 🙂 two\nkeep")); edit->cursor=4;
        key_mod(edit,SDLK_DELETE,mod); expect(edit,"one  two\nkeep");
        assert(EditBox_SetText(edit,"one two\nthree four")); select_range(edit,4,9);
        key_mod(edit,SDLK_BACKSPACE,mod); expect(edit,"one hree four");
    }
    const SDL_Keymod line_mods[]={SDL_KMOD_GUI,SDL_KMOD_GUI|SDL_KMOD_CTRL};
    for(size_t i=0;i<SDL_arraysize(line_mods);i++) {
        SDL_Keymod mod=line_mods[i];
        assert(EditBox_SetText(edit,"one two\nthree four")); edit->cursor=13;
        key_mod(edit,SDLK_BACKSPACE,mod); expect(edit,"one two\n four"); assert(edit->cursor==8);
        assert(EditBox_SetText(edit,"one two\nthree four")); edit->cursor=2;
        key_mod(edit,SDLK_DELETE,mod); expect(edit,"on\nthree four");
        assert(EditBox_SetText(edit,"one two\nthree four")); edit->cursor=10;
        key_mod(edit,SDLK_LEFT,mod); assert(edit->cursor==8);
        key_mod(edit,SDLK_RIGHT,mod); assert(edit->cursor==18);
        select_range(edit,0,3); key_mod(edit,SDLK_DELETE,mod); expect(edit," two\nthree four");
    }
}

static void test_horizontal_arrows(EditBox *edit) {
    HookProbe probe={.enabled=true,.step=2};
    EditBox_SetLayout(edit,&probe_hooks,&probe);
    assert(EditBox_SetText(edit,"abcd")); edit->cursor=0;
    /* The rich layout owns cursor geometry. Its two-byte steps must leave
     * the newly changed plain SDL text waiting for its first shape. */
    assert(edit->text->internal->needs_layout_update);
    key(edit,SDLK_RIGHT); assert(edit->cursor==2 && edit->text->internal->needs_layout_update);
    key(edit,SDLK_LEFT); assert(edit->cursor==0 && edit->text->internal->needs_layout_update);
    probe.step=1; probe.prepares=0;
    key_mod(edit,SDLK_RIGHT,SDL_KMOD_CTRL);
    assert(edit->cursor==4 && probe.prepares==1 && edit->text->internal->needs_layout_update);
    /* A faulty step into a UTF-8 continuation byte cannot move the caret. */
    assert(EditBox_SetText(edit,"风a")); edit->cursor=0;
    key_mod(edit,SDLK_RIGHT,SDL_KMOD_ALT); assert(edit->cursor==0);

    /* If rich preparation declines the note, visual arrows follow the RTL
     * run direction of the plain text. Each Hebrew letter takes two bytes. */
    probe.enabled=false;
    assert(EditBox_SetText(edit,"שלום") && TTF_SetTextDirection(edit->text,TTF_DIRECTION_RTL));
    edit->cursor=2;
    key(edit,SDLK_LEFT); assert(edit->cursor==4 && !edit->text->internal->needs_layout_update);
    key(edit,SDLK_RIGHT); assert(edit->cursor==2);
    assert(TTF_SetTextDirection(edit->text,TTF_DIRECTION_LTR));
    EditBox_SetLayout(edit,NULL,NULL);
}

/* Negative text offsets ask SDL_ttf to crop the first glyph's source. Compare
 * its remaining strokes to the same glyph cropped by the renderer at 2x. */
static void test_cropped_glyph(EditBox *edit) {
    SDL_Renderer *renderer=edit->renderer;
    assert(EditBox_SetText(edit,"墨"));
    assert(TTF_SetTextColor(edit->text,0,0,0,255));
    SDL_Rect clip={31,29,30,30},pixels={62,58,60,60};
    assert(SDL_SetRenderDrawColor(renderer,255,255,255,255) && SDL_RenderClear(renderer));
    assert(SDL_SetRenderClipRect(renderer,&clip));
    assert(ce_draw_text_sharp(renderer,edit->text,25,20)==1);
    assert(SDL_SetRenderClipRect(renderer,NULL));
    SDL_Surface *reference=SDL_RenderReadPixels(renderer,&pixels); assert(reference);
    assert(SDL_RenderClear(renderer));
    assert(TTF_SetTextPosition(edit->text,-6,-9));
    assert(ce_draw_text_sharp(renderer,edit->text,31,29)==1);
    TTF_TextData *data=edit->text->internal;
    assert(data->num_ops==1 && data->ops[0].cmd==TTF_DRAW_COMMAND_COPY);
    assert(data->ops[0].copy.src.x>0 && data->ops[0].copy.src.y>0);
    SDL_Surface *cropped=SDL_RenderReadPixels(renderer,&pixels); assert(cropped);
    int ink=0,error=0;
    for(int y=0;y<reference->h;y++) for(int x=0;x<reference->w;x++) {
        Uint8 a,b;
        assert(SDL_ReadSurfacePixel(reference,x,y,&a,NULL,NULL,NULL));
        assert(SDL_ReadSurfacePixel(cropped,x,y,&b,NULL,NULL,NULL));
        ink+=255-a; error+=SDL_abs((int)a-b);
    }
    /* Source texels round independently in the software texture sampler. */
    assert(ink>0 && error<ink/4);
    SDL_DestroySurface(reference); SDL_DestroySurface(cropped);
    assert(TTF_SetTextPosition(edit->text,0,0));
}

static bool same_pixels(const SDL_Surface *a,const SDL_Surface *b) {
    if(a->format!=b->format || a->w!=b->w || a->h!=b->h) return false;
    for(int y=0;y<a->h;y++) {
        const Uint8 *row_a=(const Uint8 *)a->pixels+y*a->pitch;
        const Uint8 *row_b=(const Uint8 *)b->pixels+y*b->pitch;
        if(memcmp(row_a,row_b,(size_t)a->w*SDL_BYTESPERPIXEL(a->format))) return false;
    }
    return true;
}

/* Large distinct glyphs recycle the device pages. The same string must
 * retain its pixels after recycling, a font style change, and a reset. */
static void test_cache_lifetime(EditBox *edit) {
    SDL_Renderer *renderer=edit->renderer;
    float original_size=TTF_GetFontSize(edit->font);
    assert(TTF_SetFontSize(edit->font,64));
    SDL_Surface *reference=NULL;
    for(int stage=0;stage<5;stage++) {
        if(stage==1) for(int i=0;i<160;i++) {
            char glyph[5]; *SDL_UCS4ToUTF8((Uint32)(0x5100+i),glyph)='\0';
            assert(TTF_SetTextString(edit->text,glyph,0));
            assert(ce_draw_text_sharp(renderer,edit->text,4,2)==1);
        }
        if(stage==2) TTF_SetFontStyle(edit->font,TTF_STYLE_BOLD);
        if(stage==3) TTF_SetFontStyle(edit->font,TTF_STYLE_NORMAL);
        if(stage==4) ce_text_raster_reset(renderer);
        assert(TTF_SetTextString(edit->text,"墨",0) && SDL_RenderClear(renderer));
        assert(ce_draw_text_sharp(renderer,edit->text,4,2)==1);
        SDL_Surface *frame=SDL_RenderReadPixels(renderer,NULL); assert(frame);
        if(!reference) reference=frame;
        else {
            assert(same_pixels(frame,reference)==(stage!=2));
            SDL_DestroySurface(frame);
        }
    }
    SDL_DestroySurface(reference);
    assert(TTF_SetFontSize(edit->font,original_size));
}

/* Same logical field at 1x and 2x; only rasterized glyphs should differ.
 * The native IME receives physical window coordinates for the logical caret. */
static void test_density(EditBox *edit) {
    SDL_Renderer *renderer=edit->renderer;
    SDL_FRect original=edit->rect;
    edit->rect=(SDL_FRect){5,3,128,84};
    EditBox_SetFocus(edit,false);
    assert(EditBox_SetText(edit,"墨色 Mixed case 中文"));
    assert(TTF_SetTextWrapWidth(edit->text,110));
    assert(TTF_SetTextColor(edit->text,23,31,39,255));
    SDL_FRect expected;
    assert(EditBox_CaretRect(edit,6,&expected));
    for(int scale=1;scale<=2;scale++) {
        assert(SDL_SetRenderLogicalPresentation(renderer,320/scale,200/scale,SDL_LOGICAL_PRESENTATION_STRETCH));
        assert(SDL_fabsf(ce_text_pixel_density(renderer)-scale)<.01f);
        assert(SDL_SetRenderDrawColor(renderer,255,255,255,255) && SDL_RenderClear(renderer));
        assert(TTF_DrawRendererText(edit->text,edit->rect.x,edit->rect.y));
        SDL_Surface *stock=SDL_RenderReadPixels(renderer,NULL); assert(stock);
        assert(SDL_SetRenderDrawColor(renderer,255,255,255,255) && SDL_RenderClear(renderer));
        EditBox_Draw(edit);
        SDL_Surface *actual=SDL_RenderReadPixels(renderer,NULL); assert(actual);
        assert(same_pixels(actual,stock)==(scale==1));
        SDL_DestroySurface(stock); SDL_DestroySurface(actual);
        SDL_FRect caret;
        assert(EditBox_CaretRect(edit,6,&caret) && !memcmp(&caret,&expected,sizeof caret));
    }
    SDL_Event click; SDL_zero(click);
    click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
    click.button.windowID=SDL_GetWindowID(edit->window);
    click.button.button=SDL_BUTTON_LEFT;
    click.button.x=2*(edit->rect.x+expected.x);
    click.button.y=2*(edit->rect.y+expected.y+expected.h/2);
    assert(SDL_ConvertEventToRenderCoordinates(renderer,&click));
    assert(EditBox_HandleEvent(edit,&click) && edit->cursor==6);
    click.type=SDL_EVENT_MOUSE_BUTTON_UP;
    assert(EditBox_HandleEvent(edit,&click));
    preedit(edit,"ni");
    const char *words[]={"你","拟"};
    SDL_Event candidates; SDL_zero(candidates);
    candidates.type=SDL_EVENT_TEXT_EDITING_CANDIDATES;
    candidates.edit_candidates.num_candidates=2;
    candidates.edit_candidates.candidates=words;
    candidates.edit_candidates.horizontal=true;
    EditBox_HandleEvent(edit,&candidates); assert(edit->candidates);
    SDL_Rect clip={5,3,128,84};
    assert(SDL_SetRenderClipRect(renderer,&clip));
    EditBox_Draw(edit);
    SDL_Rect after,ime;
    assert(SDL_GetRenderClipRect(renderer,&after) && !memcmp(&clip,&after,sizeof clip));
    assert(SDL_GetTextInputArea(edit->window,&ime,NULL));
    assert(ime.x==SDL_roundf(edit->cursor_rect.x*2) && ime.y==SDL_roundf(edit->cursor_rect.y*2));
    assert(ime.w==2 && ime.h==SDL_ceilf(edit->cursor_rect.h*2));
    assert(SDL_SetRenderClipRect(renderer,NULL));
    test_cropped_glyph(edit);
    test_cache_lifetime(edit);
    assert(SDL_SetRenderLogicalPresentation(renderer,0,0,SDL_LOGICAL_PRESENTATION_DISABLED));
    EditBox_SetFocus(edit,false);
    edit->rect=original;
    assert(TTF_SetTextWrapWidth(edit->text,(int)original.w));
    EditBox_SetFocus(edit,true);
}

int main(int argc, char **argv) {
    SDL_Window *window;
    SDL_Renderer *renderer;
    TTF_Font *font;
    TTF_TextEngine *engine;
    EditBox *edit;
    SDL_FRect rect = {0, 0, 320, 200};
    if (argc != 2) { fprintf(stderr, "Usage: test_editbox FONT_FILE\n"); return 2; }
    /* Never touch the real desktop or the user's clipboard. The dummy driver's
     * clipboard is an in-process string owned by this test. */
    assert(SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "SDL_VIDEODRIVER", "dummy", true));
    assert(SDL_Init(SDL_INIT_VIDEO));
    assert(!strcmp(SDL_GetCurrentVideoDriver(), "dummy"));
    assert(TTF_Init());
    window = SDL_CreateWindow("EditBox tests", 320, 200, SDL_WINDOW_HIDDEN);
    assert(window);
    renderer = SDL_CreateRenderer(window, "software");
    assert(renderer);
    font = TTF_OpenFont(argv[1], 16);
    if (!font) fprintf(stderr, "Cannot open test font: %s\n", SDL_GetError());
    assert(font);
    engine = TTF_CreateRendererTextEngine(renderer);
    assert(engine);
    edit = EditBox_Create(window, renderer, engine, font, &rect);
    assert(edit);
    EditBox_SetFocus(edit, true);

    assert(EditBox_SetText(edit, "original text"));
    edit->cursor = 8;
    assert(SDL_SetClipboardText("clipboard sentinel"));
    EditBox_Copy(edit);
    {
        char *clipboard=SDL_GetClipboardText();
        assert(clipboard && !strcmp(clipboard,"clipboard sentinel"));
        SDL_free(clipboard);
    }
    EditBox_Cut(edit);
    expect(edit, "original text");
    assert(edit->cursor == 8);

    select_range(edit, 3, 12);
    /* Simulate an old caller replacing text without resetting its selection. */
    assert(TTF_SetTextString(edit->text, "x", 0));
    EditBox_Copy(edit);
    {
        char *clipboard = SDL_GetClipboardText();
        assert(clipboard && !strcmp(clipboard, "clipboard sentinel"));
        SDL_free(clipboard);
    }
    assert(edit->cursor == 1 && edit->highlight1 == -1 && edit->highlight2 == -1);
    EditBox_Cut(edit);
    expect(edit, "x");
    edit->cursor = INT_MAX;
    EditBox_Backspace(edit);
    expect(edit, "");
    assert(edit->cursor == 0);

    assert(EditBox_SetText(edit, "中A"));
    edit->cursor = 2; /* Inside a three-byte UTF-8 character. */
    EditBox_Insert(edit, "X");
    expect(edit, "X中A");
    assert(edit->cursor == 1);
    edit->cursor = 3;
    EditBox_Delete(edit);
    expect(edit, "XA");
    assert(edit->cursor == 1);
    select_range(edit, 0, 2);
    EditBox_Insert(edit, "\xc0\xaf"); /* Invalid UTF-8 must not delete selection. */
    expect(edit, "XA");

    assert(EditBox_SetText(edit, "原文ABC"));
    select_range(edit, 0, 6);
    preedit(edit, "ni");
    expect(edit, "niABC");
    assert(edit->composition_snapshot && edit->composition_length == 2);
    preedit(edit, "nih");
    expect(edit, "nihABC");
    /* Return is for the IME to handle; it cannot insert a newline/commit pinyin. */
    key(edit, SDLK_RETURN);
    expect(edit, "nihABC");
    preedit(edit, "");
    expect(edit, "原文ABC");
    assert(!edit->composition_snapshot && !edit->composition_length);
    assert(edit->cursor == 6 && edit->highlight1 == 0 && edit->highlight2 == 6);
    preedit(edit, "ni");
    commit(edit, "你");
    expect(edit, "你ABC");
    assert(edit->cursor == 3 && !edit->composition_snapshot && !edit->composition_length);
    preedit(edit, ""); /* A trailing editing-ended event must not undo the commit. */
    expect(edit, "你ABC");
    commit(edit, "好");
    expect(edit, "你好ABC");

    select_range(edit, 0, 6);
    preedit(edit, "test");
    EditBox_SetFocus(edit, false);
    expect(edit, "你好ABC");
    assert(!edit->has_focus && !edit->composition_snapshot);
    commit(edit, "ignored");
    preedit(edit, "ignored");
    expect(edit, "你好ABC");
    EditBox_SetFocus(edit, true);
    preedit(edit, "pending");
    assert(EditBox_SetText(edit, "another document"));
    assert(EditBox_CancelComposition(edit));
    expect(edit, "another document");

    select_range(edit, 0, 7);
    preedit(edit, "pinyin");
    key(edit, SDLK_ESCAPE);
    expect(edit, "another document");
    assert(!edit->composition_snapshot && edit->has_focus);

    /* Valid cut and paste also exercise dummy clipboard ownership. */
    select_range(edit, 0, 7);
    EditBox_Cut(edit);
    expect(edit, " document");
    assert(edit->cursor == 0);
    EditBox_Paste(edit);
    expect(edit, "another document");
    test_layout_hooks(edit);
    test_keyboard_boundaries(edit);
    test_horizontal_arrows(edit);
    test_density(edit);
    assert(EditBox_SetText(edit,"another document"));
    select_range(edit, 0, 7);
    preedit(edit, "unfinished"); /* Destroy frees active composition snapshot. */
    EditBox_Destroy(edit);
    TTF_DestroyRendererTextEngine(engine);
    TTF_CloseFont(font);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    TTF_Quit();
    SDL_Quit();
    puts("editbox: all tests passed");
    return 0;
}
