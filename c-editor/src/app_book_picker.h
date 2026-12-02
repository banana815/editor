#ifndef CE_APP_BOOK_PICKER_H
#define CE_APP_BOOK_PICKER_H

typedef enum {
    BOOK_LIST, BOOK_SCOPE, BOOK_ALL, BOOK_UP, BOOK_DOWN, BOOK_REMOVE,
    BOOK_BACK, BOOK_NEXT, BOOK_CLOSE, BOOK_CONTROL_COUNT
} BookControl;

typedef struct { char *name; bool included,material; } BookFile;
typedef struct {
    bool open, arrange, all_files, filtered, restore_input, pressed, dragged, awaiting_save, manual_selection;
    BookFile *files;
    size_t *visible, *order;
    size_t file_count, visible_count, count, row, pressed_row;
    size_t manuscripts,visible_manuscripts;
    BookControl focus, pressed_control;
    char *title;
    SDL_FRect area, list, header, summary, buttons[BOOK_CONTROL_COUNT];
    float scroll, press_x, press_y, press_scroll;
} BookPicker;
#endif
