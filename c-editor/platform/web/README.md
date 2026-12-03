# Browser build and verification

The browser application uses the same C document/storage code as the native
application. Emscripten produces `notelab.html`, `notelab.js`, `notelab.wasm` and
`notelab.data`; serve these alongside `THIRD_PARTY.md` and the `licenses/`
directory from the build output. The data file contains the licensed Noto CJK
and monochrome Noto Emoji fonts and dependency notices. The ordinary notice
files can also be opened directly on the website without inspecting WASM.
Node is needed only for the integration test.

```sh
# Activate an installed Emscripten SDK first; verified locally with 4.0.14.
source /path/to/emsdk/emsdk_env.sh
emcmake cmake -S c-editor -B c-editor/build-web \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build c-editor/build-web --target notelab --parallel 4
python3 -m http.server 8000 --directory c-editor/build-web
# Open http://localhost:8000/notelab.html
```

Use HTTP(S), not `file://`. Notes are stored in IndexedDB for the current origin;
changing the protocol, hostname or port creates a different storage location.
Clearing browser site data removes those notes. Export JSON for a portable copy.
The imported library is stored in the same origin's private
`/notes/.notelab-library/library.json` cache. Startup restores this cache without
reopening the selected source file. A malformed cache is preserved with a
warning; notes remain available, and the empty library is not written over it.

The shell mounts `/notes` and completes an initial IndexedDB read before the C
application starts. A read error leaves an explicit error message and prevents
an empty workspace from starting. Later saves remain marked unsaved until the
IndexedDB callback succeeds. Pending or failed saves, including text queued before the next frame, trigger
the standard browser navigation warning where supported. Canceling the warning
keeps the C application running.

A native textarea supplies text, IME composition and mobile keyboard input to
the canvas editor. Its events share SDL's event queue with physical keys so
rapid typing, selection movement and filename confirmation retain their order.
Only committed text enters the document; IME preedit is temporary. Clicking or
tapping the editing area focuses the textarea within a browser gesture.
Quick Open uses the same textarea. Tap **切换** to type a title, then tap a
result to open it. If a software keyboard reduces the visible part of the
canvas, the title field and scrollable results fit in that space. Selecting
another article waits for the current save to finish. Escape cancels the
switch while the save continues.

With the writing canvas focused, Ctrl/Cmd+`[` and Ctrl/Cmd+`]` move through
visits to articles within the current page. On a phone, use the **后退** and
**前进** buttons in **切换**. A requested switch waits for IndexedDB to finish
saving. Esc cancels the switch and leaves the save running.

The browser also restores this workspace's manuscript font size, theme,
paragraph focus, current-line marker and typewriter settings from IndexedDB.
Choose **工具 → 文章 → 当前行标记** or use the writing options in focus mode.
Changing these display settings keeps article and publication content intact.

Tap **工具** to open the command palette over the article. Select **文字**,
**段落**, **编辑**, **文章** or **发布**, then tap a command. Swipe the command
list to reach lower rows in a short window. The palette keeps the article's
selection and scroll position. With the canvas focused, Ctrl/Cmd+Shift+T
toggles the palette, Tab and Shift+Tab switch groups, and the arrow keys
move between commands. Enter or Space runs a command. Escape or a tap
outside closes the palette.

With the canvas focused, Ctrl/Cmd+Shift+O opens **大纲**. The highlighted
heading follows the caret while writing and the top passage while reading.
Swipe to scroll the outline, tap an arrow to fold or expand, or tap a title
to jump. Dragging the right-hand handle moves the section in the article.
The arrow keys navigate the heading tree and Enter jumps. Escape returns to
writing and leaves a side-by-side outline visible. When the outline overlays
the page, including in focus mode, Escape closes the drawer and preserves the
original selection and passage.
On a touch screen, **写作选项 → 文章大纲** opens the drawer in focus mode.
Browsing and folding are local view state.

The reading position is checkpointed in IndexedDB after a short pause or
when switching articles. Position-only writes share the filesystem queue and
allow navigation to continue during a flush. On reload the editor can restore
both a text selection and a passage scrolled into view above or below it.
The canvas keeps its CSS viewport size on high-density screens while SDL uses
a larger backing buffer. A 390×844 viewport at device pixel ratio 3 has a
1170×2532 buffer. Text uses the output's pixel density up to 3×, including
fractional desktop scaling. Line breaks, toolbar clicks, caret hit tests and
IME placement use the same logical coordinates across displays. Moving the
window between displays updates the backing buffer without reloading the note.

The browser file chooser reads only explicitly selected files, with a 128 MiB
limit checked before reading. Cancellation and failed reads leave the loaded
library intact. CSL JSON retains its original item metadata for citation
snapshots. SQLite import reads a complete database snapshot in memory; a
WAL-mode main file is rejected because its missing journal may contain newer
records. Use a complete standalone backup or CSL JSON export in that case.
The C processor formats citations and bibliographies from source snapshots using
pinned APA 7, IEEE 2023 and GB/T 7714-2015 numeric CSL profiles. It reports an
error if formatting requires an unsupported CSL construct.
The sidebar's import button also accepts old JSON/HTML notes and text files.
Validated notes become new JSON copies, retaining formatting and citation
metadata. Duplicate names receive a numbered suffix instead of replacing an
existing note. `.txt` is treated as literal text, including angle brackets;
invalid JSON and binary input are rejected before creating a note.

## Reproducible integration check

```sh
# Node 22+ with built-in WebSocket and Chromium/Chrome must be installed.
node c-editor/tests/test_browser.mjs c-editor/build-web /path/to/chromium
# Or set CHROME_BIN. macOS defaults to the standard Google Chrome location.
```

The check starts a temporary local server and an isolated browser profile,
creates its own test note, then removes the profile. It exercises the compiled
WebAssembly application and real IndexedDB, including Unicode filenames/text,
IME commit/cancel, physical and software input, saves while editing, injected
storage failures and retry, canceled navigation, reload recovery, a narrow
viewport, downloaded JSON contents and clipboard failures. The default check
uses real DOM ClipboardEvents with a private DataTransfer object and leaves the
operating-system clipboard untouched. On a disposable CI runner only, set
`EDITOR_TEST_SYSTEM_CLIPBOARD=1` to also exercise native keyboard copy/cut/paste
and read back the known fixture through the Clipboard API. That opt-in check
overwrites the clipboard with test text before reading it.
Additional checks exercise a DPR 3 mobile viewport, actual file-chooser and
FileReader input, failed/oversized/invalid imports, library search, citation
pages and multiline quotations, metadata editing with undo/redo, bibliography
updates across all three pinned styles, and reload followed by JSON export. It also
checks cached-library recovery, preservation of malformed cache bytes, actual
JSON/legacy HTML/TXT note import, duplicate-name protection, and directly
fetchable third-party notices and license provenance.
Screenshots are written to the build directory as `browser-validation.png`,
`browser-mobile-validation.png`, `browser-emoji-validation.png` and
`browser-emoji-bold-validation.png`, plus `browser-hidpi-validation.png` and
`browser-citation-validation.png`. Cache/import evidence is captured in
`browser-library-invalid-cache.png` and `browser-document-import-validation.png`.
Emoji screenshots must be inspected for
actual glyph/ZWJ rendering; byte-preservation assertions alone cannot prove
font rendering. The integrated checks passed locally with
Emscripten 4.0.14 and Chrome 157.0.8103.79 on macOS.

The Web workflow also runs the compiled application in headless Firefox, using
its built-in WebDriver BiDi endpoint and a temporary browser profile. To run
the same input and persistence checks locally with Node 22+:

```sh
node c-editor/tests/test_browser_firefox.mjs c-editor/build-web "$(command -v firefox)"
```

On Ubuntu 24.04, install `webkit2gtk-driver`, `xvfb` and `xauth` to run
the same manuscript checks in WebKitGTK's MiniBrowser:

```sh
dbus-run-session -- xvfb-run -a -s '-screen 0 1280x900x24' \
  node c-editor/tests/test_browser_webkit.mjs c-editor/build-web "$(command -v WebKitWebDriver)"
```

Both suites create a Unicode-named article with keypad Enter, write paragraphs
with both Enter keys, wait for IndexedDB, reload, and replace a selection in
the restored article. They then create H1 and H2 headings with Markdown input,
search the outline with Ctrl+F, and insert text at the matched heading. Each
uses an isolated profile, checks the painted text
and saves a screenshot in the build directory as `firefox-writing-validation.png`
or `webkit-writing-validation.png`.

Safari, Android/iOS keyboard UI,
accessibility, browser quota eviction and device behavior still need platform
validation. The C rewrite's remaining feature parity work is tracked in the
main `c-editor/README.md`.

The 0.5.0 long-form suite runs against the actual compiled application:

```sh
node c-editor/tests/test_browser_longform.mjs c-editor/build-web /path/to/chromium
```

The application workflow retains the existing editing, touch and 6x-CPU library
regressions, and adds this suite after the 0.4.0 writing checks. Its screenshots
and diagnostic records use `browser-longform-*.png` and
`browser-longform-*.json`, and are uploaded even when a browser check fails.
See the current project-status evidence for results; wiring a command into CI
does not establish that it passed.

Image input uses explicitly selected/dropped files or image data in a browser
paste event; it does not fetch remote image URLs. The C code validates PNG,
JPEG or BMP data before storing a managed asset. Article packages and whole
workspace backups download as ZIP files. Restoring a workspace writes a fresh
copy within the existing persistent mount, validates it, and waits for the
activation marker's IndexedDB flush before switching the application. A failed
flush attempts to persist the previous selection and retains the original
live document. Keep the page open if that rollback itself cannot be saved.

## Bundled emoji coverage

`cmake/EmojiFont.cmake` pins the official Google Fonts Noto Emoji 3.002 binary
and verifies its SHA256 before copying it into the build. `assets/OFL-Emoji.txt`
is its SIL Open Font License. The font uses monochrome outlines; it does not
provide platform-specific colored emoji. Some flags use lettered flag artwork.

The renderer uses the emoji font as the primary font for complete emoji
clusters, with the CJK font as fallback. This is necessary because a CJK font
may itself contain zero-width joiners and otherwise split a sequence before the
emoji fallback can shape it. Derived bold/heading fonts need matching fallback
size and style as well. The actual browser screenshots verify 🙂, 👍🏽, 👩‍💻,
👨‍👩‍👧‍👦 and 🇨🇳 in normal and bold text, plus an emoji in a note filename.
This set does not establish coverage of every Unicode emoji or every input
method/device combination.


## Clipboard behavior

The web editor handles plain-text clipboard events through the browser. Copy
uses the current selection, including selections made immediately before the
shortcut. Cut first writes the exact selected text to the event's clipboard
and confirms it was accepted; an exception or silently ignored write leaves
the document intact. The temporary UTF-8 selection buffer is released on both
success and failure. Paste enters the same ordered SDL input stream as typing.
Native textarea events with multiple lines are consumed once, even when the
browser emits several input notifications for a single edit.
