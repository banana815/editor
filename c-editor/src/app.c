/* Note Lab: shared C application, used by SDL's desktop/mobile/web entry points. */
#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <SDL3_ttf/SDL_ttf.h>
#include "document.h"
#include "document_internal.h"
#include "writing_revision.h"
#include "writing_stats.h"
#include "list_writing_stats.h"
#include "writing_store.h"
#include "writing_positions.h"
#include "article_history.h"
#include "writing_appearance.h"
#include "writing_internal.h"
#include "manuscript_internal.h"
#include "document_search.h"
#include "document_publish.h"
#include "publish_epub.h"
#include "publish_docx.h"
#include "document_diff.h"
#include "workspace_backup.h"
#include "app_outline_state.h"
#include "app_article_excerpt.h"
#include "article_excerpt_document.h"
#include "app_images_state.h"
#include "app_recovery_state.h"
#include "image_publish.h"
#include "platform_image_clipboard.h"
#include "app_preview_state.h"
#include "app_tool_state.h"
#include "app_list_stats_view.h"
#include "app_saved_filters_panel.h"
#include "app_book_picker.h"
#include <time.h>
#include "rich_layout.h"
#include "text_raster.h"
#include "citations.h"
#include "citation_session.h"
#include "bibliography_archive.h"
#include "bibliography_selection.h"
#include "library_panel.h"
#include "platform_import.h"
#include "platform_library_source.h"
#include "cJSON.h"
#include "csl_json.h"
#include "note_store.h"
#include "article_picker.h"
#include "platform_persistence.h"
#include "platform_export.h"
#include "platform_web_input.h"
#include "touch_gesture.h"
#include "editor_clipboard.h"
#include "document_slice.h"
#include "document_internal.h"
#include "editbox.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
EM_JS(void,web_set_unsaved,(int unsaved),{ Module.editorUnsaved = !!unsaved; })
EM_JS(void,web_set_dashboard_keys,(int mode),{ Module.editorDashboardKeys = mode; })
#endif

typedef enum { PROMPT_NONE, PROMPT_NEW, PROMPT_FIND, PROMPT_LINK, PROMPT_DELETE,
    PROMPT_REPLACE_QUERY, PROMPT_REPLACE_VALUE, PROMPT_SEARCH_ALL,
    PROMPT_FOLDER, PROMPT_TAGS, PROMPT_GOAL, PROMPT_GROUP_GOAL, PROMPT_NEW_FOLDER, PROMPT_TAG_FILTER, PROMPT_FILTER_KEYWORD, PROMPT_SAVE_FILTER, PROMPT_RESTORE_NAME, PROMPT_FOOTNOTE, PROMPT_DEADLINE, PROMPT_GROUP_DEADLINE, PROMPT_QUICK_OPEN, PROMPT_TABLE,
    PROMPT_IMAGE_ALT, PROMPT_IMAGE_CAPTION, PROMPT_IMAGE_WIDTH, PROMPT_PICKER, PROMPT_HEADING_PICKER, PROMPT_SYNOPSIS, PROMPT_BOOK_TITLE, PROMPT_SAVE_EXCERPT, PROMPT_SAVED_FILTER_NAME,
    PROMPT_LIBRARY_SEARCH, PROMPT_CITATION_PAGE, PROMPT_CITATION_NOTE, PROMPT_LIBRARY_SOURCE } Prompt;
static bool list_picker_prompt(Prompt mode) { return mode==PROMPT_PICKER || mode==PROMPT_HEADING_PICKER; }
static bool goal_prompt(Prompt mode) { return mode==PROMPT_GOAL || mode==PROMPT_GROUP_GOAL; }
typedef enum {
    MAN_FOLDER, MAN_TAGS, MAN_PIN, MAN_STATUS, MAN_GOAL, MAN_PARAGRAPH,
    MAN_HISTORY, MAN_TRASH, MAN_NEW_FOLDER, MAN_FOLDERS, MAN_TAG_FILTER, MAN_STATUS_FILTER,
    MAN_CLEAR_FILTER, MAN_BACKUP, MAN_RECOVER, MAN_MOVE_UP, MAN_MOVE_DOWN, MAN_MATERIAL_FILTER,
    MAN_KEYWORD_FILTER, MAN_SAVE_FILTER, MAN_FILTERS, MAN_SPLIT, MAN_MERGE_NEXT,
    MAN_COMPILE_MD, MAN_COMPILE_HTML, MAN_COMPILE_EPUB, MAN_COMPILE_DOCX, MAN_SAVED_FILTERS, MAN_SORT, MAN_HOME_COUNT,
    MAN_RESTORE= MAN_HOME_COUNT, MAN_DIFF, MAN_BUTTON_COUNT
} ManagerAction;
typedef enum { LIB_CLOSE, LIB_IMPORT, LIB_ITEMS, LIB_CURRENT, LIB_SEARCH,
    LIB_COLLECTIONS, LIB_ALL, LIB_DESCENDANTS, LIB_PAGE, LIB_NOTE, LIB_INSERT,
    LIB_OPEN_ITEM, LIB_OPEN_PDF, LIB_STYLE, LIB_SYNC, LIB_VIEW, LIB_RETRY,
    LIB_CHECK_ALL, LIB_CHECK_NONE, LIB_BIBLIOGRAPHY, LIB_SOURCE, LIB_SOURCE_REFRESH, LIB_SOURCE_CANCEL, LIB_BUTTON_COUNT } LibraryAction;
typedef enum { ACT_SIDEBAR, ACT_NEW, ACT_SAVE, ACT_UNDO, ACT_REDO, ACT_BOLD,
    ACT_ITALIC, ACT_UNDERLINE, ACT_HIGHLIGHT, ACT_RED, ACT_LINK, ACT_BULLETS,
    ACT_NUMBERS, ACT_HEADING, ACT_FIND, ACT_THEME, ACT_TYPEWRITER,
    ACT_LINE_UPPER, ACT_LINE_MIDDLE, ACT_LINE_LOWER, ACT_ZOOM_IN, ACT_ZOOM_OUT, ACT_ZOOM_RESET, ACT_COLUMN_WIDTH, ACT_LINE_SPACING, ACT_JSON,
    ACT_DELETE, ACT_REFRESH, ACT_PARAGRAPH, ACT_CLEAR, ACT_LEFT, ACT_CENTER,
    ACT_RIGHT, ACT_JUSTIFY, ACT_FIND_PREVIOUS, ACT_FIND_NEXT, ACT_MOVE_UP,
    ACT_MOVE_DOWN, ACT_INDENT, ACT_OUTDENT, ACT_FOCUS, ACT_OUTLINE, ACT_TOOLS,
    ACT_MANAGE, ACT_REPLACE, ACT_REPLACE_ALL, ACT_SEARCH_ALL, ACT_COPY_MD, ACT_COPY_HTML, ACT_EXPORT_MD, ACT_EXPORT_HTML, ACT_EXPORT_EPUB, ACT_EXPORT_BOOK, ACT_EXPORT_DOCX,
    ACT_LIST_STATS, ACT_SAVED_FILTERS, ACT_MATERIAL, ACT_HISTORY_BACK, ACT_HISTORY_FORWARD, ACT_LINE_MARKER, ACT_IMAGE, ACT_IMAGE_ALT, ACT_IMAGE_CAPTION, ACT_IMAGE_WIDTH, ACT_PREVIEW, ACT_SYNOPSIS, ACT_SAVE_EXCERPT, ACT_PICKER, ACT_SENTENCE_FOCUS, ACT_SELECT_SENTENCE, ACT_EXPORT_STYLED_EPUB, ACT_EXPORT_STYLED_DOCX, ACT_TABLE, ACT_CODE, ACT_STRIKE, ACT_COMMENT, ACT_FOOTNOTE, ACT_DASHBOARD, ACT_QUICK_OPEN, ACT_SPLIT_REF, ACT_TASK_TOGGLE, ACT_COUNT } Action;
typedef struct { const char *label; Action action; SDL_FRect box; } Button;
typedef struct { size_t file; char *folder; unsigned char status; bool pinned,material; int64_t modified_ms; int32_t order; } ArticleRow;
typedef struct {
    size_t selected;
    float focus_scroll;
    bool keyboard,restore_input,pending,outside,previous_sidebar,previous_manual;
    SDL_FPoint outside_start;
} ArticleNavigation;
typedef struct {
    Uint64 revision;
    int cursor,highlight1,highlight2;
    float scroll,width,height;
    bool manual,trailing;
} PositionObservation;
enum { ARTICLE_ROW_HEIGHT = 72, SIDEBAR_LIST_TOP = 44 };
enum { WRITING_FONT_STEP=2 };

typedef struct { TTF_Font *base, *emoji; unsigned references; } WritingFonts;
typedef struct {
    char *name;
    CeDocument *doc;
    CeCitationSession *citations;
    CeRichLayout *rich;
    TTF_Text *plain;
    WritingFonts *plain_fonts;
    bool material,dragging;
    SDL_FRect area,body,buttons[3];
    float scroll,down_y,origin,height,shaped_width;
    CeWritingPrefs shaped_prefs;
    uint64_t images_revision;
} SplitReference;
typedef enum { DASH_OVERVIEW, DASH_OUTLINE, DASH_NOTES, DASH_TYPOGRAPHY, DASH_REVISION, DASH_TAB_COUNT } DashboardTab;
typedef struct { CeMark kind; size_t start,end,span; } DashboardMark;
typedef struct {
    DashboardTab tab;
    SDL_FRect area,body,close,tabs[DASH_TAB_COUNT];
    bool navigating,pressed,dragged;
    size_t selected;
    float scroll,down_x,down_y,origin;
    DashboardMark *marks;
    size_t mark_count;
    uint64_t marks_revision;
    bool marks_valid,history_loaded,history_ok;
    CeRevisionReport report;
    uint64_t revision_checked;
    bool revision_cached,revision_ok;
    size_t next_issue;
    char revision_summary[128];
    bool group_loaded,group_ok;
    size_t group_sheets,group_materials;
    CeWritingStats sibling_stats;
    int64_t history_day;
    CeWritingHistorySummary history;
} Dashboard;
typedef struct { size_t index; int score; bool heading; } QuickHit;
typedef struct {
    QuickHit *hits;
    char *query,*pending_note;
    size_t count,selected,first,visible;
    SDL_FRect rows;
    uint64_t revision;
    bool pressed,dragged;
    float down_x,down_y;
    size_t drag_first;
} QuickOpen;
typedef struct EditorClipboardRequest EditorClipboardRequest;
typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    TTF_Font *font, *ui_font, *emoji_font, *emoji_ui_font;
    TTF_Font *writing_font, *writing_emoji_font, *writing_plain_font;
    TTF_Font *caption_font, *emoji_caption_font;
    TTF_TextEngine *engine;
    /* Bounded cache for short interface strings, shared across panels. */
    struct {
        TTF_Text *text;
        TTF_Font *font;
        Uint32 hash;
    } labels[64];
    size_t label_victim;
    EditBox *edit, *prompt;
    CeDocument *doc;
    CeRichLayout *rich;
    Uint64 rich_text_revision;
    const CeDocument *sentence_model;
    uint64_t sentence_revision,sentence_text_revision;
    size_t sentence_caret,sentence_first,sentence_last;
    bool sentence_plain_valid;
    TTF_SubString sentence_plain_from,sentence_plain_to;
    float rich_width;
    bool rich_valid, rich_dirty, rich_dark;
    size_t preedit_block_start, preedit_block_end;
    PlatformExport *export_job;
    struct BookExportJob *book_export;
    BookPicker book;
    char export_style_warning[224];
    PlatformImport *import_job;
    PlatformLibrarySource *source_job;
    char *source_pending_config;
    PlatformImportKind import_kind;
    char *pending_note_json, *pending_note_stem;
    CeLibraryPanel library;
    bool library_open, library_citation_mode, library_dragging, library_drag_moved, library_pressed_check;
    float library_drag_y, library_drag_origin, library_drag_origin_x, library_outer_scroll, library_content_height;
    size_t library_insert_offset, library_pressed_row;
    CeCitationProfile citation_style;
    CeCitationSession *citation_session;
    uint64_t citation_revision;
    bool citation_normalized_pending;
    char citation_warning[512], edit_error[512];
    char *citation_id, *citation_title, *citation_page, *citation_note;
    char *citation_item_uri, *citation_pdf_uri, *insert_page, *insert_note;
    SDL_FRect library_button, library_area, library_rows, library_buttons[LIB_BUTTON_COUNT];
    NoteStore store;
    NoteStore library_store;
    char *notes_root, *base_notes_root;
    bool library_store_ready, library_cache_saving, library_unsaved, library_restore_failed;
    char library_warning[512];
    NoteList files;
    char *active, *previous_article;
    CeWritingPositions positions;
    CeListStatsScan list_scan;
    bool list_scanning;
    char list_error[256];
    CeWritingGroupGoal list_goal;
    bool list_goal_available;
    char list_goal_folder[256],list_goal_error[256];
    CeArticleHistory history;
    struct {
        int direction;
        uint64_t revision;
        char target[256]; /* Empty for back/forward through visit history. */
    } article_switch;
    CeAppearanceStore appearance;
    CeWritingPosition before_ime,reflow_anchor;
    uint64_t reflow_revision,reflow_session;
    bool reflow_valid;
    PositionObservation position_observed;
    Uint64 position_due,fingerprint,fingerprint_revision;
    bool fingerprint_valid,before_ime_valid;
    char *search_keyword;
    char *saving_name, *saving_snapshot;
    bool saving, persistence_error, saving_history_failed;
    char status[512];
    int status_width;
    bool passive_status, passive_prompt_result;
    TTF_Text *focus_feedback;
    Prompt prompt_mode;
    char prompt_error[512], *prompt_invalid_value;
    TTF_Text *prompt_detail;
    SDL_FRect prompt_detail_area;
    int prompt_detail_height;
    float prompt_detail_scroll, prompt_drag_y;
    bool prompt_submitting, prompt_detail_drag;
    bool prompt_goal_words;
    SDL_FRect goal_unit_buttons[2];
    uint64_t prompt_generation;
    size_t *picker_files,picker_capacity,picker_count,picker_selected,picker_pressed;
    Uint64 picker_revision,picker_content_revision;
    const CeDocument *picker_model;
    bool picker_restore_editor,picker_reveal_selection;
    SDL_FRect picker_list,picker_title_button,picker_history_buttons[2];
    int picker_history_pressed;
    float picker_scroll,picker_press_x,picker_press_y,picker_press_scroll;
    bool picker_pending,picker_dragged;
    size_t table_block;
    uint64_t table_revision;
    size_t selection_start, selection_end;
    EditorClipboardRequest *clipboard_event;
    unsigned typing_mask, typing_enabled;
    ToolSelection tool_selection;
    size_t typing_anchor;
    uint64_t typing_revision;
    char *typing_color, *typing_highlight, *typing_link, *typing_footnote;
    bool inline_markdown_enabled;
    SDL_FRect editor_area, sidebar_area, note_import_button, prompt_area, prompt_input_area, prompt_accept, prompt_cancel;
    int width, height;
    float display_density;
    float scroll, sidebar_scroll, sidebar_width, prompt_scroll;
    CeTouchGesture touch;
    uint64_t touch_revision, touch_last_tick;
    int touch_select_anchor, touch_menu_pressed;
    int touch_prior_cursor,touch_prior_start,touch_prior_end;
    bool touch_prior_trailing,touch_prior_manual_scroll;
    float touch_prior_scroll;
    bool touch_ui_active, touch_menu_visible;
    bool touch_articles, touch_articles_moved;
    float touch_articles_scroll;
    SDL_TouchID touch_ui_device;
    SDL_FingerID touch_ui_finger;
    SDL_FRect touch_menu_buttons[4];
    SDL_FRect tools_panel,tools_list;
    int tools_group,tools_selected,tools_pressed_tab,tools_pressed_item;
    float tools_scroll,tools_press_x,tools_press_y,tools_press_scroll;
    bool tools_pointer,tools_moved,tools_pressed_outside,tools_restore_input;
    ArticleNavigation article_nav;
    bool resizing_sidebar;
    bool dark, sidebar, sidebar_manual, typewriter, scroll_manual, smoke;
    bool line_marker;
    int column_width,line_spacing;
    int typewriter_band; /* -1 upper third, 0 middle, 1 lower third */
    bool focus, outline, tools;
    bool outline_keyboard,outline_restore_input,outline_previous_sidebar,outline_previous_manual,outline_outside;
    SDL_FPoint outline_outside_start;
    float outline_article_scroll,outline_focus_scroll;
    bool focus_options_open, focus_options_restore_input;
    int focus_options_row;
    OutlineView outline_view;
    CeAppImages images;
    RecoveryState recovery;
    BlogPreview preview;
    SplitReference split_ref;
    SDL_FRect focus_button, focus_options_button, outline_button, tools_button;
    CeWritingStats writing_stats;
    uint64_t stats_revision;
    size_t stats_start, stats_end;
    bool stats_valid;
    ListStatsPanel list_panel;
    SavedFiltersPanel saved_filters;
    CeWritingStore writing_store;
    CeArticleInfo article_info;
    bool manager_open, paragraph_focus, sentence_focus, manager_diff,sort_modified;
    char touch_article_name[256];
    int manager_mode, manager_selected, status_filter, material_filter;
    SDL_FRect manager_area, manager_buttons[MAN_BUTTON_COUNT], manager_rows, manager_preview, manager_close;
    float manager_scroll, manager_preview_scroll, manager_preview_height;
    CeArchiveList manager_archives;
    char *manager_preview_text, *manager_archive_data, *manager_archive_name;
    char folder_filter[256], tag_filter[512];
    ArticleExcerpts excerpts;
    uint64_t excerpt_revision;
    char excerpt_source[256];
    ArticleRow *visible_files;
    size_t visible_count;
    Uint64 history_at;
    uint64_t article_stats_revision;
    CeWritingStats article_stats;
    bool article_stats_valid;
    CeWritingPrefs prefs;
    WritingFonts *writing_fonts,*durable_fonts,*flushing_fonts;
    CeWritingPrefs durable_prefs,flushing_prefs;
    bool prefs_flushing,prefs_rollback_pending;
    bool dashboard_open;
    Dashboard dashboard;
    QuickOpen quick;
    SDL_FRect dashboard_button;
    float editor_available;
    size_t session_baseline_chars, session_baseline_words;
    CeSmartFilter sidebar_filter,*manager_filters;
    size_t manager_filter_count;
    ManagerAction pending_sheet_action;
    uint64_t pending_sheet_revision;
    int pending_sheet_cursor;
    uint64_t full_stats_revision;
    CeWritingStats full_stats;
    bool full_stats_valid;
    bool manager_pointer,manager_moved,manager_preview_drag;
    float manager_pointer_x,manager_pointer_y,manager_pointer_last_y;
    char *replace_query,*replace_text,*all_search_query;
    bool replace_all,search_open,search_scope_folder;
    unsigned search_flags;
    size_t search_count,search_skipped;
    SearchHit *search_hits;
    struct SearchScan *search_scan;
    SDL_FRect search_area,search_close,search_again,search_toggles[3],search_rows;
    float search_scroll;
    bool search_dragging,search_drag_moved;
    float search_drag_x,search_drag_y,search_drag_scroll;
    size_t search_pressed_row,search_selected;
    Uint64 undo_typed_at;
    uint64_t undo_revision;
    size_t undo_caret;
    bool undo_typing,ime_commit_pending;
    size_t typed_dash; /* Start + 1 of a just-typed "- " bullet eligible for a checkbox. */
    bool link_click_pending;
    int link_click_offset;
    float link_click_x,link_click_y;
    Uint64 link_click_ready_at;
    uint64_t link_click_revision;
    Uint64 edited_at;
    bool redraw;
    unsigned frames;
    const char *screenshot;
    Button buttons[4];
} App;

static bool book_export_start(App *a,const char *title,char *const *names,size_t count);
static void book_export_cancel(App *a);
static void book_export_tick(App *a);
static size_t book_export_done_count(const App *a);
static void book_picker_export_done(App *a,bool success);
static void book_picker_begin(App *a);
static void book_picker_submit(App *a,const char *title);
static void book_picker_layout(App *a);
static void reveal_cursor(App *a);
static void writing_layout_change(App *a,Action which);
static const char *writing_layout_label(const App *a,Action which);
static void writing_column(App *a,float left,float pane_width,bool focus);
static void scroll_editor_to(App *a,float position);
static void editing_break(App *a);
static void layout(App *a);
static void tools_set_open(App *a,bool open);
static void position_record(App *a);
static void position_enter(App *a);
static bool position_write(App *a);
static void position_checkpoint(App *a);
static bool position_cancel_preedit(App *a);
static bool position_capture_anchor(App *a,CeWritingPosition *p);
static bool position_restore_anchor(App *a,const CeWritingPosition *p);
static size_t outline_count(App *a);
static bool outline_refresh(App *a);
static void outline_clear(App *a);
static void outline_cancel_pointer(App *a);
static void outline_select_context(App *a);
static void outline_leave_keyboard(App *a);
static bool outline_is_visible(const App *a) {
    return a->focus ? a->outline_keyboard : a->outline && a->sidebar;
}
static bool preview_visible(const App *a) {
    return a->active && (a->focus ? a->preview.focus_visible : a->preview.open);
}
static bool outline_overlays(const App *a) {
    return a->focus || a->width<700 ||
        (a->preview.open && a->width-SDL_min(a->sidebar_width,a->width*.72f)<760);
}
static void preview_toggle(App *a);
static void preview_reset(App *a);
static void preview_release_keyboard(App *a);
static void preview_close(App *a);
static void preview_return_to_writer(App *a);
static void split_ref_reset(App *a);
static void split_ref_toggle(App *a);
static bool split_ref_choose(App *a,const char *preferred);
static bool split_ref_at_window(App *a,float x,float y);
static void dashboard_toggle(App *a);
static void quick_show(App *a);
static bool writing_change_prefs(App *a,CeWritingPrefs next,bool persist);
static void appearance_save(App *a);
static bool writing_retry_prefs(App *a);
static bool dashboard_prompt_accept(App *a,const char *value);
static bool manager_ready(App *a);
static bool manager_filter_files(App *a);
static bool manager_filter_rows(App *a,const NoteList *previous);
static void manager_note_saved(App *a,const char *name);
static void article_list_leave(App *a);
static void article_list_begin(App *a);
static void article_list_open(App *a,size_t row);
static bool article_list_visible(const App *a) {
    return !outline_is_visible(a) && (a->focus?a->article_nav.keyboard:a->sidebar) && a->sidebar_area.w>0;
}
static bool article_list_candidate(const App *a,size_t row) {
    return a->article_nav.keyboard && row==a->article_nav.selected;
}
static void manager_load_article(App *a);
static bool manager_save_info(App *a);
static bool manager_checkpoint(App *a,bool force);
static void manager_show(App *a,int mode);
static void manager_close(App *a);
static void saved_filters_submit(App *a,const char *value);
static void list_stats_start(App *a);
static void list_stats_cancel(App *a);
static bool list_stats_running(const App *a);
static CeListStatsView list_stats_view(const App *a,bool include_material);
static bool manager_prompt_accept(App *a,const char *value);
static void recovery_backup(App *a);
static void recovery_import(App *a);
static bool recovery_activate(App *a,const char *relative,const char *root);
static void clipped_label(App *a,const char *text,SDL_FRect rect,SDL_Color color);
static void small_label(App *a,const char *text,SDL_FRect box,SDL_Color color);
static void editor_clipboard_action(App *a, CeEditorClipboardAction action);
static bool typing_set(App *a,size_t offset,CeMark mark,const char *value,bool enabled);
static bool typing_current(App *a,size_t offset);
static void library_show(App *a);
static void library_close(App *a);
static void library_layout(App *a);
static void library_draw(App *a);
static void library_event(App *a, SDL_Event *event);
static void library_import_poll(App *a);
static bool library_prompt_accept(App *a, const char *value);
static bool library_cache_save(App *a);
static bool library_cache_load(App *a, bool startup);
static bool library_source_begin(App *a, const char *kind, const char *location);
static void library_source_refresh(App *a);
static void library_source_poll(App *a);
static char *library_source_config(const char *kind,const char *location);
static cJSON *library_source_read(App *a);
static void document_import_begin(App *a);
static bool document_import_prepare(App *a, const PlatformImportFile *file);
static void document_import_finish(App *a);

static char *copy_string(const char *s) {
    size_t len = strlen(s) + 1;
    char *out = malloc(len);
    if (out) memcpy(out, s, len);
    return out;
}
static void message(App *a, const char *s) {
    if(a->prompt_submitting) {
        a->passive_prompt_result=false;
        SDL_strlcpy(a->prompt_error,s,sizeof a->prompt_error);
        a->redraw=true;
        return;
    }
    a->passive_status=false;
    SDL_strlcpy(a->status,s,sizeof a->status);
    a->status_width=0;
    if(a->caption_font) TTF_GetStringSize(a->caption_font,a->status,0,&a->status_width,NULL);
    a->redraw=true;
}
/* Successful background updates are still reported in the workspace. */
static void passive_message(App *a,const char *text) {
    message(a,text);
    if(a->prompt_submitting) a->passive_prompt_result=true;
    else a->passive_status=true;
}
static void citation_diagnostics(App *a) {
    const CeCitationProcessStats *stats=ce_citation_prepared_stats(ce_citation_session_prepared(a->citation_session));
    if(!stats) return;
    const char *warning=stats->missing_term?"引用样式缺少所需术语，请检查格式结果":
        stats->malformed_markup?"文献字段含未闭合格式标记，已按原文保留，请检查":
        stats->literal_markup?"文献字段含不支持的格式标记，已按原文保留，请检查":"";
    SDL_strlcpy(a->citation_warning,warning,sizeof a->citation_warning);
}
static CeDocument *edit_candidate(App *a) {
    CeDocument *candidate=ce_document_copy(a->doc);
    if(!candidate) SDL_strlcpy(a->edit_error,"内存不足，原文保持不变",sizeof a->edit_error);
    else a->edit_error[0]=0;
    return candidate;
}
/* Ordinary edits can transfer the candidate's prepared indexes directly.
 * Conversion rules retain their candidate until the spelling undo is adopted. */
static bool edit_apply(App *a,CeDocument **pending,bool changed,
    const CeCitationProfile *override,bool force,const CeDocumentCommitHook *hook,bool retain) {
    CeDocument *candidate=*pending;
    if(!candidate) return false;
    if(!changed) {
        SDL_strlcpy(a->edit_error,ce_document_error(candidate),sizeof a->edit_error);
        return false;
    }
    bool ok;
    if(hook || retain) {
        ok=ce_citation_session_apply_before_commit(&a->citation_session,a->doc,candidate,
            &a->library.library,override,force,hook,a->edit_error,sizeof a->edit_error);
    } else {
        *pending=NULL;
        ok=ce_citation_session_apply_owned(&a->citation_session,a->doc,candidate,
            &a->library.library,override,force,a->edit_error,sizeof a->edit_error);
    }
    if(ok) {
        ++a->citation_revision;
        if(a->citation_session) {
            a->citation_style=ce_citation_session_profile(a->citation_session);
            citation_diagnostics(a);
        }
    }
    return ok;
}
static bool has_typing_style(const App *a,size_t start,size_t end,const char *text) {
    return a->typing_mask && a->typing_revision==a->citation_revision &&
        start==end && start==a->typing_anchor && *text;
}
static bool replace_input(const App *a,CeDocument *doc,size_t start,size_t end,const char *text,bool pending) {
    if(!pending) return ce_document_replace(doc,start,end,text);
    CeStyle style={a->typing_enabled,a->typing_color,a->typing_highlight,a->typing_link,a->typing_footnote};
    if(a->typing_mask<CE_MARK_CODE) return ce_document_insert_styled(doc,start,text,a->typing_mask,&style);
    if(!ce_document_replace(doc,start,end,text)) return false;
    for(unsigned bit=CE_MARK_BOLD;bit<=CE_MARK_FOOTNOTE;bit<<=1) {
        if(!(a->typing_mask&bit)) continue;
        const char *v=bit==CE_MARK_COLOR?style.color:bit==CE_MARK_HIGHLIGHT?style.highlight:
            bit==CE_MARK_LINK?style.link:bit==CE_MARK_FOOTNOTE?style.footnote:NULL;
        if(!ce_document_style(doc,start,start+strlen(text),(CeMark)bit,v,(style.marks&bit)!=0)) return false;
    }
    return true;
}
static bool edit_commit_with_storage(App *a,CeDocument *candidate,bool changed,const CeCitationProfile *override,
                                     bool force,const CeDocumentCommitHook *hook) {
    bool ok=edit_apply(a,&candidate,changed,override,force,hook,false);
    ce_document_free(candidate);
    return ok;
}
static bool edit_commit(App *a,CeDocument *candidate,bool changed,const CeCitationProfile *override,bool force) {
    return edit_commit_with_storage(a,candidate,changed,override,force,NULL);
}
static bool writing_apply_input_rule(App *a,CeDocument *candidate,size_t caret,char last,
                                     size_t *converted_caret,CeMark *mark);
static bool writing_sync_input(void *context,CeDocument *prepared,char *error,size_t capacity);
static bool edit_replace_input(App *a,size_t start,size_t end,const char *text,size_t *rule_caret) {
    CeDocument *candidate=edit_candidate(a);
    bool pending=has_typing_style(a,start,end,text);
    bool changed=candidate && replace_input(a,candidate,start,end,text,pending);
    size_t length=strlen(text),caret=start+length,converted_caret=SIZE_MAX;
    CeMark mark=0;
    if(changed && rule_caret && length &&
       !writing_apply_input_rule(a,candidate,caret,text[length-1],&converted_caret,&mark)) {
        ce_document_free(candidate);
        return false;
    }
    CeDocumentCommitHook sync={writing_sync_input,a};
    bool converted=converted_caret!=SIZE_MAX;
    const CeDocumentCommitHook *hook=converted?&sync:NULL;
    if(converted && !strcmp(ce_document_text(candidate),ce_document_text(a->doc))) {
        /* Retyping the selected glyph can recreate the original document.
         * Its view already belongs to the live model even if commit fails. */
        if(!writing_sync_input(a,a->doc,a->edit_error,sizeof a->edit_error)) {
            ce_document_free(candidate);
            return false;
        }
        hook=NULL;
    }
    bool ok=edit_apply(a,&candidate,changed,NULL,false,hook,converted);
    if(ok && converted) {
        ce_document_adopt_input_undo(a->doc,candidate);
        *rule_caret=caret=converted_caret;
    }
    ce_document_free(candidate);
    if(ok && pending) { a->typing_revision=a->citation_revision; a->typing_anchor=caret; }
    if(ok && mark) typing_set(a,caret,mark,NULL,false);
    return ok;
}
static bool edit_replace(App *a,size_t start,size_t end,const char *text) {
    return edit_replace_input(a,start,end,text,NULL);
}
static bool edit_style(App *a,size_t start,size_t end,CeMark mark,const char *value,bool enabled) {
    CeDocument *candidate=edit_candidate(a);
    return edit_commit(a,candidate,candidate && ce_document_style(candidate,start,end,mark,value,enabled),NULL,false);
}
static bool edit_clear(App *a,size_t start,size_t end) {
    CeDocument *candidate=edit_candidate(a);
    return edit_commit(a,candidate,candidate && ce_document_clear_block_formatting(candidate,start,end),NULL,false);
}
static bool edit_alignment(App *a,size_t start,size_t end,const char *alignment) {
    CeDocument *candidate=edit_candidate(a);
    bool ok=candidate && ce_document_set_alignment(candidate,start,end,alignment);
    /* A freshly imported candidate has no undo history until a block changes. */
    if (ok && !ce_document_can_undo(candidate)) {
        ce_document_free(candidate);
        return true;
    }
    return edit_commit(a,candidate,ok,NULL,false);
}
static bool edit_block(App *a,size_t start,size_t end,CeBlockKind kind,unsigned level) {
    CeDocument *candidate=edit_candidate(a);
    return edit_commit(a,candidate,candidate && ce_document_set_block(candidate,start,end,kind,level),NULL,false);
}
static bool edit_move(App *a,size_t from,size_t to,size_t *offset) {
    CeDocument *candidate=edit_candidate(a); size_t position=0;
    bool ok=candidate && ce_document_move_block_ex(candidate,from,to,&position);
    size_t ordinal=0; bool anchored=false;
    for(size_t i=0;ok && i<ce_document_block_count(candidate);i++) {
        CeBlockInfo block;
        if(!ce_document_block_info(candidate,i,&block) || block.kind==CE_BLOCK_ENDNOTES) continue;
        if(block.start==position) { anchored=true; break; }
        ++ordinal;
    }
    ok=edit_commit(a,candidate,ok,NULL,false);
    if(ok && anchored) {
        size_t current=0;
        for(size_t i=0;i<ce_document_block_count(a->doc);i++) {
            CeBlockInfo block;
            if(!ce_document_block_info(a->doc,i,&block) || block.kind==CE_BLOCK_ENDNOTES) continue;
            if(current++==ordinal) { position=block.start; break; }
        }
    }
    if(ok && offset) *offset=position;
    return ok;
}
static void citation_refresh(App *a) {
    bool ok=ce_citation_session_build(a->doc,&a->library.library,NULL,&a->citation_session,
        a->citation_warning,sizeof a->citation_warning);
    if(ok) { a->citation_style=ce_citation_session_profile(a->citation_session); citation_diagnostics(a); }
    else { ce_citation_session_free(a->citation_session); a->citation_session=NULL; }
    ++a->citation_revision;
    if(!ok) message(a,a->citation_warning);
}
/* Only freshly evaluated C output is a display authority. Imported JSON cache
 * fields remain document data until the whole source revision is processed. */
static CeRichCitationStatus citation_resolve(void *context,const cJSON *atom,
    const CeCitationCache **cache,char *error,size_t capacity) {
    (void)error; (void)capacity;
    if(ce_bibliography_archive_eligible(atom)) {
        *cache=NULL; return CE_RICH_CITATION_ARCHIVED;
    }
    const CeCitationPrepared *prepared=ce_citation_session_prepared(context);
    if(!prepared) return CE_RICH_CITATION_UNSUPPORTED;
    const cJSON *type=cJSON_GetObjectItemCaseSensitive(atom,"type");
    if(cJSON_IsString(type) && !strcmp(type->valuestring,"zoteroEndnoteSection"))
        *cache=ce_citation_prepared_bibliography(prepared);
    else {
        const cJSON *attrs=cJSON_GetObjectItemCaseSensitive(atom,"attrs");
        const cJSON *id=cJSON_GetObjectItemCaseSensitive(attrs,"citationId");
        *cache=cJSON_IsString(id)?ce_citation_prepared_citation(prepared,id->valuestring):NULL;
    }
    return *cache?CE_RICH_CITATION_VALID:CE_RICH_CITATION_ABSENT;
}
static char *citation_export(App *a,bool html) {
    a->edit_error[0]='\0';
    if(!a->citation_session)
        return html?ce_document_export_html(a->doc):ce_document_export_json(a->doc);
    CeCitationPrepared *snapshot=NULL;
    if(!ce_citation_session_snapshot(a->citation_session,a->doc,&a->library.library,
        &snapshot,a->edit_error,sizeof a->edit_error)) return NULL;
    char *result=NULL;
    if(!html) result=copy_string(ce_citation_prepared_json(snapshot));
    else {
        CeDocument *temporary=ce_document_new();
        if(temporary && ce_document_import(temporary,ce_citation_prepared_json(snapshot),CE_FORMAT_JSON,
            a->edit_error,sizeof a->edit_error)) result=ce_document_export_html(temporary);
        if(temporary && !result) SDL_strlcpy(a->edit_error,ce_document_error(temporary),sizeof a->edit_error);
        ce_document_free(temporary);
    }
    ce_citation_prepared_free(snapshot);
    if(!result && !*a->edit_error) SDL_strlcpy(a->edit_error,"内存不足，未导出",sizeof a->edit_error);
    return result;
}
static SDL_Color secondary_ink(App *a) { return a->dark ? (SDL_Color){166,177,183,255} : (SDL_Color){89,101,105,255}; }
static SDL_Color ink(App *a) { return ce_rich_theme_for_paper(a->dark?CE_PAPER_THEME_MIDNIGHT:a->prefs.theme).text; }
static SDL_Color paper_color(unsigned theme) {
    static const SDL_Color colors[]={{255,255,253,255},{248,241,227,255},{234,242,236,255},{25,30,36,255}};
    return colors[theme];
}
static SDL_Color paper(App *a) { return paper_color(a->dark?CE_PAPER_THEME_MIDNIGHT:a->prefs.theme); }
static SDL_Color chrome(App *a) {
    static const SDL_Color colors[]={{239,242,239,255},{234,222,202,255},{217,231,219,255},{36,43,51,255}};
    return colors[a->dark?CE_PAPER_THEME_MIDNIGHT:a->prefs.theme];
}
static void fill(App *a, SDL_FRect box, SDL_Color color) {
    SDL_SetRenderDrawColor(a->renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(a->renderer, &box);
}
static bool contains(SDL_FRect r, float x, float y) {
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}
static bool preview_allows_image_drop(App *a,float window_x,float window_y) {
    if(!preview_visible(a)) return true;
    float x,y;
    if(a->preview.area.w>=a->width ||
       !SDL_RenderCoordinatesFromWindow(a->renderer,window_x,window_y,&x,&y) ||
       !contains(a->editor_area,x,y) || contains(a->preview.area,x,y)) return false;
    if(a->preview.keyboard) preview_return_to_writer(a);
    return true;
}
static TTF_Text *ui_text(App *a, TTF_Font *font, const char *str, bool *temporary) {
    size_t length=SDL_strnlen(str,513);
    *temporary=length>512;
    if(*temporary) return TTF_CreateText(a->engine,font,str,0);
    Uint32 hash=SDL_murmur3_32(str,length,font==a->caption_font);
    size_t slots=SDL_arraysize(a->labels);
    size_t slot=hash%slots;
    for(size_t i=0;i<slots;i++) {
        TTF_Text *text=a->labels[slot].text;
        if(!text) break;
        if(a->labels[slot].hash==hash && a->labels[slot].font==font && !strcmp(text->text,str))
            return text;
        slot=(slot+1)%slots;
        if(i+1==slots) {
            slot=a->label_victim;
            a->label_victim=(slot+1)%slots;
        }
    }
    TTF_Text *text=TTF_CreateText(a->engine,font,str,length);
    if(text) {
        TTF_DestroyText(a->labels[slot].text);
        a->labels[slot].text=text;
        a->labels[slot].font=font;
        a->labels[slot].hash=hash;
    }
    return text;
}
static int ui_label_width(App *a,TTF_Font *font,const char *label_text) {
    bool temporary;
    TTF_Text *text=ui_text(a,font,label_text,&temporary);
    int width=0;
    if(text) TTF_GetTextSize(text,&width,NULL);
    if(temporary) TTF_DestroyText(text);
    return width;
}

static void draw_label(App *a,TTF_Font *font,const char *str,float x,float y,SDL_Color color) {
    if(!str || !*str) return;
    bool temporary;
    TTF_Text *text=ui_text(a,font,str,&temporary);
    if(!text) return;
    TTF_SetTextColor(text,color.r,color.g,color.b,color.a);
    ce_draw_text(a->renderer,text,x,y);
    if(temporary) TTF_DestroyText(text);
}
static void label(App *a,const char *str,float x,float y,SDL_Color color) {
    draw_label(a,a->ui_font,str,x,y,color);
}
/* NoteStore guarantees portable UTF-8 names of at most 255 bytes. */
static void article_title(const char *filename,char title[256]) {
    size_t len=SDL_min(article_picker_title_length(filename),(size_t)255);
    memcpy(title,filename,len);
    title[len]='\0';
}
#include "app_article_excerpt.inc"
static void update_title(App *a) {
    a->redraw=true;
    char title[512];
    SDL_snprintf(title, sizeof(title), "%s%s — Note Lab", (ce_document_is_modified(a->doc) || a->citation_normalized_pending) ? "* " : "", a->active ? a->active : "C Editor");
    SDL_SetWindowTitle(a->window, title);
#ifdef __EMSCRIPTEN__
    web_set_unsaved(ce_document_is_modified(a->doc) || a->citation_normalized_pending || a->persistence_error || a->library_unsaved);
#endif
}
static bool refresh_files(App *a) {
    NoteList next = {0};
    if (note_store_list(&a->store, &next) != NOTE_OK) { message(a, a->store.error); return false; }
    NoteList previous=a->files;
    a->files = next;
    if(!manager_filter_rows(a,&previous)) {
        note_store_list_free(&a->files); a->files=previous; return false;
    }
    article_excerpt_reset(a);
    a->dashboard.group_loaded=false;
    note_store_list_free(&previous);
    free(a->quick.query); a->quick.query=NULL;
    if(a->prompt_mode==PROMPT_PICKER) {
        a->picker_revision=~a->prompt->text_revision;
        a->picker_pending=false;
    }
    return true;
}
static void view_text_changed(App *a) {
    a->rich_dirty = true;
    a->stats_valid = false;
    a->article_stats_valid = false;
    a->full_stats_valid = false;
    a->ime_commit_pending=false; a->typed_dash=0;
    platform_web_input_cancel();
    update_title(a);
}
static bool sync_view(App *a) {
    bool synced=EditBox_SetText(a->edit,ce_document_text(a->doc));
    view_text_changed(a);
    return synced;
}
/* Prefer the unchanged suffix, so a caret at the edge of an insertion
 * follows that insertion through undo and redo. */
static bool map_text_anchor(const char *before,size_t old_length,const char *after,size_t length,size_t *offset) {
    if(*offset>old_length) return false;
    size_t tail=old_length-*offset;
    if(tail<=length && !memcmp(before+*offset,after+length-tail,tail)) {
        *offset=length-tail;
        return true;
    }
    return *offset<=length && !memcmp(before,after,*offset);
}
static void picker_save_failed(App *a,const char *error) {
    if(a->picker_pending) {
        a->picker_pending=false;
        SDL_strlcpy(a->prompt_error,error,sizeof a->prompt_error);
        a->redraw=true;
    }
}
static bool sync_editor_text(App *a,const CeDocument *document) {
    if(!EditBox_SetText(a->edit,ce_document_text(document))) return false;
    a->ime_commit_pending=false;
    a->typed_dash=0;
    a->rich_dirty = true;
    a->stats_valid = false;
    a->full_stats_valid = false;
    platform_web_input_cancel();
    return true;
}
static CeWritingStats document_stats(App *a) {
    uint64_t revision=ce_document_revision(a->doc);
    if(!a->full_stats_valid || a->full_stats_revision!=revision) {
        a->full_stats=ce_writing_stats(ce_document_text(a->doc),ce_document_length(a->doc));
        a->full_stats_revision=revision; a->full_stats_valid=true;
    }
    return a->full_stats;
}
static void reset_session_baseline(App *a) {
    CeWritingStats stats=document_stats(a);
    a->session_baseline_chars=stats.characters;
    a->session_baseline_words=stats.words;
}
static bool record_session_delta(App *a) {
    CeWritingStats stats=document_stats(a);
    size_t chars=stats.characters>a->session_baseline_chars ? stats.characters-a->session_baseline_chars : 0;
    size_t words=stats.words>a->session_baseline_words ? stats.words-a->session_baseline_words : 0;
    if(!a->article_info.material && !ce_writing_session_record(&a->writing_store,(int64_t)time(NULL),chars,words))
        return false;
    if(chars || words) a->dashboard.history_loaded=false;
    a->session_baseline_chars=stats.characters;
    a->session_baseline_words=stats.words;
    return true;
}
static const char *goal_unit_label(unsigned unit) {
    return unit==CE_GOAL_UNIT_WORDS ? "词" : unit==CE_GOAL_UNIT_MINUTES ? "分钟" : "字符";
}
static void persistence_complete(bool success, const char *error, void *userdata) {
    App *a = userdata;
    a->persistence_error = !success || a->saving_history_failed;
    if(!success) { picker_save_failed(a,error); message(a,error); }
    else if(a->saving_history_failed) message(a,"正文已保存，写作记录保存失败，请重试");
    else if(*a->library_warning) message(a,a->library_warning);
    else passive_message(a,"已保存到持久存储");
    if (!a->persistence_error && a->saving_snapshot && a->active && a->saving_name && !strcmp(a->active, a->saving_name)) {
        char *current = ce_document_export_json(a->doc);
        if (current && !strcmp(current, a->saving_snapshot)) {
            ce_document_mark_saved(a->doc); a->citation_normalized_pending=false;
        }
        free(current);
    }
    if(success && a->saving_name) manager_note_saved(a,a->saving_name);
    free(a->saving_name); free(a->saving_snapshot);
    a->saving_name = a->saving_snapshot = NULL;
    a->saving = false;
    update_title(a);
}
static void structure_persisted(bool success, const char *error, void *userdata) {
    App *a = userdata;
    a->persistence_error = !success;
    if (!success) { picker_save_failed(a,error); message(a,error); }
    update_title(a);
}
static bool save_document(App *a) {
    a->undo_typing=false;
    if(!writing_retry_prefs(a)) return false;
    if (a->saving) { message(a, "正在保存，请稍候"); return false; }
    if (!a->active || (!ce_document_is_modified(a->doc) && !a->citation_normalized_pending)) {
        if (a->persistence_error) platform_persist(structure_persisted, a);
        return !platform_persist_pending() && !a->persistence_error;
    }
    /* Preedit text belongs to the IME, not to the saved document. */
    char *data = citation_export(a,SDL_strcasecmp(strrchr(a->active, '.'), ".json") != 0);
    if (!data) { message(a, *a->edit_error?a->edit_error:ce_document_error(a->doc)); return false; }
    char *snapshot = ce_document_export_json(a->doc);
    char *name = copy_string(a->active);
    if (!snapshot || !name) { free(data); free(snapshot); free(name); message(a, "内存不足，未保存"); return false; }
    if(!manager_checkpoint(a,false)) { free(data); free(snapshot); free(name); return false; }
    NoteResult result = note_store_save(&a->store, a->active, data, strlen(data));
    free(data);
    if (result != NOTE_OK) { free(snapshot); free(name); message(a, a->store.error); return false; }
    article_excerpt_invalidate(a,name,false);
    /* The note and its daily delta share one IDBFS flush. If that flush is
     * retried, the delta already present in the filesystem is not added twice. */
    a->saving_history_failed=!record_session_delta(a);
    a->saving_name = name; a->saving_snapshot = snapshot; a->saving = true;
    position_record(a);
    position_write(a); /* The manuscript's own flush includes the sidecar. */
    passive_message(a,"正在保存到持久存储…");
    platform_persist(persistence_complete, a);
    return !a->saving && !a->persistence_error;
}
/* A history move is committed only after the candidate becomes the live
 * article. The read result distinguishes a deleted note from an unreadable
 * or invalid manuscript that the writer may repair and open again. */
static bool load_stored_note(App *a,const char *name,int step,NoteResult *read_status) {
    char *data = NULL;
    size_t size = 0;
    NoteResult result=note_store_read(&a->store,name,&data,&size);
    if(read_status) *read_status=result;
    if(result!=NOTE_OK) { message(a,a->store.error); return false; }
    if (size > INT_MAX || memchr(data, '\0', size)) {
        message(a, "文件过大或包含二进制内容，未打开。"); note_store_free(data); return false;
    }
    char *next_name = copy_string(name);
    if (!next_name) { note_store_free(data); message(a, "内存不足"); return false; }
    char error[512]="内存不足";
    CeDocument *candidate=ce_document_new();
    bool ok = candidate && ce_document_import(candidate, data, CE_FORMAT_AUTO, error, sizeof(error));
    note_store_free(data);
    CeCitationSession *next_session=NULL;
    char citation_warning[512]="";
    bool processed=ok && ce_citation_session_build(candidate,&a->library.library,NULL,
        &next_session,citation_warning,sizeof citation_warning);
    const char *replacement=ce_citation_prepared_json(ce_citation_session_prepared(next_session));
    bool normalized=processed && strcmp(ce_document_cached_json(candidate),replacement)!=0;
    if(normalized) ok=ce_document_import(candidate,replacement,CE_FORMAT_JSON,error,sizeof error);
    if(ok) {
        position_record(a);
        /* The widget can fail to allocate its new string. Set it before the
         * allocation-free model transfer so typing can never enter the old view. */
        ok=sync_editor_text(a,candidate);
        if(ok) ce_document_take_import(a->doc,candidate);
        else SDL_strlcpy(error,"无法显示文章，当前稿件保持不变",sizeof error);
    }
    ce_document_free(candidate);
    if (!ok) { ce_citation_session_free(next_session); free(next_name); message(a, error); return false; }
    ce_citation_session_free(a->citation_session); a->citation_session=next_session;
    a->citation_normalized_pending=normalized;
    SDL_strlcpy(a->citation_warning,citation_warning,sizeof a->citation_warning);
    a->citation_style=ce_citation_session_profile(next_session); ++a->citation_revision;
    if(processed) citation_diagnostics(a);
    if(a->active && strcmp(a->active,next_name)) {
        free(a->previous_article);
        a->previous_article=a->active;
    } else free(a->active);
    a->active = next_name;
    a->article_switch.direction=0;
    if(!step || !ce_history_commit(&a->history,step,next_name))
        ce_history_visit(&a->history,next_name);
    a->excerpts.complete=false;
    manager_load_article(a);
    ce_document_mark_saved(a->doc);
    a->scroll = 0; a->scroll_manual=false;
    a->edit->cursor = 0; a->edit->cursor_trailing=false;
    a->edit->highlight1 = a->edit->highlight2 = -1;
    view_text_changed(a);
    a->typing_mask=0; update_title(a);
    free(a->quick.query); a->quick.query=NULL;
    reset_session_baseline(a);
    a->dashboard.marks_valid=a->dashboard.revision_cached=false;
    a->dashboard.scroll=0;
    EditBox_SetFocus(a->edit, a->prompt_mode==PROMPT_NONE);
    if (a->width < 700) a->sidebar = false;
    position_enter(a);
    a->edited_at=SDL_GetTicks();
    if(a->split_ref.name && !strcmp(a->active,a->split_ref.name) && !split_ref_choose(a,a->previous_article))
        split_ref_reset(a);
    if(*a->citation_warning || *a->library_warning)
        message(a,*a->citation_warning?a->citation_warning:a->library_warning);
    else passive_message(a,"已打开 · 自动保存开启");
    return true;
}
static bool load_saved_note(App *a,const char *name) {
    return load_stored_note(a,name,0,NULL);
}
#include "app_history.inc"

static bool open_note(App *a,const char *name) {
    if(!save_document(a)) return false;
    if(load_saved_note(a,name)) return true;
    EditBox_SetFocus(a->edit,false); return false;
}
static void get_selection(App *a, size_t *start, size_t *end) {
    if (a->edit->highlight1 >= 0 && a->edit->highlight2 >= 0) {
        *start = (size_t)SDL_min(a->edit->highlight1, a->edit->highlight2);
        *end = (size_t)SDL_max(a->edit->highlight1, a->edit->highlight2);
    } else { *start = *end = (size_t)a->edit->cursor; }
}
#include "app_editing.inc"
static void clear_prompt_error(App *a) {
    a->prompt_error[0]=0;
    free(a->prompt_invalid_value); a->prompt_invalid_value=NULL;
}
static void picker_cancel_pending(App *a) {
    clear_prompt_error(a);
    a->picker_pending=false;
}
static void picker_normalize_query(EditBox *edit);
static void heading_picker_update(App *a);
static void heading_picker_accept(App *a);
static void picker_reset_query(App *a) {
    picker_normalize_query(a->prompt);
    picker_cancel_pending(a);
    a->picker_revision=a->prompt->text_revision;
    a->picker_scroll=0;
    a->picker_reveal_selection=false;
    a->picker_selected=a->picker_pressed=0; a->picker_history_pressed=0;
}
static bool picker_reserve(App *a,size_t count) {
    if(count<=a->picker_capacity) return true;
    size_t *indices=count<=SIZE_MAX/sizeof *indices?realloc(a->picker_files,count*sizeof *indices):NULL;
    if(!indices) {
        a->picker_count=0;
        SDL_strlcpy(a->prompt_error,"内存不足，无法列出结果",sizeof a->prompt_error);
        return false;
    }
    a->picker_files=indices; a->picker_capacity=count;
    return true;
}
static void picker_update(App *a) {
    if(a->prompt_mode==PROMPT_HEADING_PICKER) { heading_picker_update(a); return; }
    if(a->picker_revision==a->prompt->text_revision) return;
    picker_reset_query(a);
    if(!picker_reserve(a,a->files.count)) return;
    a->picker_count=article_picker_match(&a->files,a->prompt->text->text,a->active,a->previous_article,
        a->picker_files,a->picker_capacity);
}
static void prompt_check_edit(App *a) {
    if(!a->prompt_invalid_value) return;
    const char *value=a->prompt->composition_snapshot?a->prompt->composition_snapshot:a->prompt->text->text;
    if(strcmp(a->prompt_invalid_value,value?value:"")) clear_prompt_error(a);
}
static size_t table_at(const App *a,size_t start,size_t end) {
    for (size_t i=0;i<ce_document_block_count(a->doc);++i) {
        CeBlockInfo b;
        if (ce_document_block_info(a->doc,i,&b) && b.kind==CE_BLOCK_TABLE &&
            b.start<=start && end<=b.end) return i;
    }
    return SIZE_MAX;
}
static void show_prompt(App *a, Prompt kind) {
    editing_break(a);
    if(a->article_nav.keyboard) article_list_leave(a);
    if(!position_cancel_preedit(a)) { message(a,"无法结束输入法预编辑"); return; }
    ++a->prompt_generation;
    if (kind < PROMPT_LIBRARY_SEARCH) get_selection(a, &a->selection_start, &a->selection_end);
    const char *initial=NULL;
    if (kind==PROMPT_LINK || kind==PROMPT_FOOTNOTE) {
        CeMark mark=kind==PROMPT_LINK ? CE_MARK_LINK : CE_MARK_FOOTNOTE;
        initial=editing_mark_range(a,&a->selection_start,&a->selection_end,mark);
        if (!initial && a->selection_start==a->selection_end && typing_current(a,a->selection_start) &&
            (a->typing_enabled&mark)) initial=mark==CE_MARK_LINK ? a->typing_link : a->typing_footnote;
    }
    char *table=NULL;
    if (kind==PROMPT_TABLE) {
        a->table_block=table_at(a,a->selection_start,a->selection_end);
        a->table_revision=ce_document_revision(a->doc);
        table=ce_document_table_source(a->doc,a->table_block);
        if (!table) { message(a,"无法读取表格内容"); return; }
    }
    bool ready=EditBox_SetText(a->prompt,table ? table : initial ? initial : "");
    free(table);
    if(!ready) { message(a,"内存不足，无法打开输入框"); return; }
    a->prompt_mode = kind;
    if(kind==PROMPT_GOAL) a->prompt_goal_words=a->article_info.goal_words;
    a->prompt_scroll=a->prompt_detail_scroll=0;
    clear_prompt_error(a); a->prompt_detail_drag=false;
    EditBox_SetFocus(a->edit, false);
    /* Cancel uncommitted input when changing input controls. */
    SDL_ClearComposition(a->window);
    a->redraw=true; platform_web_input_cancel();
    a->prompt->cursor = 0;
    a->prompt->highlight1 = a->prompt->highlight2 = -1;
    if(initial) { a->prompt->highlight1=0; a->prompt->highlight2=a->prompt->cursor=(int)strlen(initial); }
    a->prompt->composition_length = 0;
    EditBox_SetFocus(a->prompt, kind != PROMPT_DELETE);
}
static void close_prompt(App *a) {
    bool heading=a->prompt_mode==PROMPT_HEADING_PICKER;
    bool return_to_panel=a->manager_open &&
        ((a->prompt_mode==PROMPT_GROUP_GOAL && a->manager_mode==MANAGER_LIST_STATS) ||
         (a->prompt_mode==PROMPT_SAVED_FILTER_NAME && a->manager_mode==MANAGER_SAVED_FILTERS));
    a->picker_pending=false; a->picker_history_pressed=0;
    if(!a->prompt_submitting) clear_prompt_error(a);
    if(a->prompt_mode==PROMPT_QUICK_OPEN) {
        free(a->quick.hits); free(a->quick.query); free(a->quick.pending_note);
        a->quick=(QuickOpen){0};
    }
    ++a->prompt_generation;
    EditBox_SetFocus(a->prompt, false);
    SDL_ClearComposition(a->window);
    a->prompt_mode = PROMPT_NONE;
    bool writer=a->active && !a->library_open && !a->manager_open && !a->search_open && !a->book.open;
    EditBox_SetFocus(a->edit,writer && (!heading || a->picker_restore_editor));
    if(a->book.open || return_to_panel || heading) { layout(a); platform_web_input_request_focus(); }
}
static void mark_changed(App *a) { a->rich_dirty = true; a->edited_at = SDL_GetTicks(); update_title(a); }
#include "app_images.inc"
#include "app_publish.inc"
#include "app_search.inc"
#include "app_save_excerpt.inc"
static void begin_list_picker(App *a,Prompt mode) {
    bool editor_focus=a->edit->has_focus;
    show_prompt(a,mode);
    if(a->prompt_mode!=mode) return;
    a->picker_model=NULL;
    a->picker_restore_editor=editor_focus;
    a->touch_menu_visible=false;
    a->picker_revision=~a->prompt->text_revision;
    layout(a);
    platform_web_input_request_focus();
}
static void picker_begin(App *a) { begin_list_picker(a,PROMPT_PICKER); }
static void heading_picker_begin(App *a) {
    if(a->active) begin_list_picker(a,PROMPT_HEADING_PICKER);
}
static void picker_accept(App *a) {
    picker_update(a);
    if(a->picker_selected>=a->picker_count) return;
    const char *name=a->files.names[a->picker_files[a->picker_selected]];
    if(!a->active || strcmp(name,a->active)) {
        if(a->saving || platform_persist_pending() || !save_document(a)) {
            if(a->saving || platform_persist_pending()) {
                a->picker_pending=true;
                passive_message(a,"保存完成后将打开所选文章");
            } else if(!*a->prompt_error) message(a,"保存失败，请重试");
            return;
        }
        if(!load_saved_note(a,name)) return;
    }
    close_prompt(a);
    layout(a);
    platform_web_input_request_focus();
}
static void writing_accept_table(App *a,const char *value);
static void commit_prompt_value(App *a) {
    if (a->prompt->composition_length || a->prompt->composition_snapshot) { message(a, "请先完成输入法选词"); return; }
    if(a->prompt_mode==PROMPT_HEADING_PICKER) { heading_picker_accept(a); return; }
    if(a->prompt_mode==PROMPT_PICKER) { picker_accept(a); return; }
    const char *value = a->prompt->text->text ? a->prompt->text->text : "";
    if(a->prompt_mode==PROMPT_BOOK_TITLE) { book_picker_submit(a,value); return; }
    if(a->prompt_mode==PROMPT_SAVED_FILTER_NAME) { saved_filters_submit(a,value); return; }
    if(a->prompt_mode==PROMPT_SAVE_EXCERPT) { save_excerpt_submit(a,value); return; }
    if(a->prompt_mode==PROMPT_SYNOPSIS && !a->dashboard_open) {
        if(!a->active || !manager_ready(a)) return;
        if(strcmp(value,ce_writing_article_synopsis(&a->writing_store,a->active))) {
            if(!ce_writing_article_set_synopsis(&a->writing_store,a->active,value)) {
                message(a,a->writing_store.error); return;
            }
            SDL_strlcpy(a->article_info.synopsis,value,sizeof a->article_info.synopsis);
            article_excerpt_invalidate(a,a->active,true);
            passive_message(a,*value?"已更新文章提要":"已恢复正文摘录");
            platform_persist(structure_persisted,a);
        }
        close_prompt(a);
        platform_web_input_request_focus();
        return;
    }
    if (a->prompt_mode==PROMPT_TABLE) { writing_accept_table(a,value); return; }
    if(images_prompt_accept(a,value) || search_prompt_accept(a,value) || (a->dashboard_open && dashboard_prompt_accept(a,value)) || manager_prompt_accept(a,value)) return;
    if (a->prompt_mode >= PROMPT_LIBRARY_SEARCH) {
        if (library_prompt_accept(a, value)) close_prompt(a);
        return;
    }
    if (a->prompt_mode == PROMPT_NEW) {
        char *name = NULL;
        if (note_store_normalize_name(value, &name) != NOTE_OK) { message(a, "请输入有效的笔记文件名"); return; }
        if (!save_document(a)) { note_store_free(name); return; }
        const char *initial = SDL_strcasecmp(strrchr(name, '.'), ".json") == 0
            ? "{\"type\":\"doc\",\"content\":[{\"type\":\"paragraph\"}]}" : "<p></p>";
        if (note_store_create(&a->store, name, initial, strlen(initial)) != NOTE_OK) {
            message(a, a->store.error); note_store_free(name); return;
        }
        ce_positions_forget(&a->positions,name);
        ce_history_forget(&a->history,name);
        close_prompt(a); refresh_files(a); open_note(a, name); note_store_free(name); platform_persist(structure_persisted,a);
        return;
    }
    if (a->prompt_mode == PROMPT_LINK || a->prompt_mode == PROMPT_FOOTNOTE) {
        CeMark mark=a->prompt_mode==PROMPT_LINK ? CE_MARK_LINK : CE_MARK_FOOTNOTE;
        if (mark==CE_MARK_FOOTNOTE && strlen(value)>CE_FOOTNOTE_MAX_BYTES) {
            message(a,"脚注最多 4096 个 UTF-8 字节"); return;
        }
        bool ok=a->selection_start==a->selection_end?
            typing_set(a,a->selection_start,mark,value,*value!='\0'):
            edit_style(a,a->selection_start,a->selection_end,mark,value,*value!='\0');
        if (!ok) { message(a, a->edit_error); return; }
        else if(a->selection_start!=a->selection_end) mark_changed(a);
    } else if (a->prompt_mode == PROMPT_DELETE && a->active) {
        if(!save_document(a) || !manager_ready(a)) return;
        if(!ce_writing_trash_note(&a->writing_store,&a->store,a->active,(int64_t)time(NULL))) { message(a,a->writing_store.error); return; }
        split_ref_reset(a);
        ce_positions_forget(&a->positions,a->active);
        ce_history_forget(&a->history,a->active);
        a->article_switch.direction=0;
        position_write(a);
        preview_reset(a);
        free(a->active); a->active = NULL;
        ce_citation_session_free(a->citation_session); a->citation_session=NULL;
        a->citation_normalized_pending=false; a->citation_warning[0]='\0'; ++a->citation_revision;
        char error[256];
        ce_document_import(a->doc, "", CE_FORMAT_TEXT, error, sizeof(error));
        ce_document_mark_saved(a->doc); sync_view(a); refresh_files(a); manager_load_article(a); platform_persist(structure_persisted,a); message(a, "文章已移入回收站，可从文章管理恢复");
    }
    close_prompt(a);
    reveal_cursor(a);
}
static void accept_prompt(App *a) {
    clear_prompt_error(a);
    a->prompt_submitting=true;
    a->prompt_detail_scroll=0;
    commit_prompt_value(a);
    a->prompt_submitting=false;
    if(*a->prompt_error) {
        if(a->prompt_mode==PROMPT_NONE) {
            if(a->passive_prompt_result) passive_message(a,a->prompt_error);
            else message(a,a->prompt_error);
        }
        else {
            const char *value=a->prompt->composition_snapshot?a->prompt->composition_snapshot:a->prompt->text->text;
            a->prompt_invalid_value=copy_string(value?value:"");
        }
    }
}

/* Browser clipboard access must use the DOM clipboard event. Return an owned
 * UTF-8 snapshot and delete only if the selection still matches that snapshot. */
static EditBox *clipboard_edit(App *a) {
    if(a->recovery.busy) return NULL;
    EditBox *edit = a->prompt_mode != PROMPT_NONE ? a->prompt : a->edit;
    bool touch_selection=edit==a->edit && a->touch_menu_visible && a->active;
    if ((!edit->has_focus && !touch_selection) || edit->composition_length || edit->composition_snapshot) return NULL;
    return edit;
}
static char *browser_clipboard_read(void *state) {
    App *a = state; EditBox *edit = clipboard_edit(a);
    if (!edit || edit->highlight1 < 0 || edit->highlight2 < 0) return NULL;
    size_t from = (size_t)SDL_min(edit->highlight1, edit->highlight2);
    size_t to = (size_t)SDL_max(edit->highlight1, edit->highlight2);
    const char *text = edit->text->text ? edit->text->text : "";
    if (from >= to || to > strlen(text) || ((unsigned char)text[from] & 0xc0) == 0x80 ||
        ((unsigned char)text[to] & 0xc0) == 0x80) return NULL;
    char *copy = malloc(to - from + 1);
    if (copy) { memcpy(copy, text + from, to - from); copy[to - from] = '\0'; }
    return copy;
}
static bool browser_clipboard_cut(const char *expected, void *state) {
    App *a = state; EditBox *edit = clipboard_edit(a);
    char *current = browser_clipboard_read(state);
    bool matches = current && expected && !strcmp(current, expected);
    free(current);
    if (!matches || !edit) return false;
    if (edit == a->prompt) return EditBox_DeleteHighlight(edit);
    size_t from, to; get_selection(a, &from, &to);
    if (!edit_replace(a, from, to, "")) { message(a, a->edit_error); return false; }
    edit->cursor = (int)from; sync_view(a); mark_changed(a); reveal_cursor(a);
    return true;
}
static void browser_clipboard_error(void *state) {
    message(state, "无法访问剪贴板，原文保持不变");
}
#include "app_clipboard.inc"
static bool typing_current(App *a,size_t offset) {
    return a->typing_mask && a->typing_revision==a->citation_revision && a->typing_anchor==offset;
}
static bool typing_set(App *a,size_t offset,CeMark mark,const char *value,bool enabled) {
    char **slot=mark==CE_MARK_COLOR?&a->typing_color:mark==CE_MARK_HIGHLIGHT?&a->typing_highlight:
        mark==CE_MARK_LINK?&a->typing_link:mark==CE_MARK_FOOTNOTE?&a->typing_footnote:NULL;
    char *owned=slot && enabled && value?copy_string(value):NULL;
    if(slot && enabled && value && !owned) { SDL_strlcpy(a->edit_error,"内存不足，输入格式保持不变",sizeof a->edit_error); return false; }
    if(!typing_current(a,offset)) { a->typing_mask=a->typing_enabled=0; }
    if(slot) { free(*slot); *slot=owned; }
    a->typing_mask|=mark;
    if(enabled) a->typing_enabled|=mark; else a->typing_enabled&=~(unsigned)mark;
    a->typing_anchor=offset; a->typing_revision=a->citation_revision;
    message(a,"已设置接下来输入文字的格式"); return true;
}
#include "app_tool_state.inc"
static void format_selection(App *a, CeMark mark, const char *value) {
    size_t start, end; get_selection(a, &start, &end);
    ToolState state=tool_mark_state(a,mark);
    if(state==TOOL_DISABLED) return;
    if (start == end) {
        if(!typing_set(a,start,mark,value,state!=TOOL_ON)) message(a,a->edit_error);
        return;
    }
    if (!edit_style(a, start, end, mark, value, state!=TOOL_ON))
        message(a, a->edit_error);
    else { mark_changed(a); reveal_cursor(a); }
}
#include "app_writing_commands.inc"
#include "app_outline_controller.inc"
#include "app_appearance.inc"

static void action(App *a, Action which) {
    if(a->recovery.busy) { message(a,"资料库备份或恢复进行中，请稍候"); return; }
    editing_break(a);
    if(a->article_nav.keyboard && which!=ACT_SIDEBAR) article_list_leave(a);
    if(a->outline_keyboard && which!=ACT_OUTLINE && which!=ACT_SIDEBAR) outline_leave_keyboard(a);
    if (which == ACT_FOCUS) {
        if(a->focus && a->preview.focus_visible) preview_close(a);
        else if(a->preview.keyboard) preview_release_keyboard(a);
        a->focus = !a->focus; a->touch_menu_visible=false; a->focus_options_open=false;
        if(a->focus && a->active && a->preview.open) EditBox_SetFocus(a->edit,true);
        a->redraw=true;
        layout(a); if(!a->scroll_manual) reveal_cursor(a); return;
    }
    if (which == ACT_TOOLS) { tools_set_open(a,!a->tools); return; }
    if (which == ACT_OUTLINE) { outline_toggle(a); return; }
    if (which == ACT_SIDEBAR) {
        if(preview_visible(a) && a->preview.area.w>=a->width) { article_list_begin(a); return; }
        if(outline_is_visible(a)) { outline_close(a,false); return; }
        if(a->article_nav.keyboard || a->sidebar) {
            article_list_leave(a);
            a->sidebar=false; a->sidebar_manual=true; layout(a);
            if(a->edit->has_focus) platform_web_input_request_focus();
        } else article_list_begin(a);
        return;
    }
    if (which == ACT_NEW) { show_prompt(a, PROMPT_NEW); return; }
    if (which == ACT_PICKER) { picker_begin(a); return; }
    if(which==ACT_HISTORY_BACK || which==ACT_HISTORY_FORWARD) {
        history_request(a,which==ACT_HISTORY_BACK?-1:1);
        return;
    }
    if (which == ACT_EXPORT_BOOK) { book_picker_begin(a); return; }
    if(which==ACT_SELECT_SENTENCE) {
        if(tool_state(a,which)==TOOL_DISABLED) return;
        const ToolCaret *range=tool_sentence(a);
        EditBox *edit=a->edit;
        /* Keep the caret on the chosen sentence even when it ends directly
         * against the next one. Repeating the command keeps the same range. */
        edit->highlight1=(int)range->sentence_end; edit->highlight2=(int)range->sentence_start;
        edit->cursor=edit->highlight2; edit->cursor_trailing=false;
        edit->highlighting=false; edit->selection_unit=0;
        a->typing_mask=0; reveal_cursor(a); a->redraw=true; return;
    }
    if(which==ACT_SAVE_EXCERPT) {
        if(tool_state(a,which)==TOOL_DISABLED) { message(a,"请先在正文中选择要另存的文字"); return; }
        save_excerpt_begin(a); return;
    }
    if(which==ACT_SAVED_FILTERS) { manager_show(a,MANAGER_SAVED_FILTERS); return; }
    if(which==ACT_LIST_STATS) { manager_show(a,MANAGER_LIST_STATS); return; }
    if (which == ACT_MANAGE) { manager_show(a,0); return; }
    if (which == ACT_SEARCH_ALL) { search_begin_all(a); return; }
    if (which == ACT_REFRESH) { if (refresh_files(a)) message(a, "笔记列表已刷新"); return; }
    if (which == ACT_DASHBOARD) { dashboard_toggle(a); return; }
    if (which == ACT_QUICK_OPEN) { quick_show(a); return; }
    if (which == ACT_THEME) {
        CeWritingPrefs next=a->prefs;
        next.theme=a->dashboard_open ? (next.theme+1)%4 : a->dark?CE_PAPER_THEME_WARM:CE_PAPER_THEME_MIDNIGHT;
        if(writing_change_prefs(a,next,true)) appearance_save(a);
        return;
    }
    if(which==ACT_SENTENCE_FOCUS) {
        if(!a->sentence_focus && a->prefs.focus_scope!=CE_FOCUS_SCOPE_OFF) {
            CeWritingPrefs next=a->prefs;
            next.focus_scope=CE_FOCUS_SCOPE_OFF;
            if(!writing_change_prefs(a,next,true)) return;
        }
        a->sentence_focus=!a->sentence_focus;
        a->paragraph_focus=false;
        appearance_save(a); a->redraw=true; return;
    }
    if(which==ACT_LINE_MARKER) {
        a->line_marker=!a->line_marker;
        appearance_save(a); a->redraw=true; return;
    }
    if (which == ACT_TYPEWRITER) {
        a->typewriter = !a->typewriter;
        appearance_save(a);
        reveal_cursor(a);
        return;
    }
    if(which>=ACT_LINE_UPPER && which<=ACT_LINE_LOWER) {
        a->typewriter_band=(int)which-ACT_LINE_MIDDLE;
        a->typewriter=true;
        appearance_save(a);
        reveal_cursor(a);
        return;
    }
    if (!a->active) { message(a, "请先新建或打开笔记"); return; }
    if(a->preview.keyboard) {
        switch(which) {
            case ACT_MATERIAL: case ACT_PREVIEW: case ACT_SAVE: case ACT_JSON: case ACT_COPY_MD: case ACT_COPY_HTML:
            case ACT_EXPORT_STYLED_EPUB: case ACT_EXPORT_STYLED_DOCX:
            case ACT_EXPORT_MD: case ACT_EXPORT_HTML: case ACT_EXPORT_EPUB: case ACT_EXPORT_DOCX: break;
            default: preview_return_to_writer(a); break;
        }
    }
    switch (which) {
        case ACT_MATERIAL:
            if(manager_ready(a)) {
                a->article_info.material=!a->article_info.material;
                if(manager_save_info(a)) passive_message(a,a->article_info.material?"已标记为素材稿":"已恢复为正文稿");
            }
            break;
        case ACT_SYNOPSIS: {
            if(!manager_ready(a)) break;
            const char *text=ce_writing_article_synopsis(&a->writing_store,a->active);
            show_prompt(a,PROMPT_SYNOPSIS);
            if(a->prompt_mode!=PROMPT_SYNOPSIS) break;
            if(!EditBox_SetText(a->prompt,text)) {
                close_prompt(a); message(a,"无法打开文章提要"); break;
            }
            a->prompt->cursor=(int)strlen(text);
            platform_web_input_request_focus();
            break;
        }
        case ACT_ZOOM_IN: case ACT_ZOOM_OUT: case ACT_ZOOM_RESET:
        case ACT_COLUMN_WIDTH: case ACT_LINE_SPACING: writing_layout_change(a,which); break;
        case ACT_PREVIEW: preview_toggle(a); break;
        case ACT_SPLIT_REF: split_ref_toggle(a); break;
        case ACT_IMAGE: images_insert_picker(a); break;
        case ACT_TABLE: writing_table(a); break;
        case ACT_TASK_TOGGLE: writing_toggle_task(a); break;
        case ACT_IMAGE_ALT: images_property_prompt(a,0); break;
        case ACT_IMAGE_CAPTION: images_property_prompt(a,1); break;
        case ACT_IMAGE_WIDTH: images_property_prompt(a,2); break;
        case ACT_REPLACE: search_begin_replace(a,false); break;
        case ACT_REPLACE_ALL: search_begin_replace(a,true); break;
        case ACT_COPY_MD: publish_action(a,CE_PUBLISH_MARKDOWN,true); break;
        case ACT_COPY_HTML: publish_action(a,CE_PUBLISH_HTML,true); break;
        case ACT_EXPORT_MD: publish_action(a,CE_PUBLISH_MARKDOWN,false); break;
        case ACT_EXPORT_HTML: publish_action(a,CE_PUBLISH_HTML,false); break;
        case ACT_EXPORT_STYLED_EPUB: publish_active_export(a,PLATFORM_EXPORT_EPUB); break;
        case ACT_EXPORT_STYLED_DOCX: publish_active_export(a,PLATFORM_EXPORT_DOCX); break;
        case ACT_EXPORT_EPUB: publish_epub_action(a); break;
        case ACT_EXPORT_DOCX: publish_docx_action(a); break;
        case ACT_SAVE:
            if(save_document(a)) { position_record(a); platform_persist_preferences(position_write(a)); }
            break;
        case ACT_UNDO: case ACT_REDO: {
            if(!(which==ACT_UNDO?ce_document_undo(a->doc):ce_document_redo(a->doc))) break;
            EditBox *edit=a->edit;
            const char *before=edit->composition_snapshot?edit->composition_snapshot:edit->text->text;
            int caret=edit->composition_snapshot?edit->composition_saved_cursor:edit->cursor;
            size_t offset=(size_t)SDL_max(0,caret);
            bool mapped=before && map_text_anchor(before,strlen(before),ce_document_text(a->doc),
                                                  ce_document_length(a->doc),&offset);
            citation_refresh(a);
            if(sync_view(a) && mapped) edit->cursor=(int)offset;
            mark_changed(a); reveal_cursor(a); break;
        }
        case ACT_BOLD: format_selection(a, CE_MARK_BOLD, NULL); break;
        case ACT_ITALIC: format_selection(a, CE_MARK_ITALIC, NULL); break;
        case ACT_UNDERLINE: format_selection(a, CE_MARK_UNDERLINE, NULL); break;
        case ACT_HIGHLIGHT: format_selection(a, CE_MARK_HIGHLIGHT, "#fff19a"); break;
        case ACT_RED: format_selection(a, CE_MARK_COLOR, tool_red); break;
        case ACT_LINK: show_prompt(a, PROMPT_LINK); break;
        case ACT_CODE: format_selection(a, CE_MARK_CODE, NULL); break;
        case ACT_STRIKE: format_selection(a, CE_MARK_STRIKE, NULL); break;
        case ACT_COMMENT: format_selection(a, CE_MARK_COMMENT, NULL); break;
        case ACT_FOOTNOTE: show_prompt(a, PROMPT_FOOTNOTE); break;
        case ACT_FIND: search_begin_find(a); break;
        case ACT_FIND_PREVIOUS: case ACT_FIND_NEXT: {
            if (!a->search_keyword || !*a->search_keyword) search_begin_find(a);
            else search_select_match(a,a->search_keyword,which==ACT_FIND_PREVIOUS);
            break;
        }
        case ACT_CLEAR: {
            size_t start, end; get_selection(a, &start, &end);
            if(!edit_clear(a,start,end)) { message(a,a->edit_error); break; }
            mark_changed(a);
            free(a->typing_footnote); a->typing_footnote=NULL;
            if (start == end) {
                a->typing_mask=(CE_MARK_FOOTNOTE<<1)-1;
                a->typing_enabled=0; a->typing_anchor=start; a->typing_revision=a->citation_revision;
                message(a,"已清除段落格式，接下来输入的文字不带格式"); break;
            }
            break;
        }
        case ACT_INDENT: case ACT_OUTDENT: {
            size_t start,end; get_selection(a,&start,&end); bool changed=false;
            int cursor=a->edit->cursor,selection1=a->edit->highlight1,selection2=a->edit->highlight2;
            CeDocument *candidate=edit_candidate(a);
            if(!candidate) { message(a,a->edit_error); break; }
            if(!ce_document_adjust_list_depth(candidate,start,end,which==ACT_INDENT?1:-1,&changed)) {
                message(a,ce_document_error(candidate)); ce_document_free(candidate); break;
            }
            if(!changed) { ce_document_free(candidate); message(a,"当前位置没有可调整层级的列表项"); break; }
            if(!edit_commit(a,candidate,true,NULL,false)) { message(a,a->edit_error); break; }
            sync_view(a); a->edit->cursor=cursor; a->edit->highlight1=selection1; a->edit->highlight2=selection2;
            mark_changed(a); reveal_cursor(a); break;
        }
        case ACT_LEFT: writing_set_alignment(a, "left", "已左对齐"); break;
        case ACT_CENTER: writing_set_alignment(a, "center", "已居中对齐"); break;
        case ACT_RIGHT: writing_set_alignment(a, "right", "已右对齐"); break;
        case ACT_JUSTIFY: writing_set_alignment(a, "justify", "已两端对齐"); break;
        case ACT_MOVE_UP: case ACT_MOVE_DOWN: {
            size_t count = ce_document_block_count(a->doc), index = 0;
            CeBlockInfo block;
            for (; index < count; ++index) {
                if (ce_document_block_info(a->doc, index, &block) &&
                    (size_t)a->edit->cursor >= block.start && (size_t)a->edit->cursor <= block.end) break;
            }
            if (index == count || (which == ACT_MOVE_UP && !index) || (which == ACT_MOVE_DOWN && index + 1 == count)) break;
            size_t target = which == ACT_MOVE_UP ? index - 1 : index + 1;
            size_t relative = (size_t)a->edit->cursor-block.start, offset;
            if (edit_move(a, index, target, &offset)) {
                sync_view(a);
                a->edit->cursor = (int)(offset+relative);
                mark_changed(a); reveal_cursor(a);
            } else message(a, a->edit_error);
            break;
        }
        case ACT_DELETE: show_prompt(a, PROMPT_DELETE); break;
        case ACT_BULLETS: case ACT_NUMBERS: case ACT_HEADING: case ACT_PARAGRAPH: {
            if (which==ACT_BULLETS || which==ACT_NUMBERS)
                writing_toggle_list(a,which==ACT_BULLETS ? CE_BLOCK_BULLET : CE_BLOCK_ORDERED);
            else writing_set_block(a,which==ACT_PARAGRAPH ? CE_BLOCK_PARAGRAPH : CE_BLOCK_HEADING,2);
            break;
        }
        case ACT_JSON: {
            if (a->export_job) { message(a, "正在导出，请先完成文件选择"); break; }
            char *json = citation_export(a,false);
            if (!json) { message(a, a->edit_error); break; }
            const char *extension = strrchr(a->active, '.');
            size_t stem = extension ? (size_t)(extension - a->active) : strlen(a->active);
            char *filename = malloc(stem + sizeof(".json"));
            if (filename) {
                memcpy(filename, a->active, stem); memcpy(filename + stem, ".json", sizeof(".json"));
                a->export_job = platform_export_json(a->window, filename, json);
            }
            free(filename); free(json);
            message(a, a->export_job ? "正在导出 JSON 文档…" : "内存不足，未导出");
            break;
        }
        default: break;
    }
}

/* Reconcile one committed input event as one undoable replacement. Never copy
 * IME preedit into the persistent model; the EditBox owns that temporary text. */
static bool reconcile_input(App *a,size_t prior_start,size_t prior_end,bool deleting,bool grouping) {
    if (a->edit->composition_length) return true;
    const char *old = ce_document_text(a->doc);
    const char *next = a->edit->text->text ? a->edit->text->text : "";
    size_t old_len = ce_document_length(a->doc), new_len = strlen(next), prefix = 0;
    if (new_len > INT_MAX) { message(a, "文本过大"); sync_view(a); return false; }
    while (prefix < old_len && prefix < new_len && old[prefix] == next[prefix]) ++prefix;
    if (prefix == old_len && prefix == new_len) return true;
    while (prefix && ((unsigned char)old[prefix] & 0xc0) == 0x80) --prefix;
    size_t old_end = old_len, new_end = new_len;
    while (old_end > prefix && new_end > prefix && old[old_end-1] == next[new_end-1]) { --old_end; --new_end; }
    while (old_end < old_len && ((unsigned char)old[old_end] & 0xc0) == 0x80) { ++old_end; ++new_end; }
    /* An insertion among identical characters has multiple equivalent text
     * diffs. Prefer the actual old selection so its text marks stay attached to
     * the user's caret instead of drifting to the last matching character. */
    if(prior_start<=prior_end && prior_end<=old_len && prior_start<=new_len &&
       old_len-prior_end<=new_len-prior_start && !memcmp(old,next,prior_start) &&
       !memcmp(old+prior_end,next+new_len-(old_len-prior_end),old_len-prior_end)) {
        prefix=prior_start; old_end=prior_end; new_end=new_len-(old_len-prior_end);
    }
    if(deleting && prior_start==prior_end && new_len<old_len) {
        size_t caret=(size_t)SDL_max(0,a->edit->cursor),removed=old_len-new_len;
        if(caret<=prior_start && caret<=new_len && removed<=old_len-caret &&
           !memcmp(old,next,caret) && !memcmp(old+caret+removed,next+caret,new_len-caret)) {
            prefix=new_end=caret; old_end=caret+removed;
        }
    }
    char *insert = malloc(new_end - prefix + 1);
    if (!insert) { editing_break(a); message(a, "内存不足"); sync_view(a); return false; }
    memcpy(insert, next + prefix, new_end - prefix); insert[new_end-prefix] = '\0';
    bool live_rule=grouping && a->edit->has_focus;
    grouping=grouping && !deleting && prior_start==prior_end && prefix==prior_start &&
        old_end==prior_start && *insert && !strchr(insert,'\n') && !strchr(insert,'\r');
    uint64_t before=ce_document_revision(a->doc);
    size_t rule_caret=SIZE_MAX;
    bool ok = edit_replace_input(a, prefix, old_end, insert,live_rule ? &rule_caret : NULL);
    free(insert);
    if (!ok) { editing_break(a); message(a, a->edit_error); sync_view(a); }
    else if (rule_caret!=SIZE_MAX) {
        editing_break(a);
        a->edit->cursor=(int)rule_caret;
        mark_changed(a); message(a,"已转换输入 · 撤销可还原原文");
    } else {
        /* Structural editing (for example leaving an empty list item or typing
         * next to a citation) may normalize block separators. Keep the input
         * surface aligned with the model, preserving the caret relative to
         * the unchanged suffix when possible. */
        const char *canonical = ce_document_text(a->doc);
        if (strcmp(canonical, next)) {
            grouping=false;
            size_t length = strlen(canonical), common = 0, suffix = 0;
            size_t cursor = (size_t)SDL_max(0, a->edit->cursor);
            if (cursor > new_len) cursor = new_len;
            while (common < length && common < new_len && canonical[common] == next[common]) ++common;
            while (suffix < length - common && suffix < new_len - common &&
                   canonical[length - suffix - 1] == next[new_len - suffix - 1]) ++suffix;
            if (cursor > common) {
                if (cursor >= new_len - suffix) cursor = length - (new_len - cursor);
                else cursor = common + SDL_min(cursor - common, length - suffix - common);
            }
            sync_view(a);
            if (cursor > length) cursor = length;
            while (cursor && ((unsigned char)canonical[cursor] & 0xc0) == 0x80) --cursor;
            a->edit->cursor = (int)cursor;
        }
        mark_changed(a);
        editing_record_input(a,before,prior_start,grouping);
        if(a->typing_mask && a->typing_revision==a->citation_revision)
            a->typing_anchor=(size_t)SDL_max(0,a->edit->cursor);
    }
    return ok;
}
/* The EditBox is the only owner of pending IME text. A preview document is
 * discarded after shaping and never enters autosave, history, or Zotero state.
 * If a structural edit normalizes offsets, use the complete plain layout until
 * commit rather than rendering one text while hit-testing another. */
static bool rich_prepare(void *userdata, EditBox *edit) {
    App *a = userdata;
    const char *input = edit->text->text ? edit->text->text : "";
    float width = edit->rect.w;
    if (!a->rich_dirty && a->rich_text_revision==edit->text_revision &&
        a->rich_width == width && a->rich_dark == a->dark) return a->rich_valid;
    a->sentence_plain_valid=false; /* A reflow also invalidates the SDL_ttf fallback clusters. */
    a->rich_text_revision=edit->text_revision;
    a->rich_width = width; a->rich_dark = a->dark; a->rich_dirty = false;
    if(edit->composition_snapshot) a->preedit_block_start=SIZE_MAX;
    const char *committed = ce_document_text(a->doc);
    CeDocument *preview = NULL;
    const CeDocument *model = a->doc;
    if (strcmp(committed,input)) {
        preview = ce_document_copy(a->doc);
        bool ok = preview != NULL;
        if (ok) {
            size_t old_len=ce_document_length(a->doc),new_len=strlen(input),start=0,old_end=old_len,new_end=new_len;
            if(edit->composition_snapshot) {
                start=(size_t)edit->composition_start;
                old_end=start+(size_t)edit->composition_removed_length;
                new_end=start+(size_t)edit->composition_length;
                ok=old_end<=old_len && new_end<=new_len;
            } else {
                while (start < old_len && start < new_len && committed[start] == input[start]) start++;
                while (start && ((unsigned char)committed[start] & 0xc0) == 0x80) start--;
                while (old_end > start && new_end > start && committed[old_end-1] == input[new_end-1]) { old_end--; new_end--; }
                while (old_end < old_len && ((unsigned char)committed[old_end] & 0xc0) == 0x80) { old_end++; new_end++; }
            }
            char *insert = ok?malloc(new_end-start+1):NULL;
            if (insert) {
                memcpy(insert,input+start,new_end-start); insert[new_end-start] = 0;
                bool pending=has_typing_style(a,start,old_end,insert);
                ok=replace_input(a,preview,start,old_end,insert,pending) && !strcmp(ce_document_text(preview),input);
                free(insert);
            } else ok = false;
        }
        if (!ok) { ce_document_free(preview); a->rich_valid=false; return false; }
        model = preview;
    }
    images_attach(a,a->rich);
    CeRichTheme theme = ce_rich_theme_for_paper(a->dark?CE_PAPER_THEME_MIDNIGHT:a->prefs.theme);
    theme.line_spacing=a->line_spacing;
    CeRichCitationSource citations={a->citation_revision,a->citation_session,citation_resolve};
    a->rich_valid = ce_rich_layout_update_citations(a->rich,model,width,&theme,&citations);
    if(edit->composition_snapshot) {
        CeBlockInfo block;
        size_t pos=(size_t)edit->composition_start+(size_t)edit->composition_cursor;
        if(ce_document_block_at(model,pos,&block)) {
            a->preedit_block_start=block.start;
            a->preedit_block_end=block.end;
        }
    }
    ce_document_free(preview);
    return a->rich_valid;
}
static bool rich_caret(void *userdata,int offset,bool trailing,SDL_FRect *rect) {
    return offset >= 0 && ce_rich_layout_caret_affinity(((App *)userdata)->rich,(size_t)offset,trailing,rect);
}
static int rich_hit(void *userdata,float x,float y) {
    return (int)ce_rich_layout_hit_test(((App *)userdata)->rich,x,y);
}
static int rich_step(void *userdata,int offset,int direction) {
    return (int)ce_rich_layout_step(((App *)userdata)->rich,(size_t)SDL_max(0,offset),direction);
}
static void rich_selection(void *userdata,int start,int end,EditBoxRectCallback callback,void *context) {
    ce_rich_layout_selection_rects(((App *)userdata)->rich,(size_t)SDL_max(0,start),(size_t)SDL_max(0,end),callback,context);
}
static void dim_focus_rect(App *a,SDL_FRect rect,SDL_Color dim) {
    SDL_FRect visible;
    if(rect.w>0 && rect.h>0 && SDL_GetRectIntersectionFloat(&rect,&a->editor_area,&visible))
        fill(a,visible,dim);
}
/* SDL_ttf's plain fallback can have right-to-left runs on a boundary row.
 * Dim the neighboring shaped clusters at their actual visual positions. */
static void dim_plain_neighbors(App *a,float x,float y,TTF_SubString edge,bool before,SDL_Color dim) {
    TTF_SubString neighbor;
    while(before ? TTF_GetPreviousTextSubString(a->edit->text,&edge,&neighbor)
                 : TTF_GetNextTextSubString(a->edit->text,&edge,&neighbor)) {
        if(neighbor.cluster_index==edge.cluster_index || neighbor.line_index!=edge.line_index) break;
        SDL_FRect rect; SDL_RectToFRect(&neighbor.rect,&rect);
        rect.x+=x; rect.y+=y; dim_focus_rect(a,rect,dim);
        edge=neighbor;
    }
}
static void writing_draw_focus(void *userdata,float x,float y,bool rich) {
    App *a=userdata;
    if(!a->paragraph_focus || a->sentence_focus || !a->active) return;
    size_t caret=(size_t)a->edit->cursor;
    size_t start=caret,end=caret;
    bool line=a->prefs.focus_scope==CE_FOCUS_SCOPE_LINE;
    bool dim_left=false,dim_right=false;
    if(!line) {
        CeBlockInfo block;
        if(!ce_document_block_at(a->doc,caret,&block)) return;
        start=block.start; end=block.end;
        if(a->prefs.focus_scope==CE_FOCUS_SCOPE_SENTENCE) {
            if(!ce_writing_sentence_range(ce_document_text(a->doc)+block.start,block.end-block.start,
                                          caret-block.start,&start,&end)) return;
            start+=block.start; end+=block.start;
            dim_left=start>block.start; dim_right=end<block.end;
        }
    }
    SDL_FRect first,last;
    TTF_SubString plain_first,plain_last;
    if(rich) {
        if(line) {
            if(!ce_rich_layout_row_rect(a->rich,caret,a->edit->cursor_trailing,&first)) return;
            last=first;
        } else if(!ce_rich_layout_caret(a->rich,start,&first) ||
                  !ce_rich_layout_caret_affinity(a->rich,end,true,&last)) return;
    } else {
        /* Query the final included glyph to keep a soft-wrapped end on the
         * preceding row. A final hard break also owns its empty next line. */
        size_t last_byte=end;
        if(end>start && ce_document_text(a->doc)[end-1]!='\n') --last_byte;
        if(!TTF_GetTextSubString(a->edit->text,(int)start,&plain_first) ||
           !TTF_GetTextSubString(a->edit->text,(int)last_byte,&plain_last)) return;
        SDL_RectToFRect(&plain_first.rect,&first); SDL_RectToFRect(&plain_last.rect,&last);
    }
    SDL_FRect area=a->editor_area;
    float top=y+first.y,bottom=y+last.y+last.h;
    SDL_Color dim=paper(a); dim.a=175;
    SDL_BlendMode previous;
    SDL_GetRenderDrawBlendMode(a->renderer,&previous);
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_BLEND);
    dim_focus_rect(a,(SDL_FRect){area.x,area.y,area.w,top-area.y},dim);
    dim_focus_rect(a,(SDL_FRect){area.x,bottom,area.w,area.y+area.h-bottom},dim);
    if(rich) {
        if(dim_left) dim_focus_rect(a,(SDL_FRect){area.x,top,x+first.x-area.x,first.h},dim);
        if(dim_right) dim_focus_rect(a,(SDL_FRect){x+last.x,y+last.y,area.x+area.w-(x+last.x),last.h},dim);
    } else {
        if(dim_left) dim_plain_neighbors(a,x,y,plain_first,true,dim);
        if(dim_right) dim_plain_neighbors(a,x,y,plain_last,false,dim);
    }
    SDL_SetRenderDrawBlendMode(a->renderer,previous);
}
static bool rich_draw(void *userdata,float x,float y,int start,int end) {
    App *a=userdata;
    return ce_rich_layout_draw(a->rich,x,y,&a->editor_area,(size_t)SDL_max(0,start),(size_t)SDL_max(0,end));
}
static float rich_adjacent_y(void *userdata,float y,int direction) {
    return ce_rich_layout_adjacent_line_y(((App *)userdata)->rich,y,direction);
}
#include "app_sentence_focus.inc"
static const EditBoxLayout rich_hooks = {rich_prepare,rich_caret,rich_hit,rich_step,rich_selection,rich_draw,rich_adjacent_y,sentence_focus_draw,writing_draw_focus};
static const char *json_string(const cJSON *object, const char *key) {
    const cJSON *value=cJSON_GetObjectItemCaseSensitive(object,key);
    return cJSON_IsString(value)?value->valuestring:"";
}
static void citation_context_clear(App *a) {
    free(a->citation_id); free(a->citation_title); free(a->citation_page); free(a->citation_note);
    free(a->citation_item_uri); free(a->citation_pdf_uri);
    a->citation_id=a->citation_title=a->citation_page=a->citation_note=NULL;
    a->citation_item_uri=a->citation_pdf_uri=NULL;
}
static bool citation_context_capture(App *a) {
    cJSON *node=NULL;
    size_t start,end; get_selection(a,&start,&end); (void)end;
    for(size_t i=0;i<ce_document_block_count(a->doc);i++) {
        CeBlockInfo block;
        if(ce_document_block_info(a->doc,i,&block) && block.kind==CE_BLOCK_CITATION && start>=block.start && start<=block.end) {
            char *json=ce_document_block_json(a->doc,i); node=json?cJSON_Parse(json):NULL; free(json); break;
        }
    }
    if(!node) { citation_context_clear(a); return false; }
    cJSON *attrs=cJSON_GetObjectItemCaseSensitive(node,"attrs");
    const char *keys[]={"citationId","title","page","note","itemUri","pdfUri"};
    char *owned[6]={0}; bool ok=true;
    for(size_t i=0;i<SDL_arraysize(owned);i++) if(!(owned[i]=copy_string(json_string(attrs,keys[i])))) ok=false;
    cJSON_Delete(node);
    if(!ok) { for(size_t i=0;i<SDL_arraysize(owned);i++) free(owned[i]); message(a,"内存不足"); return false; }
    citation_context_clear(a);
    a->citation_id=owned[0]; a->citation_title=owned[1]; a->citation_page=owned[2]; a->citation_note=owned[3];
    a->citation_item_uri=owned[4]; a->citation_pdf_uri=owned[5]; return true;
}
static bool citation_position(App *a,const char *id,size_t *end) {
    if(!id || !*id) return false;
    for(size_t i=0;i<ce_document_block_count(a->doc);i++) {
        CeBlockInfo block;
        if(!ce_document_block_info(a->doc,i,&block) || block.kind!=CE_BLOCK_CITATION) continue;
        char *json=ce_document_block_json(a->doc,i); cJSON *node=json?cJSON_Parse(json):NULL; free(json);
        bool match=node && !strcmp(json_string(cJSON_GetObjectItemCaseSensitive(node,"attrs"),"citationId"),id);
        cJSON_Delete(node); if(match) { *end=block.end; return true; }
    }
    return false;
}
static void library_show(App *a) {
    if(a->article_nav.keyboard) article_list_leave(a);
    position_cancel_preedit(a); SDL_ClearComposition(a->window); platform_web_input_cancel();
    a->dashboard_open=false; a->dashboard.navigating=false;
    EditBox_CancelComposition(a->edit); SDL_ClearComposition(a->window); platform_web_input_cancel();
    size_t end; get_selection(a,&a->library_insert_offset,&end);
    a->library_citation_mode=a->active && citation_context_capture(a);
    if(!a->active) citation_context_clear(a);
    if(a->active && !a->library_citation_mode && end>a->library_insert_offset) {
        CeDocumentSlice *slice=NULL; char *plain=NULL;
        if(ce_document_slice_capture(a->doc,a->library_insert_offset,end,&slice,NULL,a->edit_error,sizeof a->edit_error) &&
           ce_document_slice_plain(slice,clipboard_atom_text,a->citation_session,&plain,a->edit_error,sizeof a->edit_error)) {
            if(plain && *plain) { free(a->insert_note); a->insert_note=plain; plain=NULL; }
        } else message(a,"未能读取选中文字，已有摘录保持不变");
        free(plain); ce_document_slice_free(slice);
    }
    a->library_open=true; a->library_dragging=false;
    a->library_outer_scroll=0;
    EditBox_SetFocus(a->edit,false); a->rich_dirty=true;
}
static void library_close(App *a) {
    a->library_open=false; a->library_dragging=false;
    EditBox_SetFocus(a->edit,a->active!=NULL);
}
static void library_prompt(App *a,Prompt kind) {
    const char *value="";
    if(kind==PROMPT_LIBRARY_SEARCH) value=a->library.query?a->library.query:"";
    else if(kind==PROMPT_CITATION_PAGE) value=a->library_citation_mode?a->citation_page:a->insert_page;
    else if(kind==PROMPT_CITATION_NOTE) value=a->library_citation_mode?a->citation_note:a->insert_note;
    cJSON *source=NULL;
    if(kind==PROMPT_LIBRARY_SOURCE) {
        source=library_source_read(a);
        value=!strcmp(json_string(source,"kind"),"http")?json_string(source,"location"):
            "http://127.0.0.1:23119/better-bibtex/export/library?/translator=csljson";
    }
    show_prompt(a,kind); EditBox_SetText(a->prompt,value?value:"");
    a->prompt->cursor=(int)strlen(value?value:"");
    EditBox_SelectAll(a->prompt);
    cJSON_Delete(source);
}
static bool library_prompt_accept(App *a,const char *value) {
    if(a->prompt_mode==PROMPT_LIBRARY_SOURCE) return library_source_begin(a,"http",value);
    if(a->prompt_mode==PROMPT_LIBRARY_SEARCH) {
        if(!ce_library_panel_query(&a->library,value)) { message(a,"内存不足，搜索条件保持不变"); return false; }
    } else {
        char **target=a->prompt_mode==PROMPT_CITATION_PAGE?
            (a->library_citation_mode?&a->citation_page:&a->insert_page):
            (a->library_citation_mode?&a->citation_note:&a->insert_note);
        char *owned=copy_string(value);
        if(!owned) { message(a,"内存不足"); return false; }
        free(*target); *target=owned;
    }
    return true;
}
static const char *citation_style_label(App *a) {
    return a->citation_style==CE_CITATION_PROFILE_IEEE?"IEEE 2023":a->citation_style==CE_CITATION_PROFILE_GBT?"GB/T 7714-2015":"APA 7";
}
/* Footer synchronization changes offsets if an old footer was in the middle
 * of the document. Non-footer block order is stable, including duplicate-ID
 * citations that receive fresh IDs during synchronization. */
static bool library_anchor(App *a,size_t *ordinal,size_t *relative) {
    size_t count=0;
    for(size_t i=0;i<ce_document_block_count(a->doc);i++) {
        CeBlockInfo block; if(!ce_document_block_info(a->doc,i,&block)) continue;
        if(block.kind==CE_BLOCK_ENDNOTES) continue;
        if((size_t)a->edit->cursor>=block.start && (size_t)a->edit->cursor<=block.end) {
            *ordinal=count; *relative=(size_t)a->edit->cursor-block.start; return true;
        }
        count++;
    }
    return false;
}
static void library_restore_anchor(App *a,size_t ordinal,size_t relative) {
    size_t count=0;
    for(size_t i=0;i<ce_document_block_count(a->doc);i++) {
        CeBlockInfo block; if(!ce_document_block_info(a->doc,i,&block) || block.kind==CE_BLOCK_ENDNOTES) continue;
        if(count++==ordinal) { a->edit->cursor=(int)(block.start+SDL_min(relative,block.end-block.start)); return; }
    }
}
static void library_action(App *a,LibraryAction action) {
    if(action==LIB_CLOSE) { library_close(a); return; }
    if(action==LIB_VIEW) {
        a->library_outer_scroll=a->library_outer_scroll>0?0:SDL_max(0,a->library_content_height-a->library_area.h);
        return;
    }
    if(action==LIB_IMPORT) {
        if(a->import_job || a->source_job || a->pending_note_json || a->library_cache_saving) { message(a,"正在读取或保存，请稍候"); return; }
        a->import_kind=PLATFORM_IMPORT_ZOTERO;
        a->import_job=platform_import_open(a->window,PLATFORM_IMPORT_ZOTERO);
        message(a,a->import_job?"选择 Zotero 的 CSL JSON 或 SQLite 数据库":"无法打开文件选择器"); return;
    }
    if(action==LIB_ITEMS) { a->library_citation_mode=false; return; }
    if(action==LIB_CURRENT) {
        a->library_citation_mode=true;
        if(!a->citation_title) message(a,"请先关闭文献面板，在正文中点击引用块，再打开文献面板");
        return;
    }
    if(action==LIB_SEARCH) { library_prompt(a,PROMPT_LIBRARY_SEARCH); return; }
    if(action==LIB_COLLECTIONS) { if(!ce_library_panel_collections(&a->library,!a->library.collections_view)) message(a,"无法更新分类列表"); return; }
    if(action==LIB_ALL) { if(!ce_library_panel_collection(&a->library,SIZE_MAX)) message(a,"无法更新条目列表"); return; }
    if(action==LIB_DESCENDANTS) { if(!ce_library_panel_descendants(&a->library,!a->library.include_descendants)) message(a,"无法更新子分类"); return; }
    if(action==LIB_CHECK_ALL) {
        if(!ce_library_panel_check_visible(&a->library,true)) message(a,"请先返回文献条目列表");
        return;
    }
    if(action==LIB_CHECK_NONE) { ce_library_panel_uncheck_all(&a->library); return; }
    if(action==LIB_SOURCE) { library_prompt(a,PROMPT_LIBRARY_SOURCE); return; }
    if(action==LIB_SOURCE_REFRESH) { library_source_refresh(a); return; }
    if(action==LIB_SOURCE_CANCEL) {
        if(a->source_job) {
            platform_library_source_cancel(a->source_job); platform_library_source_free(a->source_job); a->source_job=NULL;
            free(a->source_pending_config); a->source_pending_config=NULL;
            message(a,"已取消来源读取，原文献库保留");
        }
        else message(a,"当前没有正在读取的来源");
        return;
    }
    if(action==LIB_PAGE || action==LIB_NOTE) { library_prompt(a,action==LIB_PAGE?PROMPT_CITATION_PAGE:PROMPT_CITATION_NOTE); return; }
    if(action==LIB_RETRY) {
        if(a->library_cache_saving) message(a,"正在保存文献库，请稍候");
        else if(a->library_restore_failed) library_cache_load(a,false);
        else library_cache_save(a);
        return;
    }
    if(action==LIB_OPEN_ITEM || action==LIB_OPEN_PDF) {
        const CeZoteroItem *item=ce_library_panel_selected(&a->library);
        const char *uri=a->library_citation_mode?(action==LIB_OPEN_ITEM?a->citation_item_uri:a->citation_pdf_uri):
            item?(action==LIB_OPEN_ITEM?item->item_uri:item->pdf_uri):NULL;
        if(!ce_library_uri_allowed(uri)) { message(a,"此条目没有可打开的 Zotero 或 http(s) 链接"); return; }
        if(!SDL_OpenURL(uri)) message(a,SDL_GetError()); else message(a,"已请求打开条目链接");
        return;
    }
    if(!a->active) { message(a,"请先新建或打开笔记，再插入引用或同步尾注"); return; }
    char error[256];
    if(action==LIB_BIBLIOGRAPHY) {
        size_t count=a->library.checked_count, at=0;
        const CeZoteroItem **items=count?calloc(count,sizeof *items):NULL;
        if(count && !items) { message(a,"内存不足，参考文献保持不变"); return; }
        for(size_t i=0;i<a->library.library.item_count;i++) if(a->library.checked && a->library.checked[i]) {
            if(at<count) items[at++]=&a->library.library.items[i];
        }
        if(at!=count) { free(items); message(a,"文献选择已改变，请重新选择"); return; }
        size_t ordinal=0,relative=0; bool anchored=library_anchor(a,&ordinal,&relative);
        CeDocument *candidate=edit_candidate(a);
        bool ok=candidate && ce_bibliography_select(candidate,items,count,error,sizeof error);
        free(items);
        if(!ok) { message(a,candidate?error:a->edit_error); ce_document_free(candidate); return; }
        if(!edit_commit(a,candidate,true,NULL,true)) { message(a,a->edit_error); return; }
        sync_view(a); mark_changed(a);
        if(anchored) library_restore_anchor(a,ordinal,relative);
        a->library_insert_offset=(size_t)a->edit->cursor;
        library_close(a); reveal_cursor(a);
        message(a,count?"已按勾选条目更新独立书目，正文引用保留，可撤销":"已清空独立书目选择，正文引用保留，可撤销");
        return;
    }
    if(action==LIB_STYLE) {
        CeCitationProfile profile=(CeCitationProfile)((a->citation_style+1)%3);
        CeDocument *candidate=edit_candidate(a);
        if(!edit_commit(a,candidate,true,&profile,true)) { message(a,a->edit_error); return; }
        sync_view(a); mark_changed(a); message(a,"引用格式已更新，可撤销"); return;
    }
    if(action==LIB_SYNC) {
        size_t ordinal=0,relative=0; bool anchored=library_anchor(a,&ordinal,&relative);
        CeDocument *candidate=edit_candidate(a);
        if(!edit_commit(a,candidate,true,NULL,true)) { message(a,a->edit_error); return; }
        const CeCitationProcessStats *result=ce_citation_prepared_stats(ce_citation_session_prepared(a->citation_session));
        sync_view(a); mark_changed(a);
        if(anchored) library_restore_anchor(a,ordinal,relative);
        a->library_insert_offset=(size_t)a->edit->cursor;
        citation_context_capture(a);
        char status[256]; SDL_snprintf(status,sizeof status,"已更新 %zu 条引用 / %zu 条文献 · %s",result->citation_count,result->reference_count,citation_style_label(a));
        message(a,status); return;
    }
    if(action==LIB_INSERT) {
        if(a->library_citation_mode) {
            if(!a->citation_id || !*a->citation_id) { message(a,"未选中有效引用；缺少 ID 的旧引用可先同步尾注修复"); return; }
            CeDocument *candidate=edit_candidate(a);
            if(!candidate) { message(a,a->edit_error); return; }
            if(!ce_citation_update(candidate,a->citation_id,a->citation_page,a->citation_note,error,sizeof error)) {
                ce_document_free(candidate); message(a,error); return;
            }
            if(!edit_commit(a,candidate,true,NULL,true)) { message(a,a->edit_error); return; }
            sync_view(a); mark_changed(a); library_close(a); reveal_cursor(a); message(a,"引用页码和摘录已更新，可撤销");
        } else {
            const CeZoteroItem *item=ce_library_panel_selected(&a->library);
            if(!item) { message(a,"请先在文献列表中选择一条文献"); return; }
            char *id=NULL;
            CeDocument *candidate=edit_candidate(a);
            if(!candidate) { message(a,a->edit_error); return; }
            if(!ce_citation_insert(candidate,a->library_insert_offset,item,a->insert_page,a->insert_note,&id,error,sizeof error)) {
                ce_document_free(candidate); message(a,error); return;
            }
            if(!edit_commit(a,candidate,true,NULL,true)) { free(id); message(a,a->edit_error); return; }
            sync_view(a); size_t end;
            if(citation_position(a,id,&end)) a->edit->cursor=(int)end;
            free(id); mark_changed(a); library_close(a); reveal_cursor(a);
            message(a,"已插入引用并更新参考文献，可撤销");
        }
    }
}
static void document_import_clear(App *a) {
    free(a->pending_note_json); free(a->pending_note_stem);
    a->pending_note_json=a->pending_note_stem=NULL;
}
static void document_import_begin(App *a) {
    if(a->article_nav.keyboard) article_list_leave(a);
    if(a->import_job || a->source_job || a->pending_note_json) { message(a,"正在读取，请先完成当前操作"); return; }
    position_cancel_preedit(a); SDL_ClearComposition(a->window); platform_web_input_cancel(); a->rich_dirty=true;
    a->import_kind=PLATFORM_IMPORT_DOCUMENT;
    a->import_job=platform_import_open(a->window,PLATFORM_IMPORT_DOCUMENT);
    message(a,a->import_job?"选择 Markdown、HTML、JSON 或文本文件，将创建新副本":"无法打开文件选择器");
}
static char *document_import_stem(const char *filename) {
    const char *base=filename && *filename?filename:"导入笔记";
    for(const char *p=base;*p;p++) if(*p=='/' || *p=='\\') base=p+1;
    const char *dot=strrchr(base,'.');
    size_t length=dot && dot>base?(size_t)(dot-base):strlen(base);
    if(length>200) { length=200; while(length && ((unsigned char)base[length]&0xc0)==0x80) length--; }
    char *stem=malloc(length+1); if(!stem) return NULL;
    memcpy(stem,base,length); stem[length]=0;
    char candidate[256]; SDL_snprintf(candidate,sizeof candidate,"%s.json",stem);
    if(!length || *stem=='.' || !note_store_valid_name(candidate)) { free(stem); stem=copy_string("导入笔记"); }
    return stem;
}
static bool document_import_prepare(App *a,const PlatformImportFile *file) {
    if(!file->data || file->size>INT_MAX || memchr(file->data,0,file->size)) {
        message(a,"旧笔记包含二进制内容或过大，未导入"); return false;
    }
    const char *extension=file->filename?strrchr(file->filename,'.'):NULL;
    const char *data=(const char *)file->data;
    CeFormat format=CE_FORMAT_AUTO;
    if(extension && !SDL_strcasecmp(extension,".txt")) format=CE_FORMAT_TEXT;
    else if(extension && !SDL_strcasecmp(extension,".json")) format=CE_FORMAT_JSON;
    else if(extension && (!SDL_strcasecmp(extension,".html") || !SDL_strcasecmp(extension,".htm"))) format=CE_FORMAT_HTML;
    else if(extension && (!SDL_strcasecmp(extension,".md") || !SDL_strcasecmp(extension,".markdown"))) {
        const char *body=strncmp(data,"\xef\xbb\xbf",3)==0?data+3:data;
        format=ce_document_detect_format(body,CE_FORMAT_MARKDOWN);
        if(format!=CE_FORMAT_MARKDOWN) data=body;
    }
    CeDocument *candidate=ce_document_new(); char error[256]="内存不足";
    bool ok=candidate && ce_document_import(candidate,data,format,error,sizeof error);
    char *json=ok?ce_document_export_json(candidate):NULL;
    char *stem=ok?document_import_stem(file->filename):NULL;
    ce_document_free(candidate);
    if(!ok || !json || !stem) { free(json); free(stem); message(a,ok?"内存不足，未导入旧笔记":error); return false; }
    document_import_clear(a); a->pending_note_json=json; a->pending_note_stem=stem;
    message(a,"旧笔记已验证，正在保存当前笔记后创建新副本…"); return true;
}
static void document_import_saved(bool success,const char *error,void *userdata) {
    App *a=userdata; structure_persisted(success,error,a);
    if(success) message(a,*a->library_warning?a->library_warning:"已导入并持久保存新笔记副本 · 原文件未改动");
}
static void document_import_finish(App *a) {
    if(!a->pending_note_json || a->saving || platform_persist_pending() || a->library_open ||
       a->tools || a->book.open || a->outline_keyboard || a->prompt_mode!=PROMPT_NONE) return;
    if(a->persistence_error) {
        document_import_clear(a); message(a,"当前笔记尚未持久保存，旧笔记未导入；请先重试保存"); return;
    }
    if(!save_document(a)) {
        if(a->saving || platform_persist_pending()) return;
        document_import_clear(a); return;
    }
    char name[256]; NoteResult result=NOTE_EXISTS;
    for(unsigned number=1;number<=10000;number++) {
        if(number==1) SDL_snprintf(name,sizeof name,"%s.json",a->pending_note_stem);
        else SDL_snprintf(name,sizeof name,"%s (%u).json",a->pending_note_stem,number);
        result=note_store_create(&a->store,name,a->pending_note_json,strlen(a->pending_note_json));
        if(result!=NOTE_EXISTS) break;
    }
    document_import_clear(a);
    if(result!=NOTE_OK) { message(a,a->store.error); return; }
    ce_positions_forget(&a->positions,name);
    ce_history_forget(&a->history,name);
    refresh_files(a); open_note(a,name);
    message(a,"已创建新笔记副本，正在保存到持久存储…");
    platform_persist(document_import_saved,a);
}

static void library_cache_problem(App *a,bool restoring,const char *detail) {
    a->library_restore_failed=restoring;
    SDL_snprintf(a->library_warning,sizeof a->library_warning,"%s：%s",restoring?"文献库缓存未恢复":"文献库尚未持久保存",detail && *detail?detail:"请重试");
    message(a,a->library_warning); update_title(a);
}
static bool library_cache_store_open(App *a) {
    if(a->library_store_ready) return true;
    char *path=NULL;
    if(!a->notes_root || SDL_asprintf(&path,"%s/.notelab-library",a->notes_root)<0) {
        SDL_strlcpy(a->library_store.error,"内存不足",sizeof a->library_store.error); return false;
    }
    NoteResult result=note_store_init(&a->library_store,path); SDL_free(path);
    a->library_store_ready=result==NOTE_OK; return a->library_store_ready;
}
static void library_cache_saved(bool success,const char *error,void *userdata) {
    App *a=userdata; a->library_cache_saving=false;
    if(success) {
        a->library_unsaved=false; a->library_warning[0]=0; a->library_restore_failed=false;
        char summary[256]; SDL_snprintf(summary,sizeof summary,"文献库已持久保存 · %zu 条文献、%zu 个分类",a->library.library.item_count,a->library.library.collection_count);
        message(a,summary); update_title(a);
    } else library_cache_problem(a,false,error);
}
static bool library_cache_save(App *a) {
    if(a->library_cache_saving) return false;
    if(!library_cache_store_open(a)) { library_cache_problem(a,false,a->library_store.error); return false; }
    char error[256]; char *json=ce_zotero_cache_export(&a->library.library,error,sizeof error);
    if(!json) { library_cache_problem(a,false,error); return false; }
    NoteResult result=note_store_save(&a->library_store,"library.json",json,strlen(json));
    if(result==NOTE_NOT_FOUND) result=note_store_create(&a->library_store,"library.json",json,strlen(json));
    free(json);
    if(result!=NOTE_OK) { library_cache_problem(a,false,a->library_store.error); return false; }
    a->library_cache_saving=true;
    message(a,"文献库已导入，正在保存到持久存储…");
    platform_persist(library_cache_saved,a);
    return !a->library_cache_saving && !a->library_unsaved;
}
static bool library_cache_load(App *a,bool startup) {
    if(!library_cache_store_open(a)) { library_cache_problem(a,true,a->library_store.error); return false; }
    char *json=NULL; size_t length=0;
    NoteResult result=note_store_read(&a->library_store,"library.json",&json,&length);
    if(startup && result==NOTE_NOT_FOUND) return true;
    if(result!=NOTE_OK) { library_cache_problem(a,true,a->library_store.error); return false; }
    CeZoteroLibrary restored={0}; char error[256]="缓存包含二进制内容";
    bool ok=!memchr(json,0,length) && ce_zotero_cache_import(json,&restored,error,sizeof error);
    note_store_free(json);
    if(ok && !ce_library_panel_replace(&a->library,&restored)) { SDL_strlcpy(error,"内存不足，文献库保持不变",sizeof error); ok=false; }
    ce_zotero_library_free(&restored);
    if(!ok) { library_cache_problem(a,true,error); return false; }
    a->library_unsaved=false; a->library_warning[0]=0; a->library_restore_failed=false;
    char summary[256]; SDL_snprintf(summary,sizeof summary,"已恢复文献库 · %zu 条文献、%zu 个分类",a->library.library.item_count,a->library.library.collection_count);
    message(a,summary); update_title(a); return true;
}

#include "app_library_source.inc"
static void library_import_poll(App *a) {
    if(!a->import_job) return;
    const char *status=NULL;
    PlatformImportStatus result=platform_import_status(a->import_job,&status);
    if(result==PLATFORM_IMPORT_PENDING) return;
    if(result==PLATFORM_IMPORT_DONE && (a->library_cache_saving || a->prompt_mode==PROMPT_CITATION_PAGE ||
       a->prompt_mode==PROMPT_CITATION_NOTE)) return;
    if(result!=PLATFORM_IMPORT_DONE) message(a,status?status:"导入已取消");
    else {
        PlatformImportFile file={0}; CeZoteroLibrary imported={0}; char error[256]="无法读取所选文件";
        bool ok=platform_import_take_result(a->import_job,&file);
        if(ok && a->import_kind==PLATFORM_IMPORT_DOCUMENT) {
            document_import_prepare(a,&file); platform_import_file_free(&file);
            platform_import_free(a->import_job); a->import_job=NULL; return;
        }
        if(ok && file.kind==PLATFORM_IMPORT_SQLITE) {
            ok=file.native_path?ce_zotero_load_sqlite(file.native_path,&imported,error,sizeof error):
                ce_zotero_load_sqlite_bytes(file.data,file.size,&imported,error,sizeof error);
        } else if(ok) {
            if(!file.data || memchr(file.data,0,file.size)) { SDL_strlcpy(error,"CSL JSON 包含二进制内容，未导入",sizeof error); ok=false; }
            else ok=ce_zotero_import_csl((const char *)file.data,&imported,error,sizeof error);
        }
        if(ok) {
            imported.client_state_json=library_source_config(file.kind==PLATFORM_IMPORT_SQLITE && file.native_path?"sqlite":"file",
                file.kind==PLATFORM_IMPORT_SQLITE && file.native_path?file.native_path:file.filename?file.filename:"");
            if(!imported.client_state_json) { SDL_strlcpy(error,"内存不足或文件名过长，原文献库保持不变",sizeof error); ok=false; }
        }
        if(ok && !ce_library_panel_replace(&a->library,&imported)) { SDL_strlcpy(error,"内存不足，原文献库保持不变",sizeof error); ok=false; }
        if(ok) {
            a->library_citation_mode=false;
            a->library_dragging=false;
            a->library_unsaved=true; a->library_restore_failed=false; a->library_warning[0]=0;
            update_title(a); library_cache_save(a);
        } else message(a,error);
        ce_zotero_library_free(&imported); platform_import_file_free(&file);
    }
    platform_import_free(a->import_job); a->import_job=NULL;
}
static void library_layout(App *a) {
    a->library_button=(SDL_FRect){a->width-94.0f,3,82,42};
    float width=SDL_min((float)a->width,480.0f),left=a->width-width,height=a->height-30.0f;
    a->library_area=(SDL_FRect){left,0,width,height};
    float base_height=SDL_max(height,600);
    a->library_content_height=base_height+150;
    a->library_outer_scroll=SDL_clamp(a->library_outer_scroll,0,a->library_content_height-height);
    for(size_t i=0;i<LIB_BUTTON_COUNT;i++) a->library_buttons[i]=(SDL_FRect){0};
    float x=left+12,w=width-24;
    a->library_buttons[LIB_CLOSE]=(SDL_FRect){left+width-68,8,56,40};
    if(height<a->library_content_height) a->library_buttons[LIB_VIEW]=(SDL_FRect){left+width-168,8,92,40};
    a->library_buttons[LIB_IMPORT]=(SDL_FRect){x,58,w/3-4,42};
    a->library_buttons[LIB_ITEMS]=(SDL_FRect){x+w/3+2,58,w/3-4,42};
    a->library_buttons[LIB_CURRENT]=(SDL_FRect){x+2*w/3+4,58,w/3-4,42};
    if(!a->library_citation_mode) {
        a->library_buttons[LIB_SEARCH]=(SDL_FRect){x,110,w,42};
        a->library_buttons[LIB_COLLECTIONS]=(SDL_FRect){x,160,w/3-4,42};
        a->library_buttons[LIB_ALL]=(SDL_FRect){x+w/3+2,160,w/3-4,42};
        a->library_buttons[LIB_DESCENDANTS]=(SDL_FRect){x+2*w/3+4,160,w/3-4,42};
    }
    a->library_buttons[LIB_SOURCE]=(SDL_FRect){x,base_height+52,w/3-4,42};
    a->library_buttons[LIB_SOURCE_REFRESH]=(SDL_FRect){x+w/3+2,base_height+52,w/3-4,42};
    a->library_buttons[LIB_SOURCE_CANCEL]=(SDL_FRect){x+2*w/3+4,base_height+52,w/3-4,42};
    float bottom=base_height-220;
    a->library_rows=(SDL_FRect){x,232,w,SDL_max(32,bottom-244)};
    a->library_buttons[LIB_PAGE]=(SDL_FRect){x,bottom+45,w/2-3,42};
    a->library_buttons[LIB_NOTE]=(SDL_FRect){x+w/2+3,bottom+45,w/2-3,42};
    a->library_buttons[LIB_INSERT]=(SDL_FRect){x,bottom+96,w/3-4,42};
    a->library_buttons[LIB_OPEN_ITEM]=(SDL_FRect){x+w/3+2,bottom+96,w/3-4,42};
    a->library_buttons[LIB_OPEN_PDF]=(SDL_FRect){x+2*w/3+4,bottom+96,w/3-4,42};
    a->library_buttons[LIB_STYLE]=(SDL_FRect){x,bottom+166,w*.46f-3,42};
    a->library_buttons[LIB_SYNC]=(SDL_FRect){x+w*.46f+3,bottom+166,w*.54f-3,42};
    if(*a->library_warning) a->library_buttons[LIB_RETRY]=(SDL_FRect){x+w-106,bottom+2,106,38};
    if(!a->library_citation_mode) {
        a->library_buttons[LIB_CHECK_ALL]=(SDL_FRect){x,base_height+2,w/3-4,42};
        a->library_buttons[LIB_CHECK_NONE]=(SDL_FRect){x+w/3+2,base_height+2,w/3-4,42};
        a->library_buttons[LIB_BIBLIOGRAPHY]=(SDL_FRect){x+2*w/3+4,base_height+2,w/3-4,42};
    }
    a->library_rows.y-=a->library_outer_scroll;
    for(size_t i=0;i<LIB_BUTTON_COUNT;i++)
        if(i!=LIB_CLOSE && i!=LIB_VIEW) a->library_buttons[i].y-=a->library_outer_scroll;
    float maximum=SDL_max(0,(float)a->library.row_count*62-a->library_rows.h);
    a->library.scroll=SDL_clamp(a->library.scroll,0,maximum);
}
static void clipped_font_label_at(App *a,TTF_Font *font,const char *text,SDL_FRect box,float x,SDL_Color color) {
    if(box.w<=0 || box.h<=0) return;
    SDL_Rect clip={(int)box.x,(int)box.y,(int)box.w,(int)box.h};
    bool had_clip=SDL_RenderClipEnabled(a->renderer); SDL_Rect previous;
    if(had_clip) {
        SDL_GetRenderClipRect(a->renderer,&previous);
        if(!SDL_GetRectIntersection(&previous,&clip,&clip)) return;
    }
    SDL_SetRenderClipRect(a->renderer,&clip); draw_label(a,font,text,x,box.y,color);
    SDL_SetRenderClipRect(a->renderer,had_clip?&previous:NULL);
}
static void clipped_font_label(App *a,TTF_Font *font,const char *text,SDL_FRect box,SDL_Color color) {
    clipped_font_label_at(a,font,text,box,box.x,color);
}
static void clipped_label(App *a,const char *text,SDL_FRect box,SDL_Color color) {
    clipped_font_label(a,a->ui_font,text,box,color);
}
static void small_label(App *a,const char *text,SDL_FRect box,SDL_Color color) {
    clipped_font_label(a,a->caption_font,text,box,color);
}
static void library_draw(App *a) {
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_BLEND);
    fill(a,(SDL_FRect){0,0,(float)a->width,a->height-30.0f},(SDL_Color){0,0,0,85});
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_NONE);
    SDL_Color bg=paper(a),text=ink(a),surface=a->dark?(SDL_Color){42,49,57,255}:(SDL_Color){234,240,236,255};
    fill(a,a->library_area,bg);
    const char *names[LIB_BUTTON_COUNT]={"关闭","导入文件","文献库","当前引用","搜索","分类列表","全部条目","含子分类","页码","摘录","插入引用","原条目","PDF","APA 7","更新参考文献","操作 ↓","重试保存","勾选结果","清空勾选","设为书目","连接来源","刷新来源","取消读取"};
    names[LIB_VIEW]=a->library_outer_scroll>0?"列表 ↑":"操作 ↓";
    names[LIB_RETRY]=a->library_restore_failed?"重试恢复":"重试保存";
    char search[512],page[256],note[256],style[64];
    SDL_snprintf(search,sizeof search,"搜索：%s",a->library.query && *a->library.query?a->library.query:"标题、作者或引用键"); names[LIB_SEARCH]=search;
    names[LIB_COLLECTIONS]=a->library.collections_view?"返回条目":"分类列表";
    names[LIB_DESCENDANTS]=a->library.include_descendants?"含子分类 ✓":"仅本分类";
    const char *page_value=a->library_citation_mode?a->citation_page:a->insert_page;
    const char *note_value=a->library_citation_mode?a->citation_note:a->insert_note;
    SDL_snprintf(page,sizeof page,"页码：%s",page_value?page_value:""); names[LIB_PAGE]=page;
    SDL_snprintf(note,sizeof note,"摘录：%s",note_value?note_value:""); names[LIB_NOTE]=note;
    names[LIB_INSERT]=a->library_citation_mode?"保存引用":"插入引用";
    SDL_snprintf(style,sizeof style,"%s",citation_style_label(a)); names[LIB_STYLE]=style;
    for(size_t i=0;i<LIB_BUTTON_COUNT;i++) if(a->library_buttons[i].w && i!=LIB_CLOSE && i!=LIB_VIEW) {
        SDL_FRect button=a->library_buttons[i];
        fill(a,button,surface); clipped_label(a,names[i],(SDL_FRect){button.x+8,button.y+10,button.w-16,24},text);
    }
    float offset=a->library_outer_scroll;
    float x=a->library_area.x+12,w=a->library_area.w-24,bottom=SDL_max(a->library_area.h,600)-220-offset;
    if(a->library_citation_mode) {
        clipped_label(a,a->citation_title && *a->citation_title?a->citation_title:"当前未选中引用块",(SDL_FRect){x,120-offset,w,30},text);
        label(a,"在正文中点击引用块，再打开此面板。",x,166-offset,text);
        label(a,"页码和摘录按“保存引用”后写入，可撤销。",x,198-offset,text);
    } else {
        const char *collection=a->library.collection<a->library.library.collection_count?a->library.library.collections[a->library.collection].name:"全部文献";
        char summary[512]; SDL_snprintf(summary,sizeof summary,"%s · %zu %s · 已勾选 %zu",collection?collection:"分类",a->library.row_count,a->library.collections_view?"个分类":"条结果",a->library.checked_count);
        clipped_label(a,summary,(SDL_FRect){x,208-offset,w,24},text);
        SDL_Rect clip={(int)a->library_rows.x,(int)a->library_rows.y,(int)a->library_rows.w,(int)a->library_rows.h};
        SDL_SetRenderClipRect(a->renderer,&clip);
        for(size_t row=0;row<a->library.row_count;row++) {
            float y=a->library_rows.y+(float)row*62-a->library.scroll;
            if(y+60<a->library_rows.y || y>a->library_rows.y+a->library_rows.h) continue;
            size_t index=a->library.rows[row];
            if(a->library.collections_view) {
                const CeZoteroCollection *c=&a->library.library.collections[index];
                float indent=(float)SDL_min(ce_library_panel_collection_depth(&a->library,index),6)*14;
                clipped_label(a,c->name?c->name:"未命名分类",(SDL_FRect){x+8+indent,y+8,w-16-indent,24},text);
                char detail[96]; SDL_snprintf(detail,sizeof detail,"%zu 条直接文献 · %zu 个子分类",c->item_count,c->child_count);
                clipped_label(a,detail,(SDL_FRect){x+8+indent,y+34,w-16-indent,24},text);
            } else {
                const CeZoteroItem *item=&a->library.library.items[index];
                if(a->library.selected_item==index) fill(a,(SDL_FRect){x,y,w,60},surface);
                label(a,a->library.checked && a->library.checked[index]?"☑":"☐",x+8,y+18,text);
                clipped_label(a,item->title && *item->title?item->title:"未命名文献",(SDL_FRect){x+40,y+7,w-48,24},text);
                char detail[512]; SDL_snprintf(detail,sizeof detail,"%s · %s",item->author?item->author:"",item->year?item->year:"");
                clipped_label(a,detail,(SDL_FRect){x+40,y+33,w-48,24},text);
            }
        }
        if(!a->library.row_count) {
            label(a,a->library.library.item_count?"没有符合条件的结果":"点击“导入文件”选择 CSL JSON 或 SQLite",x+8,a->library_rows.y+12,text);
        }
        SDL_SetRenderClipRect(a->renderer,NULL);
    }
    const CeZoteroItem *selected=ce_library_panel_selected(&a->library);
    const char *title=a->library_citation_mode?a->citation_title:selected?selected->title:NULL;
    if(*a->library_warning) clipped_label(a,a->library_warning,(SDL_FRect){x,bottom+8,w-114,30},(SDL_Color){190,55,45,255});
    else clipped_label(a,title && *title?title:"选择文献后插入到正文光标处",(SDL_FRect){x,bottom+8,w,30},text);
    clipped_label(a,*a->citation_warning?a->citation_warning:"引用和参考文献随编辑自动更新。",(SDL_FRect){x,bottom+142,w,22},text);
    const char *source_hint=a->source_job?"正在读取来源，当前文献库仍可使用…":
#ifdef __EMSCRIPTEN__
        "浏览器无法直连 Better BibTeX，可导入其导出文件。";
#else
        "连接读取 CSL JSON；来源仅在点击刷新时重新读取。";
#endif
    clipped_label(a,source_hint,(SDL_FRect){x,SDL_max(a->library_area.h,600)+102-offset,w,40},text);
    fill(a,(SDL_FRect){a->library_area.x,0,a->library_area.w,56},bg);
    clipped_label(a,"Zotero 文献",(SDL_FRect){x+4,16,a->library_buttons[LIB_VIEW].w?140:w-72,30},text);
    const LibraryAction fixed[]={LIB_CLOSE,LIB_VIEW};
    for(size_t i=0;i<SDL_arraysize(fixed);i++) {
        SDL_FRect box=a->library_buttons[fixed[i]]; if(!box.w) continue;
        fill(a,box,surface); label(a,names[fixed[i]],box.x+8,box.y+10,text);
    }
}
static void library_event(App *a,SDL_Event *event) {
    if(event->type==SDL_EVENT_KEY_DOWN) {
        if(event->key.key==SDLK_ESCAPE) library_close(a);
        else if(event->key.key==SDLK_F && (event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI))) { a->library_citation_mode=false; library_prompt(a,PROMPT_LIBRARY_SEARCH); }
        else if((event->key.key==SDLK_RETURN || event->key.key==SDLK_KP_ENTER) && !a->library.collections_view)
            library_action(a,LIB_INSERT);
        else if(!a->library_citation_mode && !a->library.collections_view && event->key.key==SDLK_A && (event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI))) library_action(a,LIB_CHECK_ALL);
        else if(!a->library_citation_mode && !a->library.collections_view && event->key.key==SDLK_SPACE && a->library.selected_item<a->library.library.item_count)
            ce_library_panel_check(&a->library,a->library.selected_item,!a->library.checked[a->library.selected_item]);
        else if(!a->library_citation_mode && !a->library.collections_view && (event->key.key==SDLK_UP || event->key.key==SDLK_DOWN) && a->library.row_count) {
            size_t row=0;
            for(size_t i=0;i<a->library.row_count;i++) if(a->library.rows[i]==a->library.selected_item) row=i;
            if(a->library.selected_item==SIZE_MAX) row=0;
            else if(event->key.key==SDLK_UP && row) row--;
            else if(event->key.key==SDLK_DOWN && row+1<a->library.row_count) row++;
            a->library.selected_item=a->library.rows[row];
            if(row*62<a->library.scroll) a->library.scroll=(float)row*62;
            if((row+1)*62>a->library.scroll+a->library_rows.h) a->library.scroll=(float)(row+1)*62-a->library_rows.h;
        }
    } else if(event->type==SDL_EVENT_MOUSE_WHEEL && !a->library_citation_mode) {
        a->library.scroll=SDL_max(0,a->library.scroll-event->wheel.y*62);
    } else if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.button==SDL_BUTTON_LEFT) {
        if(event->button.y>=a->library_area.h) return;
        if(event->button.y<56) {
            if(contains(a->library_buttons[LIB_CLOSE],event->button.x,event->button.y)) library_action(a,LIB_CLOSE);
            else if(contains(a->library_buttons[LIB_VIEW],event->button.x,event->button.y)) library_action(a,LIB_VIEW);
            return;
        }
        for(size_t i=0;i<LIB_BUTTON_COUNT;i++) if(contains(a->library_buttons[i],event->button.x,event->button.y)) {
            library_action(a,(LibraryAction)i); return;
        }
        if(!a->library_citation_mode && contains(a->library_rows,event->button.x,event->button.y)) {
            a->library_pressed_row=(size_t)((event->button.y-a->library_rows.y+a->library.scroll)/62);
            a->library_pressed_check=event->button.x<a->library_rows.x+36;
            a->library_dragging=true; a->library_drag_moved=false;
            a->library_drag_y=a->library_drag_origin=event->button.y;
            a->library_drag_origin_x=event->button.x;
        }
    } else if(event->type==SDL_EVENT_MOUSE_MOTION && a->library_dragging) {
        if(SDL_fabsf(event->motion.y-a->library_drag_origin)>5 || SDL_fabsf(event->motion.x-a->library_drag_origin_x)>5) a->library_drag_moved=true;
        a->library.scroll=SDL_max(0,a->library.scroll+a->library_drag_y-event->motion.y); a->library_drag_y=event->motion.y;
    } else if(event->type==SDL_EVENT_MOUSE_BUTTON_UP && event->button.button==SDL_BUTTON_LEFT) {
        if(a->library_dragging && !a->library_drag_moved && a->library_pressed_row<a->library.row_count &&
           contains(a->library_rows,event->button.x,event->button.y)) {
            size_t index=a->library.rows[a->library_pressed_row];
            if(a->library.collections_view) {
                /* A collection-name search should not hide all its items. */
                if(!ce_library_panel_query(&a->library,"") || !ce_library_panel_collection(&a->library,index)) message(a,"无法打开分类");
            } else {
                a->library.selected_item=index;
                if(a->library_pressed_check && event->button.x<a->library_rows.x+36)
                    ce_library_panel_check(&a->library,index,!a->library.checked[index]);
            }
        }
        a->library_dragging=false;
    } else if(event->type==SDL_EVENT_WINDOW_FOCUS_LOST) a->library_dragging=false;
}

/* Width is in safe-area points, shared by the editor and its side panes. */
static bool focus_has_notice(const App *a) {
    return *a->status && (!a->passive_status || a->persistence_error);
}
/* On a short phone window the two workspace rows and writing statistics
 * otherwise consume nearly all of a full-width publication. */
static bool preview_short_reader(const App *a) {
    return !a->focus && preview_visible(a) && a->width<700 && a->height<280 &&
        !outline_is_visible(a) && !a->tools && !a->manager_open && !a->search_open &&
        !a->library_open && a->prompt_mode==PROMPT_NONE;
}
enum { PREVIEW_SHORT_FOOTER_HEIGHT=28 };
static float workspace_footer_height(App *a) {
    if(a->focus && !a->library_open && !a->touch_menu_visible) {
        if(focus_has_notice(a) && a->status_width>a->width-32) {
            if(!a->focus_feedback) a->focus_feedback=TTF_CreateText(a->engine,a->caption_font,a->status,0);
            else if(strcmp(a->focus_feedback->text,a->status)) TTF_SetTextString(a->focus_feedback,a->status,0);
            int h=0;
            if(a->focus_feedback && TTF_SetTextWrapWidth(a->focus_feedback,SDL_max(1,a->width-32)) &&
               TTF_GetTextSize(a->focus_feedback,NULL,&h)) return SDL_clamp(h+10,32,SDL_max(32,a->height*.5f));
        }
        return focus_has_notice(a) || (a->active && a->article_info.goal)?32:8;
    }
    if(a->library_open || a->touch_menu_visible) return 30;
    if(!a->active) return 32;
    return a->width>=760 && a->status_width<=a->width*.5f-32?32:50;
}
#include "app_list_stats.inc"
#include "app_manager.inc"
#include "app_preview.inc"
#include "app_preview_keys.inc"
#include "app_dashboard.inc"
#include "app_split_ref.inc"
#include "app_quick_open.inc"
#include "app_recovery_activate.inc"
#include "app_recovery.inc"
#include "app_toolbar.inc"
#include "app_tools_input.inc"
#include "app_picker.inc"

static float sidebar_scroll_max(App *a) {
    float content=outline_is_visible(a)?(float)outline_count(a)*OUTLINE_ROW_HEIGHT:(float)a->visible_count*ARTICLE_ROW_HEIGHT;
    return SDL_max(0,content+SIDEBAR_LIST_TOP-a->sidebar_area.h);
}
#include "app_article_navigation.inc"
static size_t article_at(App *a,float x,float y) {
    float local=y-a->sidebar_area.y-SIDEBAR_LIST_TOP;
    if(local<0 || !contains(a->sidebar_area,x,y)) return SIZE_MAX;
    size_t row=(size_t)((local+a->sidebar_scroll)/ARTICLE_ROW_HEIGHT);
    return row<a->visible_count?row:SIZE_MAX;
}
typedef struct { const char *title,*hint,*confirm; } PromptCopy;

static PromptCopy prompt_copy(const App *a) {
    static const PromptCopy copy[]={
        [PROMPT_NEW]={"新建文章","输入文件名","创建"},
        [PROMPT_FIND]={"在文章中查找","","查找"},
        [PROMPT_LINK]={"链接地址","留空可移除链接","应用"},
        [PROMPT_DELETE]={"将文章移入回收站？","","移入回收站"},
        [PROMPT_REPLACE_QUERY]={"查找要替换的文字","","下一步"},
        [PROMPT_REPLACE_VALUE]={"替换为","留空会删除匹配文字","替换"},
        [PROMPT_SEARCH_ALL]={"搜索全部文章","输入正文中的文字","搜索"},
        [PROMPT_FOLDER]={"文章文件夹","留空可回到未分类","保存"},
        [PROMPT_TAGS]={"文章标签","用逗号分隔多个标签","保存"},
        [PROMPT_BOOK_TITLE]={"合订本书名","","导出 EPUB"},
        [PROMPT_SAVE_EXCERPT]={"选区另存为文章","输入标题或 .json 文件名。新稿沿用文件夹、标签和素材分类。","另存"},
        [PROMPT_SYNOPSIS]={"文章提要","仅在文章库显示，最多 160 个字符。留空使用正文摘录。","保存"},
        [PROMPT_GOAL]={"写作目标","↑ 选择字符，↓ 选择词数。输入 0 关闭目标。","保存"},
        [PROMPT_GROUP_GOAL]={"全库正文目标","↑ 选择字符，↓ 选择词数。输入 0 关闭目标。","保存"},
        [PROMPT_NEW_FOLDER]={"新建文件夹","输入文件夹名称","创建"},
        [PROMPT_SAVED_FILTER_NAME]={"保存当前筛选","输入一个便于辨认的名称","保存"},
        [PROMPT_TAG_FILTER]={"按标签筛选","留空可清除筛选","筛选"},
        [PROMPT_RESTORE_NAME]={"恢复文章","输入文件名，同名文章会保留","恢复"},
        [PROMPT_IMAGE_ALT]={"图片替代文本","描述图片中的内容","保存"},
        [PROMPT_IMAGE_CAPTION]={"图片说明","","保存"},
        [PROMPT_IMAGE_WIDTH]={"图片宽度","输入像素宽度（0–2400），0 表示自适应","应用"},
        [PROMPT_TABLE]={"表格","每行一行数据，使用 | 分隔单元格，Ctrl / Cmd + Enter 提交","应用"},
        [PROMPT_FILTER_KEYWORD]={"关键词","按标题和提要筛选","应用"},
        [PROMPT_SAVE_FILTER]={"保存智能筛选","输入名称","保存"},
        [PROMPT_FOOTNOTE]={"脚注","留空可删除脚注","应用"},
        [PROMPT_DEADLINE]={"文章截止日期","YYYY-MM-DD","保存"},
        [PROMPT_GROUP_DEADLINE]={"分组截止日期","YYYY-MM-DD","保存"},
        [PROMPT_QUICK_OPEN]={"快速打开","输入标题或 # 标题","打开"},
        [PROMPT_LIBRARY_SEARCH]={"搜索文献或分类","留空可显示全部结果","搜索"},
        [PROMPT_CITATION_PAGE]={"引用页码","留空可清除页码","应用"},
        [PROMPT_CITATION_NOTE]={"引用摘录","Enter 换行，Ctrl / Cmd + Enter 完成","完成"},
        [PROMPT_LIBRARY_SOURCE]={"连接文献来源","输入 HTTP 或 HTTPS 来源地址","连接"}
    };
    PromptCopy result=copy[a->prompt_mode];
    if(a->prompt_mode==PROMPT_GROUP_GOAL && *a->list_goal_folder) result.title="文件夹正文目标";
    if(a->prompt_mode==PROMPT_REPLACE_VALUE && a->replace_all) result.confirm="全部替换";
    if(a->prompt_mode==PROMPT_REPLACE_QUERY && a->replace_all) result.title="查找要全部替换的文字";
    return result;
}

static void prompt_layout(App *a) {
    if(a->prompt_mode==PROMPT_NONE) return;
    prompt_check_edit(a);
    bool multiline=a->prompt_mode==PROMPT_CITATION_NOTE || a->prompt_mode==PROMPT_TABLE || (a->dashboard_open && a->prompt_mode==PROMPT_SYNOPSIS),input=a->prompt_mode!=PROMPT_DELETE;
    float width=SDL_max(1,SDL_min(multiline?600:520,a->width-20));
    float max_height=SDL_max(1,a->height-16);
    float padding=SDL_min(width*.06f,width<400?12:20),inner=width-2*padding;
    float edge=SDL_min(16,max_height*.06f),gap=SDL_min(10,max_height*.045f);
    float heading=SDL_min(34,max_height*.20f),buttons=SDL_min(40,max_height*.24f);
    float body_space=SDL_max(1,max_height-2*edge-heading-buttons-gap);
    PromptCopy copy=prompt_copy(a);
    char deletion[512];
    const char *detail=*a->prompt_error?a->prompt_error:copy.hint;
    if(!*a->prompt_error && !input && a->active) {
        SDL_snprintf(deletion,sizeof deletion,"「%s」可在文章管理的回收站中恢复。",a->active);
        detail=deletion;
    }
    a->prompt_detail_height=0;
    if(*detail) {
        /* The sheet owns the wrapped layout. Other uses of the same caption
         * in the shared label cache keep their unwrapped measurements. */
        if(!a->prompt_detail) a->prompt_detail=TTF_CreateText(a->engine,a->caption_font,detail,0);
        else if(strcmp(a->prompt_detail->text,detail)) TTF_SetTextString(a->prompt_detail,detail,0);
        if(a->prompt_detail) {
            TTF_SetTextWrapWidth(a->prompt_detail,SDL_max(1,(int)inner-6));
            TTF_GetTextSize(a->prompt_detail,NULL,&a->prompt_detail_height);
        }
    }
    float detail_gap=input && a->prompt_detail_height?gap:0;
    float field_min=input?SDL_min(42,body_space*.5f):0;
    float detail_h=SDL_min((float)a->prompt_detail_height,SDL_max(0,body_space-field_min-detail_gap));
    float field=input?SDL_min(multiline?152.0f:48.0f,body_space-detail_h-detail_gap):0;
    float height=2*edge+heading+field+detail_gap+detail_h+gap+buttons;
    a->prompt_area=(SDL_FRect){SDL_floorf((a->width-width)/2),SDL_floorf((a->height-height)/2),width,height};
    float x=a->prompt_area.x+padding,y=a->prompt_area.y+edge+heading;
    a->prompt_input_area=input?(SDL_FRect){x+8,y+5,SDL_max(1,inner-16),SDL_max(1,field-10)}:(SDL_FRect){0};
    if(goal_prompt(a->prompt_mode)) {
        float unit_width=SDL_min(72,inner/4);
        float units_x=x+inner-2*unit_width;
        a->prompt_input_area.w=SDL_max(1,units_x-gap-x-16);
        for(int i=0;i<2;i++)
            a->goal_unit_buttons[i]=(SDL_FRect){units_x+i*unit_width,y,unit_width,field};
    }
    a->prompt_detail_area=(SDL_FRect){x,y+field+detail_gap,inner,detail_h};
    a->prompt_detail_scroll=SDL_clamp(a->prompt_detail_scroll,0,SDL_max(0,a->prompt_detail_height-detail_h));
    float button_width=SDL_min(100,SDL_max(1,(inner-gap)/2));
    float button_y=a->prompt_detail_area.y+detail_h+gap;
    a->prompt_accept=(SDL_FRect){x+inner-button_width,button_y,button_width,buttons};
    a->prompt_cancel=(SDL_FRect){a->prompt_accept.x-button_width-gap,button_y,button_width,buttons};
    if(!input) return;
    a->prompt->rect=a->prompt_input_area;
    TTF_SetTextWrapWidth(a->prompt->text,(int)a->prompt_input_area.w);
    SDL_FRect caret;
    int cursor=a->prompt->composition_length?a->prompt->composition_start+a->prompt->composition_cursor:a->prompt->cursor;
    if(EditBox_CaretRect(a->prompt,cursor,&caret)) {
        if(caret.y<a->prompt_scroll) a->prompt_scroll=caret.y;
        else if(caret.y+caret.h>a->prompt_scroll+a->prompt_input_area.h)
            a->prompt_scroll=SDL_min(caret.y,caret.y+caret.h-a->prompt_input_area.h);
    }
    a->prompt->rect.y-=a->prompt_scroll;
    a->prompt->rect.h+=a->prompt_scroll;
}

/* SDL window coordinates are points on macOS and physical pixels on Windows.
 * Convert both into the same writing space, including the safe-area edges. */
static SDL_Rect writing_viewport(int window_w,int window_h,int pixel_w,int pixel_h,
                                 float display_scale,SDL_Rect window_safe,SDL_Rect *logical) {
    window_w=SDL_max(1,window_w); window_h=SDL_max(1,window_h);
    SDL_Rect bounds={0,0,window_w,window_h},safe;
    *logical=bounds;
    if(display_scale>0 && pixel_w>0 && pixel_h>0) {
        double w=SDL_round((double)pixel_w/display_scale),h=SDL_round((double)pixel_h/display_scale);
        if(w>=1 && w<=INT_MAX && h>=1 && h<=INT_MAX) {
            logical->w=(int)w; logical->h=(int)h;
        }
    }
    if(!SDL_GetRectIntersection(&bounds,&window_safe,&safe)) return *logical;
    if(logical->w==window_w && logical->h==window_h) return safe;
    int left=(int)(((Sint64)safe.x*logical->w+window_w-1)/window_w);
    int top=(int)(((Sint64)safe.y*logical->h+window_h-1)/window_h);
    int right=(int)((Sint64)(safe.x+safe.w)*logical->w/window_w);
    int bottom=(int)((Sint64)(safe.y+safe.h)*logical->h/window_h);
    return (SDL_Rect){SDL_min(left,logical->w-1),SDL_min(top,logical->h-1),
                      SDL_max(1,right-left),SDL_max(1,bottom-top)};
}
static bool remember_reflow_anchor(App *a) {
    if(!a->reflow_valid || a->reflow_revision!=ce_document_revision(a->doc) ||
       a->reflow_session!=a->citation_revision) {
        a->reflow_valid=position_capture_anchor(a,&a->reflow_anchor);
        a->reflow_revision=ce_document_revision(a->doc);
        a->reflow_session=a->citation_revision;
    }
    return a->reflow_valid;
}

/* Set manuscript bounds inside the space left by sidebars and split preview.
 * Vary both the maximum line length and the margins so phone widths respond. */
static void writing_column(App *a,float left,float pane_width,bool focus) {
    float margin=focus?SDL_clamp(pane_width*.05f,14,48):24.0f;
    if(a->column_width<0) margin+=16;
    if(a->column_width>0) margin*=.55f;
    margin=SDL_min(margin,pane_width*.2f);
    float available=SDL_max(1,pane_width-2*margin);
    a->editor_available=available;
    float maximum=(focus?680.0f:(float)a->prefs.column_width)+a->column_width*160.0f;
    a->editor_area.w=SDL_min(available,maximum);
    a->editor_area.x=left+(pane_width-a->editor_area.w)/2;
}
static void layout(App *a) {
    SDL_FRect previous=a->editor_area;
    /* Layout uses window points. The renderer scales these coordinates to the
     * Retina/mobile framebuffer; text and hit testing share that same space. */
    int window_width=1,window_height=1;
    SDL_GetWindowSize(a->window,&window_width,&window_height);
    window_width=SDL_max(1,window_width); window_height=SDL_max(1,window_height);
    SDL_Rect raw={0,0,window_width,window_height},logical;
    if(!SDL_GetWindowSafeArea(a->window,&raw)) raw=(SDL_Rect){0,0,window_width,window_height};
    int pixel_width=0,pixel_height=0;
    SDL_GetWindowSizeInPixels(a->window,&pixel_width,&pixel_height);
    float content_scale=0;
#ifndef __EMSCRIPTEN__
    content_scale=SDL_GetWindowDisplayScale(a->window);
#endif
    /* On the web, the canvas's CSS size is already the logical size. */
    SDL_Rect safe=writing_viewport(window_width,window_height,pixel_width,pixel_height,content_scale,raw,&logical);
    int logical_width=0,logical_height=0; SDL_RendererLogicalPresentation mode;
    SDL_GetRenderLogicalPresentation(a->renderer,&logical_width,&logical_height,&mode);
    if(logical_width!=logical.w || logical_height!=logical.h || mode!=SDL_LOGICAL_PRESENTATION_STRETCH)
        SDL_SetRenderLogicalPresentation(a->renderer,logical.w,logical.h,SDL_LOGICAL_PRESENTATION_STRETCH);
    float density=ce_text_pixel_density(a->renderer);
    if(a->display_density!=density) {
        if(a->display_density>1) ce_text_raster_reset(a->renderer);
        a->display_density=density;
    }
    /* Let SDL translate both drawing and pointer coordinates by the safe-area
     * origin, keeping the notch/status bar and home indicator outside controls. */
    SDL_SetRenderViewport(a->renderer,&safe);
    /* A docked outline may stay open beside the focused manuscript. When that
     * window becomes a phone-width drawer, leave the writer's input visible.
     * A user navigating the outline keeps their selected row across resize. */
    if(a->width>=700 && safe.w<700 && !a->focus && a->outline && a->sidebar && !a->outline_keyboard) {
        outline_cancel_pointer(a);
        a->outline=false; a->sidebar=false;
        a->sidebar_scroll=a->outline_article_scroll; a->sidebar_manual=a->outline_previous_manual;
    }
    a->width=safe.w; a->height=safe.h;
    /* Fresh narrow windows should expose the editor. Once the user chooses
     * the sidebar state, keep that choice through subsequent layout passes. */
    if (!a->sidebar_manual) a->sidebar = a->width >= 700;
    library_layout(a);
    float top = toolbar_layout(a);
    float dock=dashboard_layout(a,top)+split_ref_layout(a,top);
    bool showing_outline=outline_is_visible(a);
    float sidebar_width = (a->focus?a->article_nav.keyboard:a->sidebar) || showing_outline ? SDL_min(a->sidebar_width, a->width * 0.72f) : 0;
    bool overlay = showing_outline ? outline_overlays(a) : a->focus || a->width<700;
    float left = overlay ? 0 : sidebar_width;
    a->sidebar_area = (SDL_FRect){0,top,sidebar_width,SDL_max(40,a->height-top-workspace_footer_height(a))};
    if(sidebar_width) a->sidebar_scroll=SDL_clamp(a->sidebar_scroll,0,sidebar_scroll_max(a));
    a->note_import_button=sidebar_width && !showing_outline?(SDL_FRect){sidebar_width-66,top,58,40}:(SDL_FRect){0};
    if(a->focus) {
        writing_column(a,0,(float)a->width,true);
        float headroom=a->width>=700?SDL_clamp(a->height*.075f,8,64):SDL_clamp(a->height*.02f,4,18);
        float y=top+headroom;
        a->editor_area.y=y;
        a->editor_area.h=SDL_max(1,a->height-y-workspace_footer_height(a)-8);
        if(a->preview.focus_visible) preview_layout(a,0,top);
        else {
            a->preview.area=a->preview.viewport=(SDL_FRect){0};
            a->preview.pointer=false;
        }
    } else {
        writing_column(a,left,a->width-left-dock,false);
        a->editor_area.y=top+30;
        a->editor_area.h=SDL_max(40,a->height-top-workspace_footer_height(a)-44);
        preview_layout(a,left,top);
    }
    if(preview_visible(a) && (a->preview.keyboard || a->preview.area.w>=a->width) && !a->outline_keyboard && !a->article_nav.keyboard && !a->tools && !a->book.open &&
       !a->focus_options_open && !a->manager_open && !a->search_open && !a->library_open && a->prompt_mode==PROMPT_NONE) {
        if(a->edit->composition_snapshot) position_cancel_preedit(a);
        preview_take_keyboard(a);
    }
    float touch_button=SDL_min(90.0f,SDL_max(1.0f,(a->width-32.0f)/4));
    for(size_t i=0;i<SDL_arraysize(a->touch_menu_buttons);i++)
        a->touch_menu_buttons[i]=(SDL_FRect){(a->width-touch_button*4)/2+(float)i*touch_button,
            SDL_max(top,a->height-78.0f),touch_button-3,40};
    bool reflow=a->active && a->scroll_manual && previous.w!=a->editor_area.w;
    if(reflow) remember_reflow_anchor(a);
    a->edit->rect = a->editor_area;
    a->edit->rect.y -= a->scroll;
    a->edit->rect.h += a->scroll;
    TTF_SetTextWrapWidth(a->edit->text, (int)a->editor_area.w);
    if(a->active && (previous.w!=a->editor_area.w || previous.h!=a->editor_area.h)) {
        if(a->scroll_manual) {
            /* Preserve the original byte when a passage wraps again. The first
             * byte of each newly wrapped line can shift backwards on each toggle. */
            if(reflow && a->reflow_valid && position_restore_anchor(a,&a->reflow_anchor))
                a->reflow_valid=true;
            else scroll_editor_to(a,a->scroll);
        }
        else reveal_cursor(a);
    }
    if(a->book.open) book_picker_layout(a);
    if(list_picker_prompt(a->prompt_mode)) picker_layout(a);
    else if(a->prompt_mode==PROMPT_QUICK_OPEN) {
        quick_layout(a); a->prompt->rect=a->prompt_input_area;
        TTF_SetTextWrapWidth(a->prompt->text,(int)a->prompt_input_area.w);
    } else prompt_layout(a);
    int input_target = a->prompt_mode != PROMPT_NONE ? (a->prompt->has_focus ? 2 : 0) :
        ((a->manager_open && (a->manager_mode==MANAGER_LIST_STATS || a->manager_mode==MANAGER_SAVED_FILTERS)) || a->book.open || a->tools || a->outline_keyboard || a->article_nav.keyboard || a->focus_options_open ||
         (preview_visible(a) && a->preview.keyboard && !a->manager_open && !a->library_open && !a->search_open)) ?
        PLATFORM_WEB_INPUT_MENU : (a->edit->has_focus ? 1 : 0);
    SDL_FRect input_area=input_target==2?a->prompt_input_area:a->editor_area;
#ifdef __EMSCRIPTEN__
    web_set_dashboard_keys(a->dashboard.area.w && input_target==1 ? (a->dashboard.navigating?2:1) : 0);
    /* The DOM bridge maps framebuffer pixels to CSS pixels. Convert from the
     * renderer's logical coordinates, including any viewport offset, first. */
    float min_x,min_y,max_x,max_y;
    if(SDL_RenderCoordinatesToWindow(a->renderer,input_area.x,input_area.y,&min_x,&min_y) &&
       SDL_RenderCoordinatesToWindow(a->renderer,input_area.x+input_area.w,input_area.y+input_area.h,&max_x,&max_y) &&
       pixel_width>0 && pixel_height>0) {
        float sx=(float)pixel_width/window_width,sy=(float)pixel_height/window_height;
        input_area=(SDL_FRect){min_x*sx,min_y*sy,(max_x-min_x)*sx,(max_y-min_y)*sy};
    }
#endif
    platform_web_input_update(input_target, a->window, &input_area);
}
static void place_editor_scroll(App *a,float position) {
    a->reflow_valid=false;
    a->scroll=position;
    a->edit->rect.y=a->editor_area.y-position;
    a->edit->rect.h=a->editor_area.h+position;
}
static float typewriter_line_scroll(const App *a,SDL_FRect caret) {
    float fraction=.5f+a->typewriter_band/6.0f;
    return caret.y+(caret.h-a->editor_area.h)*fraction;
}
static void scroll_editor_to(App *a,float position) {
    if(!a->active) return;
    float height;
    if(rich_prepare(a,a->edit)) height=ce_rich_layout_height(a->rich);
    else {
        int h;
        if(!TTF_GetTextSize(a->edit->text,NULL,&h)) return;
        height=(float)h;
    }
    float viewport=a->editor_area.h,low=0,high=SDL_max(0,height-viewport+24);
    if(a->typewriter) {
        /* The first and last lines can both reach the writing band, including
         * a final empty paragraph or an uncommitted, wrapped IME candidate. */
        size_t end=ce_document_length(a->doc);
        if(a->edit->composition_snapshot)
            end=end-(size_t)a->edit->composition_removed_length+(size_t)a->edit->composition_length;
        SDL_FRect edge;
        if(EditBox_CaretRect(a->edit,0,&edge)) low=SDL_min(low,typewriter_line_scroll(a,edge));
        if(EditBox_CaretRect(a->edit,(int)end,&edge)) high=SDL_max(high,typewriter_line_scroll(a,edge));
    }
    place_editor_scroll(a,SDL_clamp(position,low,high));
}
static void reveal_cursor(App *a) {
    if(!a->active || a->editor_area.h<=0) return;
    SDL_FRect caret;
    int index=a->edit->composition_length ? a->edit->composition_start+a->edit->composition_cursor : a->edit->cursor;
    if(!EditBox_CaretRect(a->edit,index,&caret)) return;
    a->scroll_manual=false;
    if(a->typewriter) {
        place_editor_scroll(a,typewriter_line_scroll(a,caret));
        return;
    }
    float position=a->scroll;
    if(caret.y<position) position=caret.y;
    else if(caret.y+caret.h>position+a->editor_area.h) position=caret.y+caret.h-a->editor_area.h;
    scroll_editor_to(a,position);
}
static void manual_editor_scroll(App *a,float delta) {
    if(!delta) return;
    float previous=a->scroll;
    scroll_editor_to(a,previous+delta);
    if(a->scroll!=previous) a->scroll_manual=true;
}
#include "app_position_view.inc"
static const char *writing_layout_label(const App *a,Action which) {
    static const char *const widths[]={"栏宽：窄","栏宽：标准","栏宽：宽"};
    static const char *const spacing[]={"行距：紧凑","行距：标准","行距：宽松"};
    return which==ACT_COLUMN_WIDTH?widths[a->column_width+1]:spacing[a->line_spacing+1];
}
static void writing_layout_change(App *a,Action which) {
    if(a->edit->composition_snapshot || a->edit->composition_length) return;
    bool zoom=which!=ACT_COLUMN_WIDTH && which!=ACT_LINE_SPACING;
    float current=TTF_GetFontSize(a->writing_font),size=CE_WRITING_FONT_DEFAULT;
    if(which==ACT_ZOOM_IN) size=SDL_min(current+WRITING_FONT_STEP,CE_WRITING_FONT_MAX);
    if(which==ACT_ZOOM_OUT) size=SDL_max(current-WRITING_FONT_STEP,CE_WRITING_FONT_MIN);
    if(zoom && size==current) return;

    SDL_FRect caret;
    rich_prepare(a,a->edit);
    bool reading=a->scroll_manual && remember_reflow_anchor(a);
    bool writing=!a->scroll_manual && EditBox_CaretRect(a->edit,a->edit->cursor,&caret);
    float caret_y=writing?caret.y-a->scroll:0;
    if(which==ACT_COLUMN_WIDTH) {
        a->column_width=a->column_width==1?-1:a->column_width+1;
        layout(a);
    } else {
        if(zoom && !appearance_font_size(a,size)) {
            message(a,"未能调整正文字号");
            return;
        }
        if(zoom) {
            ce_rich_layout_set_font_size(a->rich,0);
            TTF_SetTextFont(a->edit->text,a->writing_plain_font);
            a->edit->font=a->writing_plain_font;
        }
        if(which==ACT_LINE_SPACING) {
            a->line_spacing=a->line_spacing==1?-1:a->line_spacing+1;
            appearance_plain_spacing(a);
        }
        a->rich_dirty=true;
    }
    if(a->scroll_manual) {
        if(reading && position_restore_anchor(a,&a->reflow_anchor)) a->reflow_valid=true;
        else scroll_editor_to(a,a->scroll);
    } else {
        if(writing && !a->typewriter && EditBox_CaretRect(a->edit,a->edit->cursor,&caret))
            scroll_editor_to(a,caret.y-caret_y);
        reveal_cursor(a);
    }
    char status[64];
    if(zoom) SDL_snprintf(status,sizeof status,"正文字号 %d pt",(int)size);
    else SDL_strlcpy(status,writing_layout_label(a,which),sizeof status);
    message(a,status);
    appearance_save(a);
}
#include "app_positions.inc"
static void editor_handle_event(App *a,SDL_Event *event) {
    if(event->type==SDL_EVENT_KEY_DOWN && (event->key.key==SDLK_LEFT || event->key.key==SDLK_RIGHT) &&
       !(event->key.mod&(SDL_KMOD_SHIFT|SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_ALT|SDL_KMOD_MODE|SDL_KMOD_LEVEL5)) &&
       EditBox_CollapseSelection(a->edit,event->key.key==SDLK_RIGHT)) return;
    /* Typewriter headroom is part of the editor. A click above the first line
     * places the caret at the start, including when the editor lacks focus. */
    if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.y<a->edit->rect.y &&
       contains(a->editor_area,event->button.x,event->button.y)) {
        SDL_Event click=*event;
        click.button.x=a->edit->rect.x; click.button.y=a->edit->rect.y;
        EditBox_HandleEvent(a->edit,&click);
    } else EditBox_HandleEvent(a->edit,event);
}
static void touch_cancel(App *a) {
    ce_touch_cancel(&a->touch);
    a->touch_ui_active=false; a->touch_menu_visible=false; a->touch_menu_pressed=-1;
    a->library_dragging=false; a->resizing_sidebar=false; a->manager_pointer=false;
    a->picker_pressed=0; a->picker_history_pressed=0;
    a->tools_pointer=false; a->book.pressed=false;
    a->article_nav.outside=a->outline_outside=false; outline_cancel_pointer(a);
    a->preview.pointer=false; a->preview.pressed_control=0;
    if(a->edit) a->edit->highlighting=false;
    if(a->prompt) a->prompt->highlighting=false;
}
static int touch_hit(App *a,float x,float y) {
    if(!rich_prepare(a,a->edit)) return a->edit->cursor;
    return rich_hit(a,x-a->edit->rect.x,y-a->edit->rect.y);
}
static void touch_selection_move(App *a,float x,float y) {
    int end=touch_hit(a,x,y);
    if(end==a->touch_select_anchor && rich_prepare(a,a->edit)) end=rich_step(a,end,1);
    a->edit->highlight1=a->touch_select_anchor; a->edit->highlight2=end;
    a->edit->cursor=end; a->edit->cursor_trailing=false;
}
static void touch_apply(App *a,CeTouchResult r) {
    if(r.actions&CE_TOUCH_CANCEL) {
        a->touch_ui_active=false; a->touch_menu_visible=false; a->touch_menu_pressed=-1;
        a->library_dragging=false; a->resizing_sidebar=false; a->manager_pointer=false;
        a->picker_pressed=0; a->picker_history_pressed=0;
        a->tools_pointer=false;
        a->article_nav.outside=a->outline_outside=false; outline_cancel_pointer(a);
        a->preview.pointer=false; a->preview.pressed_control=0;
        a->edit->highlighting=false; a->prompt->highlighting=false;
        return;
    }
    if(r.actions&CE_TOUCH_RESTORE_PREVIEW) {
        a->edit->cursor=a->touch_prior_cursor; a->edit->cursor_trailing=a->touch_prior_trailing;
        a->edit->highlight1=a->touch_prior_start; a->edit->highlight2=a->touch_prior_end;
        scroll_editor_to(a,a->touch_prior_scroll); a->scroll_manual=a->touch_prior_manual_scroll;
    }
    if(r.actions&CE_TOUCH_SCROLL) { a->touch_menu_visible=false; manual_editor_scroll(a,r.scroll_dy); }
    if(r.actions&CE_TOUCH_TAP) {
        if(a->article_nav.keyboard) article_list_leave(a);
        if(a->preview.keyboard) preview_release_keyboard(a);
        if(!EditBox_CancelComposition(a->edit)) return;
        a->before_ime_valid=false;
        SDL_ClearComposition(a->window); a->rich_dirty=true;
        SDL_Event click; SDL_zero(click); click.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
        click.button.windowID=SDL_GetWindowID(a->window); click.button.button=SDL_BUTTON_LEFT;
        click.button.clicks=1; click.button.down=true;
        click.button.x=r.x; click.button.y=r.y;
        editor_handle_event(a,&click);
        click.type=SDL_EVENT_MOUSE_BUTTON_UP; click.button.down=false; editor_handle_event(a,&click);
        /* Publish the C-confirmed target before the same trusted pointerup
         * returns; a later frame is too late for mobile keyboard activation. */
        layout(a); platform_web_input_request_focus(); a->touch_menu_visible=true;
    }
    if(r.actions&CE_TOUCH_SELECT_BEGIN) {
        if(a->article_nav.keyboard) article_list_leave(a);
        if(a->preview.keyboard) preview_release_keyboard(a);
        if(!EditBox_CancelComposition(a->edit)) { touch_cancel(a); return; }
        a->before_ime_valid=false;
        SDL_ClearComposition(a->window); a->rich_dirty=true;
        a->touch_prior_scroll=a->scroll; a->touch_prior_cursor=a->edit->cursor;
        a->touch_prior_trailing=a->edit->cursor_trailing; a->touch_prior_manual_scroll=a->scroll_manual;
        a->touch_prior_start=a->edit->highlight1; a->touch_prior_end=a->edit->highlight2;
        int start=touch_hit(a,r.anchor_x,r.anchor_y);
        if(rich_prepare(a,a->edit) && (size_t)start>=ce_document_length(a->doc)) start=rich_step(a,start,-1);
        a->touch_select_anchor=start;
        touch_selection_move(a,r.x,r.y);
    }
    if(r.actions&(CE_TOUCH_SELECT_UPDATE|CE_TOUCH_SELECT_END)) touch_selection_move(a,r.x,r.y);
    if(r.actions&CE_TOUCH_SELECT_END) a->touch_menu_visible=true;
}
/* Touch owns one route until release. Real mouse/pen events retain their
 * existing path. Only converted logical coordinates enter this function. */
static bool touch_route(App *a,SDL_Event *event) {
    if(event->type!=SDL_EVENT_FINGER_DOWN && event->type!=SDL_EVENT_FINGER_MOTION &&
       event->type!=SDL_EVENT_FINGER_UP && event->type!=SDL_EVENT_FINGER_CANCELED) return false;
    SDL_TouchFingerEvent finger=event->tfinger;
    if(finger.touchID==SDL_MOUSE_TOUCHID || finger.touchID==SDL_PEN_TOUCHID ||
       finger.windowID!=SDL_GetWindowID(a->window)) return true;
    if(a->touch.contact_count && a->touch_revision!=a->citation_revision) touch_cancel(a);
    bool down=event->type==SDL_EVENT_FINGER_DOWN,up=event->type==SDL_EVENT_FINGER_UP;
    bool eligible=a->active && !a->tools && !a->book.open && !(a->article_nav.keyboard && (a->width<700 || a->focus)) && !(outline_is_visible(a) && outline_overlays(a)) &&
        !a->focus_options_open && !a->library_open && !a->manager_open && !a->search_open && a->prompt_mode==PROMPT_NONE &&
        contains(a->editor_area,finger.x,finger.y) &&
        !(preview_visible(a) && contains(a->preview.area,finger.x,finger.y)) &&
        !contains(a->dashboard.area,finger.x,finger.y) &&
        !contains(a->split_ref.area,finger.x,finger.y) &&
        !(a->sidebar && !a->focus && contains(a->sidebar_area,finger.x,finger.y));
    int menu=-1;
    if(a->touch_menu_visible && !a->library_open && a->prompt_mode==PROMPT_NONE)
        for(size_t i=0;i<SDL_arraysize(a->touch_menu_buttons);i++)
            if(contains(a->touch_menu_buttons[i],finger.x,finger.y)) { menu=(int)i; eligible=false; break; }
    if(down && !a->touch.contact_count) {
        a->touch_revision=a->citation_revision;
        if(eligible) {
            if(a->outline_keyboard) outline_leave_keyboard(a);
            a->typing_mask=0;
        }
    }
    CeTouchEvent input={down?CE_TOUCH_DOWN:up?CE_TOUCH_UP:
        event->type==SDL_EVENT_FINGER_CANCELED?CE_TOUCH_CANCELED:CE_TOUCH_MOVE,
        finger.touchID,finger.fingerID,finger.timestamp?finger.timestamp/1000000:SDL_GetTicks(),
        finger.x,finger.y,eligible};
    CeTouchResult result=ce_touch_event_at(&a->touch,&input,SDL_GetTicks()); touch_apply(a,result);
    if(result.handled) {
        if(a->book.open) a->book.pressed=false;
        return true;
    }
    if(down) {
        a->touch_ui_active=true; a->touch_ui_device=finger.touchID; a->touch_ui_finger=finger.fingerID;
        a->touch_articles=menu<0 && !a->tools && !a->book.open && article_list_visible(a) && !a->library_open && !a->manager_open &&
            !a->search_open && a->prompt_mode==PROMPT_NONE && contains(a->sidebar_area,finger.x,finger.y) &&
            finger.y>=a->sidebar_area.y+SIDEBAR_LIST_TOP;
        size_t row=a->touch_articles?article_at(a,finger.x,finger.y):SIZE_MAX;
        SDL_strlcpy(a->touch_article_name,row!=SIZE_MAX?a->files.names[a->visible_files[row].file]:"",
                    sizeof a->touch_article_name);
        a->touch_articles_moved=false; a->touch_articles_scroll=a->sidebar_scroll;
        a->touch_menu_pressed=menu;
        if(menu<0) a->touch_menu_visible=false;
    }
    if(!a->touch_ui_active || a->touch_ui_device!=finger.touchID || a->touch_ui_finger!=finger.fingerID) return true;
    if(a->touch_articles) {
        if(SDL_fabsf(finger.x-a->touch.down_x)>=CE_TOUCH_SLOP || SDL_fabsf(finger.y-a->touch.down_y)>=CE_TOUCH_SLOP)
            a->touch_articles_moved=true;
        bool list_visible=article_list_visible(a) && !a->library_open &&
            !a->manager_open && !a->search_open && a->prompt_mode==PROMPT_NONE;
        if(a->touch_articles_moved && list_visible)
            a->sidebar_scroll=SDL_clamp(a->touch_articles_scroll+a->touch.down_y-finger.y,0,sidebar_scroll_max(a));
        if(up) {
            a->touch_ui_active=false; a->touch_articles=false;
            size_t row=article_at(a,finger.x,finger.y);
            if(list_visible && !a->touch_articles_moved && row!=SIZE_MAX &&
               row==article_at(a,a->touch.down_x,a->touch.down_y) &&
               !strcmp(a->touch_article_name,a->files.names[a->visible_files[row].file]))
                article_list_open(a,row);
        }
        return true;
    }
    if(a->touch_menu_pressed!=-1) {
        int pressed=a->touch_menu_pressed;
        if(!up && (SDL_fabsf(finger.x-a->touch.down_x)>=CE_TOUCH_SLOP ||
                   SDL_fabsf(finger.y-a->touch.down_y)>=CE_TOUCH_SLOP)) a->touch_menu_pressed=-2;
        if(up) {
            a->touch_ui_active=false; a->touch_menu_pressed=-1;
            if(pressed>=0 && menu==pressed) editor_clipboard_action(a,(CeEditorClipboardAction)pressed);
        }
        return true;
    }
    if(up) {
        a->touch_ui_active=false;
        if(a->prompt_mode!=PROMPT_NONE && a->prompt->has_focus) {
            layout(a); platform_web_input_request_focus();
        }
    }
    SDL_zero(*event);
    event->common.timestamp=finger.timestamp;
    if(down || up) {
        event->type=down?SDL_EVENT_MOUSE_BUTTON_DOWN:SDL_EVENT_MOUSE_BUTTON_UP;
        event->button.windowID=finger.windowID; event->button.which=SDL_TOUCH_MOUSEID; event->button.button=SDL_BUTTON_LEFT;
        event->button.down=down; event->button.x=finger.x; event->button.y=finger.y;
    } else {
        event->type=SDL_EVENT_MOUSE_MOTION; event->motion.windowID=finger.windowID; event->motion.which=SDL_TOUCH_MOUSEID;
        event->motion.state=SDL_BUTTON_LMASK; event->motion.x=finger.x; event->motion.y=finger.y;
    }
    return false;
}
static void touch_tick(App *a) {
    uint64_t now=SDL_GetTicks(),elapsed=a->touch_last_tick?now-a->touch_last_tick:0;
    a->touch_last_tick=now;
    if((a->touch.contact_count || a->touch_menu_visible) &&
        (a->touch_revision!=a->citation_revision ||
         ((a->touch_menu_visible || a->touch.phase==CE_TOUCH_PENDING ||
           a->touch.phase==CE_TOUCH_SCROLLING || a->touch.phase==CE_TOUCH_SELECTING) &&
          (a->prompt_mode!=PROMPT_NONE || a->library_open || a->manager_open || a->search_open)))) touch_cancel(a);
    /* Releasing another input owner or dismissing a system IME candidate
     * cannot be undone. Wait for a captured MOVE/UP to establish that hold. */
    bool defer_preview=a->touch.phase==CE_TOUCH_PENDING && (a->edit->composition_snapshot ||
        a->edit->composition_length || a->article_nav.keyboard || a->preview.keyboard);
    if(!defer_preview) touch_apply(a,ce_touch_tick(&a->touch,now));
    if(a->touch.phase==CE_TOUCH_SELECTING) {
        float y=a->touch.last_y,delta=0;
        if(y<a->editor_area.y+24) delta=-1;
        else if(y>a->editor_area.y+a->editor_area.h-24) delta=1;
        if(delta) { manual_editor_scroll(a,delta*(float)SDL_min(elapsed,50)*.35f); touch_selection_move(a,a->touch.last_x,y); }
    }
}
#include "app_outline.inc"
#include "app_heading_picker.inc"
#include "app_article_list.inc"
static void draw_sidebar(App *a,SDL_Color surface,SDL_Color text) {
    SDL_FRect area=a->sidebar_area;
    SDL_Color muted=secondary_ink(a);
    SDL_Color line=a->dark?(SDL_Color){53,61,62,255}:(SDL_Color){216,221,215,255};
    SDL_Color selected=a->dark?(SDL_Color){47,65,60,255}:(SDL_Color){220,232,222,255};
    SDL_Color accent=a->dark?(SDL_Color){157,205,180,255}:(SDL_Color){66,113,87,255};
    fill(a,area,surface);
    fill(a,(SDL_FRect){area.w-1,area.y,1,area.h},line);
    const char *heading="文章大纲";
    bool showing_outline=outline_is_visible(a);
    if(!showing_outline) {
        const CeSmartFilter *f=&a->sidebar_filter;
        unsigned material=a->material_filter?(unsigned)a->material_filter:f->material_mode;
        if(*f->name) heading=f->name;
        else if(*a->folder_filter || *f->folder) heading=*a->folder_filter?a->folder_filter:f->folder;
        else if(*a->tag_filter || a->status_filter || f->status || *f->include_tags ||
                *f->exclude_tags || *f->keyword) heading="筛选文章";
        else heading=material==1?"正文稿":material==2?"素材稿":"文章库";
        label(a,"导入",a->note_import_button.x+11,area.y+9,accent);
    }
    SDL_FRect section=outline_section_button(a),find=outline_find_button(a);
    float header_end=showing_outline?find.x:a->note_import_button.x;
    bool compact=showing_outline && area.w<192;
    float heading_x=compact?2:16;
    SDL_FRect heading_box={heading_x,area.y+9,header_end-heading_x-(showing_outline?0:21),28};
    if(compact) clipped_font_label(a,a->caption_font,"大纲",heading_box,text);
    else if(showing_outline) clipped_label(a,heading,heading_box,text);
    else article_list_label(a,a->ui_font,heading,heading_box,text,false);
    if(showing_outline) {
        float find_inset=SDL_max(0,(find.w-ui_label_width(a,a->ui_font,"查找"))*.5f);
        clipped_label(a,"查找",(SDL_FRect){find.x+find_inset,find.y+9,find.w-find_inset,28},accent);
        float inset=SDL_max(0,(section.w-ui_label_width(a,a->ui_font,"选本节"))*.5f);
        SDL_Color color=outline_section_row(a)!=SIZE_MAX?accent:muted;
        clipped_label(a,"选本节",(SDL_FRect){section.x+inset,section.y+9,section.w-inset,28},color);
    } else {
        /* The disclosure opens the workspace manager and its folder filters. */
        float x=header_end-15,y=area.y+20;
        SDL_SetRenderDrawColor(a->renderer,muted.r,muted.g,muted.b,255);
        SDL_RenderLine(a->renderer,x-4,y-2,x,y+2);
        SDL_RenderLine(a->renderer,x,y+2,x+4,y-2);
    }
    fill(a,(SDL_FRect){12,area.y+40,area.w-24,1},line);
    SDL_Rect clip={0,(int)(area.y+SIDEBAR_LIST_TOP),(int)area.w-1,(int)area.h-SIDEBAR_LIST_TOP};
    if(clip.h<=0) return;
    SDL_SetRenderClipRect(a->renderer,&clip);
    if(showing_outline) outline_draw(a,clip,text);
    else article_list_draw(a,clip,text,muted,selected,accent);
    SDL_SetRenderClipRect(a->renderer,NULL);
}
static CeWritingStats article_statistics(App *a) {
    if(!a->article_stats_valid || a->article_stats_revision!=a->citation_revision) {
        a->article_stats=ce_writing_stats(ce_document_text(a->doc),ce_document_length(a->doc));
        a->article_stats_revision=a->citation_revision; a->article_stats_valid=true;
    }
    return a->article_stats;
}
static size_t goal_progress(App *a) {
    CeWritingStats stats=article_statistics(a);
    return a->article_info.goal_words?stats.words:stats.characters;
}
static CeGoalProgress writing_summary(App *a,char *out,size_t capacity) {
    size_t start=0,end=ce_document_length(a->doc),selected_start,selected_end;
    get_selection(a,&selected_start,&selected_end);
    selected_start=SDL_min(selected_start,end); selected_end=SDL_min(selected_end,end);
    bool selected=!a->edit->composition_length && !a->edit->composition_snapshot && selected_end>selected_start;
    if(selected) { start=selected_start; end=selected_end; }
    if(!a->stats_valid || a->stats_revision!=a->citation_revision || a->stats_start!=start || a->stats_end!=end) {
        a->writing_stats=selected?ce_writing_stats(ce_document_text(a->doc)+start,end-start):article_statistics(a);
        a->stats_revision=a->citation_revision; a->stats_start=start; a->stats_end=end; a->stats_valid=true;
    }
    char statistics[256];
    SDL_snprintf(statistics,sizeof statistics,"%s%zu 字符 · %zu 词 · %zu 段 · 约 %zu 分钟阅读%s",
        selected?"选中 · ":"",a->writing_stats.characters,a->writing_stats.words,
        a->writing_stats.paragraphs,a->writing_stats.reading_minutes,a->typewriter?" · 打字机":"");
    const CeArticleInfo *info=&a->article_info;
    const char *material=info->material ? "素材 · " : "";
    CeGoalProgress goal={.days_remaining=-1};
    if(info->goal) {
        CeWritingStats full=document_stats(a);
        goal=ce_writing_goal_progress(&full,info->goal,(CeGoalUnit)info->goal_unit,(CeGoalMode)info->goal_mode,
                                      info->goal_deadline,(int64_t)time(NULL));
        const char *mode=info->goal_mode==CE_GOAL_MODE_ABOUT ? "约" : info->goal_mode==CE_GOAL_MODE_AT_MOST ? "最多" : "至少";
        const char *state=goal.state==CE_GOAL_STATE_MET ? "已达标" : goal.state==CE_GOAL_STATE_OVER_LIMIT ? "已超出" : "进行中";
        SDL_snprintf(out,capacity,"%s目标 %zu/%zu %s（%s，%s） · %s",material,goal.current,goal.target,
                     goal_unit_label(info->goal_unit),mode,state,statistics);
    } else SDL_snprintf(out,capacity,"%s%s",material,statistics);
    return goal;
}
static void focus_footer(App *a,float h) {
    SDL_Color muted=secondary_ink(a);
    if(focus_has_notice(a)) {
        SDL_Color color=a->persistence_error?(a->dark?(SDL_Color){237,168,152,255}:(SDL_Color){144,56,45,255}):muted;
        if(a->status_width<=a->width-32 || !a->focus_feedback) {
            small_label(a,a->status,(SDL_FRect){16,a->height-h+5,a->width-32.0f,h},color);
        } else {
            TTF_SetTextColor(a->focus_feedback,color.r,color.g,color.b,255);
            SDL_Rect clip={16,(int)(a->height-h),SDL_max(1,a->width-32),(int)h};
            SDL_SetRenderClipRect(a->renderer,&clip);
            ce_draw_text(a->renderer,a->focus_feedback,16,a->height-h+5);
            SDL_SetRenderClipRect(a->renderer,NULL);
        }
    } else if(a->active && a->article_info.goal) {
        char goal[96];
        SDL_snprintf(goal,sizeof goal,"目标 %zu / %zu %s",goal_progress(a),a->article_info.goal,
            a->article_info.goal_words?"词":"字符");
        small_label(a,goal,(SDL_FRect){a->editor_area.x,a->height-h+5,a->editor_area.w,24},muted);
    }
}
static void draw_footer(App *a) {
    bool reader=preview_short_reader(a);
    float h=reader?PREVIEW_SHORT_FOOTER_HEIGHT:workspace_footer_height(a),y=a->height-h;
    if(a->focus && !a->library_open && !a->touch_menu_visible) { focus_footer(a,h); return; }
    SDL_Color rule=a->dark?(SDL_Color){58,66,69,255}:(SDL_Color){219,225,219,255};
    fill(a,(SDL_FRect){0,y,(float)a->width,h},paper(a));
    fill(a,(SDL_FRect){0,y,(float)a->width,1},rule);
    float status_y=y+(h-19)/2,status_width=a->width-32;
    SDL_Color muted=secondary_ink(a);
    if(a->active && !reader && !a->touch_menu_visible && !a->library_open) {
        char summary[256];
        writing_summary(a,summary,sizeof summary);
        if(a->article_info.goal) {
            float progress=SDL_min(1.0f,(float)goal_progress(a)/a->article_info.goal);
            fill(a,(SDL_FRect){0,y,progress*a->width,2},(SDL_Color){72,146,116,255});
        }
        if(h>32) {
            small_label(a,summary,(SDL_FRect){16,y+4,status_width,21},muted);
            status_y=y+25;
        } else {
            bool temporary;
            TTF_Text *stats=ui_text(a,a->caption_font,summary,&temporary);
            int w=0;
            if(stats && TTF_GetTextSize(stats,&w,NULL)) {
                float right=a->width-16.0f;
                float x=SDL_max(right-w,a->width*.5f);
                small_label(a,summary,(SDL_FRect){x,status_y,right-x,22},muted);
                status_width=x-32;
            }
            if(temporary) TTF_DestroyText(stats);
        }
    }
    small_label(a,a->status,(SDL_FRect){16,status_y,status_width,22},a->persistence_error?ink(a):muted);
}

static SDL_FRect empty_action(const App *a,bool import) {
    float width=SDL_min(100.0f,(a->editor_area.w-12)/2);
    float middle=a->editor_area.x+a->editor_area.w*.5f;
    return (SDL_FRect){import?middle+6:middle-6-width,
        a->editor_area.y+(a->editor_area.h-44)*.42f,width,44};
}

static void prompt_button(App *a,SDL_FRect box,const char *name,SDL_Color bg,SDL_Color fg) {
    fill(a,box,bg);
    bool temporary;
    TTF_Text *text=ui_text(a,a->ui_font,name,&temporary);
    int w,h;
    if(text && TTF_GetTextSize(text,&w,&h))
        clipped_label(a,name,(SDL_FRect){box.x+SDL_max(0,(box.w-w)/2),box.y+SDL_max(0,(box.h-h)/2),
                                          box.w,box.h},fg);
    if(temporary) TTF_DestroyText(text);
}
#include "app_book_picker.inc"
static void prompt_draw(App *a) {
    if(a->prompt_mode==PROMPT_NONE) return;
    SDL_FRect sheet=a->prompt_area;
    SDL_Color fg=ink(a),bg=paper(a);
    SDL_Color muted=secondary_ink(a);
    SDL_Color edge=a->dark?(SDL_Color){68,80,79,255}:(SDL_Color){205,215,209,255};
    SDL_Color field=a->dark?(SDL_Color){37,44,50,255}:(SDL_Color){248,250,247,255};
    SDL_Color primary=a->dark?(SDL_Color){147,192,169,255}:(SDL_Color){51,107,81,255};
    bool deletion=a->prompt_mode==PROMPT_DELETE;
    if(deletion) primary=a->dark?(SDL_Color){226,162,154,255}:(SDL_Color){152,64,55,255};
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_BLEND);
    fill(a,(SDL_FRect){0,0,(float)a->width,(float)a->height},(SDL_Color){15,22,21,90});
    fill(a,(SDL_FRect){sheet.x-1,sheet.y+3,sheet.w+2,sheet.h+1},(SDL_Color){12,20,17,26});
    SDL_SetRenderDrawBlendMode(a->renderer,SDL_BLENDMODE_NONE);
    fill(a,sheet,edge);
    fill(a,(SDL_FRect){sheet.x+1,sheet.y+1,sheet.w-2,sheet.h-2},bg);
    PromptCopy copy=prompt_copy(a);
    float top=sheet.y+SDL_min(16,SDL_max(1,a->height-16)*.06f);
    SDL_FRect detail=a->prompt_detail_area;
    clipped_font_label(a,a->font,copy.title,(SDL_FRect){detail.x,top,detail.w,32},fg);
    if(detail.h>0 && a->prompt_detail) {
        if(*a->prompt_error) muted=a->dark?(SDL_Color){238,170,156,255}:(SDL_Color){150,57,46,255};
        TTF_SetTextColor(a->prompt_detail,muted.r,muted.g,muted.b,255);
        SDL_Rect clip={(int)detail.x,(int)detail.y,(int)detail.w,(int)SDL_ceilf(detail.h)};
        SDL_SetRenderClipRect(a->renderer,&clip);
        ce_draw_text(a->renderer,a->prompt_detail,detail.x,detail.y-a->prompt_detail_scroll);
        if(a->prompt_detail_height>detail.h) {
            float scale=detail.h/a->prompt_detail_height;
            fill(a,(SDL_FRect){detail.x+detail.w-3,detail.y+a->prompt_detail_scroll*scale,2,detail.h*scale},muted);
        }
        SDL_SetRenderClipRect(a->renderer,NULL);
    }
    prompt_button(a,a->prompt_cancel,"取消",field,fg);
    if(goal_prompt(a->prompt_mode)) {
        SDL_Color selected_text=a->dark?(SDL_Color){29,38,34,255}:(SDL_Color){255,255,253,255};
        for(int i=0;i<2;i++) {
            bool selected=(i!=0)==a->prompt_goal_words;
            prompt_button(a,a->goal_unit_buttons[i],i?"词数":"字符",selected?primary:field,selected?selected_text:fg);
        }
    }
    prompt_button(a,a->prompt_accept,copy.confirm,primary,a->dark?(SDL_Color){29,38,34,255}:(SDL_Color){255,255,253,255});
    /* EditBox draws IME candidates beyond the field, above sheet controls. */
    if(!deletion) {
        SDL_FRect r=a->prompt_input_area;
        fill(a,(SDL_FRect){r.x-8,r.y-5,r.w+16,r.h+10},edge);
        fill(a,(SDL_FRect){r.x-7,r.y-4,r.w+14,r.h+8},field);
        if(a->prompt->has_focus) fill(a,(SDL_FRect){r.x-8,r.y+r.h+4,r.w+16,1},primary);
        TTF_SetTextColor(a->prompt->text,fg.r,fg.g,fg.b,255);
        SDL_Rect clip={(int)r.x,(int)r.y,(int)r.w,(int)r.h};
        SDL_SetRenderClipRect(a->renderer,&clip);
        EditBox_Draw(a->prompt);
        SDL_SetRenderClipRect(a->renderer,NULL);
    }
}
static bool prompt_scroll_event(App *a,const SDL_Event *e) {
    if(a->prompt_detail_drag) {
        if(e->type==SDL_EVENT_MOUSE_MOTION) {
            a->prompt_detail_scroll+=a->prompt_drag_y-e->motion.y;
            a->prompt_drag_y=e->motion.y;
            return true;
        }
        if(e->type==SDL_EVENT_MOUSE_BUTTON_UP || e->type==SDL_EVENT_WINDOW_FOCUS_LOST)
            a->prompt_detail_drag=false;
    }
    SDL_FRect r=a->prompt_detail_area;
    if(a->prompt_detail_height<=r.h) return false;
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button==SDL_BUTTON_LEFT &&
       contains(r,e->button.x,e->button.y)) {
        a->prompt_detail_drag=true;
        a->prompt_drag_y=e->button.y;
        return true;
    }
    if(e->type==SDL_EVENT_MOUSE_WHEEL && contains(r,e->wheel.mouse_x,e->wheel.mouse_y)) {
        a->prompt_detail_scroll-=e->wheel.y*24;
        return true;
    }
    return false;
}

enum { FOCUS_TYPEWRITER,FOCUS_PARAGRAPH,FOCUS_OUTLINE,
    FOCUS_LINE_UPPER,FOCUS_LINE_MIDDLE,FOCUS_LINE_LOWER,FOCUS_LINE_MARKER,FOCUS_COLUMN_WIDTH,FOCUS_LINE_SPACING,FOCUS_SENTENCE,FOCUS_OPTION_COUNT };
static void focus_options_set_open(App *a,bool open);
static int focus_option_rows(const App *a) {
    float available=a->height-a->focus_options_button.y-a->focus_options_button.h-5;
    return available<44*FOCUS_OPTION_COUNT && a->width>=320?(FOCUS_OPTION_COUNT+1)/2:FOCUS_OPTION_COUNT;
}
static SDL_FRect focus_option_box(const App *a,int row) {
    SDL_FRect button=a->focus_options_button;
    float y=button.y+button.h+1;
    float available=a->height-y-4;
    int rows=focus_option_rows(a);
    int columns=(FOCUS_OPTION_COUNT+rows-1)/rows;
    float h=SDL_clamp(available/rows,1,44);
    float w=SDL_min(236.0f,(a->width-button.x-6)/columns);
    return (SDL_FRect){button.x+(row/rows)*w,y+(row%rows)*h,w,h};
}

static void focus_option_toggle(App *a,int row) {
    if(row==FOCUS_TYPEWRITER) action(a,ACT_TYPEWRITER);
    else if(row==FOCUS_SENTENCE) action(a,ACT_SENTENCE_FOCUS);
    else if(row==FOCUS_LINE_MARKER) action(a,ACT_LINE_MARKER);
    else if(row==FOCUS_COLUMN_WIDTH) action(a,ACT_COLUMN_WIDTH);
    else if(row==FOCUS_LINE_SPACING) action(a,ACT_LINE_SPACING);
    else if(row==FOCUS_PARAGRAPH) {
        CeWritingPrefs next=a->prefs;
        next.focus_scope=a->paragraph_focus?CE_FOCUS_SCOPE_OFF:CE_FOCUS_SCOPE_PARAGRAPH;
        if(writing_change_prefs(a,next,true)) {
            a->paragraph_focus=next.focus_scope!=CE_FOCUS_SCOPE_OFF;
            if(a->paragraph_focus) a->sentence_focus=false;
            appearance_save(a);
        }
    }
    else if(row==FOCUS_OUTLINE) { focus_options_set_open(a,false); action(a,ACT_OUTLINE); }
    else if(row>=FOCUS_LINE_UPPER && row<=FOCUS_LINE_LOWER)
        action(a,(Action)(ACT_LINE_UPPER+(row-FOCUS_LINE_UPPER)));
}

static void focus_options_draw(App *a) {
    if(!a->focus_options_open) return;
    const char *names[]={"打字机滚动","段落聚焦","文章大纲","打字行靠上","打字行居中","打字行靠下","当前行标记",
                         writing_layout_label(a,ACT_COLUMN_WIDTH),writing_layout_label(a,ACT_LINE_SPACING),"句子聚焦"};
    const char *shortcuts[]={"F8","Shift+F8"};
    SDL_Color rule=a->dark?(SDL_Color){70,82,79,255}:(SDL_Color){202,213,205,255};
    SDL_Color active=a->dark?(SDL_Color){49,66,60,255}:(SDL_Color){232,239,231,255};
    int rows=focus_option_rows(a);
    for(int i=0;i<FOCUS_OPTION_COUNT;i+=rows) {
        SDL_FRect box=focus_option_box(a,i);
        fill(a,(SDL_FRect){box.x-1,box.y-1,box.w+2,box.h*SDL_min(rows,FOCUS_OPTION_COUNT-i)+2},rule);
    }
    for(int i=0;i<FOCUS_OPTION_COUNT;i++) {
        SDL_FRect box=focus_option_box(a,i);
        fill(a,box,a->focus_options_row==i?active:paper(a));
        float mid=SDL_floorf(box.y+box.h*.5f);
        bool active_band=i>=FOCUS_LINE_UPPER && i<=FOCUS_LINE_LOWER && a->typewriter && i-FOCUS_LINE_MIDDLE==a->typewriter_band;
        if(active_band || (i==FOCUS_SENTENCE && a->sentence_focus) || (i==FOCUS_LINE_MARKER && a->line_marker) || (i==FOCUS_TYPEWRITER && a->typewriter) || (i==FOCUS_PARAGRAPH && a->paragraph_focus)) {
            SDL_Color c=ink(a); SDL_SetRenderDrawColor(a->renderer,c.r,c.g,c.b,255);
            SDL_RenderLine(a->renderer,box.x+8,mid,box.x+12,mid+4);
            SDL_RenderLine(a->renderer,box.x+12,mid+4,box.x+20,mid-5);
        }
        clipped_label(a,names[i],(SDL_FRect){box.x+28,mid-13,box.w-32,26},ink(a));
        if(i==FOCUS_OUTLINE) {
            SDL_Color c=secondary_ink(a); SDL_SetRenderDrawColor(a->renderer,c.r,c.g,c.b,255);
            float x=box.x+box.w-17;
            SDL_RenderLine(a->renderer,x-2,mid-4,x+2,mid);
            SDL_RenderLine(a->renderer,x+2,mid,x-2,mid+4);
        } else if(i<(int)SDL_arraysize(shortcuts) && box.w>=198)
            small_label(a,shortcuts[i],(SDL_FRect){box.x+box.w-66,mid-10,62,22},secondary_ink(a));
    }
}

static void focus_options_set_open(App *a,bool open) {
    if(open && a->article_nav.keyboard) article_list_leave(a);
    if(open) {
        a->focus_options_restore_input=a->edit->has_focus;
        EditBox_SetFocus(a->edit,false);
        if(a->edit->has_focus) return;
        a->touch_menu_visible=false;
        a->focus_options_row=0;
    } else if(a->focus_options_restore_input) EditBox_SetFocus(a->edit,true);
    a->focus_options_open=open;
    layout(a);
}

static bool focus_options_event(App *a,const SDL_Event *e) {
    if(!a->focus) return false;
    if(e->type==SDL_EVENT_MOUSE_BUTTON_DOWN && e->button.button==SDL_BUTTON_LEFT) {
        float x=e->button.x,y=e->button.y;
        if(contains(a->focus_options_button,x,y)) {
            focus_options_set_open(a,!a->focus_options_open);
            return true;
        }
        if(!a->focus_options_open) return false;
        for(int i=0;i<FOCUS_OPTION_COUNT;i++) if(contains(focus_option_box(a,i),x,y)) {
            a->focus_options_row=i;
            focus_option_toggle(a,i);
            return true;
        }
        focus_options_set_open(a,false);
        return !contains(a->focus_button,x,y);
    }
    if(!a->focus_options_open) return false;
    if(e->type==SDL_EVENT_KEY_DOWN) {
        if(e->key.key==SDLK_F && (e->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI)) && (e->key.mod&SDL_KMOD_SHIFT)) {
            focus_options_set_open(a,false);
            action(a,ACT_FOCUS);
            return true;
        }
        switch(e->key.key) {
        case SDLK_ESCAPE: focus_options_set_open(a,false); break;
        case SDLK_UP: case SDLK_DOWN: case SDLK_TAB: {
            bool previous=e->key.key==SDLK_UP || (e->key.key==SDLK_TAB && (e->key.mod&SDL_KMOD_SHIFT));
            a->focus_options_row=(a->focus_options_row+(previous?FOCUS_OPTION_COUNT-1:1))%FOCUS_OPTION_COUNT;
            break;
        }
        case SDLK_O:
            if(!e->key.repeat && (e->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI)) && (e->key.mod&SDL_KMOD_SHIFT) &&
               !(e->key.mod&SDL_KMOD_ALT)) focus_option_toggle(a,FOCUS_OUTLINE);
            break;
        case SDLK_SPACE: case SDLK_RETURN: case SDLK_KP_ENTER:
            if(!e->key.repeat) focus_option_toggle(a,a->focus_options_row);
            break;
        case SDLK_F8:
            if(!e->key.repeat && !(e->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_ALT)))
                focus_option_toggle(a,!!(e->key.mod&SDL_KMOD_SHIFT));
            break;
        }
        return true;
    }
    if(e->type==SDL_EVENT_MOUSE_MOTION) {
        for(int i=0;i<FOCUS_OPTION_COUNT;i++) if(contains(focus_option_box(a,i),e->motion.x,e->motion.y)) a->focus_options_row=i;
        return true;
    }
    return e->type==SDL_EVENT_TEXT_INPUT || e->type==SDL_EVENT_TEXT_EDITING ||
        e->type==SDL_EVENT_MOUSE_BUTTON_UP || e->type==SDL_EVENT_MOUSE_WHEEL;
}

/* Use the same shaped caret and soft-wrap affinity as EditBox_Draw. During
 * composition these coordinates belong to the transient input surface. */
static bool writing_line_marker(App *a,SDL_FRect *rect) {
    EditBox *edit=a->edit;
    if(!a->line_marker || !a->active || !edit->has_focus) return false;
    size_t start,end; get_selection(a,&start,&end);
    if(start!=end) return false;
    int cursor=edit->cursor;
    if(edit->composition_length) cursor=edit->composition_start+edit->composition_cursor;
    else {
        CeBlockInfo block;
        if(cursor<0 || !ce_document_block_at(a->doc,(size_t)cursor,&block)) return false;
        if(block.kind==CE_BLOCK_IMAGE || block.kind==CE_BLOCK_CITATION || block.kind==CE_BLOCK_ENDNOTES ||
           block.kind==CE_BLOCK_RULE || block.kind==CE_BLOCK_UNKNOWN) return false;
    }
    SDL_FRect caret;
    if(!EditBox_CaretRect(edit,cursor,&caret)) return false;
    SDL_FRect line={a->editor_area.x,edit->rect.y+caret.y,a->editor_area.w,caret.h};
    return SDL_GetRectIntersectionFloat(&line,&a->editor_area,rect) && rect->h>0;
}
static void draw(App *a) {
    layout(a);
    SDL_Color text = ink(a), bg = paper(a);
    SDL_Color surface = chrome(a);
    SDL_SetRenderDrawColor(a->renderer,bg.r,bg.g,bg.b,255); SDL_RenderClear(a->renderer);
    if(!preview_short_reader(a)) toolbar_draw(a);
    if(!preview_visible(a) || a->preview.area.w<a->width) {
        SDL_Rect clip={(int)a->editor_area.x,(int)a->editor_area.y,(int)a->editor_area.w,(int)a->editor_area.h};
        SDL_SetRenderClipRect(a->renderer,&clip);
        if (a->active) {
            TTF_SetTextColor(a->edit->text,text.r,text.g,text.b,255);
            SDL_FRect line;
            if(writing_line_marker(a,&line))
                fill(a,line,a->dark?(SDL_Color){39,46,51,255}:(SDL_Color){241,245,241,255});
            EditBox_Draw(a->edit);
        } else {
            SDL_FRect create=empty_action(a,false),import=empty_action(a,true);
            fill(a,create,a->dark?(SDL_Color){55,79,69,255}:(SDL_Color){222,235,226,255});
            fill(a,import,surface);
            clipped_label(a,"新建文章",(SDL_FRect){create.x+SDL_max(2,(create.w-64)/2),create.y+9,create.w-4,28},text);
            clipped_label(a,"导入文章",(SDL_FRect){import.x+SDL_max(2,(import.w-64)/2),import.y+9,import.w-4,28},text);
        }
        SDL_SetRenderClipRect(a->renderer,NULL);
    }
    if(a->split_ref.area.w) split_ref_draw(a);
    if(a->dashboard.area.w) dashboard_draw(a);
    if(preview_visible(a)) preview_draw(a);
    if(a->sidebar_area.w>0) draw_sidebar(a,surface,text);
    if(a->library_open) library_draw(a);
    if(a->touch_menu_visible && a->active && !a->library_open && !a->manager_open && !a->search_open && a->prompt_mode==PROMPT_NONE) {
        const char *names[]={"复制","剪切","粘贴","全选"};
        for(size_t i=0;i<SDL_arraysize(names);i++) {
            fill(a,a->touch_menu_buttons[i],surface);
            label(a,names[i],a->touch_menu_buttons[i].x+8,a->touch_menu_buttons[i].y+9,text);
        }
    }
    draw_footer(a);
    focus_options_draw(a);
    if(a->tools) tools_draw(a);
    manager_draw(a); search_draw(a);
    if(a->book.open) book_picker_draw(a);
    if(list_picker_prompt(a->prompt_mode)) picker_draw(a);
    else if(a->prompt_mode==PROMPT_QUICK_OPEN) quick_draw(a);
    else prompt_draw(a);
    if(a->screenshot && a->frames==2) {
        SDL_Rect viewport;
        if(SDL_GetRenderViewport(a->renderer,&viewport) && SDL_SetRenderViewport(a->renderer,NULL)) {
            /* Include the device insets in startup evidence, not just the
             * current safe-area viewport. Restore it before normal drawing. */
            SDL_Surface *shot=SDL_RenderReadPixels(a->renderer,NULL);
            if(!shot) SDL_Log("Screenshot read failed: %s",SDL_GetError());
            if(!SDL_SetRenderViewport(a->renderer,&viewport))
                SDL_Log("Screenshot viewport restore failed: %s",SDL_GetError());
            if(shot) {
                if(!SDL_SaveBMP(shot,a->screenshot)) SDL_Log("Screenshot save failed: %s",SDL_GetError());
                SDL_DestroySurface(shot);
            }
        } else SDL_Log("Screenshot viewport setup failed: %s",SDL_GetError());
    }
    SDL_RenderPresent(a->renderer);
}

SDL_AppResult SDL_AppInit(void **state, int argc, char **argv) {
    App *a=calloc(1,sizeof(*a)); if(!a) return SDL_APP_FAILURE; *state=a;
    a->prefs=ce_writing_prefs_default();
    a->inline_markdown_enabled=a->prefs.inline_markdown;
    ce_library_panel_init(&a->library);
    const char *notes=NULL, *font=NULL;
    for(int i=1;i<argc;++i) {
        if(!strcmp(argv[i],"--notes") && i+1<argc) notes=argv[++i];
        else if(!strcmp(argv[i],"--font") && i+1<argc) font=argv[++i];
        else if(!strcmp(argv[i],"--smoke-test")) a->smoke=true;
        else if(!strcmp(argv[i],"--screenshot") && i+1<argc) a->screenshot=argv[++i];
    }
    if(a->smoke && !notes) { SDL_Log("--smoke-test requires an explicit --notes test directory"); return SDL_APP_FAILURE; }
    /* Idle iterations still service persistence, pickers and gesture timers. */
#ifndef __EMSCRIPTEN__
    SDL_SetHintWithPriority(SDL_HINT_MAIN_CALLBACK_RATE,"60",SDL_HINT_DEFAULT);
#endif
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS,"0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS,"0");
    if(!SDL_Init(SDL_INIT_VIDEO) || !TTF_Init()) { SDL_Log("Initialization: %s",SDL_GetError()); return SDL_APP_FAILURE; }
    int initial_w=1100,initial_h=760;
#if !defined(__EMSCRIPTEN__) && !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_IOS)
    SDL_DisplayID display=SDL_GetPrimaryDisplay();
    float preferred=SDL_GetDisplayContentScale(display);
    SDL_Rect usable;
    if(preferred>1 && SDL_GetDisplayUsableBounds(display,&usable) && usable.w>0 && usable.h>0) {
        /* Windows specifies the initial client size in device pixels. Leave
         * some room for the system frame on smaller scaled desktops. */
        initial_w=SDL_max(1,(int)SDL_min(initial_w*(double)preferred,usable.w*.96));
        initial_h=SDL_max(1,(int)SDL_min(initial_h*(double)preferred,usable.h*.90));
    }
#endif
    a->window=SDL_CreateWindow("Note Lab",initial_w,initial_h,SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if(a->window) a->renderer=SDL_CreateRenderer(a->window,NULL);
    if(!a->window || !a->renderer) { SDL_Log("Window: %s",SDL_GetError()); return SDL_APP_FAILURE; }
    SDL_SetRenderVSync(a->renderer,1);
#ifdef __EMSCRIPTEN__
    if(!font) font="/assets/font.otf";
    if(!notes) notes="/notes";
#endif
    char *font_path=NULL;
    if(!font) {
#ifdef __ANDROID__
        font="font.otf";
#else
        const char *base=SDL_GetBasePath();
        if(base) SDL_asprintf(&font_path,"%s%s",base,EDITOR_FONT_PATH);
        font=font_path?font_path:EDITOR_FONT_PATH;
#endif
    }
    a->font=TTF_OpenFont(font,CE_WRITING_FONT_DEFAULT); a->ui_font=TTF_OpenFont(font,16);
    SDL_free(font_path);
    char *emoji_path=NULL;
#ifdef __EMSCRIPTEN__
    const char *emoji="/assets/emoji.ttf";
#elif defined(__ANDROID__)
    const char *emoji="emoji.ttf";
#else
    const char *base=SDL_GetBasePath();
    if(base) SDL_asprintf(&emoji_path,"%sassets/emoji.ttf",base);
    const char *emoji=emoji_path?emoji_path:"assets/emoji.ttf";
#endif
    a->emoji_font=TTF_OpenFont(emoji,CE_WRITING_FONT_DEFAULT); a->emoji_ui_font=TTF_OpenFont(emoji,16);
    SDL_free(emoji_path);
    if(a->ui_font) a->caption_font=TTF_CopyFont(a->ui_font);
    if(a->font) {
        a->writing_font=TTF_CopyFont(a->font);
        a->writing_plain_font=TTF_CopyFont(a->font);
    }
    if(a->emoji_font) a->writing_emoji_font=TTF_CopyFont(a->emoji_font);
    if(a->emoji_ui_font) a->emoji_caption_font=TTF_CopyFont(a->emoji_ui_font);
    if(!a->writing_font || !a->writing_plain_font || !a->writing_emoji_font ||
       !TTF_AddFallbackFont(a->writing_font,a->writing_emoji_font) ||
       !TTF_AddFallbackFont(a->writing_plain_font,a->writing_emoji_font) ||
       !a->caption_font || !a->emoji_caption_font ||
       !TTF_SetFontSize(a->caption_font,13) || !TTF_SetFontSize(a->emoji_caption_font,13) ||
       !TTF_AddFallbackFont(a->caption_font,a->emoji_caption_font) ||
       !a->font || !a->ui_font || !a->emoji_font || !a->emoji_ui_font ||
       !TTF_AddFallbackFont(a->font,a->emoji_font) || !TTF_AddFallbackFont(a->ui_font,a->emoji_ui_font)) {
        SDL_Log("Required text/emoji font: %s",SDL_GetError()); return SDL_APP_FAILURE;
    }
    a->engine=TTF_CreateRendererTextEngine(a->renderer);
    a->doc=ce_document_new();
    if(!a->font || !a->ui_font || !a->engine || !a->doc) { SDL_Log("Font/model: %s",SDL_GetError()); return SDL_APP_FAILURE; }
    SDL_FRect box={260,160,800,540};
    a->edit=EditBox_Create(a->window,a->renderer,a->engine,a->writing_plain_font,&box);
    a->prompt=EditBox_Create(a->window,a->renderer,a->engine,a->font,&box);
    if(!a->edit || !a->prompt) return SDL_APP_FAILURE;
    a->rich=ce_rich_layout_create(a->renderer,a->writing_font);
    if(!a->rich) return SDL_APP_FAILURE;
    ce_rich_layout_set_fallback(a->rich,a->writing_emoji_font);
    a->rich_dirty=true;
    EditBox_SetLayout(a->edit,&rich_hooks,a);
    if(!writing_change_prefs(a,a->prefs,false)) return SDL_APP_FAILURE;
    char *default_path=notes?NULL:SDL_GetPrefPath("NoteLab","notes");
    a->base_notes_root=notes||default_path?copy_string(notes?notes:default_path):NULL;
    char recovery_error[512]={0};
    NoteResult result=a->base_notes_root?note_store_init(&a->store,a->base_notes_root):NOTE_NO_MEMORY;
    if(result!=NOTE_OK || !ce_workspace_resolve(a->base_notes_root,&a->notes_root,recovery_error,sizeof recovery_error)) {
        SDL_free(default_path); SDL_Log("Workspace: %s",recovery_error); return SDL_APP_FAILURE;
    }
    note_store_destroy(&a->store);
    result=note_store_init(&a->store,a->notes_root);
    SDL_free(default_path);
    if(result!=NOTE_OK) { SDL_Log("Notes: %s",a->store.error); return SDL_APP_FAILURE; }
    if(!a->notes_root) return SDL_APP_FAILURE;
    appearance_open(a);
    ce_positions_open(&a->positions,a->notes_root);
    Button buttons[]={
        {"侧栏",ACT_SIDEBAR,{0}}, {"新建",ACT_NEW,{0}},
        {"搜索",ACT_SEARCH_ALL,{0}}, {"切换",ACT_PICKER,{0}}
    };
    SDL_COMPILE_TIME_ASSERT(button_count, SDL_arraysize(buttons) == SDL_arraysize(a->buttons));
    memcpy(a->buttons,buttons,sizeof(buttons)); a->sidebar=true; a->sidebar_width=240;
    platform_web_input_init();
    images_web_init(a);
    platform_web_input_clipboard(browser_clipboard_read, browser_clipboard_cut, browser_clipboard_error, SDL_AppEvent, a);
    platform_web_input_clipboard_rich(browser_clipboard_prepare, browser_clipboard_finish, browser_clipboard_paste, a);
    refresh_files(a);
    /* Device appearance survives switching or restoring a workspace. */
    /* Match the effective settings before comparing future preference changes.
     * A newly restored workspace can have no local preferences yet. */
    if(a->appearance.value.dark) {
        a->dark=true;
        a->prefs.theme=CE_PAPER_THEME_MIDNIGHT;
    }
    if(a->appearance.value.paragraph_focus && !a->sentence_focus) {
        a->paragraph_focus=true;
        if(a->prefs.focus_scope==CE_FOCUS_SCOPE_OFF) a->prefs.focus_scope=CE_FOCUS_SCOPE_PARAGRAPH;
    }
    layout(a);
    passive_message(a,"就绪 · Ctrl/Cmd+N 新建 · Ctrl/Cmd+S 保存");
    library_cache_load(a,true);
    position_open_initial(a);
    return SDL_APP_CONTINUE;
}
SDL_AppResult SDL_AppEvent(void *state, SDL_Event *event) {
    App *a=state;
    if(event->type==SDL_EVENT_POLL_SENTINEL) return SDL_APP_CONTINUE;
    a->redraw=true;
    if(event->type==SDL_EVENT_RENDER_DEVICE_RESET) {
        ce_text_raster_reset(a->renderer);
        SDL_DestroyTexture(a->preview.texture); a->preview.texture=NULL; a->preview.paint_valid=false;
    }
    if(event->type==SDL_EVENT_RENDER_TARGETS_RESET) a->preview.paint_valid=false;
    if (platform_web_input_handle_event(event, SDL_AppEvent, state)) return SDL_APP_CONTINUE;
    bool literal=writing_literal_event(a,event);
    if(literal) a->typed_dash=0;
    if(a->recovery.busy) {
        if(event->type==SDL_EVENT_QUIT || event->type==SDL_EVENT_WINDOW_CLOSE_REQUESTED)
            message(a,"资料库操作进行中，请完成后再退出");
        return SDL_APP_CONTINUE;
    }
    if(event->type==SDL_EVENT_DROP_FILE) {
        if(a->book.open) return SDL_APP_CONTINUE;
        if(split_ref_at_window(a,event->drop.x,event->drop.y) || !preview_allows_image_drop(a,event->drop.x,event->drop.y)) return SDL_APP_CONTINUE;
        if(a->article_nav.keyboard) return SDL_APP_CONTINUE;
        if(a->tools) tools_set_open(a,false);
        if(a->outline_keyboard) outline_leave_keyboard(a);
        images_drop(a,event->drop.data); return SDL_APP_CONTINUE;
    }
    editing_event(a,event);
    if((event->type==SDL_EVENT_MOUSE_BUTTON_DOWN || event->type==SDL_EVENT_MOUSE_BUTTON_UP) && event->button.which==SDL_TOUCH_MOUSEID) return SDL_APP_CONTINUE;
    if(event->type==SDL_EVENT_MOUSE_MOTION && event->motion.which==SDL_TOUCH_MOUSEID) return SDL_APP_CONTINUE;
    if(event->type==SDL_EVENT_WINDOW_FOCUS_LOST || event->type==SDL_EVENT_WINDOW_RESIZED ||
       event->type==SDL_EVENT_WILL_ENTER_BACKGROUND || event->type==SDL_EVENT_QUIT) touch_cancel(a);
    if(event->type==SDL_EVENT_WINDOW_FOCUS_LOST && a->edit->composition_snapshot) position_cancel_preedit(a);
    if(event->type==SDL_EVENT_QUIT) {
        if (a->export_job || a->import_job || a->pending_note_json) { message(a, "请先完成或取消文件导入导出"); return SDL_APP_CONTINUE; }
        if(a->library_unsaved && !library_cache_save(a)) return SDL_APP_CONTINUE;
        if(!save_document(a)) return SDL_APP_CONTINUE;
        position_checkpoint(a);
        return SDL_APP_SUCCESS;
    }
    if(event->type==SDL_EVENT_WILL_ENTER_BACKGROUND || event->type==SDL_EVENT_WINDOW_HIDDEN) {
        if(!a->saving && save_document(a)) position_checkpoint(a);
        if(a->library_unsaved && !a->library_cache_saving) library_cache_save(a);
        return SDL_APP_CONTINUE;
    }
    if(a->article_switch.direction && event->type==SDL_EVENT_KEY_DOWN && event->key.key==SDLK_ESCAPE) {
        a->article_switch.direction=0;
        passive_message(a,"已取消文章切换");
        return SDL_APP_CONTINUE;
    }
    layout(a);
    SDL_ConvertEventToRenderCoordinates(a->renderer,event);
    if(touch_route(a,event)) return SDL_APP_CONTINUE;
    if(a->outline_view.consume_release && outline_preview_event(a,event)) return SDL_APP_CONTINUE;
    if (a->resizing_sidebar) {
        if (event->type == SDL_EVENT_MOUSE_MOTION) a->sidebar_width = SDL_clamp(event->motion.x, 150, SDL_min(600, a->width * 0.72f));
        if (event->type == SDL_EVENT_MOUSE_BUTTON_UP || event->type == SDL_EVENT_WINDOW_FOCUS_LOST) {
            a->resizing_sidebar = false; SDL_CaptureMouse(false);
        }
        if (event->type == SDL_EVENT_MOUSE_MOTION || event->type == SDL_EVENT_MOUSE_BUTTON_UP) return SDL_APP_CONTINUE;
    }
    if(a->prompt_mode==PROMPT_QUICK_OPEN) { quick_event(a,event); return SDL_APP_CONTINUE; }
    if(a->prompt_mode!=PROMPT_NONE) {
        if(list_picker_prompt(a->prompt_mode)) {
            if(picker_event(a,event)) return SDL_APP_CONTINUE;
        }
        if(prompt_scroll_event(a,event)) return SDL_APP_CONTINUE;
        if(goal_prompt(a->prompt_mode) && !a->prompt->composition_snapshot && !a->prompt->composition_length) {
            if(event->type==SDL_EVENT_KEY_DOWN && (event->key.key==SDLK_UP || event->key.key==SDLK_DOWN)) {
                a->prompt_goal_words=event->key.key==SDLK_DOWN;
                return SDL_APP_CONTINUE;
            }
            if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.button==SDL_BUTTON_LEFT)
                for(int i=0;i<2;i++) if(contains(a->goal_unit_buttons[i],event->button.x,event->button.y)) {
                    a->prompt_goal_words=i!=0;
                    platform_web_input_request_focus();
                    return SDL_APP_CONTINUE;
                }
        }
        if(event->type==SDL_EVENT_KEY_DOWN && (event->key.key==SDLK_RETURN || event->key.key==SDLK_KP_ENTER) &&
           !a->prompt->composition_length &&
           ((a->prompt_mode!=PROMPT_CITATION_NOTE && a->prompt_mode!=PROMPT_TABLE && !(a->dashboard_open && a->prompt_mode==PROMPT_SYNOPSIS)) || (event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI)))) accept_prompt(a);
        else if(event->type==SDL_EVENT_KEY_DOWN && event->key.key==SDLK_ESCAPE) close_prompt(a);
        else if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.button==SDL_BUTTON_LEFT && contains(a->prompt_accept,event->button.x,event->button.y)) accept_prompt(a);
        else if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.button==SDL_BUTTON_LEFT && contains(a->prompt_cancel,event->button.x,event->button.y)) close_prompt(a);
        else if(a->prompt_mode!=PROMPT_DELETE) {
            if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN && !contains(a->prompt_input_area,event->button.x,event->button.y))
                return SDL_APP_CONTINUE;
            if(event->type==SDL_EVENT_KEY_DOWN && (event->key.mod&SDL_KMOD_GUI)) event->key.mod|=SDL_KMOD_CTRL;
            EditBox_HandleEvent(a->prompt,event);
            prompt_check_edit(a);
        }
        return SDL_APP_CONTINUE;
    }
    if(a->book.open) { book_picker_event(a,event); return SDL_APP_CONTINUE; }
    if(manager_event(a,event) || search_event(a,event)) return SDL_APP_CONTINUE;
    if(a->library_open) { library_event(a,event); return SDL_APP_CONTINUE; }
    if(a->tools && tools_event(a,event)) return SDL_APP_CONTINUE;
    if(event->type==SDL_EVENT_KEY_DOWN && !a->edit->composition_length && !a->edit->composition_snapshot) {
        bool command=(event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI))!=0;
        bool shift=(event->key.mod&SDL_KMOD_SHIFT)!=0, alt=(event->key.mod&SDL_KMOD_ALT)!=0;
        if(command && alt && !shift && (event->key.key==SDLK_S || event->key.scancode==SDL_SCANCODE_S)) {
            if(!event->key.repeat) action(a,ACT_SPLIT_REF);
            return SDL_APP_CONTINUE;
        }
        if(command && ((!alt && shift && event->key.key==SDLK_D) || (alt && !shift && event->key.key==SDLK_P))) {
            if(!event->key.repeat) action(a,shift ? ACT_DASHBOARD : ACT_QUICK_OPEN);
            return SDL_APP_CONTINUE;
        }
        if (command && a->active && a->edit->has_focus && !shift) {
            if (alt && (event->key.key==SDLK_X || event->key.scancode==SDL_SCANCODE_X)) {
                if (!event->key.repeat) action(a,ACT_TASK_TOGGLE);
                return SDL_APP_CONTINUE;
            }
            if (!alt && event->key.key==SDLK_GRAVE) { action(a,ACT_CODE); return SDL_APP_CONTINUE; }
            if (alt && event->key.key==SDLK_M) { action(a,ACT_COMMENT); return SDL_APP_CONTINUE; }
            if (alt && event->key.key==SDLK_N) { action(a,ACT_FOOTNOTE); return SDL_APP_CONTINUE; }
        }
        if(command && alt && shift && a->active && a->edit->has_focus &&
           (event->key.key==SDLK_L || event->key.key==SDLK_E)) {
            action(a,event->key.key==SDLK_L?ACT_LEFT:ACT_CENTER); return SDL_APP_CONTINUE;
        }
    }
    if(event->type==SDL_EVENT_KEY_DOWN && (event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI)) &&
       (event->key.mod&SDL_KMOD_SHIFT) && !(event->key.mod&SDL_KMOD_ALT) && event->key.key==SDLK_L) {
        if(!event->key.repeat) {
            if(a->focus_options_open) focus_options_set_open(a,false);
            if(a->article_nav.keyboard) article_list_dismiss(a); else article_list_begin(a);
        }
        return SDL_APP_CONTINUE;
    }
    if(article_list_event(a,event) || outline_outside_event(a,event)) return SDL_APP_CONTINUE;
    if(a->outline_keyboard && event->type==SDL_EVENT_KEY_DOWN) {
        SDL_Keycode key=event->key.key;
        bool command=event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI),alt=event->key.mod&SDL_KMOD_ALT;
        bool shift=event->key.mod&SDL_KMOD_SHIFT;
        if(command && !shift && !alt && key==SDLK_F) {
            if(!event->key.repeat) heading_picker_begin(a);
            return SDL_APP_CONTINUE;
        }
        /* Clipboard events belong to a text input. Browsing the outline keeps
         * its source selection intact, including while the writer is hidden. */
        if(command && !alt && (key==SDLK_A || key==SDLK_C || key==SDLK_X || key==SDLK_V))
            return SDL_APP_CONTINUE;
        Action shortcut;
        if((command && !alt && (writing_shortcut_action(&event->key,&shortcut) ||
              key==SDLK_P || key==SDLK_G || (shift && (key==SDLK_M || key==SDLK_T)))) ||
           (command && alt && key>=SDLK_0 && key<=SDLK_6) ||
           (!alt && (key==SDLK_F3 || (!command && key==SDLK_F8))))
            outline_leave_keyboard(a);
    }
    if(outline_key_event(a,event)) return SDL_APP_CONTINUE;
    if(focus_options_event(a,event)) return SDL_APP_CONTINUE;
    if(preview_key_event(a,event) || article_adjacent_event(a,event)) return SDL_APP_CONTINUE;
    if(event->type==SDL_EVENT_KEY_DOWN && event->key.key==SDLK_F8 && !a->edit->composition_snapshot &&
       !(event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_ALT))) {
        if(!event->key.repeat) focus_option_toggle(a,!!(event->key.mod&SDL_KMOD_SHIFT));
        return SDL_APP_CONTINUE;
    }
    if(event->type==SDL_EVENT_KEY_DOWN && !a->edit->composition_length && !a->edit->composition_snapshot) {
        if(a->edit->has_focus && !a->edit->composition_snapshot &&
           (event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI)) && !(event->key.mod&(SDL_KMOD_ALT|SDL_KMOD_SHIFT)) &&
           (event->key.key==SDLK_LEFTBRACKET || event->key.key==SDLK_RIGHTBRACKET)) {
            if(!event->key.repeat) action(a,event->key.key==SDLK_LEFTBRACKET?ACT_HISTORY_BACK:ACT_HISTORY_FORWARD);
            return SDL_APP_CONTINUE;
        }
        if(a->focus && event->key.key==SDLK_ESCAPE) { action(a,ACT_FOCUS); return SDL_APP_CONTINUE; }
        if(event->key.key==SDLK_P && (event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI)) &&
           !(event->key.mod&(SDL_KMOD_SHIFT|SDL_KMOD_ALT)) && !a->edit->composition_snapshot) {
            if(!event->key.repeat) picker_begin(a);
            return SDL_APP_CONTINUE;
        }
        if((event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI)) && (event->key.mod&SDL_KMOD_SHIFT) && !(event->key.mod&SDL_KMOD_ALT)) {
            if(event->key.key==SDLK_F) { action(a,ACT_FOCUS); return SDL_APP_CONTINUE; }
            if(event->key.key==SDLK_O && !(event->key.mod&SDL_KMOD_ALT)) {
                if(!event->key.repeat) action(a,ACT_OUTLINE);
                return SDL_APP_CONTINUE;
            }
            if(event->key.key==SDLK_E && !(event->key.mod&SDL_KMOD_ALT)) {
                if(!event->key.repeat && a->active) action(a,ACT_PREVIEW);
                return SDL_APP_CONTINUE;
            }
            if(event->key.key==SDLK_T && !(event->key.mod&SDL_KMOD_ALT)) { if(!event->key.repeat) action(a,ACT_TOOLS); return SDL_APP_CONTINUE; }
            if(event->key.key==SDLK_H) { action(a,ACT_REPLACE_ALL); return SDL_APP_CONTINUE; }
            if(event->key.key==SDLK_P) { action(a,ACT_SEARCH_ALL); return SDL_APP_CONTINUE; }
            if(event->key.key==SDLK_M) { action(a,ACT_MANAGE); return SDL_APP_CONTINUE; }
            if (a->active && a->edit->has_focus) {
                switch (event->key.key) {
                    case SDLK_X: action(a, ACT_STRIKE); return SDL_APP_CONTINUE;
                    case SDLK_R: action(a, ACT_RIGHT); return SDL_APP_CONTINUE;
                    case SDLK_J: action(a, ACT_JUSTIFY); return SDL_APP_CONTINUE;
                }
            }
        }
    }
    bool composing=a->edit->composition_length || a->edit->composition_snapshot;
    if(split_ref_event(a,event)) return SDL_APP_CONTINUE;
    if (a->active && composing) {
        if (event->type == SDL_EVENT_KEY_DOWN) {
            if(event->key.key==SDLK_ESCAPE && position_cancel_preedit(a)) {
                platform_web_input_cancel();
            }
            return SDL_APP_CONTINUE;
        }
        if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
            float x=event->button.x,y=event->button.y;
            bool in_body=contains(a->editor_area,x,y) &&
                !(a->sidebar && !a->focus && contains(a->sidebar_area,x,y)) &&
                !(preview_visible(a) && contains(a->preview.area,x,y));
            if(in_body) {
                if(!EditBox_CancelComposition(a->edit)) return SDL_APP_CONTINUE;
                a->before_ime_valid=false;
            } else if(!position_cancel_preedit(a)) return SDL_APP_CONTINUE;
            platform_web_input_cancel();
        }
    }
    if(dashboard_event(a,event)) return SDL_APP_CONTINUE;
    if(outline_event(a,event)) return SDL_APP_CONTINUE;
    if(preview_event(a,event)) return SDL_APP_CONTINUE;
    if(preview_visible(a) && event->type==SDL_EVENT_KEY_DOWN && event->key.key==SDLK_ESCAPE &&
       !a->edit->composition_snapshot) {
        if(!event->key.repeat) preview_close(a);
        return SDL_APP_CONTINUE;
    }
    if(event->type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
        if(event->button.button==SDL_BUTTON_LEFT && contains(a->picker_title_button,event->button.x,event->button.y)) {
            picker_begin(a); return SDL_APP_CONTINUE;
        }
        if(contains(a->dashboard_button,event->button.x,event->button.y)) { action(a,ACT_DASHBOARD); return SDL_APP_CONTINUE; }
        if(contains(a->focus_button,event->button.x,event->button.y)) { action(a,ACT_FOCUS); return SDL_APP_CONTINUE; }
        if(contains(a->outline_button,event->button.x,event->button.y)) { action(a,ACT_OUTLINE); return SDL_APP_CONTINUE; }
        if(contains(a->tools_button,event->button.x,event->button.y)) { action(a,ACT_TOOLS); return SDL_APP_CONTINUE; }
        if(contains(a->library_button,event->button.x,event->button.y)) { library_show(a); return SDL_APP_CONTINUE; }
        if (a->sidebar && !a->focus && a->width >= 700 && contains((SDL_FRect){a->sidebar_area.w-4,a->sidebar_area.y,8,a->sidebar_area.h},event->button.x,event->button.y)) {
            a->resizing_sidebar = true; SDL_CaptureMouse(true); return SDL_APP_CONTINUE;
        }
        for(size_t i=0;i<SDL_arraysize(a->buttons);++i) if(contains(a->buttons[i].box,event->button.x,event->button.y)) {
            action(a,a->buttons[i].action); return SDL_APP_CONTINUE;
        }
        if(article_list_visible(a) && contains(a->sidebar_area,event->button.x,event->button.y)) {
            if(event->button.y<a->sidebar_area.y+40 && event->button.x<a->note_import_button.x) { manager_show(a,0); return SDL_APP_CONTINUE; }
            if(contains(a->note_import_button,event->button.x,event->button.y)) { document_import_begin(a); return SDL_APP_CONTINUE; }
            if(event->button.button==SDL_BUTTON_LEFT) {
                size_t row=article_at(a,event->button.x,event->button.y);
                if(row!=SIZE_MAX) article_list_open(a,row);
            }
            return SDL_APP_CONTINUE;
        }
        if(!a->active && event->button.button==SDL_BUTTON_LEFT) {
            if(contains(empty_action(a,false),event->button.x,event->button.y)) { action(a,ACT_NEW); return SDL_APP_CONTINUE; }
            if(contains(empty_action(a,true),event->button.x,event->button.y)) { document_import_begin(a); return SDL_APP_CONTINUE; }
        }
        if(!contains(a->editor_area,event->button.x,event->button.y)) return SDL_APP_CONTINUE;
        if(a->preview.keyboard && event->button.button==SDL_BUTTON_LEFT) {
            preview_release_keyboard(a); EditBox_SetFocus(a->edit,true);
            layout(a); platform_web_input_request_focus();
        }
    }
    if(event->type==SDL_EVENT_MOUSE_WHEEL) {
        float dy=event->wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-event->wheel.y:event->wheel.y;
        if(contains(a->sidebar_area,event->wheel.mouse_x,event->wheel.mouse_y))
            a->sidebar_scroll=SDL_clamp(a->sidebar_scroll-dy*(outline_is_visible(a)?OUTLINE_ROW_HEIGHT:ARTICLE_ROW_HEIGHT),0,sidebar_scroll_max(a));
        else if(!outline_is_visible(a) || !outline_overlays(a)) {
            size_t before=a->outline_keyboard?outline_context_row(a):SIZE_MAX;
            manual_editor_scroll(a,-dy*48);
            if(a->outline_keyboard && before!=outline_context_row(a)) outline_select_context(a);
        }
        return SDL_APP_CONTINUE;
    }
    if(a->active && event->type==SDL_EVENT_KEY_DOWN && !a->edit->composition_snapshot &&
       !(event->key.mod&SDL_KMOD_ALT) &&
       (event->key.key==SDLK_F3 || (event->key.key==SDLK_G && (event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI))))) {
        action(a,event->key.mod&SDL_KMOD_SHIFT?ACT_FIND_PREVIOUS:ACT_FIND_NEXT);
        return SDL_APP_CONTINUE;
    }
    if(writing_heading_shortcut(a,event) || writing_return_event(a,event)) return SDL_APP_CONTINUE;
    if(event->type==SDL_EVENT_KEY_DOWN && (event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI)) && !a->edit->composition_length) {
        if(event->key.key==SDLK_A) {
            editor_clipboard_action(a,CE_EDITOR_SELECT_ALL); return SDL_APP_CONTINUE;
        }
        if(event->key.key==SDLK_X && (event->key.mod&(SDL_KMOD_SHIFT|SDL_KMOD_ALT))) return SDL_APP_CONTINUE;
        if(event->key.key==SDLK_N && (event->key.mod&SDL_KMOD_ALT)) return SDL_APP_CONTINUE;
        if(event->key.key==SDLK_C || event->key.key==SDLK_X || event->key.key==SDLK_V) {
#ifndef __EMSCRIPTEN__
            editor_clipboard_action(a,event->key.key==SDLK_C?CE_EDITOR_COPY:
                event->key.key==SDLK_X?CE_EDITOR_CUT:CE_EDITOR_PASTE);
#endif
            /* DOM clipboard events own the browser transaction synchronously. */
            return SDL_APP_CONTINUE;
        }
        Action cmd;
        if(writing_shortcut_action(&event->key,&cmd)) {
            if(!event->key.repeat || cmd==ACT_UNDO || cmd==ACT_REDO) action(a,cmd);
            return SDL_APP_CONTINUE;
        }
        /* The upstream sample uses Ctrl; map Command on macOS for clipboard. */
        if(event->key.mod&SDL_KMOD_GUI) event->key.mod|=SDL_KMOD_CTRL;
    }
    if(a->active && event->type==SDL_EVENT_KEY_DOWN && event->key.key==SDLK_TAB && !a->edit->composition_length &&
       !(event->key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_ALT))) {
        CeBlockInfo block; size_t start,end; get_selection(a,&start,&end); (void)end;
        if(ce_document_block_at(a->doc,start,&block) && block.depth>0) {
            action(a,event->key.mod&SDL_KMOD_SHIFT?ACT_OUTDENT:ACT_INDENT); return SDL_APP_CONTINUE;
        }
    }
    if(a->active) {
        if(!literal && writing_markdown_input(a,event)) return SDL_APP_CONTINUE;
        bool grouping=event->type==SDL_EVENT_TEXT_INPUT && !composing && !literal;
        size_t prior_start,prior_end; get_selection(a,&prior_start,&prior_end);
        if(event->type==SDL_EVENT_TEXT_INPUT && a->edit->composition_snapshot) {
            prior_start=(size_t)SDL_max(0,a->edit->composition_start);
            prior_end=prior_start+(size_t)SDL_max(0,a->edit->composition_removed_length);
        }
        int cursor=a->edit->cursor, anchor=a->edit->highlight1, focus=a->edit->highlight2;
        Uint64 input_revision=a->edit->text_revision;
        bool navigation=event->type==SDL_EVENT_KEY_DOWN && (event->key.key==SDLK_LEFT || event->key.key==SDLK_RIGHT || event->key.key==SDLK_UP || event->key.key==SDLK_DOWN || event->key.key==SDLK_HOME || event->key.key==SDLK_END);
        if(navigation || (event->type==SDL_EVENT_MOUSE_BUTTON_DOWN &&
            contains(a->editor_area,event->button.x,event->button.y))) a->typing_mask=0;
        if(event->type==SDL_EVENT_TEXT_EDITING && event->edit.text && *event->edit.text &&
           !a->edit->composition_snapshot)
            a->before_ime_valid=position_capture_view(a,0,NULL,&a->before_ime);
        editor_handle_event(a,event);
        if(navigation) {
            if(event->key.mod&SDL_KMOD_SHIFT) {
                if(a->edit->highlight1<0) a->edit->highlight1=cursor;
                a->edit->highlight2=a->edit->cursor;
            } else a->edit->highlight1=a->edit->highlight2=-1;
        }
        if(event->type==SDL_EVENT_TEXT_INPUT || event->type==SDL_EVENT_KEY_DOWN) {
            if(!a->edit->composition_snapshot) a->before_ime_valid=false;
            bool deleting=event->type==SDL_EVENT_KEY_DOWN && (event->key.key==SDLK_BACKSPACE || event->key.key==SDLK_DELETE);
            bool changed=input_revision!=a->edit->text_revision;
            if(changed && !reconcile_input(a,prior_start,prior_end,deleting,grouping) && !composing) {
                a->edit->cursor=cursor; a->edit->highlight1=anchor; a->edit->highlight2=focus;
            }
            if(a->edit->has_focus && (changed || navigation || event->type==SDL_EVENT_TEXT_INPUT)) reveal_cursor(a);
        }
        else if(event->type==SDL_EVENT_TEXT_EDITING) {
            if(a->edit->composition_snapshot || !a->before_ime_valid ||
               !position_restore_view(a,0,&a->before_ime)) reveal_cursor(a);
            if(!a->edit->composition_snapshot) a->before_ime_valid=false;
        }
    }
    editing_after_event(a,event);
    return SDL_APP_CONTINUE;
}
SDL_AppResult SDL_AppIterate(void *state) {
    App *a=state;
    manager_finish_pending_sheet(a);
    quick_finish_pending(a);
    editing_tick(a);
    touch_tick(a);
    outline_select_held(a,SDL_GetTicks(),true);
    images_poll(a);
    recovery_poll(a);
    book_export_tick(a);
    library_import_poll(a);
    library_source_poll(a);
    document_import_finish(a);
    if(a->prompt_mode==PROMPT_PICKER && a->picker_pending && !a->saving && !platform_persist_pending()) {
        /* A query edit or a changed list invalidates the original selection. */
        picker_update(a);
        if(a->picker_pending) {
            a->picker_pending=false;
            if(a->persistence_error) {
                SDL_strlcpy(a->prompt_error,a->status,sizeof a->prompt_error);
                a->redraw=true;
            } else accept_prompt(a);
        }
    }
    if (a->export_job && !*a->export_style_warning) {
        const char *result = NULL;
        PlatformExportStatus status=platform_export_status(a->export_job,&result);
        if(status!=PLATFORM_EXPORT_PENDING) {
            message(a,result);
            book_picker_save_result(a,status,result);
            platform_export_free(a->export_job); a->export_job=NULL;
        }
    }
    publish_export_poll(a);
    if(a->active && !a->recovery.busy && !a->saving && (ce_document_is_modified(a->doc) || a->citation_normalized_pending) && !a->edit->composition_length && SDL_GetTicks()-a->edited_at>=1000) {
        if(!save_document(a)) a->edited_at=SDL_GetTicks();
    }
    Uint64 now=SDL_GetTicks();
    search_tick(a);
    list_stats_tick(a);
    article_switch_tick(a);
    article_list_tick(a);
    article_excerpt_tick(a);
    position_idle(a,now);
    bool blink=(a->active && EditBox_CursorBlinkDue(a->edit,now)) ||
        (a->prompt_mode!=PROMPT_NONE && EditBox_CursorBlinkDue(a->prompt,now));
    if(a->redraw || blink || a->touch.contact_count || a->smoke || (a->screenshot && a->frames<3)) {
        a->redraw=false;
        draw(a);
        ++a->frames;
    }
    if(a->smoke && a->frames>=3) { SDL_Log("NoteLab smoke test passed"); return SDL_APP_SUCCESS; }
    return SDL_APP_CONTINUE;
}
void SDL_AppQuit(void *state, SDL_AppResult result) {
    (void)result; App *a=state; if(!a) return;
    if(a->active && !ce_document_is_modified(a->doc)) position_checkpoint(a);
    book_export_cancel(a); book_picker_clear(&a->book);
    list_stats_cancel(a);
    ce_positions_close(&a->positions);
    ce_appearance_close(&a->appearance);
    platform_web_input_destroy();
    split_ref_reset(a);
    images_destroy(a); recovery_shutdown(a);
    clipboard_request_free(a->clipboard_event); a->clipboard_event=NULL;
    TTF_DestroyText(a->focus_feedback);
    saved_filters_dispose(a);
    list_panel_clear(&a->list_panel);
    clear_prompt_error(a); TTF_DestroyText(a->prompt_detail);
    EditBox_Destroy(a->prompt); EditBox_Destroy(a->edit);
    writing_fonts_release(a->writing_fonts);
    writing_fonts_release(a->durable_fonts);
    writing_fonts_release(a->flushing_fonts);
    free(a->dashboard.marks);
    ce_writing_revision_free(&a->dashboard.report);
    free(a->quick.hits); free(a->quick.query); free(a->quick.pending_note);
    ce_rich_layout_destroy(a->rich);
    outline_clear(a);
    preview_reset(a);
    ce_citation_session_free(a->citation_session);
    manager_view_clear(a); ce_writing_archive_list_free(&a->manager_archives); ce_writing_store_close(&a->writing_store); article_rows_free(a->visible_files,a->visible_count);
    search_results_clear(a); free(a->replace_query); free(a->replace_text); free(a->all_search_query);
    ce_document_free(a->doc); note_store_list_free(&a->files); note_store_destroy(&a->store);
    note_store_destroy(&a->library_store); free(a->notes_root); free(a->base_notes_root);
    free(a->active); free(a->previous_article); free(a->search_keyword); free(a->picker_files);
    free(a->typing_color); free(a->typing_highlight); free(a->typing_link);
    free(a->typing_footnote);
    free(a->saving_name); free(a->saving_snapshot);
    platform_export_free(a->export_job);
    platform_import_free(a->import_job);
    platform_library_source_free(a->source_job); free(a->source_pending_config);
    document_import_clear(a);
    ce_library_panel_destroy(&a->library); citation_context_clear(a);
    free(a->insert_page); free(a->insert_note);
    for(size_t i=0;i<SDL_arraysize(a->labels);i++)
        TTF_DestroyText(a->labels[i].text);
    if(a->caption_font) TTF_CloseFont(a->caption_font);
    if(a->emoji_caption_font) TTF_CloseFont(a->emoji_caption_font);
    if(a->engine) TTF_DestroyRendererTextEngine(a->engine);
    if(a->ui_font) TTF_CloseFont(a->ui_font);
    if(a->writing_plain_font) TTF_CloseFont(a->writing_plain_font);
    if(a->writing_font) TTF_CloseFont(a->writing_font);
    if(a->writing_emoji_font) TTF_CloseFont(a->writing_emoji_font);
    if(a->font) TTF_CloseFont(a->font);
    if(a->emoji_ui_font) TTF_CloseFont(a->emoji_ui_font);
    if(a->emoji_font) TTF_CloseFont(a->emoji_font);
    if(a->renderer) SDL_DestroyRenderer(a->renderer);
    if(a->window) SDL_DestroyWindow(a->window);
    TTF_Quit(); SDL_Quit(); free(a);
}
