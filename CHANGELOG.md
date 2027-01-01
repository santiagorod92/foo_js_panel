# Changelog

All notable changes to foo_js_panel (JS Panel). Versions are the `v*` git tags; the GitHub
release of each version has the downloadable `.fb2k-component`.

## [1.27.1](https://github.com/santiagorod92/foo_js_panel/compare/v1.27.0...v1.27.1) (2027-01-01)

### Changed
- The Web UI now loads cover art through a small pool of background workers instead of one request
  per cover, so opening a large album grid no longer floods a music server (such as Navidrome) with
  connections all at once.
- A script's `gdi.Image(path)` shares one decoded copy of an image across every panel that loads the
  same file, so a theme's shared backgrounds and icons are decoded once and reloads are faster.

## [1.27.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.26.0...v1.27.0) (2026-12-30)

### Added
- Preferences › Display › JS Panel shows the installed version (`Version: X.Y.Z`) under the author line, above
  the GitHub link, on Windows and macOS.

## [1.26.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.25.0...v1.26.0) (2026-12-30)

### Added
- Preferences › Display › JS Panel › General sets the default font and size (in points) that
  scripts get from `window.GetFontDUI`/`GetFontCUI`. Left blank, it's foobar2000's (Segoe UI 9 pt
  on Windows, the system font on macOS). The panel's own **Font…** and a Panels UI skin's fonts
  still come first.

### Fixed
- A font a script names that isn't installed draws with the default font, and icon faces with an
  installed symbol font, so the text and icons of a theme made on Windows still show on macOS and
  on Linux with Wine.

### Changed
- The samples, the error screen and the `ui` module's buttons use the default font instead of Segoe UI.

## [1.25.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.24.0...v1.25.0) (2026-12-29)

### Added
- Preferences › Display › JS Panel › Web UI shows a picture of the chosen template: the template's
  own `preview.png` (or `screenshot.png`, `.jpg` too), or a capture taken the first time it is shown.

### Fixed
- The Web UI no longer reloads the page each time WebView2 restarts its graphics process: the page
  keeps its state, and a load in progress isn't cut off.
- The notice shown when the WebView2 Runtime is missing is larger and centred.
- On Linux with Wine, the Web UI starts in a few seconds instead of staying dark while WebView2
  restarts its graphics process, and the page can use the graphics card.
- On Linux with Wine, the progress bar no longer jumps back and forth and rows no longer flicker.
- On Linux with Wine, the mouse pointer goes back to normal after it crosses a window edge.

## [1.24.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.23.0...v1.24.0) (2026-12-29)

### Highlights
- **Updates install themselves.** Once a day, shortly after foobar2000 starts, the component
  looks for new releases of Panels UI, JS Panel and Navidrome (the ones you have installed),
  shows what changed and, if you say yes, downloads them, checks their SHA-256 checksum and has
  foobar2000 install them when it restarts, on Windows and macOS. *View › JS Panel › Check for
  updates...*, or the button of the same name in the Diagnostics tab of Preferences › Display ›
  JS Panel, checks right away; *Check for updates automatically* turns the daily check off.

## [1.23.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.22.0...v1.23.0) (2026-12-27)

### Highlights
- **Install from the author.** Right-click a panel › *Install from the author* to download Library
  Tree, Playlist Manager, World Map, Find & Play or Georgia-ReBORN straight from its author's GitHub,
  fonts included, and run it in that panel. No copying folders or installing fonts by hand.
- **A clearer script error.** A script that stops on an error now names the file and line and has
  buttons to edit it at that line, reload it or copy the details for a bug report.

### Added
- regorxxx's scripts (Library Tree, Playlist Manager, World Map) get the JSplitter extras they check
  for: `utils.LoadFont` (their icon fonts load by themselves), `utils.MD5`, `utils.CRC32`,
  `utils.GetFolderSizeAsync` / `GetFolderSizeAsyncV2`, `utils.IsOS64Bit`, `window.IsFocused` and
  `window.IsUnload`.
- *Copy error details* in the panel's right-click menu while its script is stopped on an error.

### Fixed
- 32-bit foobar2000 no longer writes a crash report when it closes with Gatefold running: menus
  Gatefold had built were released after foobar2000 had shut down.
- On macOS, fonts that Windows knows by their family name (such as Georgia-ReBORN's *HelveticaNeueLT
  Pro 65 Md*) are now found once installed, and a font a script installs while running is used
  right away instead of the fallback.
- regorxxx's scripts no longer say they need Spider Monkey Panel 1.6.1 or JSplitter.
- A script that adds an API it finds missing (a polyfill) no longer lists that API as missing.

## [1.22.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.21.0...v1.22.0) (2026-12-26)

### Added
- **Web UI: Gatefold's playback speed.** The *Sound* panel's speed card now works on macOS and
  Windows, from 0.5× to 2×, keeping the pitch (time-stretch) or not (varispeed). The first change
  adds *JS Panel playback speed* to foobar2000's DSP chain.
- **Web UI: Gatefold's tray icon.** Its icon and menu show in the notification area on Windows and
  in the menu bar on macOS, and Gatefold can hide its window there when it's minimized or closed.
- **Web UI: taskbar and Dock.** Gatefold's buttons in the taskbar thumbnail and its progress on the
  taskbar button work on Windows; on macOS the progress shows on the Dock icon.
- **Web UI: Mica and acrylic.** Gatefold's window backdrops work on Windows 11; on macOS they make
  the window translucent.
- **Web UI: foobar2000's keyboard shortcuts** work while Gatefold has the focus, and Gatefold's
  *Exit* and *Restart* close or restart foobar2000.

### Fixed
- Gatefold 2.8 no longer freezes half-drawn on macOS: its spectrum analyzer asks the browser for its canvas
  size in device pixels, which macOS's WebKit refuses, and that stopped the whole interface from
  starting. JS Panel now answers that request with the size in points instead.

## [1.21.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.20.0...v1.21.0) (2026-12-22)

### Added
- **Web UI: Gatefold follows library changes track by track.** When a file is added, removed or
  retagged, or a play count changes, Gatefold now gets just those tracks instead of reading the
  whole library again, so a big library stays quick while you play.
- **Web UI: Gatefold's equalizer.** The *Sound* panel's equalizer now works on macOS and Windows:
  the 10-band graphic one with Gatefold's presets, and the parametric one (bells, shelves, low and
  high cuts) with auto gain. Switching it on adds *JS Panel equalizer* to foobar2000's DSP chain;
  switched off, it leaves the sound untouched.
- **Web UI: battery and Low Power Mode.** Gatefold now knows when the computer runs on battery or in
  Low Power Mode (battery saver on Windows) and lowers its animation rate, as its own component does.

### Fixed
- Gatefold no longer waits about ten seconds after starting before it fills its library views and
  *Recently added*: the Navidrome library now loads as the Web UI starts, before the page asks for it,
  instead of arriving a moment later and making Gatefold hold its background work.
- Gatefold's *Sound* panel no longer offers its Windows installer for playback speed on macOS: the
  speed card is hidden where JS Panel can't change the speed.
- Gatefold's library list no longer repeats tracks in a library of more than 25,000 tracks: reading
  it in parts now starts each part where the previous one ended.

## [1.20.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.19.0...v1.20.0) (2026-12-19)

### Added
- **A font and size for each panel.** The panel menu's new **Font…** takes a face, a size in pixels
  and bold, italic or underline (`Segoe UI, 16`). The script then gets that font from
  `window.GetFontDUI` / `GetFontCUI`, ahead of the layout's and the system's, so a playlist or
  library panel can have bigger text without zooming the whole window. Leaving it empty goes back
  to the default.

## [1.19.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.18.3...v1.19.0) (2026-12-16)

### Added
- **Web UI: Gatefold 2.6's playlist editing.** Replacing a playlist in one step, undoing a removal
  from its toast, and putting tracks whose files moved back in their playlists (Gatefold's *Relink*)
  now work, and Gatefold's *Roll back* knows whether a previous version is there.

### Fixed
- Gatefold 2.6 no longer says its component is older than the interface and offers its Windows
  installer: JS Panel now speaks the level of Gatefold's API that 2.6 asks for (its *About* shows
  2.6.0 as the component's API level).
- Gatefold's *Live spectrum* seek bar and the spectrum and VU meters under the track move with the
  music again: they stayed flat because the live audio Gatefold reads them from never reached the
  page.

## [1.18.3](https://github.com/santiagorod92/foo_js_panel/compare/v1.18.2...v1.18.3) (2026-12-16)

### Changed
- **Web UI (Gatefold) opens faster.** The template's files are revalidated instead of downloaded
  again at every start, and album art of streamed tracks (Navidrome) is kept, already resized, so the
  album grid doesn't ask the server for every cover again.

### Fixed
- Navidrome tracks that aren't in the Media Library were never seen as library tracks by
  `fb.IsMetadbInMediaLibrary`, `fb.GetLibraryRelativePath` and the Web UI's `inLibrary`.
- Web UI: rating a Navidrome track from a template now sets the rating on the server instead of
  failing to write the file.

## [1.18.2](https://github.com/santiagorod92/foo_js_panel/compare/v1.18.1...v1.18.2) (2026-12-16)

### Fixed
- **No duplicate Navidrome tracks with the server in the Media Library** (foobar2000 2.26.4 or newer,
  foo_navidrome 1.50 or newer): when the Media Library has a `navidrome://` folder,
  `fb.GetLibraryItems()` and the Web UI templates (Gatefold) use only the library's copy instead
  of also adding the server's tracks, which doubled the library. The server's list also waits for
  the Media Library to finish loading, so it is no longer announced twice at startup.

## [1.18.1](https://github.com/santiagorod92/foo_js_panel/compare/v1.18.0...v1.18.1) (2026-12-16)

### Fixed
- Web UI (Gatefold): skipping through streamed tracks (Navidrome and other remote files) no longer
  slows playback down. Drawing a track's waveform means reading the whole file, and each skip used to
  start another full download that kept running after the track had changed, so on a slow connection
  several of them competed with the song that was playing. Now a new track cancels the previous
  waveform still being read, and two requests for the same track share one read.

## [1.18.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.17.3...v1.18.0) (2026-12-16)

### Highlights
- **Web Panel**: the Web UI template (an HTML page, Gatefold included) can now sit in a layout as a
  panel next to the others, in the Default UI, Columns UI or Panels UI (`$panel(<name>,Web Panel,…)`),
  instead of taking over the whole window.
- Waveforms and web requests are cached: a track's waveform is decoded once and comes back at once
  afterwards, even after a restart, and repeated web requests are answered from disk while the
  server says they're still fresh.
- A script error painted in a panel is clickable: it opens the editor at the failing line, in the
  file that failed, even when that's a file the script `include`s.

### Added
- *Web Panel* layout element (Windows and macOS) showing the Web UI template inside the layout.
- Waveform cache (`foo_js_panel/cache/waveforms`) shared by `utils.GetWaveformAsync`,
  `GetWaveformAsyncV2` and the Web UI's waveform calls; a file that changes is decoded again.
- HTTP cache (`foo_js_panel/cache/http`) for `fetch`, XMLHTTP, `utils.HTTPRequestAsync` and the Web
  UI's `net.fetch`: plain GET requests whose answer allows caching (`Cache-Control: max-age`,
  `Expires`) are served from it until they expire.
- The Web UI reloads when a file of its template changes (with *Reload scripts when their files
  change* on), so a template can be edited in any editor and seen at once.
- *Copy Diagnostics* lists the slowest Web UI calls (count, total, average, slowest).
- Gatefold: `tags.write` writes ReplayGain values and clears them with `clearReplayGain`.

### Fixed
- Web UI on macOS: a template update (Gatefold's own updater, its rollback, or a template file
  edited in Preferences or through the MCP) now shows the new version as soon as the page reloads,
  without restarting foobar2000. WebKit kept serving the previous version's preloaded scripts from
  its cache.
- Web UI on macOS: ⌘ shortcuts reach the page as Ctrl ones (⌘F, ⌘A…), as Windows templates expect.

## [1.17.3](https://github.com/santiagorod92/foo_js_panel/compare/v1.17.2...v1.17.3) (2026-12-10)

### Fixed
- `utils.GetWaveformAsync` works like JSplitter's, which had it first: it resolves to a
  `Float32Array` of averaged peaks and takes `start`, `duration` and an `on_progress` callback
  (return `false` to cancel), so scripts written for JSplitter, like Not-A-Waveform-Seekbar-SMP,
  read the waveform JS Panel gives them. The previous `{ peaks, rms }` result is now
  `utils.GetWaveformAsyncV2`, with the same arguments. The built-in Waveform seekbar sample uses it;
  an edited copy of that sample needs `GetWaveformAsync` renamed to `GetWaveformAsyncV2`.

## [1.17.2](https://github.com/santiagorod92/foo_js_panel/compare/v1.17.1...v1.17.2) (2026-12-10)

### Changed
- `window.Parent` answers `foo_js_panel` again instead of pretending to be Spider Monkey Panel,
  and playlists locked with `plman.SetPlaylistLockedActions` carry the same name, as SMP does with
  its own. regorxxx's scripts recognise JS Panel from their next release on; older releases show
  their "This script requires…" notice on load.

## [1.17.1](https://github.com/santiagorod92/foo_js_panel/compare/v1.17.0...v1.17.1) (2026-12-10)

### Fixed
- Web UI: Gatefold's YouTube videos play. YouTube refused them with error 153 because the page had
  no web address; it's now served from `https://foo-ui-webview2.local/` on Windows and from
  `http://127.0.0.1:41790/` on macOS (only to JS Panel's own window, while the Web UI is open). The
  theme's saved settings move along on the first start.

## [1.17.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.16.1...v1.17.0) (2026-12-10)

### Highlights
- JS Panel has its own page in *Preferences › Display › JS Panel*, with a **Code** tab that edits
  the Web UI template's files (Gatefold and other web themes) and every open panel's scripts,
  including the files they `include`, right inside foobar2000.
- Connecting an AI assistant is one click: the page's **MCP** tab copies the ready-to-paste command for
  Claude Code, Codex, Gemini CLI, Cursor, VS Code or Claude Desktop.

### Added
- Preferences page with four tabs: **General** (reload on file changes, DPI scaling, Navidrome
  tracks in the library), **Web UI** (choose or install a template, open its folder), **Code**
  (pick a file, edit it, Save / Revert; JavaScript is syntax-checked before it's written, the
  Web UI or the panels that use the file reload, line endings and BOM are kept, and the first save
  keeps the original in `foo_js_panel/backups`) and **Diagnostics** (verbose logging, Copy
  Diagnostics, the log file, report an issue). *View › JS Panel › Preferences...* opens it, so it's
  reachable from the Web UI too, where right-clicking belongs to the page.
- An **MCP** tab: turn the server on or off, see its address, the token masked with an eye button to
  show it and *New token*, and **Copy command** for Claude Code, Codex, Gemini CLI, Cursor, VS Code
  or Claude Desktop with the token filled in.

### Fixed
- Windows: *View › JS Panel › Web UI template...* and *Install Web UI template...* were hidden.
- A Web UI template copied into `webview-ui` by hand is found without restarting foobar2000.

## [1.16.1](https://github.com/santiagorod92/foo_js_panel/compare/v1.16.0...v1.16.1) (2026-12-09)

### Fixed
- regorxxx's scripts (Library Tree SMP, Playlist Manager, World Map) found their own folder and
  load completely: `include` throws Spider Monkey Panel's error message, which they read to know
  where they're installed, `window.ScriptInfo.Path` gives the main script's file (as JSplitter
  does), and `window.Parent` answers `foo_spider_monkey_panel`, so they no longer show the
  "This script requires…" popup on every load.
- `Intl.Collator` (and `DateTimeFormat`, `NumberFormat`) have `supportedLocalesOf`: Library Tree
  SMP stopped while loading without it.

### Changed
- README: Library Tree points to regorxxx's maintained version and Biography to his current
  release on Hydrogenaudio.

## [1.16.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.15.0...v1.16.0) (2026-12-09)

### Highlights
- The Web UI comes to Windows: Gatefold 1.x and 2.x and other foo_ui_webview2 themes run in JS Panel
  on Windows x64, ARM64 and 32-bit foobar2000 (WebView2), with the same template installer as on
  macOS.
- AI assistants can work on web themes too: the MCP server sees, runs JS in and edits the Web UI's
  template on both platforms.

### Added
- Web UI (JS Panel) user interface on Windows over the Microsoft Edge WebView2 Runtime, with both
  `window.fb2k` and `window.gf`: artwork, PCM and spectrum, popup windows, file drops, dialogs, menus,
  zoom, full screen and always on top. Gatefold 2.x gets its own frame: its bar moves the window (a
  double click maximizes it) and its minimize, maximize and close buttons work.
- Without the WebView2 Runtime the window says so and links to Microsoft's installer.
- MCP server: tools for the Web UI, on Windows and macOS. `list_web_windows`, `web_screenshot`,
  `web_evaluate` (JS in the page), `web_console`, `web_call` (a Web UI method) and `web_reload`;
  `read_file` / `edit_file` / `write_file` reach the template's folder and reload its windows, and
  `get_api_reference` topic `web` lists every Web UI method.

### Changed
- On Windows, the first start after updating shows foobar2000's *New user interface module(s) found*
  once, because JS Panel now brings the Web UI: keep the interface it has selected (your current one).

## [1.15.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.14.0...v1.15.0) (2026-12-09)

### Highlights
- Web UI: foobar2000's whole window can be a web page, and Gatefold, until now Windows only, runs
  on macOS, versions 1.x and 2.x. *View › JS Panel › Install Web UI template…* takes its zip, then
  choose **Web UI (JS Panel)** in *Preferences › Display*. The Windows version comes next.

### Added
- Web UI (JS Panel) user interface on macOS (WebKit) with both web-theme APIs: foo_ui_webview2's
  `window.fb2k` and Gatefold 2.x's `window.gf` (playback, playlists, queue, library, artwork, lyrics,
  tags, menus, output, ReplayGain, DSP presets, files, dialogs, HTTP, spectrum, waveforms, PCM, popup
  windows, zoom), tracks from foo_navidrome in its library, the page's console and errors in
  `foo_js_panel.log`.
- *View › JS Panel › Install Web UI template…* unpacks a theme's zip into `webview-ui/` and selects
  it; *Web UI template…* picks among several.
- Gatefold 2.x updates itself in the Web UI: its *Update* installs the new release over the template,
  and *Roll back* puts the previous one back.
- On macOS Gatefold 2.x has no system title bar: its own bar moves the window, its Windows buttons
  are hidden and the traffic lights sit at its left; the green button keeps its sidebar.

## [1.14.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.13.0...v1.14.0) (2026-12-08)

### Highlights
- AI assistants can build your panels: JS Panel has a built-in MCP server (*View › JS Panel › MCP
  server*), so Claude, Cursor, VS Code and other MCP clients can read and write a panel's script, see
  a screenshot of it, click it, read its errors and look up the API, in the running foobar2000. With
  Panels UI's own MCP server (1.29.0) next to it, an assistant can work on a whole theme.

### Added
- MCP server, off by default: local connections only, a token on every request, *Copy client setup*
  for Claude Code, Claude Desktop, Cursor and VS Code, and *New token*. Tools: `list_panels`,
  `get_panel_script`, `set_panel_script`, `screenshot_panel`, `send_mouse`, `evaluate`, `get_console`,
  `reload_panel`, `get_api_reference`, `get_samples`, `check_script`, `read_log`, `get_diagnostics`, and
  for themes made of several files `list_files`, `read_file`, `search_files`, `edit_file` (a unique piece
  of text replaced; the panels using the file reload) and `write_file`.

## [1.13.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.12.2...v1.13.0) (2026-12-04)

### Highlights
- New samples: **Waveform seekbar** (the playing track's waveform, click to seek) and **Lyrics**
  (synced `.lrc` files, tags or Navidrome, following the playback).
- regorxxx's Playlist Manager and World Map run: Spider Monkey Panel's `docs` helper files are now
  built in.
- Writing scripts: Ctrl+Space completes names in the script editor, and *View › JS Panel › Write API
  typings for code editors* gives VS Code autocompletion.

### Added
- `utils.GetWaveformAsync(handle, points)`: a track's peaks and RMS, decoded in the background.
- `fb.RegisterMainMenuCommand` / `UnregisterMainMenuCommand` and `on_main_menu_dynamic`, as in Spider
  Monkey Panel 1.6: a panel's own commands under *View › JS Panel › Panel commands*, which can get
  keyboard shortcuts. `fb.RunMainMenuCommand` also runs commands other components add on the fly.
- `import { Scrollbar, Slider, Button } from 'jsp:ui'`: a small built-in widget library.
- Panel menu › *Import package…* installs a Spider Monkey Panel package `.zip`; *Export package…* zips
  the running package.
- `include(fb.ComponentPath + 'docs\\Flags.js')`, `Helpers.js` and `Codepages.js` work without the
  files: JS Panel has Spider Monkey Panel's copies built in.
- `window.DPI`, `utils.GetClipboardText` / `SetClipboardText`, `CreateFolder` and `RenamePath` for
  every script, not only JScript Panel 3 ones; `window.DrawMode` reads 0.

### Fixed
- A `setTimeout` callback runs with the global object as `this`, as in Spider Monkey Panel and
  browsers: Playlist Manager stopped on `setTimeout(this.checkPanelNames, …)`.
- `FbProfiler` is a constructor of its own, so a script that wraps both it and `fb.CreateProfiler`
  no longer recurses until the stack runs out.

## [1.12.2](https://github.com/santiagorod92/foo_js_panel/compare/v1.12.1...v1.12.2) (2026-12-02)

### Fixed
- *Samples*: a sample copied to `<profile>/foo_js_panel/samples/` by an earlier version is now
  updated when JS Panel ships a newer one, so fixes reach it (1.12.1's *Follow the selected track*
  fix never reached a Text display picked on 1.12.0). A sample you edited is kept as it is.

## [1.12.1](https://github.com/santiagorod92/foo_js_panel/compare/v1.12.0...v1.12.1) (2026-12-02)

### Fixed
- *Samples › Text display*: *Follow the selected track* follows foobar2000's selection wherever it
  was made (Album List, Facets, Library Search…), not only the playlist's focused track.

## [1.12.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.11.1...v1.12.0) (2026-11-30)

### Added
- *Samples › Text display*: the playing or selected track's tags (comments, credits, lyrics…)
  through your own title formatting, wrapped to the panel, empty lines kept, with a scrollbar you can
  drag as well as the mouse wheel. Right-click › *Edit text…* opens its title formatting in the
  editor; Shift+right-click shows the JS Panel menu.

## [1.11.1](https://github.com/santiagorod92/foo_js_panel/compare/v1.11.0...v1.11.1) (2026-11-30)

### Fixed
- JScript Panel 3's Text Display and Album Art samples no longer stop with "cannot read property
  'length' of undefined" when the track has album art: images now have JScript Panel 3's `Path`
  (the album art file, or the track for embedded art).
- `metadb.Path` is the path as shown (`C:\Music\a.flac`), as in Spider Monkey Panel and JScript
  Panel 3, so `utils.IsFile(handle.Path)` works; `RawPath` keeps foobar2000's `file://` form.
- `on_get_album_art_done`'s `path` argument and `utils.GetAlbumArtAsyncV2`'s `path` now name the
  album art file instead of being empty.

## [1.11.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.10.2...v1.11.0) (2026-11-26)

### Added
- `navidrome.GetLyricsAsync(handle)`: a Navidrome track's lyrics from your server, as
  `{ Synced, Lines: [{ Time, Text }] }` (`Time` in ms), or `null` for any other track or when the
  server has none.
- `on_panelsui_panel_changed(name, visible, x, y, w, h)`: Panels UI (1.28.0 or later) tells every
  script when one of the skin's panels is shown, hidden or moved, in skin units like
  `panelsui.GetPanelRect`.
- Wil-B's [Find & Play](https://github.com/Wil-B/Find-and-Play) runs; it's now in the list of
  other authors' themes `make themes-check` runs.

## [1.10.2](https://github.com/santiagorod92/foo_js_panel/compare/v1.10.1...v1.10.2) (2026-11-26)

### Fixed
- A portable foobar2000 synced between computers keeps its JS Panel scripts and their settings: a
  script inside the profile folder is now remembered relative to it, so the panel no longer falls
  back to the built-in sample, and its properties are no longer lost, when the folder sits at a
  different path on the other computer. Settings saved by earlier versions are still read.

### Added
- *View › JS Panel › Scale scripts with the display DPI* (off by default): on Windows,
  `window.DPI` and the `AppliedDPI` registry value report the display's DPI instead of 96, so
  JScript Panel 3 scripts such as Playlist Organizer size their fonts for the display, as in
  JScript Panel 3.

## [1.10.1](https://github.com/santiagorod92/foo_js_panel/compare/v1.10.0...v1.10.1) (2026-11-25)

### Fixed
- A drop with `ToSelect` set now also makes the target playlist the active one, focused on the
  first dropped track, as in Spider Monkey Panel and JScript Panel 3 (Playlist Organizer's drops
  switch to the playlist they land on). It also applies to `plman.AddLocations(…, true)`.

## [1.10.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.9.5...v1.10.0) (2026-11-24)

### Highlights
- The script editor has a console: it shows the script's `console.log` output and evaluates what
  you type in the running panel, and `:watch EXPR` keeps a value on show while you use the panel.
- Every sample Spider Monkey Panel 1.6 ships now runs unchanged (the 19 basic ones, JS Smooth
  Browser, Playlist and Playlist Manager, JSPlaylist), and so do the DarkOneJSP3 and Cadence
  JScript Panel 3 themes.
- Georgia-ReBORN's peak meter moves: AudioWizard's real-time meters read what's playing.

### Added
- Script editor console (both platforms): type an expression or statement and press Enter to run
  it in the panel's global scope (your variables, `window`, `fb`, `plman`…); objects show as
  `{key: value}` and the panel's own objects with their main properties. `:watch EXPR`,
  `:unwatch N`, `:clear`, `:help`; **F6** switches between the code and the console. It keeps
  working after the script stopped on an error.
- AudioWizard's real-time meters: RMS and sample peaks per channel (`PeakmeterAdjusted…` with
  `PeakmeterOffset`), momentary and short-term LUFS (ITU BS.1770), PSR, phase correlation and the
  raw samples.
- `utils.GetSystemMetrics` answers real values (Windows' own; on macOS the screen size and
  Windows' standard sizes), which JS Smooth and JSPlaylist size their scroll bars with.
- `include()` also looks in the component folder (`fb.ComponentPath`), as Spider Monkey Panel
  does: its samples include `docs/Flags.js` that way.
- `fb.GetSelectionType()` tells what the current selection is (playlist selection, active
  playlist, playlist manager, now playing…), as in Spider Monkey Panel.
- JScript Panel 3's `fb.GetAlbumArtStub(art_id)` returns foobar2000's stub image for that kind.
- `utils.MapString` converts between simplified and traditional Chinese.
- `Shell.Application`'s `NameSpace(10).MoveHere(path)` moves a file or folder to the Recycle Bin /
  Trash (Library Tree and Biography empty their caches this way); `ScriptControl` evaluates
  VBScript's `MsgBox(…)` and `InputBox(…)`.

### Fixed
- macOS: `fb.DoDragDrop` returns the effect the drop used (0 when it was cancelled) instead of
  always 0, so a script can tell a move from a copy, as on Windows.
- macOS: after an HTML dialog (`utils.ShowHtmlDialog`) closed, the panels could stop getting mouse
  moves and tooltips until you clicked the window: two dialogs open at once left the app in a
  leftover modal state, and the main window didn't get the focus back.
- Windows: dragging tracks onto a windowless JS Panel needs Panels UI 1.27.3, which fixes the
  drop being refused there.

## [1.9.5](https://github.com/santiagorod92/foo_js_panel/compare/v1.9.4...v1.9.5) (2026-11-24)

### Fixed
- Scrolling with a touchpad or a smooth-scroll mouse wheel works on Windows: their small wheel
  movements were each rounded down to no step at all, so lists didn't move or stopped after a
  few lines (Playlist Organizer, [#5](https://github.com/santiagorod92/foo_js_panel/issues/5)).
  They now add up to whole steps, as a mouse wheel notch does. Windowless panels need Panels UI
  1.27.2 for the same fix.

## [1.9.4](https://github.com/santiagorod92/foo_js_panel/compare/v1.9.3...v1.9.4) (2026-11-24)

### Fixed
- foobar2000 no longer crashes on exit, on Windows, when a script left an image's `GetGraphics()`
  open: the drawing was written back after the image had been freed (Playlist Organizer).
- `img.ReleaseGraphics()` without an argument, as JScript Panel 3 scripts call it, releases the
  image's open `gr` and writes its drawing to the image right away.

## [1.9.3](https://github.com/santiagorod92/foo_js_panel/compare/v1.9.2...v1.9.3) (2026-11-23)

### Fixed
- JScript Panel 3 scripts that import `%fb2k_component_path%samples\js\lodash.min.js` get the
  built-in lodash 3, the version JScript Panel 3 shipped there, even when a lodash 4 copy sits in
  that folder: lodash 4 drops `_.forEach`'s `this` argument (Playlist Organizer's context menu
  stopped with "cannot read property 'AppendMenuItem' of undefined").

## [1.9.2](https://github.com/santiagorod92/foo_js_panel/compare/v1.9.1...v1.9.2) (2026-11-19)

### Fixed
- JScript Panel 3 scripts find API names whatever their case, as JScript Panel 3 did:
  `window.repaint()` and `gr.fillrectangle` work (Playlist Organizer stopped when releasing its
  scrollbar).

## [1.9.1](https://github.com/santiagorod92/foo_js_panel/compare/v1.9.0...v1.9.1) (2026-11-18)

### Fixed
- JScript Panel 3 scripts that track playlists by GUID load again: `plman.GetGUID(p)` and
  `plman.FindByGUID(guid)` are implemented (Playlist Organizer stopped at `plman.GetGUID`).

## [1.9.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.8.0...v1.9.0) (2026-11-16)

### Highlights
- **Real HTML dialogs**: `utils.ShowHtmlDialog` opens the theme's page in a real window, the
  Internet Explorer engine Spider Monkey Panel used on Windows and WebKit on macOS. Forms work now
  (Eole's input and radio dialogs used to be answered Cancel), and the page's buttons call back into
  the script.
- **Windowless panels take drag and drop**: with Panels UI 1.26.0, tracks and files dragged onto a
  `panel.<name>.windowless = 1` panel reach its script, `fb.DoDragDrop` starts drags from it, and
  its `SetPseudoCaption` area moves the window.

### Added
- `window.IsDark` for every script: foobar2000's dark mode (Georgia-ReBORN switches *View › Mode*
  with it).
- `utils.HTTPRequestAsync` for every script, with or without a window id, answered by
  `on_http_request_done` with the response headers.
- Response headers: `fetch`'s `Response.headers`, XMLHTTP's `getResponseHeader` and
  `getAllResponseHeaders` (the common ones: content type, length, dates, `etag`, caching,
  `location`, cookies, rate limits).
- `UIWizard` (Georgia-ReBORN's window control) moves, sizes, maximizes and snaps the main window
  instead of doing nothing: window state, position and size, grid positions, size limits, the
  caption area and full screen.
- JScript Panel 3: the playlist recycler (`RecyclerCount`, `GetRecyclerName`, `GetRecyclerItems`,
  `RecyclerRestore`, `RecyclerPurge`) and `fb.GetAudioChunk`, so VU meters move.
- macOS: Segoe Fluent Icons and Segoe MDL2 Assets icons (JScript Panel 3's playback, rating,
  check box and menu buttons) draw as symbols instead of boxes.

## [1.8.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.7.2...v1.8.0) (2026-11-16)

### Highlights
- **CaTRoX runs whole**: imported with Panels UI 1.25.0, the CaTRoX theme's 16 panels load and
  paint on macOS and Windows, menu bar and icons included.
- **Theme fonts without installing them**: the fonts in `<profile>/foo_js_panel/fonts/` are
  loaded for foobar2000 alone when a panel starts. Panels UI's *Import Columns UI layout…* copies a
  theme's `fonts/` folder there.

### Added
- `fb.IsLibraryEnabled()` (it only existed for JScript Panel 3 scripts, always true).
- macOS: Marlett, the Windows caption-button font, draws its minimize, maximize, restore, close,
  arrow and check glyphs as symbols, and `utils.CheckFont('Marlett')` is true.

### Fixed
- A playback callback set off by the script's own code (`fb.RunMainMenuCommand('Playback/Play')`
  while it loads, as CaTRoX's panels do) no longer runs in the middle of that code: it waits until
  the code returns, as Spider Monkey Panel's posted messages do. CaTRoX's seekbar failed on it.
- `gr.MeasureString` with a width of 0 measures without wrapping, as GDI+ does (it measured each
  letter on its own line, so CaTRoX's menu showed "Fil Ed Vi").
- Georgia-ReBORN on macOS: its cache and settings folders are made where it expects them (its file
  name cleaner turned the path's `/` into `_`).

## [1.7.2](https://github.com/santiagorod92/foo_js_panel/compare/v1.7.1...v1.7.2) (2026-11-15)

### Fixed
- **macOS: punctuation keys reach `on_key_down`**: the punctuation keys (minus, equals, brackets,
  backslash, semicolon, quote, comma, period, slash, backtick) and the keypad's operators now send
  their Windows codes (`VK_OEM_*`, `VK_ADD`…), so a script can handle them, and typing one into a
  script's text box no longer beeps.

## [1.7.1](https://github.com/santiagorod92/foo_js_panel/compare/v1.7.0...v1.7.1) (2026-11-15)

### Fixed
- **macOS: `on_focus(false)` when switching to another app**: a panel now loses focus when its
  window stops being the key window (another app, or another foobar2000 window) and gets it back
  on return, as on Windows. A script's text box no longer keeps its caret blinking while typing
  goes elsewhere.

## [1.7.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.6.1...v1.7.0) (2026-11-15)

### Highlights
- **Panels drawn straight into Panels UI**: a skin with `panel.<name>.windowless = 1` (Panels UI
  1.24.0) draws the JS Panel into its own window. The skin can draw over the panel, a transparent
  panel sees the live skin beneath it, and mouse, wheel, keys, cursor, tooltips, menus and timers
  work as usual. Drag and drop and `SetPseudoCaption` don't work in such a panel yet.

### Fixed
- `window.ScriptInfo.PackageId` names the package when a script `include`s a package's `main.js`
  (as the layouts Panels UI imports from Spider Monkey Panel 1.6 do), not only when `main.js` is
  the panel's script.

## [1.6.1](https://github.com/santiagorod92/foo_js_panel/compare/v1.6.0...v1.6.1) (2026-11-12)

### Fixed
- **macOS: scripts can tell ⌘ from ⌃**: `utils.IsKeyPressed` also answers `VK_LWIN`/`VK_RWIN`
  (91/92) for ⌘, which still counts as `VK_CONTROL`, so `IsKeyPressed(17) && !IsKeyPressed(91)`
  is ⌃ while Windows scripts keep taking ⌘C as Ctrl+C.
- **macOS: `on_key_up` for keys let go while ⌘ is held**: AppKit doesn't send those to views, so
  shortcuts like ⌘A used to leave the key stuck down for the script.

## [1.6.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.5.1...v1.6.0) (2026-11-10)

### Highlights
- **WSH Panel Mod scripts run**: scripts and themes made for WSH Panel Mod (the panel behind most
  Columns UI themes before Spider Monkey Panel) are recognised by their `@feature` header or the
  names only WSH Panel Mod had, and get its API: `CollectGarbage()`, `VBArray` and `.toArray()`,
  `Enumerator`, `GetColorCUI`/`GetColorDUI`, `utils.GetSysColor`, timer objects with `on_timer`,
  `WatchMetadb`, the playlist functions on `fb`, `gdi.CreateStyleTextRender()` and `@import`.
- **Copy diagnostics names what a script is missing**: each panel lists the API names its script
  used that JS Panel doesn't have (and logs each once as a warning), so a report about a script
  that doesn't work says exactly what's needed.

### Added
- `fb.AddFiles`, `AddDirectory`, `ClearPlaylist`, `LoadPlaylist`, `SavePlaylist`, `ShowConsole`,
  `ShowPreferences` and `GetSelectionType` for Spider Monkey Panel scripts too (they were only
  there for JScript Panel 3 scripts).
- `gr.GdiDrawText` returns the box it drew in and the characters drawn, as WSH Panel Mod did
  (scripts measure text with `DT_CALCRECT` this way).
- **Other authors' themes**: Georgia-ReBORN, CaTRoX and Wil-B's Library Tree and Biography load
  and paint. For them: `fb.IsMainMenuCommandChecked`, `plman.FindPlaylist`, fonts' `Height`,
  `FileSystemObject` files' `OpenAsTextStream`/`Copy`/`Move`/`Delete`, and stand-ins for
  Georgia-ReBORN's `AudioWizard` and `UIWizard`.

### Fixed
- **Centred and bottom-aligned text that wraps** (`gr.DrawString` with a vertical alignment) is
  placed in the middle or at the bottom of its box instead of at the top, on both platforms.
- **`include` works like Spider Monkey Panel's**: a relative path is found next to the file whose
  code calls it (a helper in another file that includes its neighbours works), then in the running
  package's `scripts` folder, and each file runs only once unless `{ always_evaluate: true }` is
  passed, so themes that include the same file from several places no longer stop with
  "redeclaration".
- **Text files saved as UTF-16** (with a byte order mark, as Windows tools often save them) are
  read correctly by `include`, `utils.ReadTextFile` and `FileSystemObject`.

## [1.5.1](https://github.com/santiagorod92/foo_js_panel/compare/v1.5.0...v1.5.1) (2026-11-09)

### Fixed
- **macOS: popup menus opened near the left or top edge of a screen** (like Eole's main menu
  button) no longer jump to the middle of the window when another display sits next to that edge.

## [1.5.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.4.0...v1.5.0) (2026-11-07)

### Highlights
- **See-through panels in Panels UI**: with `panel.<name>.transparent = 1` in the skin's
  `foo_ui_panels.ini`, a panel is drawn over the skin beneath it instead of its dark background,
  and `window.IsTransparent` is true.
- **Scripts follow the skin**: inside Panels UI, `window.GetColourDUI`/`GetColourCUI` and
  `GetFontDUI`/`GetFontCUI` return the skin's `color.*` and `font.*` settings first.

### Added
- **More of the `panelsui` object** (Panels UI 1.22 or later): `PanelName`, `GetPanelRect([name])`,
  `ShowPanel`, `TogglePanel`, `MovePanel`, `ResetPanel` (hide, show or move skin panels),
  `SetValue` / `GetValue` (values the skin reads with `$getvalue`, not saved) and `Eval(expr)`
  (titleformat run the way the skin runs it).
- **Callbacks** `on_panelsui_mini_mode(on)` and `on_panelsui_zoom(percent)`.

## [1.4.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.3.0...v1.4.0) (2026-11-06)

### Highlights
- **Syntax colours in the editor**, on both platforms: keywords, strings, numbers, comments and
  regular expressions, next to the line numbers and the live syntax check. Pasting always pastes
  plain text.
- **Modern JavaScript where you want it**: `fetch()` (with `Response` and `Headers`), and ES
  modules: a script with `import`/`export` runs as a module, imports resolve next to the file that
  imports them and reload with it, and `export function on_paint(gr) {…}` is a callback.
- **Skins talk to scripts**: with Panels UI 1.21, a skin button's `JSPANEL:<name>[:<info>]`
  action reaches every panel as `on_notify_data(name, info)`, and every skin variable change as
  `on_panelsui_variable_changed(name, value)`.
- **Search your Navidrome server**: `navidrome.SearchAsync(query)` → `{ Artists, Albums, Tracks }`
  (foo_navidrome 1.40 or later).

### Added
- **More of Spider Monkey Panel 1.6**: the playback queue (`plman.GetPlaybackQueueContents`,
  `FindPlaybackQueueItemIndex`, `RemoveItemFromPlaybackQueue`, `RemoveItemsFromPlaybackQueue`,
  `on_playback_queue_changed`), `plman.AddLocations`, `on_mouse_wheel_h` (also a sideways
  trackpad swipe on macOS), `on_mouse_rbtn_dblclk`, `utils.ReadINI` / `WriteINI`, and packages
  (`utils.GetPackageInfo`, `GetPackagePath`, `window.ScriptInfo.PackageId`).
- **Copy diagnostics** lists each panel's memory and its five most expensive callbacks.
- Screenshots in the README, Eole's views among them.

### Fixed
- Eole's Biography showed `&#x27;` instead of apostrophes in last.fm biographies: the `htmlfile`
  stand-in now decodes character references in `innerHTML` as Internet Explorer did, and
  `outerHTML` includes the closing tag.

## [1.3.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.2.0...v1.3.0) (2026-11-05)

### Highlights
- **Eole without Python**: unzip Eole, then *View › Panels UI › Import Columns UI layout…* and pick
  `themes/eole/columnsUI_eole.fcl` (Panels UI 1.20). JS Panel adapts Eole's files as it loads
  them, without changing them on disk: `navidrome://` tracks can be rated, the Biography's and the
  Artists filter's photos also come from Navidrome, and Enter in the Library Tree plays the
  selection. `tools/eole_patches.py` and `tools/eole_skin.py` are gone. Any other Columns UI +
  Spider Monkey Panel theme imports the same way.
- **JScript Panel 3 scripts run**: a compatibility layer picked from the script's
  `==PREPROCESSOR==` header (`@import` of `lodash` or a JScript Panel 3 file) or its JScript Panel
  3-only calls: `gr.WriteText`, `FillRectangle` and the rest of its drawing, JSON font strings,
  `utils`/`fb`/`plman` additions, `PushLayer`/`PopLayer`, lodash 3.10.1 built in. Every sample
  of JScript Panel 3.8.5 loads and paints.
- **Scripts reload when you save them**: a panel reloads by itself within a second when its
  script, or a file it `include()`s or `@import`s, changes on disk (*View › JS Panel › Reload
  scripts when their files change*, on by default).

### Added
- **Editor**: line numbers; a syntax error's line number turns red and **F8** jumps to it; a
  script that stopped on an error opens on the line that failed.
- **Samples** in the panel's menu: *Now playing*, *Album art*, *Playlist* (selection, keyboard,
  drag out and drop in) and *Seekbar and volume*, copied to `<profile>/foo_js_panel/samples/` to
  edit.
- **A script per panel on macOS**: `foo_js_panel script="~/Music/scripts/now_playing.js"` in the
  layout (a relative path starts in the profile folder).
- **Drag and drop**: `on_drag_enter` / `on_drag_over` / `on_drag_drop` / `on_drag_leave`,
  `fb.DoDragDrop`, `fb.CopyHandleListToClipboard`, `CheckClipboardContents`,
  `GetClipboardContents`. Tracks and files dropped on a panel go into the playlist the script
  picks.
- **Callbacks**: `on_selection_changed`, `on_always_on_top_changed`,
  `on_playlist_stop_after_current_changed`, `on_cursor_follow_playback_changed`,
  `on_playback_follow_cursor_changed`, `on_replaygain_mode_changed`, `on_output_device_changed`,
  `on_dsp_preset_changed`, `on_main_menu` (*View › JS Panel › Script commands*),
  `on_colours_changed`, `on_font_changed` (also when macOS switches light/dark).
- **`fb`**: `PlaybackTime` can be set to seek, `PlaybackFollowCursor`, `AlwaysOnTop` (floats the
  window on macOS, where foobar2000 has no such setting), `ReplaygainMode`, `GetOutputDevices`,
  `SetOutputDevice`, `GetDSPPresets`, `SetDSPPreset`, `ShowLibrarySearchUI`.
- **`plman`**: `GetPlaylistLockedActions`, `SetPlaylistLockedActions`, `GetPlaylistLockName`.
- **`utils`**: `GetSysColour`, `ColourPicker`, `DetectCharset`, `MapString`; `CheckFont` says
  whether a face draws as itself.
- **`window`**: `GetColourDUI/CUI` and `GetFontDUI/CUI` follow the host (Default UI on Windows,
  the system's colours under light or dark mode on macOS), `CreateTooltip()` is the system
  tooltip, `ShowProperties()` edits the panel's properties as JSON, and the header's `@name`,
  `@author` and `@version` fill `window.Name` and `window.ScriptInfo`.
- **`UIHacks.FrameStyle`** hides (2, 3) or shows (0, 1) the window's title bar under Panels UI.
- **Windows fonts on macOS**: Segoe UI and its weights, Tahoma, Verdana, Calibri, Bahnschrift,
  Consolas and Cascadia draw with the system fonts.

### Changed
- **GitHub release notes are this changelog's section** for the version, in full, instead of the
  commit titles.

## [1.2.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.1.0...v1.2.0) (2026-10-31)

### Highlights
- **Eole's layout options work**: the skin `tools/eole_skin.py` builds now follows Eole's own
  Columns UI layout, so ☰ › *Skin settings › Panel layout* (right playlist, left menu, playlist
  panel and lyrics widths, filters, bottom playlist, track info) changes the window as in Eole.
  The Playlists view gains Eole's three filters and playlist header, the control bar its small
  cover, and the mini player shows the now-playing playlist. Run step 3 of *Running the Eole
  theme* again to get it, then toggle ☰ › *Dark theme* off and on in each view.

### Added
- **`window.Name`**: the name given to `DefinePanel` (Eole tells its panels apart by it).
- **Shutdown on macOS**: `WScript.Shell.Run('shutdown.exe /s')`, `/r` and `/h` shut down, restart
  and sleep the Mac (Eole's scheduler: *Shutdown / Hibernate after current or playlist*).
- **Eole skin**: the Now playing view's lyrics are Panels UI's *Lyric Show* and the Visualization
  view is Panels UI's *Spectrum* (Eole's ESLyric and Shpeck don't exist on macOS).

### Fixed
- **Mini player button on macOS**: it switched to the mini layout and straight back. A window
  shrunk to its maximum size counted as maximized; now only a window that fills the screen does.
- **`window.IsVisible`** was always true; it now follows the host, which hides panels outside the
  current view. Eole's hidden playlist answered for the visible one and saved the full layout's
  height as the mini player's, so the mini player opened as tall as the screen.
- **Mini player size on Windows**: `UIHacks` size limits counted the window frame and the menu
  bar, so the mini player lost their height on every switch until it was one row tall. Limits
  now apply to the content area on both platforms.
- **Menus on macOS** show a Windows `&&` as `&` and drop `&` accelerators.

## [1.1.0](https://github.com/santiagorod92/foo_js_panel/compare/v1.0.0...v1.1.0) (2026-10-31)

### Highlights
- **Eole runs on macOS and Windows**: the Eole theme (Columns UI + Spider Monkey Panel) becomes a
  Panels UI skin whose panels are JS Panels, with your Navidrome server as the library. The README's
  *Running the Eole theme* walks through it: get Eole, patch it, build the skin, pick it.
- **Most of the Spider Monkey Panel API**: properties, panel messages, popup menus with the
  context and main menus, input boxes, off-screen images and image effects, translucent drawing,
  the ActiveX objects Windows themes create, and many more `fb`, `plman`, `utils` and `window`
  members (the README's *What's implemented* has the full list).

### Added
- **Panel properties**: `window.GetProperty` / `SetProperty`, kept per script in
  `<profile>/foo_js_panel/properties/`.
- **Panel messages**: `window.NotifyOthers(name, info)` and `on_notify_data`; track handles and
  handle lists inside `info` arrive as real objects.
- **Popup menus**: `window.CreatePopupMenu()` (items, separators, checks, radio groups, submenus,
  `TrackPopupMenu`), `fb.CreateContextMenuManager()` and `fb.CreateMainMenuManager()` with
  `ExecuteByID`, on Windows and macOS.
- **Input and message boxes**: `utils.InputBox`, `WScript.Shell.Popup`, `utils.ShowHtmlDialog`
  for the confirm/alert dialogs themes build in HTML.
- **Keyboard and mouse**: `on_key_up`, `on_char`, `on_focus`, the middle button,
  `window.SetCursor`.
- **Off-screen images**: `gdi.CreateImage`, `GetGraphics` / `ReleaseGraphics`, `Clone`, `Resize`,
  `RotateFlip`, `ApplyMask`, `ApplyAlpha`, `InvertColours`, `StackBlur`, `GetColourScheme(JSON)`,
  `SaveAs`; `gdi.LoadImageAsync(V2)`, `utils.GetAlbumArtV2` / `GetAlbumArtAsyncV2`.
- **Drawing**: translucent shapes and `DrawString` honour the colour's alpha; anti-aliased
  strokes; `FillGradRect` at any angle with alpha and a focus point; `MeasureString`,
  `EstimateLineWrap`, `CalcTextHeight`.
- **ActiveX stand-ins** (both platforms): `Scripting.FileSystemObject`, `Microsoft.XMLHTTP` /
  `Msxml2.XMLHTTP` / `WinHttp.WinHttpRequest.5.1` through foobar2000's HTTP client,
  `WScript.Shell` (`Run`, `RegRead`, `Popup`), `htmlfile` (clipboard and a small HTML DOM for
  scrapers: `innerHTML`, `getElementsByTagName`, `className`, `innerText`, `href`, `src`),
  `UIHacks` (window state, full screen, minimum and maximum size, and a draggable pseudo caption
  for themes that hide the title bar), plus inert `ESLyric`, `Shell.Application` and
  `ScriptControl`.
- `WScript.Shell.Run` of a `cscript` download script (XMLHTTP + `SaveToFile`, as Biography's
  `foo_lastfm_img.vbs`) downloads the URL into the file on both platforms.
- **Globals**: `setTimeout` / `setInterval` / `clear*`, `new FbMetadbHandleList`,
  `new FbTitleFormat`, `new FbProfiler`, a small `Intl`; `include` resolves paths relative to the
  file that calls it.
- **Handles and playlists**: `FbMetadbHandleList[i]`, sorting, searching and set operations,
  `UpdateFileInfoFromJSON` (Navidrome tracks rate through foo_navidrome), the UI selection
  holder, and many more `plman` and `fb` members.
- **Ratings**: `%rating%` falls back to Navidrome's rating on server tracks.
- **`panelsui` object** (with Panels UI 1.19 or later): read and write skin variables and run
  skin actions, so a script can switch the skin's views.
- **Navidrome**: with foo_navidrome 1.38 or later, the server's tracks join
  `fb.GetLibraryItems()` (*View › JS Panel › Navidrome tracks in the library*, on by default),
  and `navidrome.GetArtistInfoAsync(name)` returns the biography and the artist's image.
- **Eole tools** in a source checkout: `tools/eole_patches.py` and `tools/eole_skin.py` (see the
  README), `make theme-check` to run a Columns UI layout's panels offline in a sandbox.

### Fixed
- `FillRoundRect` corners were twice too round and `FillEllipse` half size.
- `GdiDrawText` with `DT_CALCRECT` and `DT_BOTTOM` clipped the text to a box shorter than the
  line (Eole's controls bar cut the track title).
- `gdi.LoadImageAsync` handed the script back a path with `/` instead of the one it asked for,
  so themes that look images up by path (Eole's Biography photos) never showed them.
- `fb.GetLibraryRelativePath` uses `\` separators on macOS too, and Navidrome tracks get an
  *Album artist\Album\NN - Title* path, so folder views (Eole's Library Tree) group them;
  `OrderByPath` sorts them by that path.
- `InitNowPlaying` on a context menu manager with nothing playing returns an empty menu instead
  of stopping the script.
- The Windows unit tests ran again (three tests wrote Windows paths into JavaScript strings
  without escaping them).

## 1.0.0 (2026-10-27)

### Highlights
- **JS Panel**: JavaScript panels for foobar2000 v2 on Windows (x64, x86, ARM64) and macOS, on
  the QuickJS-ng engine, with a first slice of the Spider Monkey Panel API.

### Added
- The JS Panel layout element (Default UI on Windows, layout element on macOS), hostable by
  Panels UI as `$panel(name,JS Panel,…)`.
- Callbacks `on_paint`, `on_size`, mouse, wheel and playback; `gr` shapes, gradients and text;
  `gdi.Font`; `fb` playback state, control and `TitleFormat`; `window` size, repaint and timers;
  `include`, `console.log`.
- A built-in sample script; right-click › *Choose script file…* / *Reload script*.
- Script errors shown in the panel; runaway scripts stopped after 5 s.
- *View › JS Panel › Verbose logging* and *Copy diagnostics*; `foo_js_panel.log` in the profile.
- *Edit script…* in the panel menu: an editor window with live syntax checking, Apply / OK /
  Revert, on Windows and macOS.
- `navidrome` object (with foo_navidrome): albums and artists of your server, play or add them.
- Panels UI can pick each JS Panel's script (`panel.<name>.script`), and its layout wizard offers
  *Album browser + JS Panel*, *Playlist + JS Panel* and *Library + Navidrome (JS)* when JS Panel
  is installed.
- Keyboard: a panel takes the keyboard when clicked; `on_key_down(vkey)` and `utils.IsKeyPressed`;
  Enter plays the selection in the library and Navidrome panels.
- Album art (`utils.GetAlbumArtAsync`, `GdiBitmap`, `gr.DrawImage`, `gdi.Image`), track handles
  and lists, the Media Library (`fb.GetLibraryItems`, library change callbacks) and `plman`.
