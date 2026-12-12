/*
  Copyright (C) 1997-2025 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely.
*/

/* This is an example of using SDL_ttf to create a multi-line editbox
 * with full IME support.
 */

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>

/* Define this if you want to test the surface text engine */
#define TEST_SURFACE_ENGINE

struct EditBox;
typedef void (*EditBoxRectCallback)(const SDL_FRect *, void *);
typedef struct EditBoxLayout {
    /* prepare must return false to use the complete plain-text path. Geometry
     * is local to edit->rect; all offsets address edit->text->text, including
     * temporary IME text. Callbacks never own or commit editor text. */
    bool (*prepare)(void *, struct EditBox *);
    bool (*caret)(void *, int, bool, SDL_FRect *);
    int (*hit)(void *, float, float);
    int (*step)(void *, int, int);
    void (*selection)(void *, int, int, EditBoxRectCallback, void *);
    bool (*draw)(void *, float, float, int, int);
    float (*adjacent_line_y)(void *, float current_y, int direction); /* Optional for spaced rows. */
    /* Optional manuscript decoration, before IME, candidate and caret overlays. */
    void (*after_text)(void *,bool rich,int selection_start,int selection_end);
    /* Optional painting between the text and caret, for a collapsed selection
     * with no IME preedit. rich identifies the layout used for this frame. */
    void (*draw_focus)(void *, float, float, bool rich);
} EditBoxLayout;

typedef struct EditBox {
    SDL_Window *window;
    SDL_Renderer *renderer;
    TTF_Font *font;
    TTF_Text *text;
    Uint64 text_revision; /* Includes temporary IME text and its restoration. */
    SDL_FRect rect;
    bool has_focus;

    /* Cursor support */
    int cursor;
    int cursor_length;
    bool cursor_visible;
    Uint64 last_cursor_change;
    SDL_FRect cursor_rect;
    const EditBoxLayout *layout;
    void *layout_userdata;
    bool cursor_trailing;

    /* Highlight support */
    bool highlighting;
    int highlight1;
    int highlight2;
    int selection_unit; /* 0: character, 1: word, 2: logical paragraph */
    int selection_anchor_start, selection_anchor_end;

    /* IME composition */
    int composition_start;
    int composition_length;
    int composition_cursor;
    int composition_cursor_length;
    /* Committed state before preedit, restored on cancellation. */
    char *composition_snapshot;
    int composition_saved_cursor;
    int composition_saved_highlight1;
    int composition_saved_highlight2;
    bool composition_saved_trailing;
    int composition_removed_length;

    /* IME candidates */
    TTF_Text *candidates;
    int selected_candidate_start;
    int selected_candidate_length;

#ifdef TEST_SURFACE_ENGINE
    SDL_Surface *window_surface;
#endif
} EditBox;


extern EditBox *EditBox_Create(SDL_Window *window, SDL_Renderer *renderer, TTF_TextEngine *engine, TTF_Font *font, const SDL_FRect *rect);
extern void EditBox_Destroy(EditBox *edit);
extern void EditBox_SetFocus(EditBox *edit, bool focus);
/* Use this instead of replacing text->text directly when loading/undoing a
 * document. It discards stale preedit and normalizes byte offsets. */
extern bool EditBox_SetText(EditBox *edit, const char *text);
extern bool EditBox_CancelComposition(EditBox *edit);
extern void EditBox_SetLayout(EditBox *edit, const EditBoxLayout *layout, void *userdata);
/* Caret in text-local coordinates, using the same layout as drawing/hit test. */
extern bool EditBox_CaretRect(EditBox *edit, int offset, SDL_FRect *rect);
extern bool EditBox_CursorBlinkDue(const EditBox *edit, Uint64 now);
/* Move to the left or right edge of the current selection without taking a step. */
extern bool EditBox_CollapseSelection(EditBox *edit, bool right);
extern void EditBox_Draw(EditBox *edit);
extern void EditBox_MoveCursorLeft(EditBox *edit);
extern void EditBox_MoveCursorRight(EditBox *edit);
extern void EditBox_MoveCursorUp(EditBox *edit);
extern void EditBox_MoveCursorDown(EditBox *edit);
extern void EditBox_MoveCursorBeginningOfLine(EditBox *edit);
extern void EditBox_MoveCursorEndOfLine(EditBox *edit);
extern void EditBox_MoveCursorBeginning(EditBox *edit);
extern void EditBox_MoveCursorEnd(EditBox *edit);
extern void EditBox_Backspace(EditBox *edit);
extern void EditBox_BackspaceToBeginning(EditBox *edit);
extern void EditBox_DeleteToEnd(EditBox *edit);
extern void EditBox_Delete(EditBox *edit);
extern void EditBox_SelectAll(EditBox *edit);
extern bool EditBox_DeleteHighlight(EditBox *edit);
extern void EditBox_Copy(EditBox *edit);
extern void EditBox_Cut(EditBox *edit);
extern void EditBox_Paste(EditBox *edit);
extern void EditBox_Insert(EditBox *edit, const char *text);
extern bool EditBox_HandleEvent(EditBox *edit, SDL_Event *event);

