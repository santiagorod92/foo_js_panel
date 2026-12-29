# Themes and scripts from other panels

Running JS Panel inside Panels UI, Columns UI themes such as Eole and CaTRoX, and scripts written for JScript Panel 3 or WSH Panel Mod.

## Works with Panels UI

[Panels UI (reborn)](https://github.com/santiagorod92/foo_ui_panels) hosts a JS Panel like any
other panel: `$panel(Browser,JS Panel,0,40,%_width%,$eval(%_height% - 40))`, and
`panel.Browser.script = js/browser.js` in the skin's `foo_ui_panels.ini` picks the script that
panel runs (relative to the skin folder), so every JS Panel in a skin has its own. With JS Panel
installed, Panels UI's layout wizard also offers three layouts built on it, each written out with
its scripts in `js/`, ready to edit:
- **Albums + JS**: the Album browser with a now-playing bar (`js/now_playing.js`:
  the album cover, title, artist and album, progress; click to play/pause, wheel for next/previous).
- **Playlist + JS**: the playlist (double-click or Enter plays, Delete removes, drop files to
  add) with the same bar.
- **Library + Navidrome**: two JS Panels on the left, the Media Library as artists › albums
  (`js/library_tree.js`) and the Navidrome artists (`js/navidrome_artists.js`), next to the
  playlist. Click to select (a panel takes the keyboard when clicked), then double-click or Enter
  plays (the library one through a "Library selection" playlist) and Ctrl+double-click /
  Ctrl+Enter adds; arrows, Page Up/Down, Home/End move, ←/→ fold/unfold an artist.

Both components work without the other. The two share their drawing code (Panels UI's `gfx::Canvas`, GDI+ on Windows and
CoreGraphics/CoreText on macOS), so text and shapes look the same in both.

## Columns UI themes (Eole and others)

Themes made for Columns UI + Spider Monkey Panel ship a layout export, a `.fcl` file. Panels UI
turns one into a skin whose panels are JS Panels: **View › Panels UI › Import Columns UI layout…**
(Panels UI 1.20 or later). Its README's
[Importing a Columns UI layout](https://github.com/santiagorod92/foo_ui_panels/blob/main/docs/js-panel-and-navidrome.md#importing-a-columns-ui-layout)
lists what's converted. Third-party themes aren't included here: you download your own copy.

### Other authors' themes and scripts

`make themes-check` (macOS) fetches the themes listed in `tests/themes.tsv`, each at a fixed
commit, and runs every one of their panels in the engine, offline and sandboxed. It saves a
picture of each panel and `build/themes/report.md`, with the panels that load and paint and the
API names they use that JS Panel doesn't have yet. As of this release:

| Theme | Author | Panels | Notes |
|---|---|---|---|
| [Georgia-ReBORN](https://github.com/TT-ReBORN/Georgia-ReBORN) | TT | 1/1 | Its Audio Wizard peak meter reads what's playing (the waveform and full-track analysis stay empty). *Install from the author* sets it up with its fonts; on macOS its fonts are found by the names Windows uses for them. Its cache folders are made where it expects them on macOS too (its file name cleaner is patched in memory, see below). |
| [CaTRoX (QWR)](https://github.com/TheQwertiest/CaTRoX_QWR) | TheQwertiest | 16/16 | SMP 1.6 packages; Panels UI's *Import Columns UI layout…* on its `layout/theme.fcl` installs them, copies its fonts to the folder below and builds the skin, on macOS and Windows. |
| [Library Tree](https://github.com/regorxxx/Library-Tree-SMP) | regorxxx (after Wil-B) | 1/1 | regorxxx's maintained version, with many fixes over Wil-B's original. Its fonts (Font Awesome 4, EmojiTwo) load through `utils.LoadFont`, and *Install from the author* puts them in place. Its host check is patched in memory so it doesn't ask for Spider Monkey Panel 1.6.1 / JSplitter (also in Playlist Manager and World Map). |
| [Biography](https://hydrogenaudio.org/index.php/topic,112914.msg1086723.html#msg1086723) | Wil-B, maintained by regorxxx | 1/1 | Use regorxxx's current release from that Hydrogenaudio post: [Wil-B's original](https://github.com/Wil-B/Biography) (what's checked here, at a fixed commit) no longer downloads with today's sites and can crash foobar2000 under every host. |
| [Find & Play](https://github.com/Wil-B/Find-and-Play) | Wil-B | 1/1 | |
| [Spider Monkey Panel samples](https://github.com/TheQwertiest/foo_spider_monkey_panel/tree/master/component/samples) | TheQwertiest, marc2003 and others | 23/23 | `basic`, JS Smooth (Browser, Playlist, Playlist Manager) and JSPlaylist. |
| [DarkOneJSP3](https://github.com/Pav-Osmolski/DarkOneJSP3) | Pav-Osmolski (after tedGo) | 6/6 | JScript Panel 3. Copy its `user-components-x64/foo_jscript_panel3` folder's `helpers.txt` and `samples` into `<profile>/foo_js_panel/jsp3/`. |
| [Cadence](https://github.com/firenev22/cadence-foobar2000) | firenev22 | 1/1 | JScript Panel 3, one panel; use `panels/cadence-relative.stub.txt` with the theme in `<profile>/Cadence`. |
| [JSP3 scripts](https://github.com/dertex909/foobar2000-Jscript-Panel-3-scripts) | dertex909 | 3/3 | Buttons, output switcher, VU meter. |
| [Playlist Manager](https://github.com/regorxxx/Playlist-Manager-SMP) | regorxxx | 1/1 | Uses Spider Monkey Panel's `docs` files (built in) and JSplitter's extras (`utils.LoadFont`, `MD5`, `GetFolderSizeAsync`…); a few calls it checks for first (`fb.AddLocationsAsync`, `utils.RunCmdAsync`…) aren't there yet and it falls back. |
| [World Map](https://github.com/regorxxx/World-Map-SMP) | regorxxx | 1/1 | Same helpers as Playlist Manager. |
| [JSP3 contributions](https://github.com/ZoeySamples/foobar2000-JScriptPanel3-contributions) | ZoeySamples | 1/1 | Volume slider; the lyrics widget runs once its support files are in `jsp3/custom/`. The other widgets load icons from paths you edit in the script first. |

Like Eole's, Georgia-ReBORN's files are adapted in memory as they're read (nothing is written to
disk): its `CleanFilePath` only split paths at `\` and turned `/` into `_`, so on macOS its cache
landed in a flat `_Users_…` file; JS Panel makes it split at both.

`make mac-vm-catrox` and `make win11-arm-catrox ARCH=…` import CaTRoX into the test VMs'
foobar2000 through Panels UI and check its panels, fonts and log (after `make themes-check
THEMES=catrox`, which fetches it).

### Running the Eole theme

[Eole](https://github.com/Ottodix/Eole-foobar-theme) runs this way on Windows and macOS, with your
[Navidrome](https://www.navidrome.org/) server as the library if foo_navidrome is installed.

**You need:** foobar2000 v2, JS Panel, [Panels UI](https://github.com/santiagorod92/foo_ui_panels)
as the user interface and Eole itself. Optional:
[foo_navidrome](https://github.com/santiagorod92/foo_navidrome) 1.38 or later for the server's
tracks, ratings and artist photos. Columns UI, Spider Monkey Panel and Eole's other components
aren't needed.

1. **Install the components:** JS Panel and
   [Panels UI](https://github.com/santiagorod92/foo_ui_panels/releases/latest) (and foo_navidrome
   if you want it): double-click each `.fb2k-component` and restart foobar2000. Then
   *Preferences › Display › User interface module* → **Panels UI (reborn)** and restart
   foobar2000 again (close the layout wizard if it opens).
2. **Get Eole:** download it from its GitHub page (green *Code* button › *Download ZIP*) and
   unzip it anywhere.
3. **Import it:** *View › Panels UI › Import Columns UI layout…* and pick
   `themes/eole/columnsUI_eole.fcl` in the unzipped folder (the `.fcl` file is the layout Eole
   exported from Columns UI). Eole's `themes` and `wsh-data` folders are copied into your
   foobar2000 profile folder, the **Eole** skin is written and Panels UI switches to it.
4. **Set it up:**
   - **Dark theme:** Eole's ☰ menu (top left) › *Dark theme*, once in each view (Library,
     Playlists, Now playing…). If a panel shown later (such as the Library Tree) is still light,
     toggle it off and on while that panel is visible.
   - **Navidrome library:** on by default (*View › JS Panel › Navidrome tracks in the library*):
     the server's tracks join the Media Library in the filters, the Library Tree and the album
     browser. The first start after foobar2000 opens takes a moment while the list loads. With
     foobar2000 2.26.4 or newer, the server can instead be a Media Library folder (foo_navidrome
     1.50 or newer, the Media Library's network location dialog with a `navidrome://` address): when the library has one, `fb.GetLibraryItems()` and the templates use only the
     library's copy and JS Panel doesn't add the server's tracks a second time, so every song
     shows up once.
   - **Title bar:** Eole hides the system title bar and draws its own (drag it to move the window,
     double-click to maximize).
   - **Library filter:** the arrow next to *Genres* switches between Genres, Artists, Albums and
     the Library Tree. In Artists, the photos come from the Biography's cache and, for artists
     it hasn't seen yet, from Navidrome. The Library Tree's arrow menu picks its view (by folder,
     artist, album artist, album, genre, year).
   - **Tracklist background:** the tracks shown under an album take their colour from the cover,
     so a light cover gives a light list. Right-click the album browser › *Tracklist ›
     Background › Transparent background* keeps the theme's own colour.
   - **Biography:** last.fm, Wikipedia and AllMusic text, with photos from last.fm and
     Navidrome. On macOS last.fm's pages may answer foobar2000 with a JavaScript check instead
     (seen in testing; Windows got them), and then the Wikipedia text and the Navidrome photos
     still show.

Eole's view buttons (Library, Playlists, Now playing, Visualization, mini player) and its ☰ ›
*Skin settings › Panel layout* options switch the layout as on Columns UI. Eole's lyrics (ESLyric)
and spectrum (Shpeck) components don't exist on macOS, so the Now playing view's lyrics are Panels
UI's *Lyric Show* and the Visualization view is Panels UI's *Spectrum*.

JS Panel adapts Eole's own files as it loads them, without changing them on disk: `navidrome://`
tracks can be rated like local files, the Biography's and the Artists filter's photos also come
from Navidrome, and Enter in the Library Tree replaces the playlist with the selection and plays
it.

To update Eole, unzip the new version and import it again; your settings stay in
`PROFILE/foo_js_panel/properties/` (`PROFILE` is the foobar2000 profile folder). A skin built by
the Python scripts of JS Panel 1.1 and 1.2 names its panel scripts differently, so its panels start from
Eole's saved settings after the first import.

## JScript Panel 3 scripts

A script written for JScript Panel 3 runs with a compatibility layer over the same engine. It's
picked when the script's `// ==PREPROCESSOR==` header imports `lodash` or a JScript Panel 3 file, or
when it calls JScript Panel 3-only drawing (`gr.WriteText`, `FillRectangle`…):
- The header's `@name`, `@author` and `@version` are `window.Name` and `window.ScriptInfo`'s, for
  Spider Monkey Panel scripts too.
- `@import` lines load before the script: `lodash` is built in (3.10.1, the API JScript Panel 3
  scripts are written for, plus its `nest`), `%fb2k_component_path%`
  is `<profile>/foo_js_panel/jsp3/` and `%fb2k_profile_path%` the profile folder. JScript Panel 3's
  own `helpers.txt` and `samples` folder aren't included: copy them there from its
  `.fb2k-component` (it's a zip) to run scripts that import them. An import of
  `%fb2k_component_path%samples\js\lodash.min.js` gets the built-in lodash, whatever copy is there.
- Names are found whatever their case, as JScript Panel 3 found them (`window.repaint()`,
  `gr.fillrectangle`), for reading and for setting.
- `gr`: `Clear`, `FillRectangle`, `DrawRectangle`, `Fill/DrawRoundedRectangle`, `Fill/DrawEllipse`
  (centre and radii), `DrawImage`/`DrawBitmap` (opacity 0–1), `DrawImageWithMask`, `WriteText`,
  `WriteText2`, `WriteTextSimple`, `WriteTextLayout` with JSON font strings and the DirectWrite
  alignment, wrapping and trimming values; see below for `$rgb` and gradients.
- `window.GetFontDUI/CUI` return font strings; `IsDefaultUI`, `DPI`, `SetSelection`,
  `SetPlaylistTracking`, `SetPlaylistSelectionTracking`. `DPI` is 96 unless *View › JS Panel ›
  Scale scripts with the display DPI* is on (off by default): on Windows it then reports the
  display's DPI (168 at 175 %), so scripts that size their fonts with it look the same at any
  scaling, as in JScript Panel 3. The same setting applies to the `AppliedDPI` value
  `WScript.Shell.RegRead` answers. On macOS it stays 96: panels draw in points there.
- `utils`: `CalcTextWidth`, `CalcTextWidth2`, `CreateTextLayout(2)`, `InputBox`, `TextBox`,
  `ColourPicker(default)`, `MessageBox`, `Run`, `ReadUTF8`, `ListFiles`/`ListFolders` (`.toArray()`),
  `IsFolder`, `CreateFolder`, `RemovePath`, `RemoveFolderRecursive`, `RenamePath`, `CopyFile`,
  `GetLastModified`, `Get/SetClipboardText`, `Now`, `TimestampToDateString`,
  `DateStringToTimestamp`, `ReplaceIllegalChars`, `ConvertToAscii`, `HashString`, `LoadImage`,
  `LoadImageAsync`, `HTTPRequestAsync` (`on_http_request_done`), `DownloadFileAsync`, `DownloadImageAsync`.
- `fb`: `ComponentPath` (the folder above), `VersionString`, `CustomVolume`, `CheckComponent`;
  `GetAudioChunk(duration, offset)` (the playing audio: `ChannelCount`, `ChannelConfig`, `SampleRate`,
  `SampleCount`, `Data`; `null` while nothing plays); `GetAlbumArtStub(art_id)` is foobar2000's stub image for that kind (*Preferences › Display › Album art*), `null` when none is set.
- `plman`: `GetPlaylistItemCount`, `FindPlaylist`, `GetPlaylistSelectedIndexes`, `InvertSelection`,
  `RemovePlaylists`, `GetPlaybackOrders`, the lock-mask functions, `SelectQueryItems`,
  `SortPlaylistsByName`, `MovePlaylistSelectionV2`, `GetGUID(p)` / `FindByGUID(guid)` (-1 when there's
  none), the playlist recycler (`RecyclerCount`,
  `GetRecyclerName`, `GetRecyclerItems`, `RecyclerRestore`, `RecyclerPurge`).
- Handles and lists: `GetAlbumArt`/`GetAlbumArtAsync`/`GetAlbumArtThumbAsync`/`GetAlbumArtEmbedded`,
  `IsInLibrary`, `AddItem(s)`, `GetItem`, `InsertItem(s)`, `RemoveByIdx`, `Reverse`, `Randomise`,
  `SortByPath`…; images' `CreateBitmap`, `FlipRotate` and `Path` (the file an image was loaded from:
  the album art file, the track itself for embedded art, empty for an image made in the script).

Every sample of JScript Panel 3.8.5 loads and paints, album art included
(`make jsp3-check JSP3=<unzipped component>`).
Its buttons use Segoe Fluent Icons, which ships with Windows 11 only: on macOS, Panels UI's canvas draws
the icons the samples use (playback, rating, hearts, check boxes, chevrons, menu, volume, playback orders…)
as the matching Unicode symbols.
`PushLayer`/`PopLayer` clip; linear gradient brushes fill rectangles (other shapes and radial
brushes use the blend of their first and last stops); `$rgb` codes, `$font` codes and colour-range
arrays colour single-line text (wrapped text draws in one colour).

## WSH Panel Mod scripts

Scripts written for WSH Panel Mod (and WSH Panel Mod Plus), the panel most Columns UI themes from
before Spider Monkey Panel were made for, run with their own compatibility layer. It's picked when
the `// ==PREPROCESSOR==` header has a `@feature` line, or when the script uses a name only WSH Panel
Mod had (`window.GetColorCUI`, `CollectGarbage()`, `new VBArray`, `.toArray()`, `on_timer`
timer objects, `WatchMetadb`, `BoxBlur`, `fb.PlaybackOrder`, `fb.trace`…):
- Names are found whatever their case, as JScript found them (`fb.PlayBackOrder`,
  `gr.gdidrawtext`), for reading and for setting.
- `@import` lines load before the script, with `%fb2k_path%`, `%fb2k_component_path%` and
  `%fb2k_profile_path%`.
- JScript's globals: `CollectGarbage()`, `VBArray` (`toArray`, `getItem`, `ubound`…), `Enumerator`
  (over arrays, `FileSystemObject` collections and handle lists), `ScriptEngine()`; arrays answer
  `.toArray()`.
- The American spellings: `window.GetColorCUI` / `GetColorDUI`, `utils.GetSysColor`,
  `on_colors_changed()`, images' `GetColorScheme`.
- `window.CreateTimerInterval` / `CreateTimerTimeout` → a timer with `ID` and `Dispose()`, sent to
  `on_timer(id)` until `window.KillTimer(timer)`.
- `@feature "v1.4"` behaves as in WSH Panel Mod: without it, `on_selection_changed(handle)` gets
  the selected track, and a script that calls `window.WatchMetadb(handle)` only hears
  `on_metadb_changed(handle, fromhook)` for that track.
- The playlist functions WSH Panel Mod kept on `fb` (`fb.PlaylistCount`, `ActivePlaylist`,
  `GetPlaylistName`, `CreatePlaylist`…), `plman.GetPlaybackQueueCount`, `IsPlaybackQueueActive`,
  `GetPlaylistFocusItemHandle`, `InsertPlaylistItemsFilter` (skips tracks already in the playlist).
- `gdi.CreateStyleTextRender()`: outlined text draws a ring of copies under the text, glowing
  text a blurred halo, shadows a solid copy at the offset. Fonts' `Height`, `MeasureString`'s lowercase
  `x`, `y`, `lines`, `chars`, images' `BoxBlur` (a stack blur), `utils.PathWildcardMatch`, and
  `Dispose()` on fonts, lists, title formats and the tooltip.
- Not there: VBScript, `window.GetBackgroundImage()` (pseudo-transparency; it answers `null`, use
  a see-through Panels UI panel instead), `utils.GetAlbumArt(rawpath)` and
  `GetAlbumArtEmbedded(rawpath)` (they answer `null`; `GetAlbumArtV2` and `GetAlbumArtAsync`
  work), tooltip custom painting, themed progress bars and buttons (`CreateThemeManager` only draws
  tree expand glyphs).

The 24 samples that came with WSH Panel Mod 1.5.6 load and paint, except `Preprocessor`, which
imports a file it asks you to copy next to `foobar2000.exe` first.
