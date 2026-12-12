# Note Lab — focused writing in C

This directory is the active implementation of Note Lab for **Windows, macOS,
Linux, Android, iOS and the browser**. Version 0.6.0 expands the writing-first
workspace for notes and articles, alongside the existing rich-text and Zotero
workflows. The retired Tauri application is available in Git history. Legacy
note import remains supported; feature parity and final acceptance work are
tracked in the project status document.

This guide includes the writing and publishing features on
`codex/longform-publishing`. For branch verification, remaining acceptance
criteria and earlier release evidence, see [项目状态与交接](PROJECT_STATUS.md).

Application code and document/storage logic are C11. The iOS file picker uses
the platform's Objective-C API behind a C interface. SDL3 handles windows and
input; SDL_ttf, FreeType and HarfBuzz handle Unicode shaping. HarfBuzz is a C API
implemented in C++, and the platform SDKs supply their required native glue.
The new application does not depend on React, TypeScript, Node or Rust at runtime.

## Writing workspace

Desktop windows 700 points and wider keep the sidebar toggle, new article,
article search, current title and view controls on one row. Narrower windows
place the article actions, including **切换**, on a second row for touch.
**文献** opens the citation tools. An empty workspace offers **新建文章** and **导入文章** directly.
The text column stays at a comfortable width on wide windows, while the article
library and editor adapt to smaller screens. Headings sit closer to the text
they introduce, and consecutive list items use tighter spacing. Mixed Chinese
and Latin prose can wrap between Han characters while keeping common opening
and closing punctuation with nearby text when the column has room.
On high-density displays, text is rasterized for the actual output scale up
to 3×. Changing screens keeps the writing column, selection and click targets
in window points. This also applies to toolbar labels and IME candidate text
drawn by the editor.
Horizontal arrows and Shift+arrow selections follow the glyph clusters of the
displayed manuscript. Ctrl/Alt+Left or Right moves by word within the current
paragraph, including consecutive Chinese characters. Double-click selects
the same kind of word.

- **工具** opens a palette over the article and keeps the current selection and
  scroll position. Choose **文字** for text formatting, **段落** for paragraph
  layout, **编辑** for undo and find/replace, **文章** for article management and
  writing settings, or **发布** for images, preview and export. A check marks
  an active setting. A dash marks a setting that varies across the selection.
  Tab and Shift+Tab switch groups. Use the arrow keys to choose a command,
  then Enter or Space to run it and close the palette. Escape or a tap outside
  dismisses it. The last group stays selected when you reopen it in an article.
- Reopening a workspace returns to its last available article. The editor
  remembers the caret, selection and visible passage for the 16 most recently
  opened articles. Scrolling away from the caret keeps that reading position,
  even when the writing column changes width. If the text changed elsewhere,
  the article opens at the beginning. These positions stay in the workspace's
  local control directory and are excluded from backups and exports.
- **文章库** shows titles, available opening excerpts, and article details.
  Choose **工具 → 文章 → 文章提要** to write a private single-line synopsis
  of up to 160 Unicode scalar values. It replaces the opening excerpt in the
  article list. Clear it to show the excerpt again. Trash recovery and workspace
  backups retain the synopsis. Word counts and publication exports use the manuscript.
  Mark an interview, outline or research note with **工具 → 文章 → 素材稿**.
  The sidebar labels material articles. In **文章管理**, the manuscript-type
  filter cycles through all articles, writing and material. It works together
  with the current folder, tag and status filters. Press M there to cycle it.
  In **文章管理**, tap **排序** or press S to switch between title order and
  most recently modified. In the latter view, the date at the right of each
  row shows when that file was last changed, in your local time zone.
  Pinned drafts stay first in both modes. Equal file timestamps use filename
  order. Saving a manuscript updates its position,
  and **刷新** picks up changes made outside Note Lab. The workspace remembers
  this setting. Bulk selection from the current list follows the displayed
  order in the EPUB picker. Scroll with the wheel or by swiping, tap an
  article to open it, or select the list header to manage articles and filters.
  Ctrl/Cmd+Shift+L opens keyboard navigation. Use the arrow keys, Page Up/Down,
  or Home/End to move the highlight between candidate rows. Enter opens the selected article,
  and Escape returns to the manuscript at the previous reading position.
  In the manuscript, Ctrl/Cmd+Alt+Up or Down opens the previous or next article
  in the same filtered order, including pinned drafts. Both shortcuts work in
  focus mode. At either end of the list the current manuscript stays open.
  If the selected manuscript cannot be loaded, the editor keeps the current
  selection and undo history. In long manuscripts, italic text is rasterized
  as it enters the viewport and reused when you scroll back.
- Select a passage and choose **工具 → 文章 → 选区另存为文章** to save it as
  a separate editable JSON article. Enter a new title or accept the suggested
  filename. The new draft keeps the selected formatting, the source folder,
  tags and material designation. Citations and any selected bibliography are
  regenerated for the new article. The original stays open at the same
  selection and reading position.
- **工具 → 文章 → 列表统计** totals the articles in the current folder, tag,
  status and manuscript-type filters. It uses the current draft for the open
  article, including unsaved edits. Choose **仅正文** or **含素材** to see the
  article, character, word and paragraph counts and the total reading time.
  Reading time rounds up once across the whole selection. The panel shows
  how many files were skipped and the first affected filename and reason.
  **刷新** starts a new scan. Escape or **取消** stops a scan and returns to
  the same passage and selection.
  For the whole library or a single folder, choose **目标** to set a character
  or word target. Progress uses the manuscript total even while **含素材** is
  selected. If a manuscript could not be read, the panel identifies the
  progress as a partial count. Tags, status and material-only filters show
  statistics for that smaller selection. Each folder and the whole library
  keep their own target. Setting it to 0 clears the selected target.
- Choose **常用筛选** in **文章管理** or **工具 → 文章** to name the current
  combination of folder, tag, status and manuscript type. Choose a saved name
  and **应用** to return to its matching articles. New and reclassified articles
  appear automatically. The same results are available to list statistics and
  the EPUB collection picker. **更新** replaces the selected name's criteria
  with the current ones. Deleting a saved filter affects only its definition.
  Workspace backups retain these names and criteria.
- **快速打开** opens from the title arrow on the compact desktop toolbar. Choose
  **切换** on a narrow screen, or **工具 → 文章 → 切换文章** at any width.
  Type part of a title to search across folders. Exact titles come first, followed
  by titles that start with or contain the query. Space-separated fragments
  also match in order, so `河岸 手记` can find `河岸的冬季手记`. The picker shows the total
  match count and up to eight rows at once. Scroll or use Page Up and Page Down
  to reach every match. Use the arrow keys and Enter, or tap a
  result. With a blank query, Enter returns to the previous article when available.
  Escape returns to the original text selection.
- **访问历史** keeps the last 32 article visits in this session.
  Press Ctrl/Cmd+`[` to go back or Ctrl/Cmd+`]` to go forward. **快速打开**
  has touch buttons for both directions, and **工具 → 文章** offers the same
  commands. Opening another manuscript after going back starts a new branch.
  An outstanding save finishes before the switch. Esc or further editing
  keeps the current draft open while the save completes.
- **专注** centers the writing column and hides the sidebar, toolbar and
  publication preview. Ctrl/Cmd+Shift+E opens a temporary full-width preview
  in focus mode. Ctrl/Cmd+Shift+T opens the tools palette. **写作选项** lets you switch on
  typewriter scrolling, paragraph focus and **当前行标记** independently.
  The marker follows the caret across wrapped lines and IME composition. A configured character
  goal and messages needing attention stay visible. Escape closes the options,
  then exits focus. **退出专注** returns directly to the workspace.
- **大纲** shows the article's H1–H6 headings. Each heading displays the
  non-whitespace character count for its title, body and all subsections.
  Folding a section keeps its full count visible. The current section follows the
  caret while writing and the top visible passage when you scroll through the
  manuscript. A folded parent represents its hidden subsections. Swipe the list
  to browse, tap a disclosure arrow to fold or expand, or select a title to jump.
  Browsing and folding affect only the view. Drag the right-hand handle to move
  a section with its body and subheadings in one undoable edit.
  Choose **选本节** or hold a heading title to select the heading and everything
  under it, including folded subsections. The selection opens at the heading.
- Choose **大纲 → 查找**, or press Ctrl/Cmd+F while the outline has keyboard
  focus, to search every heading in the current draft, including folded ones.
  Type part of the title or several terms in order. Results show the heading
  level and its parent title. Enter or a tap jumps to the selected heading
  and expands its ancestors. Escape returns to the original outline position.
- Ctrl/Cmd+Shift+O opens the outline at the current section. Up and Down select
  visible headings. Home and End select the first and last. Right expands a
  heading or selects its first child. Left folds it or selects its parent.
  Enter jumps to the selected heading. Shift+Enter selects its entire section.
  Alt+Up or Alt+Down swaps it with an adjacent heading at the same level and
  under the same parent. Escape or Tab returns keyboard control
  to the manuscript. A side-by-side outline stays open, and an overlay closes.
  In focus mode, use the shortcut or **写作选项 → 文章大纲** to open a temporary drawer. Dismissing it keeps the
  original selection and reading position.
- The footer shows statistics for the document, or just the selected text:
  non-whitespace characters, approximate words, non-empty text paragraphs and
  estimated reading time. Characters are counted as Unicode scalar values,
  not user-perceived grapheme clusters; combining marks and emoji sequences can
  therefore contribute more than one character. Invisible formatting controls
  and embedded citation placeholders are excluded. Word estimation counts each
  CJK character as a unit and groups other letter/number runs; reading time is
  rounded up at 200 units per minute. This is a drafting aid, not linguistic
  segmentation or a measured reading speed.

| Action | Keyboard shortcut |
| --- | --- |
| Toggle focus | Ctrl/Cmd+Shift+F; Escape exits |
| Toggle typewriter scrolling | F8 |
| Toggle paragraph focus | Shift+F8 |
| Enlarge / reduce manuscript text | Ctrl/Cmd + Plus / Minus |
| Restore the default manuscript size | Ctrl/Cmd+0 |
| Toggle the outline | Ctrl/Cmd+Shift+O |
| Toggle the tools palette | Ctrl/Cmd+Shift+T |
| Toggle publishing preview | Ctrl/Cmd+Shift+E |
| Scroll the preview | Up/Down, Page Up/Down or Home/End. With the page focused, Space pages down and Shift+Space pages up. |
| Use preview controls | Tab/Shift+Tab selects a control. Enter or Space activates it. Escape closes the preview. |
| Toggle writing dashboard | Ctrl/Cmd+Shift+D |
| Quick Open (articles & headings) | Ctrl/Cmd+Alt+P |
| Toggle Reference Split View | Ctrl/Cmd+Alt+S |
| Set H1–H6 | Ctrl/Cmd+Alt+1 through Ctrl/Cmd+Alt+6 |
| Return to a body paragraph | Ctrl/Cmd+Alt+0 |
| Align left | Ctrl/Cmd+Alt+Shift+L |
| Center | Ctrl/Cmd+Alt+Shift+E |
| Align right | Ctrl/Cmd+Shift+R |
| Justify | Ctrl/Cmd+Shift+J |
| Toggle inline code | Ctrl/Cmd+` |
| Toggle strikethrough | Ctrl/Cmd+Shift+X |
| Toggle draft comment | Ctrl/Cmd+Alt+M |
| Edit lightweight footnote | Ctrl/Cmd+Alt+N; clear the note to remove it |
| Toggle task list item | Ctrl/Cmd+Alt+X |
| Edit the current link | Ctrl/Cmd+K; clear the address to remove it |
| Find in article (prefill from a short single-line selection) | Ctrl/Cmd+F |
| Next / previous match | Ctrl/Cmd+G / Ctrl/Cmd+Shift+G or F3 / Shift+F3 |
| Navigate article search results | Up/Down, Page Up/Down or Home/End; Enter opens the selected match |
| Replace next / replace all | Ctrl/Cmd+H / Ctrl/Cmd+Shift+H |
| Quick open by article title | Ctrl/Cmd+P |
| Open the previous / next article in the current list | Ctrl/Cmd+Alt+Up / Down |
| Return to an earlier visit / move forward | Ctrl/Cmd+`[` / Ctrl/Cmd+`]` |
| Search all article bodies | Ctrl/Cmd+Shift+P |
| Article management | Ctrl/Cmd+Shift+M |

Choose **工具 → 文字 → 放大正文 / 缩小正文** to adjust the manuscript in 2 pt steps
from 14 to 36 pt. **默认字号** restores 20 pt. In the same menu, **栏宽** cycles
through standard, wide and narrow. **行距** cycles through standard, loose and
compact. Both controls are also in **写作选项** while focused. The margins
adjust on phones as well. Reading positions follow the same passage when
lines wrap again. The workspace remembers both choices, manuscript size, light or dark appearance,
typewriter scrolling and its line position, paragraph focus and the current-line
marker when reopened. Menus and publication preview keep their own sizes.
These settings live in `.notelab-recovery/appearance.json` under the original
notes directory. Restoring a backup in that workspace retains the local
appearance. Article exports and backup archives contain the writing content.
Alignment applies to the paragraph or heading at the caret, or to the paragraphs
and headings in the selection.

### Writing marks and Dashboard

Use inline code (`` `code` ``), strikethrough (`~~text~~`) and draft comments
(`%%note%%`) alongside bold and italic. Draft comments stay in the editable
note and are omitted from publication and preview. Select a phrase and press
Ctrl/Cmd+Alt+N to give it a lightweight footnote. Publication numbers these
notes in reading order, independently of Zotero citations.

With inline Markdown enabled, typing the closing `**`, `*`, backtick, `~~`
or `%%` converts the matching span. Undo restores the typed spelling. Paste,
code blocks and IME composition keep their literal text.

Open **仪表盘** (Ctrl/Cmd+Shift+D) beside the editor on wide screens or as a
dismissible panel on narrow screens.

- **概览** shows the article's live statistics and writing goal. When the
  article belongs to a group, **改组目标** sets a separate target for that group
  and its descendants. Choose characters, words or reading minutes, then at
  least, about or at most. **组截止日** accepts a date for daily pacing. Leave
  it blank to clear the deadline, or set the target to zero to turn off the goal.
  The group bar counts the active draft as you type and skips Material Sheets.
  Daily history and streaks also skip Material Sheets and are saved in
  `.notelab-writing/sessions.json`.
- **大纲** jumps to the current article's H1–H6 headings. **备注** stores its
  synopsis and lists draft comments and footnotes with jump targets.
- **排版** offers four paper themes, font sizes of 14–26, line heights of
  130%–200%, and column widths of 560–920 px. It also controls inline Markdown,
  Smart Typography, Focus Scope and the export style. Workspace backups include
  these settings in `.notelab-writing/preferences.json`.
- **校对** opens offline Revision Mode. Select a finding or **定位下一处** to
  jump to its text. The C checker flags leftover comments, unsafe or empty
  links, images missing alt text, empty headings, repeated words, unmatched
  brackets, repeated spaces, long paragraphs and mixed CJK punctuation. It
  checks prose outside code and comments, lists up to 500 findings and leaves
  corrections to the writer.

**快开** (Ctrl/Cmd+Alt+P) fuzzy-matches filenames, group paths, tags, synopses and
the open article's headings. Prefix the query with `#` to list only headings.
Use the arrow keys and Enter to jump.

### Typing and focus

Smart Typography is enabled by default. Typing `--` within prose produces an
em dash (—), and `...` produces an ellipsis (…). Undo restores the literal
punctuation. A leading run of hyphens stays available for horizontal-rule
input. Pasted text, IME commits, code blocks and inline code stay literal.

Cycle **聚焦范围** in **排版** or **管理** through off, paragraph, sentence and
visual line. The selected scope keeps the caret's passage at full contrast as
the surrounding text dims. **打字机** keeps the caret near the center. The
full-article goal uses the entire document even when the footer shows a
selection.

At the beginning of a top-level body paragraph, type one to six `#` characters
and then a space to turn it into the corresponding heading, or type `[ ] `,
`[x] `, `- [ ] `, or `- [x] ` to start a task list item. Use **待办** or
Ctrl/Cmd+Alt+X to toggle task items between unchecked and checked, or to turn
selected body paragraphs into unchecked tasks. Pressing Enter on a task adds a
new unchecked item; pressing Enter on an empty task returns to a paragraph. The
conversion is one undo step; undo restores the typed marker. Pasted text and
active IME composition do not trigger this rule. Selecting a list type that
already applies to the entire selection removes that list formatting; otherwise
it applies the chosen type. Metadata that cannot safely survive the change
causes an explicit failure and preserves the original document.

Adjacent ordinary typing within 500 ms can share an undo step. Navigation,
selection, formatting, deletion, IME composition and savepoints end a group.
Double-click selects a word and triple-click selects a logical paragraph.
Dragging extends the selection in the same units. Click a link or use
Ctrl/Cmd+K to edit its address while preserving other marks.

1. **Editing.** Adjacent ordinary typing within 500 ms can share an undo step.
   Navigation, selection, formatting, deletion, IME composition and savepoints
   end a group. Double-click selects a word; triple-click selects a logical
   paragraph, with corresponding drag extension. A single click on an existing
   link opens its address editor after the double-click interval, or use
   Ctrl/Cmd+K immediately. Editing/removing the link preserves other marks.
2. **Organization.** Open **工具 → 文章 → 文章管理** for a single-level logical folder, free-form
   tags, pinned-first ordering and 草稿 / 待修改 / 已发布 status. Folder assignment
   does not move the note file into a physical directory. Folder/status filters
   are exact; tag filtering is a case-sensitive substring of the stored tag
   text. 已发布 is a local workflow label and does not upload anything.
3. **Publication.** **复制 Markdown** and **复制 HTML** copy the whole article as literal
   source for a blog's Markdown/HTML source editor. **导出 Markdown** and **导出 HTML**
   create `.md` and UTF-8 `.html` files through the platform save/download flow
   for text-only articles; articles containing images export as ZIP bundles.
   Choose **工具 → 发布 → 导出 Word** for an editable `.docx` copy of the current
   draft. Word's navigation pane uses the six heading styles. Lists retain
   their numbering, hyperlinks stay active, and illustrations are embedded
   with their captions and alternative text. The exporter regenerates
   citations and bibliographies from their sources. It preserves APA hanging
   indents and uses editable table cells for numbered IEEE and GB/T entries.
   If a source image or required citation format is unavailable, the editor
   explains the problem before writing a file.
   Choose **工具 → 发布 → 导出 EPUB** to save the current manuscript as an EPUB 3
   book. The article name supplies the title. Headings form a linked table of
   contents, including subsections. PNG and JPEG illustrations are embedded,
   and BMP illustrations are converted to PNG. Private article properties
   stay in your workspace. EPUB export reports an error if a local link has
   no destination in the book.
   For a collection, choose **工具 → 发布 → 合订 EPUB**. Select articles from
   the current folder, tag or status filter, or switch to the entire library.
   **全选正文** selects the manuscripts in that range. To include a material
   article, select it individually. Explicit selections keep their order.
   Space toggles the highlighted article. Enter opens the chapter list, where
   Alt+Up/Down reorders and Delete removes a chapter. Enter again to name the
   book. Each chapter has its own table-of-contents entry and heading links.
   All chapters share the packaged illustrations. The active article contributes
   its current draft. Esc during preparation returns to the chapter list.
   The HTML copy is a body fragment; the HTML file includes a document wrapper
   and charset declaration. Headings, nested lists, text marks, links and
   alignment are supported. Markdown uses HTML where needed for styled spans,
   aligned blocks and evaluated citations. Unknown structures, unsafe links or
   unsupported formatting fail explicitly. Citations and bibliographies are
   regenerated from source snapshots; imported render caches are not trusted.
   Publication omits source metadata and is not a lossless backup: use workspace
   backup for notes with assets and sidecars. Browser copying needs a permitted user gesture; a
   rejected copy reports failure and file export remains available. No direct
   blog-service publishing is included.
4. **Search.** **替换** / **全部替换** replace literal single-line text in the current
   article, retaining unmatched formatting and committing one undo step. ASCII
   letters ignore case; other UTF-8 characters match exactly. Searches do not
   cross paragraphs or atomic citation blocks, and replacements are not searched
   again. **搜索文章** searches all article bodies, using current unsaved text for
   the open article and saved content for others. Results show the first match
   per article with a snippet and jump to the match. While scanning the library,
   the panel shows the number of articles checked. Escape or **关闭** stops
   the scan and returns to the manuscript. Unreadable files are counted
   in the result message; there is no regex or linguistic Unicode case folding.
5. **Focus and goals.** **段落聚焦** dims the paragraphs around the caret during
   writing and IME composition. For finer control, choose **工具 → 文章 → 句子聚焦**
   or **专注 → 写作选项 → 句子聚焦**. It keeps the sentence at the caret at full
   contrast, including when two sentences share a line. Sentence and paragraph
   focus are alternatives. Selecting text restores its usual contrast. The
   workspace remembers the chosen focus mode. To rewrite the sentence at the
   caret, choose **工具 → 编辑 → 选本句**. The selection includes the ending
   punctuation and closing quote and leaves the surrounding spaces in place.
   Undo after replacing the sentence restores its original text and formatting.
   **打字机** keeps the current line at a fixed
   height, including the first and last lines. It starts in the middle.
   In **工具 → 文章**, or **写作选项** in focus mode, choose **打字行靠上**,
   **打字行居中** or **打字行靠下** to enable typewriter scrolling at the upper
   third, middle or lower third of the writing area. F8 toggles scrolling
   and remembers the position when the workspace reopens. Scroll with a wheel or swipe
   to reread a passage. Typing or moving the caret with the keyboard returns
   to the chosen position.
   In **文章管理 → 目标**, choose **字符** for non-whitespace characters or **词数**
   for the estimated words shown in the footer. The Up and Down arrows select
   characters and words respectively. Enter a target up to 10,000,000, or 0 to
   disable it. Existing targets use characters. Both the progress bar and the
   focus footer track the whole article while a passage is selected.
6. **Recovery.** Before the first changed save, then at most once per 60 seconds
   during subsequent saves, history keeps the previous saved source bytes;
   unchanged snapshots are deduplicated. It is not a recording of every edit or
   a timed capture of unsaved content. **文章管理 → 历史版本** previews without changing
   the current note; restoration first preserves current saved content and is
   undoable. Deleting a note writes a recovery copy before removing the original.
   **回收站** previews and restores to an unused name, keeping its recovery copy.
   History/trash are stored under `.notelab-writing/` within the selected notes
   root, are not cloud backups, and are not automatically pruned. Browser changes
   still need the normal persistent-storage flush to survive a reload.
### Organizing and compiling a manuscript

**管理** (Ctrl/Cmd+Shift+M) assigns logical group paths such as
`Book/Part I` with up to eight levels. Files stay in the notes directory.
Selecting a group includes its descendants. Pinned sheets come first, then
custom sheet order, with filename order breaking ties. **上移文章** and
**下移文章** move a sheet within its pinned or unpinned section.

Smart filters combine a group, workflow status, included and excluded tags,
Material Sheet status, and a keyword across filename, group path, tags and
synopsis. For example, `draft,-archive` requires the tag `draft` and excludes
`archive`. Tags match whole tokens with ASCII case folding. Use
**保存为智能筛选** to name the combination and **智能筛选** to reapply it.
Filters are stored in `.notelab-writing/filters.json`. **已发布** records a
local workflow status.

- **光标处拆篇** splits the current sheet at the caret and creates a numbered
  sibling such as `chapter-part2.json`. **合并下一篇** appends the next visible
  sheet, then places the absorbed sheet in the trash. The active article's
  text change is undoable. Compatible marks, block attributes and source
  metadata survive the operation. Incompatible metadata or ambiguous citation
  IDs stop the merge.
- **整组导出** compiles the selected group, or the active sheet's group, in
  writing order. Named groups include descendants. Material Sheets are
  skipped, the open sheet contributes its current draft, and other sheets are
  read from disk. Choose Markdown, HTML, EPUB or DOCX. DOCX places page breaks
  between sheets. The other group formats use horizontal rules.
- **参考对照** (Ctrl/Cmd+Alt+S) opens a read-only saved sheet with independent
  scrolling. It prefers a Material Sheet in the active group. **换一篇** cycles
  sheets and **复制全文** copies the reference as plain text. The view sits
  beside the editor at widths of 860 px and up. On narrower windows it fills
  the editing area until dismissed.

### Search and replace

**上一个** and **下一个** navigate matches in either direction and show the
current match number and total. **搜文章** (Ctrl/Cmd+Shift+P) searches article
bodies, using the unsaved draft for the open article. Each result shows its
match count and a snippet and jumps to the first match. The panel offers case
sensitivity, whole-word matching and a current-group filter with descendants.

Search and replace use single-line literal text. By default ASCII letters
ignore case and other UTF-8 text matches exactly. Whole-word boundaries use
ASCII letters, digits and underscore. **替换** and **全替换** honor the case
and word options. Matches stay within a paragraph and outside atomic citation
blocks. Replace All edits non-overlapping matches in the original text as one
undo step and preserves surrounding formatting.

### Export styles, EPUB 3 and DOCX

Use **复制MD** or **复制HTML** for article source, or **导出MD** and
**导出HTML** to save a file. HTML copy produces a body fragment. HTML file
export adds the document wrapper and charset. Markdown uses HTML for styled
spans, aligned blocks and evaluated citations. File exports with images use
the article packages described below.

Choose **仪表盘 → 排版 → 导出样式** for the Blog, Book, Academic or Print
preset. To add your own rules, place a UTF-8 file such as
`.notelab-writing/styles/proof.css` in the workspace. Cycle **自定义样式**
to **proof**, or choose **无** for the preset alone. Existing files such as
`book.css` are selectable with any preset. The picker shows the first 64
portable names sorted by UTF-8 bytes. A name can use up to 127 bytes before
the lowercase `.css` extension.

The workspace remembers the selection in `preferences.json` as `customStyle`.
Single-article and whole-group HTML and EPUB 3 exports append the selected
stylesheet after the preset. If the file is missing or fails validation, the
export uses the preset and reports the fallback. Each stylesheet is limited
to 64 KiB. Saving, loading, workspace backup and recovery validate UTF-8,
embedded markup, imports and remote resource references.

- **导出 EPUB** builds an EPUB 3 archive in C with an OPF manifest and spine,
  XHTML content, navigation for H1/H2 headings, numbered notes and packaged
  images. Managed PNG and JPEG keep their original bytes. BMP is converted to
  PNG and repeated images share one archive entry.
- **导出 DOCX** builds an Office Open XML document in C. It includes Word
  headings, lists, text marks, hyperlinks, image relationships and native
  Word footnotes. Both formats work offline and regenerate citations and
  bibliographies from their source snapshots. Unsupported structures or
  unresolved assets stop the export before a file is handed to the save dialog.

### History and recovery

Before the first changed save, then at most once per 60 seconds during
subsequent saves, history keeps the previous saved source bytes and
deduplicates identical snapshots. **管理 → 历史版本** previews the saved
text. Restoring first preserves the current saved version and creates an
undoable edit. Deleting a note writes a recovery copy before removing the
original. **回收站** restores to an unused name and retains the recovery copy.
History and trash live under `.notelab-writing/`. Browser changes need the
persistent-storage flush to survive a reload.

## Long-form writing and publishing in 0.5.0

- **Outline structure.** Folding affects the outline list, without hiding or
  deleting article content. Moving a heading includes the content up to the next
  equal-or-higher-level heading, including descendant sections. List-item
  headings move their complete section items. Cross-container moves and drops
  into the source section are rejected. Heading levels and unknown metadata are
  preserved, and a move is one undoable edit.
- **Markdown input.** At the start of a top-level body paragraph, a space after
  `-`, `*`, `+`, `1.` / `1)` or `>` starts a list or quote. One to six `#` markers
  still create headings. Return after `---`, `***` or `___` inserts a rule;
  Return after a triple-backtick fence, optionally followed by a language name,
  starts a code block. Return continues list items, and Return on an empty item
  leaves the list. Code blocks retain literal newlines: Ctrl/Cmd+Enter, or a
  closing triple-backtick line followed by Return, returns to body text. An
  empty quote can also be exited with Return. These input rules are undoable;
  paste and IME composition remain literal input. Language labels are retained,
  but there is no syntax-highlighting engine.
- **Images.** **发布 → 插入图片**, desktop/browser file drops and supported image clipboard
  representations accept PNG, JPEG and BMP. Image actions require an insertion
  caret; they do not replace a text selection implicitly. Move the caret to the
  image and use **替代文本 / 图片说明 / 图片宽度** to edit its properties. Width 0
  fits the available column; explicit widths are 1–2400 pixels. Each image is
  limited to 16 MiB of encoded data and 16,777,216 decoded pixels. Images are
  validated in C and stored as immutable content-addressed files under
  `.notelab-writing/assets/`. Failed insertion may leave an unused asset, which
  is kept for recovery rather than silently deleted. Remote image URLs are not
  automatically downloaded. Platform clipboard/provider support varies; the
  file picker is also available.
- **Article packages.** Exporting an article with images creates a ZIP containing
  `article.md` or `article.html` and an `assets/` directory with relative links.
  Keep those files together when uploading. Copying article source embeds local
  images as data URLs; the destination blog editor must allow them. Source
  output retains its 16 MiB limit, so large embedded images can require a file
  bundle instead. ZIP output is bounded to 128 MiB and 10,000 entries; oversized
  output fails instead of omitting content. JSON export retains managed asset
  references, not the referenced image bytes.
- **Publishing preview.** Open **工具 → 发布 → 预览** to read beside the
  manuscript on a wide screen or in a full-width view on a narrow screen.
  Initially, panes narrower than 560 points use the 390 px **手机** layout.
  At 560 points and above, the initial layout is the 720 px **桌面** preset.
  Resizing the window keeps the current preset. Choosing either preset keeps
  the passage you're reading in view and makes that preset the default for other
  articles and subsequent previews in the same session.
  Scroll with a wheel, swipe or use the reading keys above. Click a link to
  inspect its address, or choose **导出 HTML** to export the validated article
  with its images and freshly evaluated citations. The page uses Note Lab's
  publication layout. Your blog's theme may render the exported file differently.
  Errors appear in the preview and long messages scroll. On short phone screens,
  the preview gives the workspace toolbar’s space to the page. **关闭** brings
  the toolbar back. Where the toolbar is visible, **侧栏** opens the article list
  from the full-width preview. Click back into the manuscript to edit beside
  the preview. Edits before or after the passage you are reviewing keep it in
  view. If you opened the preview while
  writing, **关闭** or Escape restores keyboard focus at the same caret or selection.
- **Version comparison.** In **文章管理 → 历史版本**, select a version and choose
  **对比当前**. The report shows added, deleted and changed paragraphs from that
  saved version to the current, potentially unsaved article. Formatting and
  image-attribute differences are included even when plain text is unchanged.
  **查看原文** returns to the saved text. Both views leave the current document,
  selection and undo history untouched; restore is still a separate action.
- **Workspace backup and recovery.** **文章管理 → 备份整个资料库** saves current edits
  and packages the active workspace's notes, image assets, catalog, versions,
  trash, library cache and other regular files. **恢复资料库副本** accepts Note Lab
  backups, validates ZIP structure/CRCs, portable paths, documents, referenced
  images and sidecars, then writes a fresh workspace beneath
  `.notelab-restored/` in the original base directory. Activation is recorded in
  `.notelab-recovery/active.txt` and survives restart, including browser IDBFS
  persistence. The original workspace is retained. Recovery never merges into
  or overwrites the original articles. A failed staged write can leave an
  unactivated partial recovery folder, which is not selected on restart.
  Recovery-control directories and atomic-write temporary files are excluded
  from backups; symlinks/reparse points, unsafe or colliding names and unreadable
  files cause explicit failure. Backups preserve regular file bytes, not OS
  permissions or empty physical directories. Note Lab's backup ZIP uses the
  STORE method and the 128 MiB / 10,000-entry limits above; arbitrary or
  recompressed ZIP files are not a supported import format.

## Build and run on the development machine

Install CMake 3.24 or newer, a C/C++ toolchain and Python 3.8 or newer. Python
verifies and embeds the pinned citation styles during the build; the installed
application does not need Python.

```sh
cmake -S c-editor -B c-editor/build -DCMAKE_BUILD_TYPE=Debug
cmake --build c-editor/build --config Debug --parallel 4
ctest --test-dir c-editor/build -C Debug --output-on-failure
./c-editor/build/notelab
```

On Windows with a multi-configuration generator, run
`c-editor/build/Debug/notelab.exe` instead.

The first configuration downloads pinned source archives, Noto Sans CJK SC and
a monochrome Noto Emoji fallback font. Versions and checksums are in
`cmake/Dependencies.cmake`, `cmake/EmojiFont.cmake` and `cmake/SQLite.cmake`.
An installed SDL3 can be used on the host. For fully source-built dependencies,
pass `-DEDITOR_USE_SYSTEM_SDL=OFF`. For an offline local font override, pass
`-DEDITOR_FONT_PATH=/absolute/path/to/font.ttf`; redistribution rights for an
override font are the caller's responsibility.

The default notes directory is the platform's application storage directory.
Use `--notes /absolute/path/to/a/copied-notes-folder` to test an existing set of
notes. Older workspaces often store rich HTML in files with a `.md` extension.

Use **文章管理 → 备份整个资料库** on every platform, including the browser. As an
additional filesystem backup, copy the entire base notes directory, including
hidden `.notelab-writing/`, `.notelab-library/`, recovery directories and the
activation marker. Exporting one article as JSON omits image assets and
workspace sidecars. Browser storage is persisted in IndexedDB and is not an
operating-system notes directory; use the downloadable workspace backup there.

### Native Markdown and legacy imports

The sidebar's **导入** button reads a selected file and creates a new `.json`
copy. The C11 Markdown importer reads `.md` and `.markdown` manuscripts
directly. It supports headings, nested lists, quotes, fenced code, rules,
emphasis, inline code, strikethrough, links, draft comments and footnotes.
Two trailing spaces preserve a line break. A defined footnote reference marks
the preceding word or serves as its own anchor. Unsafe links and undefined
references retain their literal spelling. Markdown input is limited to 16 MiB,
250,000 JSON values and 64 nested containers.

Content detection routes legacy HTML-in-MD to the rich HTML importer and
recognizes TipTap JSON stored with a Markdown extension. HTML/HTM preserves
supported rich formatting and citation blocks. JSON preserves unknown
attributes. TXT imports as literal text. The file picker
accepts up to 128 MiB for legacy formats.
The original file is never overwritten. Existing names receive a numbered
suffix, and the current note must save successfully before switching documents.

Copy and paste carry a C-validated document slice: text marks, list ancestry,
citation source snapshots and unknown attributes. Plain text uses readable
citation labels; escaped HTML carries the private slice when a browser cannot
transfer its custom clipboard type. Clipboard representations are bounded to
16 MiB, 250,000 JSON values and 128 nested containers. These limits do not claim
one shared allocation budget. Complex replacements across incompatible list
ancestors fail explicitly. Pasted citations receive distinct identifiers and
pass the same whole-document processing as other edits. A cut deletes only
after clipboard acceptance and verification of its original note, revision and
selection; failed or stale operations preserve the document. The touch menu
requires multi-format `ClipboardItem`/`write` support for rich copying; otherwise
it fails without cutting. Browser-native copy/cut events remain supported, and
plain-only prompts can use `writeText`.

Formatting at an empty caret sets the marks for subsequent typing without
creating a document edit. Consecutive ordinary input may merge into the bounded
typing undo group described above; IME commits remain separate. On touch screens, dragging scrolls without moving the
caret; tapping focuses input, and a long press selects text for the floating
copy/cut/paste/select-all menu. The Web editor uses the time of the physical
touch, so a tap still places the caret when a busy frame delays its release.

List items support one-level indent/outdent through toolbar actions and
Tab/Shift+Tab. Selections retain their text offsets and each operation is one
undo step. Clear formatting also resets selected headings, alignment and list
structure; at a caret it changes the block and subsequent typing, preserving
marks on existing unselected text. Unknown wrapper metadata that cannot survive
unwrapping causes an explicit failure.

The library panel keeps independent checkboxes across search and collection
filters. “勾选结果” selects the current filtered items, “清空勾选” clears all
checks, and “设为书目” replaces the explicit reading-list selection. The resulting
bibliography combines those sources with actual body citations. It does not
insert fake citation blocks. Changing the style, clearing the selection and
deleting a body citation all use the same C processing and undo transaction.
Opening the panel with selected prose copies that text into the quotation field.

“连接来源” explicitly downloads CSL JSON from an editable HTTP(S) URL;
“刷新来源” rereads the saved URL or a previously selected desktop SQLite file.
File imports on browsers and mobile devices ask the user to select the file
again. Sources are never contacted automatically on startup. Bytes are parsed
in C before replacing the library; cancellation, malformed content and failed
requests preserve the previous library. The source configuration and its
library snapshot are saved together in the local cache.

Transport uses WinHTTP, NSURLSession, Android HttpURLConnection, system libcurl
on Linux, and browser fetch. Application decisions and CSL parsing stay in C;
platform bridge code only transfers bytes. Responses are limited to 128 MiB
after decompression and normally 30 seconds. Redirects are rejected and TLS
verification remains enabled. Plain HTTP is limited to loopback, private/link
local IP addresses and localhost/.localhost/.local names. URLs must be ASCII
with non-ASCII path/query bytes percent-encoded. The Android bridge relies on
this application not installing a global Authenticator; it rejects an installed
CookieHandler instead of changing global handlers.

Browser CORS and local-network permissions still apply. Better BibTeX pull
exports reject browser access, so use file import there, or a CSL JSON endpoint
that permits the browser origin. On a phone, `127.0.0.1` refers to the phone.
The desktop SQLite refresh always uses the existing read-only WAL-aware loader;
mobile file-provider grants are not fabricated or retained as reusable paths.

## Desktop preview packages

```sh
cmake -S c-editor -B c-editor/build-package \
  -DCMAKE_BUILD_TYPE=Release -DEDITOR_DISTRIBUTION=ON
cmake --build c-editor/build-package --config Release --parallel 4
ctest --test-dir c-editor/build-package -C Release --output-on-failure
cpack --config c-editor/build-package/CPackConfig.cmake -C Release
python3 c-editor/tests/test_distribution.py c-editor/build-package/packages
```

This produces a ZIP with a macOS application bundle or Windows executable, or
a Linux tar.gz, including fonts and third-party notices. Extract the complete
archive before launching the application. The archive is specific to the OS
and architecture used for the build. Application libraries are linked statically;
Linux still uses the host's system libraries, libcurl (7.84 or later) and window services. The CI Linux
package targets Ubuntu 24.04 and compatible environments.

Packages are development previews. Apple signing/notarization, Windows signing
and automatic updates are not configured. The package test extracts into an
isolated directory and starts that copy with temporary notes and bundled fonts.
It does not install anything or change the user's notes. Dependency versions,
attribution and license texts are recorded in [THIRD_PARTY.md](THIRD_PARTY.md).

The application workflow also accepts version tags such as `v0.6.0`. A tag must
match the CMake project version exactly. Only after all desktop, sanitizer,
Android, iOS and browser jobs succeed does it publish a GitHub **Pre-release**.
This is eight application checks across the six target platforms: three desktop,
one sanitizer, one Android, two iOS targets and one browser job. The separate
CSL workflow is not a release-job dependency.
Release assets include three desktop archives, an unsigned Android APK,
unsigned iOS device/simulator archives, a Web archive and `SHA256SUMS.txt`.
The Web archive must be served over HTTP(S), opening `notelab.html`; `file://`
is not supported. Android installation requires signing the APK, and iOS device
installation requires signing and provisioning. These are development previews,
not signed installers or app-store releases. Signing, accessibility and the
remaining third-party licensing review are not established by a successful CI
run. Incomplete package sets fail before publication; test screenshots and
fixtures are not included in the Web distribution.

## Tests

```sh
cmake -S c-editor -B c-editor/build-core \
  -DEDITOR_BUILD_APP=OFF -DEDITOR_SANITIZERS=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build c-editor/build-core --parallel 4
ctest --test-dir c-editor/build-core --output-on-failure
```

Tests use isolated temporary directories and dummy SDL video. They do not open
the user's real notes or Zotero library. Assertions remain enabled in Release
test builds. The core tests cover Unicode editing, formatting and legacy
roundtrips, undo/savepoints, malformed-input rollback, randomized replacements,
atomic-write failure, symlink rejection and filename portability. The input
tests cover stale selections, IME cancellation/commit and clipboard edge cases.

The publisher, manuscript, revision and preview tests inject allocation
failures and check output ownership and document state. On Windows, Debug CRT
checks also cover allocations in the linked publishers and their dependencies.
Run the three Node bridge fixtures directly from the repository root.

```sh
node c-editor/tests/test_web_input_bridge.mjs
node c-editor/tests/test_export_bridge.mjs
node c-editor/tests/test_import_bridge.mjs
```

## Current implementation and remaining acceptance work

The table records earlier platform checkpoints. The current branch's Windows
regression and Node bridge results, together with outstanding CI, WebAssembly
and mobile checks, are recorded in [PROJECT_STATUS.md](PROJECT_STATUS.md).

| Area | Current evidence / remaining work |
| --- | --- |
| C document core | Tested text/HTML/TipTap JSON import/export, rich marks, alignment, history, search, citation/endnote preservation, nested-list Enter/exit, indent/outdent, full clear-formatting, atom-adjacent insertion and paragraph splitting. Same-container block/list-item movement is supported; arbitrary cross-container moves remain restricted. |
| Note storage | Unicode filenames, exclusive creation, atomic saving, read/delete/list and failure propagation pass on macOS, Windows and Linux CI. |
| Native interface | Rich-text rendering, input, headings, marks, lists, alignment, selection, IME, reference cards and emoji shaping are tested. Autosave, themes, resizable sidebar, repeat search, file export and safe legacy import are wired. The library panel supports search, collection filtering, citation insertion/editing and undo. Logical-pixel and device-safe-area layout keep controls and IME within the usable mobile area. RTL/bidi text uses the plain layout; full rich bidi layout and Unicode line-breaking rules remain. |
| Browser | Actual Emscripten/Chrome integration tests cover IME, Unicode, IndexedDB save/reload and failures, navigation cancellation, real system clipboard, JSON download, file chooser import and the citation workflow. Safari/Firefox and mobile browser device validation remain. |
| Windows / Linux | Full desktop builds, C tests and dummy-video application startup pass in GitHub Actions. Interactive OS-specific input and install-package validation remain. |
| Android | Release/debug APKs, two native ABIs and font resources pass CI. The C application actually launches and renders on an Android emulator. Physical-device input, lifecycle and file-provider interaction still need validation. |
| iOS | Unsigned simulator/device bundles compile; the C app actually launches and renders on a GitHub-hosted iPhone simulator. New UIKit import/export bridges also link in complete local device/simulator builds. Actual file-picker/provider interactions and hardware validation remain. |
| Zotero and citations | CSL JSON and read-only modern/legacy SQLite import, collection queries and cross-library identities are supported. The C processor is connected to citation insertion/editing, numbering, bibliography generation, style changes and undo. Pinned APA 7, IEEE 2023 and GB/T 7714-2015 numeric profiles produce controlled formatting; unsupported constructs fail explicitly. Source snapshots and unknown metadata are preserved. See the processing limits below. |
| Distribution | Desktop preview archives include fonts and notices; the extracted macOS arm64 bundle passes startup independently of the build directory. Windows/Linux archive checks are in CI. Mobile artifacts remain unsigned, and signing, update behavior and accessibility remain to be completed and verified. |

The six-platform objective is not satisfied by compilation on one host. Final
acceptance requires platform builds and runtime checks, editing/formatting
parity, safe legacy migration, persistent browser saves, and usable Zotero
workflows. Desktop-only access to a running Zotero instance or its private
database must be exposed honestly; mobile/browser users need an import workflow.

Build details and reproducible platform checks:

- [Browser](platform/web/README.md)
- [Android](platform/android/README.md)
- [iOS](platform/ios/README.md)

The checkpoint at commit `8edc978de1dfedb09937dd569417600992444f29` passed all
eight desktop, sanitizer, browser, Android and iOS jobs in
[application run 43686573923](https://github.com/banana815/editor/actions/runs/43686573923),
plus all nine [citation processor jobs](https://github.com/banana815/editor/actions/runs/43686573919).
Android and iOS results include a success marker from the C application and a
complete rendered screenshot. This is evidence for that commit's startup;
later feature changes need their own checks, and startup alone does not verify
complete mobile usability or feature parity.

The **文献** button opens the library panel. Import CSL JSON on any platform,
or select a SQLite database. Desktop SQLite reads use the original path and a
read-only transaction so committed WAL data remains visible. Browser/mobile
single-file SQLite imports use a bounded, read-only memory snapshot and reject
WAL-mode main files because their separate journal may contain newer data;
export CSL JSON or a standalone SQLite backup in that case. Failed imports
retain the current library and note. Select a document, set page/excerpt, then
insert; use the current-citation view to edit it. Insertion and citation edits
update the bibliography in the same undo transaction. Deleting or moving a
citation recalculates numbering and disambiguation. The style button cycles
**APA 7**, **IEEE 2023** and **GB/T 7714-2015** and persists that choice in the
note, including undo/redo. **更新参考文献** explicitly rebuilds the revision.

The processing implementation and profile resources are C and embedded data;
no JavaScript processor or interpreter runs citation logic. Native and browser
builds use the same pipeline. Formatting retains italic/bold/underline,
superscript/subscript, bibliography columns, hanging indentation and spacing.
Rendered cards remain atomic editor selections. User quotations are displayed
separately and do not become CSL locators or note numbers.

An embedded `cslJson` snapshot is authoritative. A legacy citation without one
may use a unique exact match from the imported library; author/year display
strings are never turned into invented structured metadata. Conflicting
snapshots for one source cause a visible error and leave the document unchanged.
Ordinary prose in an unprocessable legacy note remains editable. The startup
sequence restores the library before processing the first note.

Legacy reference lists can contain independently selected items with no body
citation. Such unmatched entries are retained and displayed as “旧存档” using
their stored text and a bounded, controlled HTML subset. Unsupported stored
formatting falls back to readable text with a diagnostic. This is archival
display, not newly computed citation output; processing still reports when a
list needs migration. Opening a legacy note never deletes its unmatched items.

A section marked `bibliographyMode: "citations"` declares ordinary entries
derived from actual body citations. New explicit reading lists instead store
`bibliographyMode: "selected"` with complete source attributes in
`selectedItemsJson`. The C processor regenerates the union of selected and cited
sources, preserving unknown source attributes. Removing a body citation leaves
an explicitly selected source in the bibliography. An empty selected set removes
only the explicit selection, retaining body-cited sources. Unknown metadata or
conflicting snapshots that cannot be merged cause an atomic failure. Unmanaged
legacy entries are not silently converted into complete CSL sources.

`cslRenderJson` stores versioned controlled runs and bibliography rows, bound to
the complete source order, style/locale pins and a SHA-256 consistency digest.
The digest is not authentication: opening a document always regenerates output
from source data. Current prose is included in each save/export snapshot.
HTML interchange preserves those strings and root profile settings as escaped
attributes; it is editable interchange, not a promise of a print-ready HTML
publication. JSON preserves additional metadata that HTML cannot represent.

The [C processor documentation](csl/README.md) and
[document support boundaries](csl/DOCUMENT.md) describe the supported subset.
These fixed profiles and representative tests do not establish full CSL or
APA/IEEE/GB conformance. Unsupported active constructs produce explicit errors,
with no approximate formatter fallback. Default Unicode collation has no CLDR
language tailoring. Rich display currently reports unsupported small caps,
light/oblique styles and bidirectional citation text rather than dropping those
format flags. SQLite metadata interpretation limits below also remain.

The imported library is cached only in the application's own
`.notelab-library/library.json` beneath its notes directory. Restart restores
items, collections and CSL metadata. No external Zotero directory is scanned
automatically. A damaged cache remains untouched, with a visible warning;
failed saves retain the imported library in memory and offer a retry. Browser
success is reported only after the persistent-storage flush completes.

SQLite field mappings follow Zotero data schema version 45 at commit
`b86c79b56479cadac3288e1f122cf34ef04e8809`; `tools/generate_zotero_mapping.py`
regenerates the C lookup data from that schema. Raw fields/creator metadata are
retained in the generated CSL object's `custom.zotero` property. Advanced date
interpretation, name particles and CSL overrides in Zotero's Extra field still
need compatibility work.

Zotero's multipart date prefixes preserve year-only and year/month precision;
explicit ISO date intervals in the original date text retain both endpoints.
The importer keeps the original SQLite field alongside the structured date.

The SQLite importer is also tested as actual WebAssembly code, including
modern/legacy database fixtures and failure rollback:

```sh
# After activating Emscripten; '/' here is the WASM in-memory filesystem root.
emcmake cmake -S c-editor -B c-editor/build-wasm-tests \
  -DEDITOR_BUILD_APP=OFF -DBUILD_TESTING=ON
cmake --build c-editor/build-wasm-tests --target test_zotero --parallel 4
node c-editor/build-wasm-tests/test_zotero.js /
```

## Platform references

- [SDL CMake guide](https://wiki.libsdl.org/SDL3/README-cmake)
- [SDL Android integration](https://wiki.libsdl.org/SDL3/README-android)
- [SDL iOS integration](https://wiki.libsdl.org/SDL3/README-ios)
- [SDL browser integration](https://wiki.libsdl.org/SDL3/README-emscripten)
- [Emscripten persistent filesystems](https://emscripten.org/docs/api_reference/Filesystem-API.html)

These documents describe toolkit capabilities, not proof that this application's
six-platform acceptance checks have passed.
