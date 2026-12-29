# Web UI

Running web themes such as Gatefold and foo_ui_webview2 templates on Windows and macOS.

## Web UI (Gatefold and foo_ui_webview2 themes)

JS Panel also has a **Web UI (JS Panel)** user interface: foobar2000's whole window becomes a web
page. It speaks both APIs web themes for foobar2000 are written against:
[foo_ui_webview2](https://github.com/NereaFantasia/foo_ui_webview2)'s `window.fb2k` and the
`window.gf` of [Gatefold](https://github.com/DEVIROYrus/gatefold-foobar2000)'s own component, so
Gatefold 2.x runs as well as 1.x and other foo_ui_webview2 templates. Those hosts are Windows only;
the Web UI runs on Windows (WebView2: x64, ARM64 and 32-bit foobar2000) and on macOS (WebKit), from
the same JS Panel component.

On Windows the page is drawn by the Microsoft Edge **WebView2 Runtime**, which Windows 11 and an
up-to-date Windows 10 already have; without it the window says so and links to Microsoft's
installer.

| | |
|:---:|:---:|
| ![Gatefold's Home on macOS, in the Web UI](screenshots/gatefold-home.jpg) | ![Gatefold's Now playing on macOS, its colours taken from the cover](screenshots/gatefold-nowplaying.jpg) |
| Gatefold 2.5 on macOS: Home | Now playing, in the colours of the cover |

**Installing a theme such as Gatefold:**

1. Download the theme's zip. For Gatefold, `gatefold-theme-x.y.z.zip` from its
   [latest release](https://github.com/DEVIROYrus/gatefold-foobar2000/releases/latest).
2. *View › JS Panel › Install Web UI template…* and pick the zip. JS Panel unpacks it into
   `webview-ui/<name>/` in the profile and makes it the template the Web UI loads (an older copy is
   kept as `.<name>.old`).
3. *Preferences › Display*: choose **Web UI (JS Panel)** as the user interface and restart foobar2000.

Choosing the Web UI before any template is installed shows a page with the same *Install a
template* button. A template can also be copied by hand into `webview-ui/<name>/` (its `index.html`
directly inside); with several, *Preferences › Display › JS Panel › Web UI* (or *View › JS Panel ›
Web UI template…*) picks one, and its **Code** tab edits the template's files. Tracks from
foo_navidrome are part of the library (*Navidrome tracks in the library*), or come from the Media
Library itself when it has a `navidrome://` folder (see below).

A template that says it needs Gatefold's component (its `gatefold.json`) gets `window.gf`; any other
gets `window.fb2k`. Playback, playlists and autoplaylists, the queue, the library (albums, search,
folders), artwork, lyrics, tags and embedded covers, titleformat, the main and context menus, output
devices, ReplayGain, DSP presets, advanced preferences, files and dialogs, HTTP, waveforms and decoded
PCM, the live audio for its spectrum, VU meters and *Live spectrum* seek bar, popup windows (Gatefold's mini player) and the window itself (zoom, full screen, always on top)
are there. With Gatefold 2.x the window has no system title bar: Gatefold's own bar moves the window
and a double click on it maximizes it. On Windows its own minimize, maximize and close buttons work
the window; on macOS (where a double click zooms, as *System Settings* says) they're hidden and
macOS's traffic lights sit at its left, centred on its buttons. Gatefold's playback speed works
(0.5× to 2×, keeping the pitch or not): JS Panel adds its own *JS Panel playback speed* to foobar2000's
DSP chain the first time you change it. Its tray icon and menu work too, and so does hiding the window
there when it's minimized or closed (on macOS the icon sits in the menu bar), along with its progress on
the taskbar button (the Dock icon on macOS), Gatefold's buttons in the taskbar
thumbnail (Windows), the Mica and acrylic backdrops (Windows 11; a translucent window on macOS),
foobar2000's own keyboard shortcuts while the page has the focus, and its *Exit* and *Restart*. What
only Gatefold's or foo_ui_webview2's Windows components do answers `UNSUPPORTED` / `NOT_SUPPORTED`,
and the themes hide it: updating the component itself, importing Gatefold 1.x's data. Gatefold 2.x's own *Update* still
works: it downloads the new release, checks it, and JS Panel puts it in place of the template
(the previous version is kept for its *Roll back*). Gatefold 2.6's playlist editing works too: replacing a
playlist in one step, undoing a removal, and putting tracks whose files moved back in their playlists. When the library changes (new or removed files, edited tags, play counts, the Navidrome library arriving), Gatefold 2.x gets only the tracks that changed instead of reading the whole library again. Gatefold's equalizer works too, graphic (10 bands) and parametric (bells, shelves, low and high cuts, auto gain): JS Panel adds its own *JS Panel equalizer* to foobar2000's DSP chain the first time you switch it on, and while it's off it leaves the sound untouched. On a laptop Gatefold also learns when you're on battery or in Low Power Mode / battery saver, and slows its animations down as it does on Windows. A theme can check `fb2k.platform` /
`gf.info.platform` (`'windows'` or `'macos'`); `<html>` gets the `platform-windows` or `platform-mac`
class. The theme's own files
(`storage.*` in Gatefold) live in `foo_js_panel/web-data/<template>/` in the profile. On Windows
F12 (or *Inspect* in the page's context menu) opens the WebView2 developer tools, on macOS Safari's
*Develop* menu inspects the page; its console messages, errors and calls to methods the Web UI lacks
go to `foo_js_panel.log` (INFO with *Verbose logging*).

The page is served from a web address, as YouTube's embedded player requires (it refuses a page
without one with error 153, *Video player configuration error*), so Gatefold's YouTube view plays
videos. On Windows that's `https://foo-ui-webview2.local/`, the same address foo_ui_webview2 uses,
answered inside WebView2. On macOS WebKit can't answer an `https` address itself, so while the Web UI
is open JS Panel serves the template on `http://127.0.0.1:41790/` (the next free port up to 41799),
only to its own window: every request must carry a cookie with a token made at each start, and
anything else gets *403*. The server stops with the Web UI's last window. The page's saved settings
(`localStorage`) are copied once from the old `webui://app` address; the file
`foo_js_panel/webui-origin-migrated` in the profile marks that it's done.

**Web Panel:** the same template can also be one panel of a layout instead of the whole window: add
the *Web Panel* element in the Default UI or Columns UI layout editor, or `$panel(<name>,Web Panel,…)`
in a Panels UI skin, with any user interface. A template sees `window.getMode()` answer `panel` and
the window calls (minimize, maximize, full screen, frame) do nothing there.

With *Reload scripts when their files change* on, the Web UI and its panels reload when a file of the
template changes, so a template can be edited in any editor. On macOS ⌘ shortcuts reach the page as
Ctrl ones (`ctrlKey` is set), as templates written for Windows expect. Gatefold's `tags.write` writes
ReplayGain values (`replayGain`) and clears them (`clearReplayGain`); a `RATING` written to a Navidrome
track goes to the server through foo_navidrome. The template's files carry an `ETag`, so the page
revalidates them instead of downloading them again at every start, and the log says how long the page
took to load (`page loaded in … ms: N files (M unchanged)`).

**Caches:** decoded waveforms (`utils.GetWaveformAsync`, `GetWaveformAsyncV2` and the Web UI's
waveform calls) are kept in `foo_js_panel/cache/waveforms` (2000 tracks), so a track is decoded once;
a file that changes is decoded again. The Web UI decodes one waveform per window at a time: asking for
another track's cancels the one still decoding (with a streamed track, that's a whole download that
would compete with playback), and two requests for the same track share one decode. Album art of
streamed tracks (Navidrome) is kept, already resized, in `foo_js_panel/cache/art` for a week. Plain GET requests from `fetch`, XMLHTTP,
`utils.HTTPRequestAsync` and the Web UI's `net.fetch` whose answer allows caching (`Cache-Control:
max-age`, `Expires`; not `no-store`, `no-cache`, cookies or authorization) are answered from
`foo_js_panel/cache/http` until they expire. These folders can be deleted at any time.
