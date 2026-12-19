---
paths:
  - "src/core/panel.*"
  - "src/core/settings.*"
  - "src/core/windowless.*"
  - "src/core/packages.*"
  - "src/core/sample_script.*"
  - "src/core/js_highlight.*"
  - "src/core/editor_console.*"
  - "src/core/platform*.h"
  - "src/platform/win/win_element.cpp"
  - "src/platform/win/win_dragdrop.*"
  - "src/platform/win/win_editor.*"
  - "src/platform/win/win_html_dialog.*"
  - "src/platform/win/win_input.*"
  - "src/platform/win/win_platform.cpp"
  - "src/platform/mac/mac_element.mm"
  - "tests/test_packages.cpp"
  - "tests/test_editor_console.cpp"
  - "tests/test_js_highlight.cpp"
---

# Panel host and platform windows

- **Script choice:** Windows keeps it in the element's config (per instance, in the layout); macOS
  layout elements have no config, so the global default script (`cfg_var.4876F6EE-…`) is used.
  A host hands a panel its own script through `src/core/js_panel_api.h` (the original of the
  contract Panels UI vendors, see Shared conventions › Hosting): config data on Windows, the
  `script` dictionary key on macOS; such a script is never written back as the default.
- **Panel properties:** `window.GetProperty/SetProperty` live in
  `<profile>/foo_js_panel/properties/<FNV-1a of the stored script path>.json` (`sample.json` for the
  built-in one), written once after a callback that changed them. Panels running the same script
  share them; a converted theme gives each panel its own script file.
- **Portable script paths:** a script under the profile is stored as `%fb2k_profile_path%<rest>`
  (`stored_script_path` / `script_from_stored` in `settings.cpp` over `portable_path` /
  `expand_portable_path`): Windows element config, the default script `cfg_var`, and the properties
  key, so a portable install synced to another path keeps both. `load_properties` falls back to the
  old absolute-path key. `window.DPI` / `AppliedDPI` are `JsHost::dpi()`: 96 unless the *Scale
  scripts with the display DPI* toggle is on (Windows `GetDpiForWindow`; macOS stays 96, points).
- **No `SetForegroundWindow` before `TrackPopupMenu`:** on a window that isn't foreground it
  hides the menu and stops the panels painting. A right-click already makes the window
  foreground; the VM UI test clicks first (`win11-arm.sh move` + `click`) for the same reason.
- **`UIHacks.MainWindowState` on macOS:** 2 (maximized) only when the window is zoomed *and* fills
  the screen's visible frame. `NSWindow.zoomed` alone is also true for a window shrunk to its
  `contentMaxSize` (the standard frame is capped by it), and Eole's `on_size` would read that as
  maximized and leave mini mode right after entering it.
- **`UIHacks.MinSize` / `MaxSize`** clamp the main window's content area (macOS `contentRect`,
  Windows client rect, so without the frame and Panels UI's menu bar): Eole computes them from
  its own panel heights and saves the mini playlist height back, so a frame counted in would
  shrink it on every round trip. `UIWizard` (Georgia-ReBORN) is the same window control under other
  names, plus geometry through `Surface::window_rect`/`set_window_rect` (content area and the
  monitor's work area, screen coordinates from the top left) for `SetWindowSize`, `SetWindowPosition`
  and `SetWindowPositionInGrid`.
- **Theme fonts:** `Panel::reload` registers new font files in `<profile>/foo_js_panel/fonts/` for the
  process (`ui::register_font`: `AddFontResourceExW(FR_PRIVATE)` / `CTFontManagerRegisterFontsForURL`
  process scope), so the canvases of both components find them. Panels UI's import copies a theme's
  `fonts/` there (as it copies packages to `foo_spider_monkey_panel/packages`); `render_script` loads
  the same folder of its `--profile` and `themes-check` copies the theme's fonts into it. Marlett and
  Segoe Fluent Icons / MDL2 Assets are emulated in Panels UI's mac canvas (`CGCanvas::shown` maps
  Marlett's glyph letters and the Fluent code points JSP3's samples use to Unicode symbols).
- **HTML dialogs:** `utils.ShowHtmlDialog` hands `Surface::html_dialog` the page and `options.data`
  as a `DialogValue` tree (functions become indexes the platform calls back through `DialogCall`).
  Windows: MSHTML's `ShowHTMLDialogEx` (the engine SMP used), the page written next to its own file
  (so relative links work) or to %TEMP%; `dialog_html` turns `window.external.dialogArguments` into
  the dialog's `window.dialogArguments` (a `VT_ARRAY` VARIANT, so `.toArray()` works; functions are
  `IDispatch` objects) and adds a `resizeTo` shim after the X-UA-Compatible meta. macOS: a modal
  `NSPanel` with a `WKWebView` and a document-start script that defines `window.external`,
  `close` and `resizeTo` over a `jsp` message handler; a `<base>` gives relative links. Each dialog runs its own
  modal session (`beginModalSessionForWindow` + a `done` flag, ended in LIFO order) and gives the key window back:
  with `runModalForWindow`, two panels' dialogs nested and the first one's `stopModal` ended the other's session,
  leaving an orphan modal session that blocked every mouse-moved event and tooltip in the app. When no
  engine answers (Wine without Gecko) the old fallback stays: the dialog kind from the element ids
  (`btn_cancel`, `btn_later`, `input_container`, `radio_container`) through `message_box`, or Cancel
  for forms.
- **Sample copies:** *Samples* copies a sample to `<profile>/foo_js_panel/samples/` for editing, and
  `refresh_samples` (once per process, from `Panel::reload`) rewrites a copy nobody edited when the built-in
  source changes: `classify_sample_copy` (SDK-free, tested) compares the copy's hash (FNV-1a, CR ignored)
  with the current source, the hash recorded in `samples/.written` when we wrote it, and
  `kShippedBeforeRecords` (every version shipped up to 1.12.1, before the record existed, taken from the
  tags; frozen, never extended). Anything else is the user's edit and is kept.
- **Edit script:** `Surface::open_editor` (one editor window per panel, closed with it; Windows
  `win_editor.cpp` = RichEdit (see Editor colours), macOS `NSTextView` in `mac_element.mm`). Applying writes
  the file and reloads; the built-in sample is saved as `<profile>/foo_js_panel/script[-N].js`.
  The syntax check is `check_syntax()` (QuickJS compile-only, own small runtime). The script editor (not the
  properties one) has a console: `EditorHooks::evaluate` (silent, for watches) / `run` (typed lines, logged at
  INFO as `console: EXPR = RESULT`) go to `JsEngine::evaluate` (`JS_Eval` global, under the call budget, an
  exception never stops the script, `busy` while `running > 0` so a modal call is never re-entered, the value
  formatted by `__jsp.inspect`, native objects named by `native.className` with their prototype getters), and
  `console_lines` hands over the panel's buffered `console.log` lines (200 kept). QuickJS-ng has no debugger
  API (no line hooks, breakpoints or locals), hence a console + watches instead of breakpoints. The commands
  (`:watch`, `:unwatch`, `:clear`, `:help`) and the watch text are `EditorConsole` (`editor_console.cpp`,
  SDK-free, tested); each platform polls it every 500 ms. F6 switches between the code and the console.
- **foo_navidrome:** `navidrome` script object over the vendored `navidrome_library_api.h`
  (identical to Panels UI's copy). `list_albums[_v2]` blocks, so `Panel::navidrome_albums` runs it on
  a detached thread with the panel's `abort_callback` and hands the result back with
  `fb2k::inMainThread`; the engine resolves the Promise only while it's alive (`Impl::alive`).
  Artists are derived from the albums (`library_artists`). v3 adds `list_tracks` (merged into
  `fb.GetLibraryItems()`) and `artist_info` (`GetArtistInfoAsync`; `theme_patches.cpp` makes
  Eole's Biography fetch artist photos from it, since last.fm's photo pages now answer non-browser
  clients with a JS challenge).
  `GetLyricsAsync` goes through the vendored `navidrome_lyrics_api.h` (identical to Panels UI's
  copy): resolves `null` for a track `is_navidrome_track` refuses, so a script can call it for any
  track.
- **SDK exceptions vs. hosts:** an SDK call that throws (e.g. `config_object::g_get_data_bool_simple`
  throws `exception_service_not_found` for an object that doesn't exist, like
  `bool_ui_always_on_top` on macOS) must not escape `Panel`'s constructor: Panels UI swallows the
  exception from `instantiate()` and the half-built `Panel` stays in `live()`, so the next
  broadcast crashes. Host methods look services up with `g_find`/`tryGet`, and `Panel::reload`
  catches what still gets through and logs it as an ERROR.
- **State callbacks:** config flags (`config_object_notify`), DSP (`dsp_config_callback`),
  ReplayGain (`replaygain_manager_v2::add_notify`) and output (`output_manager_v2::addCallback`)
  are global services that `Panel::broadcast` to every live panel through `later`.
  `fb.AlwaysOnTop` falls back to `Surface::set_always_on_top` (NSWindow level) where foobar2000
  has no such setting, and broadcasts the callback itself. `on_main_menu(n)` comes from the
  *View › JS Panel › Script commands* group (10 commands, as SMP).
- **Playlist locks:** `SetPlaylistLockedActions` installs our own `playlist_lock` (one per
  playlist, kept in `js_locks()`, index tracked by `on_playlist_index_change`); a playlist locked
  by another component is refused. Locks aren't persisted: scripts reapply them on load, as in SMP.
- **Drag and drop:** the engine passes `DropTargetAction` as a plain JS object and reads its fields
  back; the platform asks the panel at enter/over/drop and inserts on a drop with an effect and a
  playlist through `Panel::drop_notify` (abort-guarded). Windows: `IDropTarget` per HWND +
  `ole_interaction` data objects for `DoDragDrop` and the clipboard (`win_dragdrop.cpp`). macOS
  has no SDK pasteboard format, so the view writes our own type (`subsong\tpath` lines, any scheme,
  so `navidrome://` survives) plus file URLs, and reads ours back with `metadb::handle_create`
  (the SDK's synchronous `process_locations` crashes on macOS); Finder files go through
  `process_locations_async`. `NSDraggingSession` is asynchronous, so `start_drag` pumps events
  (`nextEventMatchingMask` in `NSEventTrackingRunLoopMode` + `sendEvent`, 120 s cap) until the source's
  `endedAtPoint:operation:` and returns that operation as a `DROPEFFECT`, as Windows' modal `DoDragDrop` does.
  `make win11-arm-dragdrop` drives a real drag (`win11-arm.sh tap drag,…`); `make mac-dragdrop`
  does the same with `mac-click.sh … drag` and moves this Mac's pointer.
- **Panel fonts:** the panel menu's *Font…* (`Panel::choose_font`, an `input_box`) stores
  `Face[, px][, bold][, italic][, underline]` (`parse_font_override`, the format of Panels UI's `font.*`)
  per stored script path, like the properties, as `key\tspec` lines in `cfg_var.805DA140-…`
  (`keyed_line`/`set_keyed_line`). `Panel::ui_font` answers it before Panels UI's `get_font` and the host,
  for every kind but the console (5), and a change reloads the panels running that script, since most
  scripts read their fonts once. The `smoke` UI scenario sets it and asserts `GetFontDUI`.
- **UI colours and fonts:** the engine maps DUI and CUI kinds to `UiColour` (CUI kinds go to their DUI
  equivalents: there's no Columns UI SDK here) and keeps a dark table as the fallback. Windows asks
  the element's `ui_element_instance_callback` (`query_std_color`, `getSysColor`, `query_font_ex`);
  macOS resolves semantic `NSColor`s under the view's effective appearance and answers "Segoe UI"
  (the canvas maps it to the system font). `ui_config_callback_impl` sends
  `on_colours_changed`/`on_font_changed`; macOS also sends the first on an appearance change.
- **Editor colours:** `highlight_js` (`js_highlight.cpp`, SDK-free, tested) returns spans in UTF-16
  units. macOS paints them as `NSLayoutManager` temporary attributes (not in the undo stack); Windows'
  editor is RichEdit (`Msftedit.dll`) and paints through TOM `ITextDocument` with `tomSuspend` around
  it, only the visible lines ±40 (repainted on scroll), so big themes stay fast. RichEdit counts a line
  break as one character (CR), so the text is read with `EM_GETTEXTEX GT_DEFAULT` and CR → LF;
  Ctrl+V pastes plain text and its formatting shortcuts are swallowed.
- **Packages (.zip):** `packages.cpp` (SDK-free) over `third_party/miniz` (3.1.2, the same copy as foo_ui_panels):
  `package.json` at the top or in one folder (the shallowest), paths with `..`/absolute refused, 20 000 entries / 512 MB
  caps, id limited to `[A-Za-z0-9{}_.-]`; installs into `.<id>.partial` then renames over the old copy. Panel menu
  *Import package…* / *Export package…* (only while a package runs); `Surface::choose_file(FileChoice)` is the one
  open/save dialog (it replaced `choose_script_file`).
- **Error click:** a left click on a failed panel runs `edit_script`; `error_location(message, main, source_files())`
  picks the earliest `file:line` of a source file in the error (an `include`d one too) and the editor edits that
  file. The Windows unit tests build with `/DNOMINMAX` (`page_server.cpp` uses `std::max`).
- **Windowless panels** (`windowless.cpp`, see Shared conventions › Windowless panels):
  `WindowlessSurface` decorates a platform `Surface` anchored to the main window
  (`make_owner_surface`: menus, dialogs, window state) and sends invalidate, cursor and tooltip to
  the host; timers are `fb2k::registerTimer`. `paint` draws into the host's buffer through
  `pixels_canvas` (on Windows that canvas draws twice to recover alpha: the cost of no window).
  Keys go through `windowless_key` (`mac_key` / `char_from`, shared with the windowed element).
  `has_backdrop` makes a transparent panel skip `get_backdrop`: the buffer already holds the skin.
  Drops go through `windowless_drag` (the same `drag_event` the windowed element's `IDropTarget` /
  `NSDraggingDestination` use) and `DoDragDrop` through the owner surface (macOS `start_drag` with a
  shared `NSDraggingSource`). The pseudo-caption is `Surface::caption_drag`, which hit-tests the
  current message's position (`GetMessagePos` / `NSApp.currentEvent`), so it works from a
  forwarded click; Panels UI only takes the mouse capture when a button is still down after the
  panel handled the click, since the window-move loop has already eaten the button-up.
- Keyboard: the hosts take focus on a click (Windows `SetFocus` + `WM_GETDLGCODE` = all keys;
  macOS `makeFirstResponder`) and send `on_key_down` Windows VK codes (`mac_key_to_vk` in
  `js_api_util.h`, tested); a key the script doesn't handle goes to
  `keyboard_shortcut_manager::on_keydown_auto` (Windows) / `super keyDown` (macOS). On macOS ⌘ is
  `VK_LWIN`/`VK_RWIN` for `IsKeyPressed`, so scripts can tell ⌘A from ⌃A, and it still counts as
  `VK_CONTROL`, so Windows scripts take ⌘C as Ctrl+C (`mac_modifier_pressed`, tested). AppKit drops
  `keyUp:` for keys released while ⌘ is down, so a local `NSEventMaskKeyUp` monitor delivers those to
  the first-responder panel in its window and consumes them (returns `nil`), giving ⌘ combos their
  `on_key_up`.
- Tracks cross the SDK-free boundary as `jsp::Track` (Panel's `SdkTrack` wraps a
  `metadb_handle_ptr`); `FbMetadbHandle`/`FbMetadbHandleList` hold `TrackPtr`s. Album art:
  `Panel::album_art` (worker `album_art_manager_v2`; for the now-playing front cover first
  `now_playing_album_art_notify_manager::current()`, else it waits for that manager's notify —
  the only path that has Navidrome covers). Results go through `fb2k::inMainThread`, guarded by
  the panel's abort and the engine's `alive` token. The library tree starts from
  `fb.GetLibraryItems()` and rebuilds on the library callbacks (the library is still loading
  when a panel starts with foobar2000).
