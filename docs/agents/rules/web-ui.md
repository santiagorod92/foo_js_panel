---
paths:
  - "src/web/**"
  - "src/platform/mac/mac_web.mm"
  - "src/platform/win/win_web.cpp"
  - "tests/webui*/**"
  - "tests/skins/panels-ui-webpanel/**"
  - "tests/test_web_bridge.cpp"
  - "tests/test_page_server.cpp"
  - "scripts/webview2-sdk.sh"
---

# Web UI and Web Panel

- **Web UI (`window.fb2k` and `window.gf`):** a second engine next to QuickJS, a `user_interface` named "Web UI
  (JS Panel)" that runs a template from `<profile>/webview-ui/<name>/` (`cfg_var.2D6B9E14-…` picks one; else the first
  non-hidden folder with an `index.html`). Two protocols over one method registry: foo_ui_webview2's `window.fb2k`
  (names as they are) and Gatefold 2.x's `window.gf` (registered as `gf/<name>`; `gf.call` unwraps the envelope and
  throws an `Error` with `.code`). A template whose `gatefold.json` `requires.foo_gatefold` gets only `window.gf`:
  Gatefold 2.x's `boot.js` shows its Windows-only upgrade page whenever `window.fb2k` exists. `gf.info.version` is the
  `window.gf` level we implement (`kGfProtocol`, ≥ Gatefold's `HOST_MIN`, else it nags about an old component) and
  `dataDir` is `%profile%`, which Gatefold's `gfnative.js` maps to `storage.*` relative paths (rooted in
  `foo_js_panel/web-data/<template>/`). The protocol is read from Gatefold's MIT `js/gfnative.js`; foo_ui_webview2 is
  GPL-3 and only its docs are used. Code: `src/web/bridge.cpp` SDK-free and tested (registry, envelopes, `Call`
  params over `pui::mcp::Json`, windows and subscriptions, the injected JS), `host.cpp` the fb2k glue (tracks,
  playlists, paths, `serve` for template files, `fb2k://artwork`, `/~art/track`, `/~art/file`, `/__pcm/`),
  `api_*.cpp` both protocols side by side over the same helpers (`JSP_WEB_API` registrars run on the first window;
  the always-registered callbacks return at once while nothing subscribed). Per platform only the webview, windows
  (`WebWindow`), dialogs, shell and popup menus: `mac_web.mm` (WKWebView, the page on the loopback
  `PageServer`, `postMessage` with reply carrying JSON strings, only the main frame of our origin reaches the bridge,
  `pageZoom`) and `win_web.cpp` (WebView2: `https://foo-ui-webview2.local/*` and `fb2k://` served from
  `WebResourceRequested` with a deferral completed on the main thread, `chrome.webview.postMessage` both ways with an
  id per call, messages only from that origin, the bridge only in the top frame). `<html>` gets `platform-mac` / `platform-windows`.
  WebView2 runs document-created scripts before `<html>` exists, so the bridge marks the root once it appears.
  WebView2 has its own `chrome.webview`, so the bridge reroutes its `sharedbufferreceived` listeners to the shim.
  **The page has a web origin** because YouTube's embedded player answers error 153 to a page without an http(s)
  Referer (`webui://app` failed even with `origin=https://<bundle id>`). Windows uses foo_ui_webview2's own
  `https://foo-ui-webview2.local` (Gatefold already knows it). WKWebView can't handle `https` with a scheme handler nor
  set a subframe's Referer, so macOS serves the template from `PageServer` (`page_server.cpp`, SDK-free, tested in
  `tests/test_page_server.cpp`): `127.0.0.1:41790` (+9 tries; the port is part of the origin, so it stays fixed),
  keep-alive, a thread per connection, requests handed to `serve()` on the main thread; only while the Web UI is open
  (`start_pages`/`stop_pages`), and only requests carrying the `jsp_page` cookie (a fresh token per start, set
  `SameSite=Lax` in the default `WKHTTPCookieStore` before the first load: `Strict` wasn't sent on the navigation
  from `webui://`). The MCP `Listener` didn't fit (one connection at a time, `Connection: close`, `no-store`). The
  origin move copies `localStorage` once (Gatefold's settings live there): the main window first loads
  `webui://app/__jsp_migrate.html`, which posts every key, then a document-start `restore_script` (top frame of the new
  origin only: WebView2 also runs it in iframes, YouTube's included) sets the missing ones; `webui-origin-migrated` in
  `foo_js_panel/` marks it done. IndexedDB isn't moved (Gatefold rebuilds its snapshots).
  The WebView2 SDK isn't committed (its static loaders are 33 MB): `scripts/webview2-sdk.sh` fetches the pinned
  NuGet package (SHA-256 checked) into `SDK_ROOT/webview2-<version>/` and build.sh passes it to CMake. The x64
  `WebView2LoaderStatic.lib` is also linked into the ARM64EC DLL (there's no ARM64EC one; it works, tested), so no
  `WebView2Loader.dll` ships. Its version is bumped by hand (Renovate doesn't track it: the SHA-256 changes too).
  Gatefold's `app-region` CSS is read by the bridge on both platforms (WebView2's own non-client regions didn't
  move a windowed host); a frameless window keeps its resize borders (`WM_NCCALCSIZE` drops only the caption).
  A data folder per profile: `foo_js_panel/webview2/`. On Windows foobar2000 keeps the UI module as the GUID blob
  `cfg_var.094A28DA-…` and the modules it has seen in `cfg_var.AD13B1D4-…` (count + GUIDs sorted by bytes); a
  module missing from that list brings up the *New user interface module(s) found* dialog, so the VM scenarios
  write both and put the old bytes back (every Windows scenario lists the Web UI as seen, since the DLL brings it). Gatefold's live spectrum (*Live spectrum* seek bar, spectrum, VU meters) reads a WebView2 shared ring buffer that `gf.onAudioStream` hands out (16 `u32` header: [6] capacity in frames, [7] sequence, odd while writing, [8] frames written, [15] next slot; interleaved floats from index 16); `gf/audio.openStream` sends each new stretch of the `visualisation_stream` as base64 floats (`__gfstream`, 60 Hz while playing) and the bridge writes them into an `ArrayBuffer` it keeps (a new one, handed out again, for each `openStream` session: Gatefold drops the buffer when it unsubscribes and waits for a new one), so both platforms share the path; Gatefold's `gfnative` has no `audio.subscribeSpectrum`, so without it every spectrum stayed flat. The bridge also takes over WebView2's `dispatchEvent` for `sharedbufferreceived`, since gfnative dispatches its own events there. PCM reaches the page as a `/__pcm/<task>` fetch: the
  `sharedbufferreceived` shim for `fb2k`, `gf.onPcm` for `gf`. foobar2000 mac can't instantiate the main menu with
  a null root, so both menu APIs build it from the standard groups. *Install Web UI template…* reuses
  `packages.cpp`'s zip reader (`read_zip_folder` with `index.html` as the marker, `install_folder` keeps `.<name>.old`).
  `dispatch` logs every call or reply slower than 250 ms (`kSlowCallMs`) with its size: Gatefold's "tracks: N in X ms"
  counts its own idle wait (`trackstore.js` reads in the background once the user and the library are quiet), the
  host answers 6 600 tracks in ~0.3 s. Gatefold keeps its snapshots in IndexedDB, which WebKit persists per origin.
  WebKit has no `app-region`, so on macOS the `gf` bridge reads the `app-region: drag / no-drag` rules from the page's
  `<style>` elements (gfnative's `dragCss`) and turns a press there into `__window.drag` (`performWindowDragWithEvent`,
  or the double-click action from `AppleActionOnDoubleClick`); it hides Gatefold's `#caption`, pads `#titlebar` by 80 px
  and reports the drag band's height (`__window.chrome`, × `pageZoom`) so the traffic lights centre on it.
  `gf/window.setFrame` answers a custom frame only where `supports_css_drag()`.
  macOS's green button (native full screen) is reported to the page as *maximized*: `fullscreen` is only true when the
  page asked for it (`set_fullscreen`, Gatefold's immersive mode that hides its sidebar), and leaving it only exits
  the native full screen the page itself entered. `html.mac-fullscreen` drops the traffic lights' padding there.
  Gatefold's own updater (`updater.js` `installOwn`) checks the release's SHA-256 in the page, writes it with
  `storage.write` to `themes/<version>.new/`, then calls `gf/theme.activate`: the host copies that folder over the
  template with `install_folder(…, keepOld)` (previous one = `.<name>.old`) and reloads; `gf/theme.rollback` swaps the
  two. On macOS `WebWindow::reload` clears WebKit's memory and disk cache first: WebKit reuses a `<link rel="modulepreload">` script
  from its memory cache across navigations even with `no-cache`/`no-store`, so Gatefold (which preloads all its modules)
  ran the old version after an update until a restart; WebView2 revalidates them. `capabilities` is `rgWrite` (`tags.write` takes `replayGain` / `clearReplayGain`, written through
  `file_info::set_replaygain`, since foobar2000 keeps ReplayGain out of the meta fields) and `playlistEdit`
  (`playlist.replace`, `playlist.relink`, `playlist.undo`/`redo`, whose `revision` is `content_version`: an undo
  with a stale one answers `done: false`); never `componentUpdate`, so it never tries `component.update`
  (Gatefold's Windows DLL); `libraryChanges` (`gf/library.changes {since}`, `rev` on `library.changed` and `library.search`, from `core/library_changes`; revs start at the session's `now_ms` so an old page's rev asks for a full read; with it gfnative also takes `library.search` rows as complete and skips its `titleformat.evalBatch`). Gatefold's `sched.js` holds background work 10 s after any `library.changed`, so the Navidrome library is preloaded at host start. `gf/eq.*` drive our own DSP (`core/equalizer`, the biquads of Gatefold's `eq.js`), added to the chain on first enable and only bypassed when off (A/B toggles mustn't rebuild the chain). `gf/speed.*` drive our own DSP (`core/speed`: varispeed resampling or overlap-add time-stretch), added to the chain on the first active setting; a failing speed call must answer `NOT_AVAILABLE`, since `UNSUPPORTED` makes Gatefold offer its Windows installer. `gf/tray.*`, `gf/taskbar.*` (`api_shell.cpp`), `gf/window.setBackdrop`, `gf/input.playerShortcut` (`shortcut_code` → `keyboard_shortcut_manager_v2`; ⌘ counts as Ctrl on macOS), `gf/misc.exit` and `gf/host.restart` are real; per platform only `tray_update`, `taskbar_*`, `set_backdrop` and showing/hiding the main window (thumbnail buttons are Windows-only and answer `UNSUPPORTED` on macOS). `gf/host.importOld` answers `found: false`. On macOS the bridge retries `ResizeObserver.observe` with `content-box` when WebKit refuses `device-pixel-content-box` (Gatefold 2.8's `viz.js` asks for it at module load, and the throw stopped the whole app). `kGfProtocol` follows Gatefold's `HOST_MIN` (`js/version.js`): below it, Gatefold
  shows its "component older than the interface" note once a day; raise it only with the calls that level adds. On macOS the bridge script sets `ctrlKey` on key and mouse
  events with `metaKey` (capture listeners), so Windows-minded templates take ⌘ as Ctrl.
- **Web Panel:** the template as a layout element (`kWebPanelGuid`, named "Web Panel": Panels UI finds a hosted
  element by a case-insensitive *contains* match, so a name with "JS Panel" in it would capture
  `$panel(…,JS Panel,…)`). `MacWebPanel` / `WinWebPanel` subclass the window classes with the window calls as
  no-ops, `panel = true` (`window.getMode` answers `panel`), ids `panel-N`; on macOS `forget` tolerates a panel
  already gone after `shutdown_all`, which never closes a panel's host `NSWindow`. `make mac-vm-webpanel` /
  `win11-arm-webpanel` host one next to a JS Panel (`tests/skins/panels-ui-webpanel`, `tests/webui-panel`).
- **Template hot reload:** `host.cpp`'s `watch_template` (a 1 s `fb2k::registerTimer` while the host runs, only
  with *Reload scripts when their files change*) stamps the template's `template_files` (path, size, mtime) and
  reloads every web window on a change; a write through the MCP or Preferences resets the stamp, so it isn't
  reloaded twice.
- **Template loading:** `serve` answers template files with an `ETag` (size + mtime) and a 304 when it matches;
  `page_loaded` (called on a finished navigation) logs the load time, files, how many were unchanged and, on macOS,
  the longest wait for the main thread (`PageServer` requests hop to it). WebView2 only sends `If-None-Match`
  for responses it cached, so Windows is unaffected when it doesn't.
- **Web call timings:** `dispatch` adds every call (not the `__` ones) to `web::call_timings()`, which Copy
  Diagnostics lists as "Web UI calls (slowest in total)", top 10.
- `make mac-vm-webui` / `mac-vm-webui-gf`: the Web UI as the UI module with `tests/webui` (`window.fb2k`) or
  `tests/webui-gf` (`window.gf`: gf calls, then `theme.activate` and `theme.rollback`) as its template;
  ui.module and the template setting are put back. `make win11-arm-webui` / `win11-arm-webui-gf ARCH=…` are the same
  in the Windows 11 ARM VM. Gatefold itself is tested by hand from its release zip (third-party code, never committed
  or bundled).
- `make mac-vm-navidrome` / `win11-arm-navidrome ARCH=…`: the Web UI with `tests/webui-nd` against a real Navidrome
  (`NAVIDROME_TEST_URL`, `NAVIDROME_TEST_USERNAME`, `NAVIDROME_TEST_PASSWORD`, a read-only account, kept in the owner's
  `~/.zshrc`, never committed; both VMs reach the server's LAN name through this Mac's Tailscale). foo_navidrome's server
  settings are saved as SQL before and put back after, and the waveform cache is cleared so every waveform downloads.
  The page skips six tracks every 1.5 s through Null Output, asking for each waveform as Gatefold does; the script prints
  the per-track timings and fails when the host logs `waveform decoding, N at once` with N > 1. A locked terminal-mac
  session hides the window and WebKit then pauses the page's timers, so `ui-test.sh mac-vm` refuses to start on one.
- Wine only (`on_wine()` in `win_web.cpp`): `--in-process-gpu`, since WebView2's GPU process crashes six times at
  start, and `--ui-disable-partial-swap`, since Wine's swap chain alternates with a stale buffer (flicker; a full
  redraw such as Gatefold's snow hides it). `WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS` never reached the browser there:
  try flags with `put_AdditionalBrowserArguments`.
