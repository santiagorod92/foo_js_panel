#!/usr/bin/env bash
usage() {
  cat <<'USAGE'
Usage: scripts/ui-test.sh <mac|mac-vm|win11-arm|wine> smoke|dragdrop|jsp3|wsh|reload|import|editor|windowless|textdisplay|features|mcp (mac-vm: smoke|jsp3|wsh|reload|editor|editor-error|httpcache|windowless|catrox|textdisplay|features|mcp|webui|webui-gf|webpanel; win11-arm: webui|webui-gf|webpanel too)
       scripts/ui-test.sh win11-arm catrox
       scripts/ui-test.sh win11-arm menus|images|wheel|editor
wine runs the win11-arm scenarios (x64) in foobar2000 under Linux Wine, in foo_navidrome's
scripts/wine-linux.sh container (Arch, wine-staging, the AUR foobar2000, WebView2 158): the
same steps, input through xdotool on its Xvfb screen, the Web UI's port reached directly.
Runs tests/scripts/smoke.js in a real foobar2000, hosted by Panels UI through the
tests/skins/panels-ui-embed skin, and asserts on foo_js_panel.log: the session banner, the
script loading (include + titleformat), on_size, two paints (the second after the interval timer
cleared itself), SetTimeout, whether foo_navidrome is reachable (its artists when configured), and from two
panels: properties, fb paths, a main menu command by path, a library query, plman and NotifyOthers. The active skin, the default script and the verbose-logging
setting are put back afterwards (on mac also every component it replaced); the screenshot lands in build/ui-test/.
menus (win11-arm) runs tests/scripts/menus.js instead: a popup menu with the Playback main menu,
checked/grayed items, a radio submenu and the playlist context menu (screenshot, then a click
outside it), then utils.InputBox (screenshot, types "hi" + Enter), then a click on the panel and
"a" (on_focus, on_char, on_key_up), then utils.ColourPicker (screenshot, Esc keeps the default), then window.ShowProperties
(screenshot, Esc);
it asserts each result in the log.
editor (win11-arm) runs tests/scripts/editor.js, whose line 3 doesn't parse, opens Edit script… from the
panel's menu and takes a screenshot: the editor opens on line 3, its number in red.
On mac and mac-vm, editor runs tests/scripts/editor-open.js instead, which opens its own editor with
window.EditScript() (mac-vm takes a screenshot: the code is highlighted).
windowless runs tests/scripts/windowless.js as a windowless JS Panel (tests/skins/panels-ui-windowless:
panel.WL.windowless = 1): Panels UI draws it into its own frame over a red skin box, with skin text
above it; the test clicks the panel, presses a, scrolls (mac) and takes a screenshot.
import runs tests/scripts/import.js, which asks Panels UI (SKIN:IMPORT_FCL:<path>) to import Eole's
columnsUI_eole.fcl: on mac the copy in the profile, in the VM an unzipped copy outside it (so its
themes/ and wsh-data/ are copied in); it asserts that the new skin runs Eole's panels, then
removes the skins it made. Needs Eole in this Mac's profile.
catrox (mac-vm, win11-arm) pushes CaTRoX (build/themes/src/catrox, fetched by make themes-check THEMES=catrox)
to the guest and runs a copy of tests/scripts/catrox.js that imports its layout/theme.fcl: it asserts
that the theme's fonts load, that its Panel Stack Splitter panels run (Menu, the top panel, the
seekbar) without errors, takes a screenshot, then removes the skin, packages and fonts it added.
reload runs a copy of tests/scripts/reload.js, changes it on disk while foobar2000 runs and asserts
that the panels reload it by themselves (Reload scripts when their files change).
jsp3 runs tests/scripts/jsp3.js, a JScript Panel 3 style script (preprocessor header, the bundled
lodash, string fonts, WriteText, Clear, centre/radius ellipses) and takes a screenshot.
textdisplay builds tests/scripts/textdisplay.js from the built-in Text display sample (src/core/sample_script.cpp)
with 40 long lines of text and tests/scripts/textdisplay-hook.js, which logs its line count and scrollbar, scrolls
with the wheel and logs the new offset.
features builds tests/scripts/features.js from the built-in Waveform seekbar sample and tests/scripts/features-hook.js:
SMP's docs files from fb.ComponentPath (built in), the jsp:ui module, a fb.RegisterMainMenuCommand command run
through fb.RunMainMenuCommand, utils.GetWaveformAsync on the active playlist's first track and the
Write API typings menu command; then takes a screenshot of the waveform.
mcp turns on the MCP server (View > JS Panel > MCP server) with a test token, runs a copy of
tests/scripts/mcp.js and drives the server with scripts/mcp-check.sh (win11-arm: through an ssh
tunnel to the guest's port): every tool on the first panel, the PNG from screenshot_panel lands in
build/ui-test/. The server's setting and token are put back afterwards.
webui (mac, mac-vm) makes the Web UI the user interface with tests/webui as its template (a page
that calls the window.fb2k bridge like a foo_ui_webview2 theme: playlists, titleformat, menus,
artwork, a waveform, PCM through the emulated shared buffer, playback with its events, the
spectrum), asserts its log lines, takes a screenshot, then puts the UI module back.
webpanel (mac, mac-vm, win11-arm) shows tests/skins/panels-ui-webpanel: a JS Panel and a Web Panel side by side
in Panels UI, the Web Panel running tests/webui-panel as the Web UI template (the UI module stays Panels UI);
the page reports window.getMode = panel and that window.minimize leaves foobar2000 alone.
webui-gf does the same with tests/webui-gf, a Gatefold 2.x style template that gets window.gf: a round of
gf calls (equalizer, ReplayGain write and clear, playback speed, tray, taskbar, backdrop, player shortcuts), the live
audio stream (a local track on repeat through Null Output), then the theme updating itself (storage.write of a new
version, theme.activate, theme.rollback).
editor-error (mac-vm) runs tests/scripts/editor.js, which has a syntax error, clicks the error view's Copy details
(the clipboard gets the error) and then the error itself, and asserts the editor opens on its line.
httpcache (mac-vm) serves a counter on the guest's 127.0.0.1:41799 (Cache-Control: max-age=60) and runs
tests/scripts/httpcache.js: a second fetch of the same URL comes from JS Panel's HTTP cache, another URL doesn't.
navidrome (mac-vm, win11-arm) points foo_navidrome at NAVIDROME_TEST_URL as NAVIDROME_TEST_USERNAME /
NAVIDROME_TEST_PASSWORD (a read-only account; foo_navidrome's own server settings are put back afterwards),
clears the waveform cache and runs tests/webui-nd as the Web UI template: six Navidrome tracks played through
Null Output and skipped every 1.5 s, asking for each one's waveform the way Gatefold does. It prints how long
each track took to start and each waveform to arrive, and fails when a track doesn't start within 15 s, the
last waveform doesn't arrive, or the host ever decodes two waveforms at once.
wsh runs tests/scripts/wsh.js, a WSH Panel Mod style script (@feature header, GetColorDUI,
GetSysColor, VBArrays, Enumerator, a timer object with on_timer, a style text render, the
lowercase MeasureString fields), asserts that reading a name JS Panel lacks is logged, and takes a
screenshot.
dragdrop runs tests/scripts/dragdrop.js: the big panel copies two tracks to the clipboard
and reads them back, then a mouse drag from it to the small panel (fb.DoDragDrop) drops them into a
'jsp-drop' playlist through on_drag_drop; it asserts the clipboard, the drop and the source's effect (on mac the drag is asynchronous, so
DoDragDrop answers 0 there, and the clipboard's text is put back afterwards). WINDOWLESS=1 makes the small panel
windowless (tests/skins/panels-ui-dragdrop-windowless), so the drop goes through Panels UI's own drop target.
images (win11-arm) runs tests/scripts/images.js: off-screen images drawn with GetGraphics,
translucent shapes, a circle mask, a blurred shadow, a rotated image and a colour scheme, then
takes a screenshot (compare with make render SCRIPT=tests/scripts/images.js on macOS).
wheel (win11-arm) runs tests/scripts/wheel.js and sends touchpad-sized wheel events (a third of a
notch each) and one whole notch: on_mouse_wheel only gets whole steps, never 0. WINDOWLESS=1 runs
it as a windowless panel (tests/skins/panels-ui-windowless), so the wheel goes through Panels UI.
  mac        this Mac's foobar2000 (build-mac/, make mac-build first); needs Panels UI built
             in ../foo_ui_panels/build-mac
  mac-vm     the macOS VM on this Mac (terminal-mac, ../foo_navidrome/scripts/terminal-mac.sh,
             MAC_VM=...): the bundles, scripts/ and tests/ are copied to ~/jsp-test in the guest,
             mac-local.sh runs there over ssh, so this Mac's desktop and foobar2000 are never
             touched; screenshot in build/ui-test/. No dragdrop (terminal-mac's drag is one
             atomic action, too quick for an NSDraggingSession) and no import (no Eole there)
  win11-arm  the Windows 11 ARM VM (../foo_navidrome/scripts/win11-arm.sh, WIN11_ARM=...);
             ARCH=arm64ec (default), x64 (same ARM foobar2000) or x86 (portable 32-bit install);
             Panels UI must already be the guest's UI module
USAGE
}
case "${1:-}" in -h|--help|'') usage; exit 0 ;; esac

set -euo pipefail
REPO="$(cd "$(dirname "$0")/.." && pwd)"
PLATFORM="$1"
SCENARIO="${2:-smoke}"
case "$PLATFORM:$SCENARIO" in mac-vm:import|mac-vm:dragdrop) usage >&2; exit 2 ;; mac-vm:catrox|win11-arm:catrox|wine:catrox|mac-vm:editor-error|mac-vm:httpcache|mac:webui|mac-vm:webui|win11-arm:webui|wine:webui|mac:webui-gf|mac-vm:webui-gf|win11-arm:webui-gf|wine:webui-gf|mac-vm:navidrome|win11-arm:navidrome|wine:navidrome|mac:webpanel|mac-vm:webpanel|win11-arm:webpanel|wine:webpanel|*:smoke|*:dragdrop|*:jsp3|*:wsh|*:reload|*:import|*:menus|*:audio|*:textdisplay|*:features|*:mcp|mac:layout|mac-vm:layout|win11-arm:images|win11-arm:wheel|wine:images|wine:wheel|wine:menus|*:editor|*:windowless) ;; *) usage >&2; exit 2 ;; esac
SHOTS="$REPO/build/ui-test"
mkdir -p "$SHOTS"
if [ "$SCENARIO" = navidrome ]; then
  for v in NAVIDROME_TEST_URL NAVIDROME_TEST_USERNAME NAVIDROME_TEST_PASSWORD; do
    [ -n "${!v:-}" ] || { echo "navidrome needs $v (the test server and its read-only account)" >&2; exit 2; }
  done
fi
if [ "$SCENARIO" = textdisplay ]; then
  td_text='[%title%]$crlf()$crlf()'
  for i in $(seq 1 40); do td_text+="Line $i of the JS Panel text display check, long enough to wrap in a narrow panel\$crlf()"; done
  { awk '/kTextDisplay = R"JS\(/{f=1;next} f&&/^\)JS";/{exit} f' "$REPO/src/core/sample_script.cpp" |
      TD_TEXT="$td_text" perl -0pe 's/String\.raw`.*?`;/"String.raw`$ENV{TD_TEXT}`;"/se'
    cat "$REPO/tests/scripts/textdisplay-hook.js"; } > "$REPO/tests/scripts/textdisplay.js"
  grep -q 'Line 40 of' "$REPO/tests/scripts/textdisplay.js" || { echo "couldn't build tests/scripts/textdisplay.js" >&2; exit 1; }
fi
if [ "$SCENARIO" = features ]; then
  { awk '/kWaveform = R"JS\(/{f=1;next} f&&/^\)JS";/{exit} f' "$REPO/src/core/sample_script.cpp"
    cat "$REPO/tests/scripts/features-hook.js"; } > "$REPO/tests/scripts/features.js"
  grep -q 'GetWaveformAsyncV2(h, points)' "$REPO/tests/scripts/features.js" || { echo "couldn't build tests/scripts/features.js" >&2; exit 1; }
fi
FEATURES_EXPECT=('foo_js_panel .* QuickJS' 'features: docs codepage=65001 rgb=ff010203' 'features: ui visible=true'
                 'features: waveform points=800 rms=800 finite=true' 'features: jsplitter points=300 float32=true finite=true progress=true' 'features: run=true' 'features: dynamic 7' 'features: typings=true')
TEXTDISPLAY_EXPECT=('foo_js_panel .* QuickJS' 'textdisplay: lines=[4-9][0-9] bar=true max=[1-9]' 'textdisplay: scrolled offset=[1-9][0-9]* first=')
ACTIVE_SKIN='cfg_var.2A7E4C11-8B3F-4D6A-9E52-1C8F3A6B0D24'
DEFAULT_SCRIPT='cfg_var.4876F6EE-F0D3-47D7-BFA4-58D677FC9ADF'
VERBOSE='cfg_var.BBE2ECF8-9204-42D9-A7F1-0D5293B95080'
MCP_ENABLED='cfg_var.6D3B1F84-2A7C-4E19-9B52-C1087FE34D26'
MCP_TOKEN='cfg_var.0E8C4A17-93D2-4B6F-A83E-5F21B97C06D4'
MCP_TEST_TOKEN='ui-test-token-0123456789abcdef'
PANEL_FONTS='cfg_var.805DA140-A5DF-4406-ACDB-8068D8D07D54'
SMOKE_FONT='Courier New, 17, bold'
MCP_EXPECT=('foo_js_panel .* QuickJS' 'mcp: ready' 'server listening on http://127[.]0[.]0[.]1:[0-9]+/mcp' 'mcp: applied' 'mcp: click 20,20 n=1')
SKIN=panels-ui-embed
[ "$SCENARIO" = windowless ] && SKIN=panels-ui-windowless
[ "$SCENARIO" = webpanel ] && SKIN=panels-ui-webpanel
[ "$SCENARIO" = dragdrop ] && [ "${WINDOWLESS:-0}" = 1 ] && SKIN=panels-ui-dragdrop-windowless
[ "$SCENARIO" = wheel ] && [ "${WINDOWLESS:-0}" = 1 ] && SKIN=panels-ui-windowless
SEGOE=true
[ "$PLATFORM" = wine ] && SEGOE=false
EXPECT=('foo_js_panel .* QuickJS' 'smoke: loaded, include ok' 'smoke: size ' 'smoke: paint .* ticks=0'
        'smoke: timeout ok' 'smoke: timer ok' 'smoke: paint .* ticks=3' 'smoke: navidrome available='
        'smoke: properties runs=[0-9]+' 'smoke: paths profile=true foobar=true version=[0-9]' 'smoke: menu Playback/Stop=true nope=false'
        'smoke: library=[0-9]+ tracks=[0-9]+ query=[0-9]+' 'smoke: plman playlists=[0-9]+ .* guid=true noguid=-1' 'smoke: notify from [0-9]+ to [0-9]+' 'smoke: menus built' 'smoke: pixels ff386898 fff80808:1$' 'smoke: activex fso=hello files=1 gone=true reg=10 ui=0 timers=function'
        'smoke: state outputs=[1-9][0-9]* active=1 dsp=[0-9]+ rg=true lock=AddItems\+RenamePlaylist/foo_js_panel unlocked=0 charset=0 map=AB' 'smoke: state-cb top=(true|false)'
        'smoke: script command run=true' 'smoke: main menu 2' 'smoke: tooltip smoke tooltip [0-9]+' 'smoke: zh simp=true trad=true sel=number scrollbar=true' 'smoke: recycle gone=true'
        'smoke: theme dui=ff[0-9a-f]{6},ff[0-9a-f]{6} cui=ff[0-9a-f]{6} font=Courier New 17 style=1 playlists=Courier New console-own=true sys=ff[0-9a-f]{6}'
        "smoke: fonts segoe=$SEGOE semibold=$SEGOE nope=false fallback=true"
        'smoke: ini write=true read=[0-9]+,js panel missing=def package=null' 'smoke: queue found=true contents=[1-9][0-9]* removed=true'
        'smoke: queue-cb origin=0' 'smoke: add-locations items=1' 'smoke: module answer=42' 'smoke: fetch TypeError'
        'smoke: skin variable jsp.smoke=[0-9]+' 'smoke: skin message smoke-skin n=1 from=[0-9]+'
        'smoke: navidrome search (artists=[1-9][0-9]* albums=[0-9]+ tracks=[0-9]+ path=(navidrome|none)|skipped)'
        'smoke: dark=boolean wizard=true state=[0-2]' 'smoke: html dialog ok JS Panel dialog 2' 'smoke: html dialog closed')

say() { printf '==> %s\n' "$*"; }
fail() { printf 'FAIL: %s\n' "$*" >&2; exit 1; }

all_seen() {
  local re
  for re in "${EXPECT[@]}"; do grep -aEq "$re" <<<"$1" || return 1; done
}

check_log() {
  local log="$1" missing=0
  for re in "${EXPECT[@]}"; do
    if grep -aEq "$re" <<<"$log"; then echo "  ok   $re"; else echo "  FAIL $re"; missing=1; fi
  done
  local errors; errors="$(grep -a '  ERROR  ' <<<"$log" | grep -avE "${EXPECTED_ERRORS:-^$}" || true)"
  if [ -n "$errors" ]; then echo "  FAIL errors in the log:"; head -5 <<<"$errors"; missing=1; fi
  return "$missing"
}

IMPORT_EXPECT=('foo_js_panel .* QuickJS' 'import: layout found' 'import: requested' 'loaded .*foo_ui_panels-skins.Eole[^/\\]*.js.titlebar[.]js')
CATROX_EXPECT=('foo_js_panel .* QuickJS' 'catrox: layout found' 'catrox: requested' 'font loaded: fontawesome[.]ttf'
               'font loaded: Guifx v2 Transports[.]ttf' 'loaded .*foo_ui_panels-skins.Theme.js.Menu[.]js'
               'loaded .*foo_ui_panels-skins.Theme.js.Top_Panel[.]js' 'loaded .*foo_ui_panels-skins.Theme.js.SeekBar(_2)?[.]js')
RELOAD_EXPECT=('foo_js_panel .* QuickJS' 'reload: generation 1' 'reload: generation 2')
JSP3_EXPECT=('foo_js_panel .* QuickJS' 'jsp3: stub=(image|null)' 'jsp3: paths display=(true|none) raw=(true|none) art=(none|path) made=""' 'jsp3: loaded lodash=function chunks=2 dui=true dark=boolean files=number now=true caseless=function release=true' 'jsp3: paint w=[1-9][0-9]*')
WSH_EXPECT=('foo_js_panel .* QuickJS' 'wsh: loaded colour=number sys=number playlists=true glob=number enum=6 vb=2 height=true match=true'
            'uses fb[.]NoSuchWshApi, which JS Panel doesn.t implement' 'wsh: paint lines=1 chars=20' 'wsh: timer ticks=2')
WINDOWLESS_EXPECT=('foo_js_panel .* QuickJS' 'windowless panel WL runs' 'windowless: loaded name=WL transparent=true'
                   'windowless: size [1-9][0-9]*x[1-9][0-9]*' 'windowless: paint .* n=1' 'windowless: timer ok' 'windowless: paint .* n=3'
                   'windowless: move' 'windowless: focus true' 'windowless: down [0-9]+,[0-9]+' 'windowless: up [0-9]+,[0-9]+' 'windowless: key 65')
DRAGDROP_EXPECT=('foo_js_panel .* QuickJS' 'dragdrop: clipboard copied=true has=true count=2' 'dragdrop: ready source'
                 'dragdrop: ready target' 'dragdrop: enter effect=[1-3]' 'dragdrop: drop at ' 'dragdrop: added 2 active=true selected=2')
MENUS_EXPECT=('foo_js_panel .* QuickJS' 'menus: showing' 'menus: picked 0' 'inputbox: showing' 'inputbox: value=hi$'
              'menus: focus true' 'menus: char a' 'menus: key_up 65' 'picker: showing' 'picker: colour=ff123456' 'properties: showing')
DEFAULT_UI_MODULE='6EBCE8DE-A55C-4E09-9EFE-A8B6A66D69FD'
CUSTOM_LAYOUT_ID='93759692-3FF5-4301-8E1A-237D98BCB38F'
WEB_UI_MODULE='8A3F5C21-6D4E-4B97-A10C-3E72D95846B3'
PANELS_UI_MODULE='6F0A1B2C-3D4E-4F50-9A1B-2C3D4E5F6071'
WEB_TEMPLATE='cfg_var.2D6B9E14-7C30-4A85-9F42-0B81E65DA327'
ND_CFG="'cfg_var.A1B2C3D4-1111-2222-AABB-CCDDEEFF0101','cfg_var.A1B2C3D4-1111-2222-AABB-CCDDEEFF0102','cfg_var.A1B2C3D4-1111-2222-AABB-CCDDEEFF0103','cfg_var.A1B2C3D4-1111-2222-AABB-CCDDEEFF010A','cfg_var.A1B2C3D4-1111-2222-AABB-CCDDEEFF011B','cfg_var.A1B2C3D4-1111-2222-AABB-CCDDEEFF011C'"
ND_DELETE_SQL="delete from configStrings where name in ($ND_CFG);"
ND_SAVE_SQL="select 'insert or replace into configStrings(name,value) values(''' || name || ''',cast(X''' || hex(value) || ''' as text));' from configStrings where name in ($ND_CFG);"
nd_quote() { printf "'%s'" "$(printf '%s' "$1" | sed "s/'/''/g")"; }
nd_set_sql() {
  local k='cfg_var.A1B2C3D4-1111-2222-AABB-CCDDEEFF'
  echo "$ND_DELETE_SQL
insert into configStrings(name,value) values('${k}0101',$(nd_quote "$NAVIDROME_TEST_URL")),('${k}0102',$(nd_quote "$NAVIDROME_TEST_USERNAME")),('${k}0103',$(nd_quote "$NAVIDROME_TEST_PASSWORD"));"
}
nd_report() {
  grep -aE 'navidrome: (library|track|summary)|waveform (decoding|decoded|aborted|[A-Z_]+ in)' <<<"$1" | sed -E 's/^[0-9:.]+ +INFO +web +\[[^]]*\] (\[main\] )?/    /' || true
  if grep -aEq 'waveform decoding, ([2-9]|[1-9][0-9]+) at once' <<<"$1"; then echo "  FAIL the host decoded more than one waveform at once"; return 1; fi
  return 0
}
WIN_UI_MODULE='cfg_var.094A28DA-C6E8-4392-BAF1-AD0F29E5B303'
WIN_UI_KNOWN='cfg_var.AD13B1D4-A6F7-425E-A93B-2A3C7DC37A93'
WIN_WEB_UI_BYTES='215C3F8A4E6D974BA10C3E72D95846B3'
WEBUI_EXPECT=('foo_js_panel .* QuickJS' 'host started, [0-9]+ methods' 'webui: bridge platform=macos html=platform-mac' 'webui: main menu items=[1-9]'
              'webui: waveform points=64' 'webui: pcm bytes=[0-9]+ frames=[0-9]+' 'webui: playing state=.*playing.* ticks=many position=moving'
              'webui: spectrum bands=16' 'webui: done ok=[0-9]+ failed=0')
NAVIDROME_EXPECT=('foo_js_panel .* QuickJS' 'navidrome: library total=[1-9][0-9]*' 'navidrome: summary started=6/6 answered=6/6 aborted=[0-9]+ last=peaks'
                  'navidrome: verdict=ok' 'waveform decoding, 1 at once' 'waveform decoded in [0-9]+ ms')
WEBUIGF_EXPECT=('foo_js_panel .* QuickJS' 'webui-gf: page v1 step=start fb2k=undefined host=JS Panel version=[0-9.]+ dataDir=%profile%'
                'webui-gf: keys cmd-as-ctrl=ok caps=rgWrite,playlistEdit,libraryChanges'
                'webui-gf: calls playlists=[1-9][0-9]* state=[a-z]+ albums=[0-9]+ tf=1 menu=[1-9][0-9]* zoom=1 storage=hello entries=1'
                'webui-gf: eq enabled=true inChain=true gain=6 preamp=12 bands=10 event=true power=boolean' 'webui-gf: library rev=number same=true old=true offset=(true|n/a)' 'webui-gf: waves shared=ok superseded=ok next=true' 'webui-gf: waves decoded=peaks next=peaks' 'webui-gf: edit replace=3 undo=false/true relink=1/1 rows=ok' 'webui-gf: replaygain write=done gain=-6.5 peak=0.5 clear=done cleared=true' 'webui-gf: stream tag=gf-test channels=[1-9] rate=[1-9][0-9]+ cap=true written=true even=true reopened=true' 'webui-gf: speed set=1.5/true varispeed=0.8/false inChain=true event=true rate=1.5' 'playback speed: 1.5' 'webui-gf: shell tray=true items=5 hide=true buttons=(2|unsupported) backdrop=boolean/true shortcut=false import=false' 'webui-gf: calls done ok=[0-9]+ failed=0 theme=[0-9.]+' 'updated by the page to 9[.]9[.]9' 'webui-gf: updated page=v2 previous=string'
                'rolled back by the page' 'webui-gf: rolled back page=v1')
WEBPANEL_EXPECT=('foo_js_panel .* QuickJS' 'smoke: paint' 'webpanel: mode=panel window=panel-[0-9]+ html=platform-mac state=[a-z]+ minimized=false'
                 'reloading the Web UI: a file of jsp-webui-test changed')
AUDIO_EXPECT=('foo_js_panel .* QuickJS' 'audio: play' 'audio: level -([0-9]|[1-8][0-9])[.][0-9] lufs -?[0-9]+[.][0-9] corr -?[0-9][.][0-9]{2}')
MAC_PROFILE="$HOME/Library/foobar2000-v2"
MAC_VM="${MAC_VM:-$REPO/../foo_navidrome/scripts/terminal-mac.sh}"
MAC_REPO="$REPO"
m() { bash -c "$1"; }
mac_vm_init() {
  [ -x "$MAC_VM" ] || fail "no $MAC_VM (clone foo_navidrome next to this repo, or set MAC_VM)"
  m() { "$MAC_VM" ssh "$1"; }
  local home; home="$(m 'echo $HOME')"
  [ -n "$home" ] || fail "no ssh into the VM ($MAC_VM status)"
  m 'ioreg -n Root -d1 | grep -q "CGSSessionScreenIsLocked\"=Yes"' && fail "the VM's session is locked: unlock it from $MAC_VM open (a locked screen hides foobar2000 and pauses its pages)"
  MAC_PROFILE="$home/Library/foobar2000-v2"
  MAC_REPO="$home/jsp-test/foo_js_panel"
  [ -d "$REPO/../foo_ui_panels/build-mac/foo_ui_panels.component" ] || fail "no ../foo_ui_panels/build-mac/foo_ui_panels.component (make mac-build there)"
  say "push the bundles, scripts and tests"
  m "rm -rf ~/jsp-test && mkdir -p ~/jsp-test/foo_js_panel ~/jsp-test/foo_ui_panels"
  tar -C "$REPO" -cf - scripts tests build-mac/foo_js_panel.component | m "tar -xf - -C '$MAC_REPO'"
  tar -C "$REPO/../foo_ui_panels" -cf - build-mac/foo_ui_panels.component | m "tar -xf - -C ~/jsp-test/foo_ui_panels"
}
mac_quit() {
  if [ "$PLATFORM" = mac-vm ]; then "$MAC_VM" fb2k stop >/dev/null 2>&1 || true; return 0; fi
  osascript -e 'tell application "foobar2000" to quit' >/dev/null 2>&1 || true
  for _ in $(seq 1 20); do pgrep -x foobar2000 >/dev/null || break; sleep 0.5; done
}
mac_launch() {
  if [ "$PLATFORM" = mac-vm ]; then "$MAC_VM" fb2k start; else open -a foobar2000; fi
}
mac_crashes() { m 'ls ~/Library/Logs/DiagnosticReports 2>/dev/null | grep -c "^foobar2000" || true'; }
mac_restore() {
  mac_quit
  if [ -n "${MAC_ND_SAVED:-}" ]; then
    printf '%s\n' "$MAC_ND_RESTORE" | m "sqlite3 '$MAC_DB'"
    m "rm -rf '$MAC_PROFILE/foo_js_panel/cache/waveforms'"
    say "restored foo_navidrome's server settings"
  fi
  if [ -n "${MAC_WEB_SAVED:-}" ]; then
    m "sqlite3 '$MAC_DB' \"insert or replace into configStrings(name,value) values('ui.module','$MAC_PREV_MODULE');\""
    if [ -n "$MAC_PREV_TEMPLATE" ]; then m "sqlite3 '$MAC_DB' \"insert or replace into configStrings(name,value) values('$WEB_TEMPLATE','$MAC_PREV_TEMPLATE');\""
    else m "sqlite3 '$MAC_DB' \"delete from configStrings where name='$WEB_TEMPLATE';\""; fi
    m "rm -rf '$MAC_PROFILE/webview-ui/jsp-webui-test' '$MAC_PROFILE/webview-ui/.jsp-webui-test.old' '$MAC_PROFILE/foo_js_panel/web-data/jsp-webui-test'; rmdir '$MAC_PROFILE/webview-ui' '$MAC_PROFILE/foo_js_panel/web-data' 2>/dev/null; true"
    say "restored the UI module and the Web UI template"
  fi
  if [ -n "${MAC_LAYOUT_SAVED:-}" ]; then
    m "sqlite3 '$MAC_DB' \"insert or replace into configStrings(name,value) values('ui.module','$MAC_PREV_MODULE');\""
    if [ -n "$MAC_PREV_LAYOUT_ID" ]; then m "sqlite3 '$MAC_DB' \"insert or replace into configStrings(name,value) values('Mac.UI.layoutID','$MAC_PREV_LAYOUT_ID');\""
    else m "sqlite3 '$MAC_DB' \"delete from configStrings where name='Mac.UI.layoutID';\""; fi
    m "if [ -f '$MAC_LAYOUT_SAVED' ]; then cp '$MAC_LAYOUT_SAVED' '$MAC_PROFILE/UI-Layout.txt'; else rm -f '$MAC_PROFILE/UI-Layout.txt'; fi"
    say "restored the UI module and the layout"
  fi
  [ "$SCENARIO" = httpcache ] && m "pkill -f 'LocalPort=>41799' 2>/dev/null; true"
  if [ -n "${MAC_PUI_SAVED:-}" ]; then
    m "sqlite3 '$MAC_DB' \"insert or replace into configStrings(name,value) values('ui.module','$MAC_PUI_PREV');\""
    say "restored the UI module"
  fi
  m "MAC_LOCAL_STATE='$MAC_LOCAL_STATE' '$MAC_REPO/scripts/mac-local.sh' --restore"
  if [ -n "$MAC_PREV_VERBOSE" ]; then m "sqlite3 '$MAC_DB' \"insert or replace into configInts(name,value) values('$VERBOSE',$MAC_PREV_VERBOSE);\""
  else m "sqlite3 '$MAC_DB' \"delete from configInts where name='$VERBOSE';\""; fi
  if [ -n "$MAC_PREV_PANEL_FONTS" ]; then m "sqlite3 '$MAC_DB' \"insert or replace into configStrings(name,value) values('$PANEL_FONTS',cast(X'$MAC_PREV_PANEL_FONTS' as text));\""
  else m "sqlite3 '$MAC_DB' \"delete from configStrings where name='$PANEL_FONTS';\""; fi
  if [ "$SCENARIO" = mcp ] || [ "$SCENARIO" = webui ]; then
    if [ -n "$MAC_PREV_MCP" ]; then m "sqlite3 '$MAC_DB' \"insert or replace into configInts(name,value) values('$MCP_ENABLED',$MAC_PREV_MCP);\""
    else m "sqlite3 '$MAC_DB' \"delete from configInts where name='$MCP_ENABLED';\""; fi
    if [ -n "$MAC_PREV_MCP_TOKEN" ]; then m "sqlite3 '$MAC_DB' \"insert or replace into configStrings(name,value) values('$MCP_TOKEN','$MAC_PREV_MCP_TOKEN');\""
    else m "sqlite3 '$MAC_DB' \"delete from configStrings where name='$MCP_TOKEN';\""; fi
    m "find '$MAC_PROFILE/foo_js_panel/backups' \\( -name 'mcp.js.*.orig' -o -name 'index.html.*.orig' \\) -delete 2>/dev/null; rmdir '$MAC_PROFILE/foo_js_panel/backups' 2>/dev/null; true"
  fi
  if [ -n "${MAC_SKINS_BEFORE:-}" ]; then
    local d
    for d in $(m "ls '$MAC_PROFILE/foo_ui_panels-skins'"); do
      grep -qxF "$d" "$MAC_SKINS_BEFORE" || m "rm -rf '$MAC_PROFILE/foo_ui_panels-skins/$d'"
    done
    rm -f "$MAC_SKINS_BEFORE"
  fi
  m "rm -rf '$MAC_PROFILE/foo_ui_panels-skins/$SKIN' '$MAC_LOCAL_STATE'"
  [ -n "${MAC_CLIP:-}" ] && { m pbcopy < "$MAC_CLIP"; rm -f "$MAC_CLIP"; }
  local dir
  for dir in ${MAC_NEW_DIRS:-}; do m "rm -rf '$MAC_PROFILE/$dir'"; done
  [ "$PLATFORM" = mac-vm ] && m 'rm -rf ~/jsp-test'
  return 0
}

mac_smoke() {
  local log
  [ -d "$REPO/build-mac/foo_js_panel.component" ] || fail "no build-mac/foo_js_panel.component (make mac-build)"
  [ "$PLATFORM" = mac-vm ] && mac_vm_init
  MAC_DB="$MAC_PROFILE/config.sqlite"
  MAC_LOG="$MAC_PROFILE/foo_js_panel.log"
  MAC_LOCAL_STATE="$(m 'mktemp -d')"
  MAC_PREV_VERBOSE="$(m "sqlite3 '$MAC_DB' \"select value from configInts where name='$VERBOSE'\"")"
  MAC_PREV_MCP="$(m "sqlite3 '$MAC_DB' \"select value from configInts where name='$MCP_ENABLED'\"")"
  MAC_PREV_MCP_TOKEN="$(m "sqlite3 '$MAC_DB' \"select value from configStrings where name='$MCP_TOKEN'\"")"
  MAC_PREV_PANEL_FONTS="$(m "sqlite3 '$MAC_DB' \"select hex(value) from configStrings where name='$PANEL_FONTS'\"")"
  local crashes_before; crashes_before="$(mac_crashes)"
  trap mac_restore EXIT
  if [ "$SCENARIO" = catrox ]; then
    [ -f "$REPO/build/themes/src/catrox/layout/theme.fcl" ] || fail "no build/themes/src/catrox (make themes-check THEMES=catrox)"
    local dir
    for dir in foo_spider_monkey_panel theme_settings foo_js_panel/fonts; do
      m "[ -e '$MAC_PROFILE/$dir' ]" || MAC_NEW_DIRS="${MAC_NEW_DIRS:-} $dir"
    done
    m 'mkdir -p ~/jsp-test/catrox'
    tar -C "$REPO/build/themes/src/catrox" -cf - layout packages fonts | m 'tar -xf - -C ~/jsp-test/catrox'
  fi
  if [ "$SCENARIO" = import ] || [ "$SCENARIO" = catrox ]; then
    MAC_SKINS_BEFORE="$(mktemp)"
    m "ls '$MAC_PROFILE/foo_ui_panels-skins'" > "$MAC_SKINS_BEFORE"
  fi
  if [ "$SCENARIO" = dragdrop ] || [ "$SCENARIO" = editor-error ]; then
    MAC_CLIP="$(mktemp)"
    m pbpaste > "$MAC_CLIP" 2>/dev/null || true
  fi
  local script="$MAC_REPO/tests/scripts/$SCENARIO.js"
  [ "$SCENARIO" = editor ] && script="$MAC_REPO/tests/scripts/editor-open.js"
  [ "$SCENARIO" = editor-error ] && script="$MAC_REPO/tests/scripts/editor.js"
  { [ "$SCENARIO" = webui ] || [ "$SCENARIO" = webui-gf ] || [ "$SCENARIO" = webpanel ] || [ "$SCENARIO" = navidrome ]; } && script="$MAC_REPO/tests/scripts/smoke.js"
  if [ "$SCENARIO" = catrox ]; then
    script="$MAC_LOCAL_STATE/catrox.js"
    m "sed \"s|CATROX_FCL|\$HOME/jsp-test/catrox/layout/theme.fcl|\" '$MAC_REPO/tests/scripts/catrox.js' > '$script'"
  fi
  if [ "$SCENARIO" = reload ] || [ "$SCENARIO" = mcp ]; then
    script="$MAC_LOCAL_STATE/$SCENARIO.js"
    m "cp '$MAC_REPO/tests/scripts/$SCENARIO.js' '$script'"
  fi
  mac_quit
  m "MAC_LOCAL_STATE='$MAC_LOCAL_STATE' '$MAC_REPO/scripts/mac-local.sh' --panels-ui --skin '$MAC_REPO/tests/skins/$SKIN' --script '$script'"
  m "sqlite3 '$MAC_DB' \"insert or replace into configInts(name,value) values('$VERBOSE',1);\""
  [ "$SCENARIO" = smoke ] && m "sqlite3 '$MAC_DB' \"insert or replace into configStrings(name,value) values('$PANEL_FONTS','$script'||char(9)||'$SMOKE_FONT'||char(10));\""
  { [ "$SCENARIO" = mcp ] || [ "$SCENARIO" = webui ]; } && m "sqlite3 '$MAC_DB' \"insert or replace into configInts(name,value) values('$MCP_ENABLED',1); insert or replace into configStrings(name,value) values('$MCP_TOKEN','$MCP_TEST_TOKEN');\""
  if [ "$PLATFORM" = mac-vm ]; then
    MAC_PUI_PREV="$(m "sqlite3 '$MAC_DB' \"select value from configStrings where name='ui.module'\"")"
    if [ -n "$MAC_PUI_PREV" ] && [ "$MAC_PUI_PREV" != "$PANELS_UI_MODULE" ]; then
      m "sqlite3 '$MAC_DB' \"insert or replace into configStrings(name,value) values('ui.module','$PANELS_UI_MODULE');\""
      MAC_PUI_SAVED=1
    fi
  fi
  if [ "$SCENARIO" = webui ] || [ "$SCENARIO" = webui-gf ] || [ "$SCENARIO" = webpanel ] || [ "$SCENARIO" = navidrome ]; then
    MAC_PREV_MODULE="$(m "sqlite3 '$MAC_DB' \"select value from configStrings where name='ui.module'\"")"
    MAC_PREV_TEMPLATE="$(m "sqlite3 '$MAC_DB' \"select value from configStrings where name='$WEB_TEMPLATE'\"")"
    MAC_WEB_SAVED=1
    local template_dir="tests/$SCENARIO"
    [ "$SCENARIO" = webpanel ] && template_dir=tests/webui-panel
    [ "$SCENARIO" = navidrome ] && template_dir=tests/webui-nd
    m "mkdir -p '$MAC_PROFILE/webview-ui/jsp-webui-test' && cp '$MAC_REPO/$template_dir/'* '$MAC_PROFILE/webview-ui/jsp-webui-test/'"
    m "sqlite3 '$MAC_DB' \"insert or replace into configStrings(name,value) values('$WEB_TEMPLATE','$MAC_PROFILE/webview-ui/jsp-webui-test');\""
    [ "$SCENARIO" = webpanel ] || m "sqlite3 '$MAC_DB' \"insert or replace into configStrings(name,value) values('ui.module','$WEB_UI_MODULE');\""
  fi
  if [ "$SCENARIO" = navidrome ]; then
    MAC_ND_RESTORE="$ND_DELETE_SQL
$(printf '%s\n' "$ND_SAVE_SQL" | m "sqlite3 '$MAC_DB'")"
    MAC_ND_SAVED=1
    nd_set_sql | m "sqlite3 '$MAC_DB'"
    m "rm -rf '$MAC_PROFILE/foo_js_panel/cache/waveforms'"
  fi
  if [ "$SCENARIO" = layout ]; then
    MAC_PREV_MODULE="$(m "sqlite3 '$MAC_DB' \"select value from configStrings where name='ui.module'\"")"
    MAC_PREV_LAYOUT_ID="$(m "sqlite3 '$MAC_DB' \"select value from configStrings where name='Mac.UI.layoutID'\"")"
    MAC_LAYOUT_SAVED="$MAC_LOCAL_STATE/UI-Layout.txt"
    m "[ -f '$MAC_PROFILE/UI-Layout.txt' ] && cp '$MAC_PROFILE/UI-Layout.txt' '$MAC_LAYOUT_SAVED'; true"
    m "printf '%s\\n' 'splitter horizontal style=thin' ' splitter vertical style=thin' '  foo_js_panel script=\"$MAC_REPO/tests/scripts/layout-a.js\"' '  foo_js_panel script=\"$MAC_REPO/tests/scripts/layout-b.js\"' '  foo_js_panel' ' playback-controls' > '$MAC_PROFILE/UI-Layout.txt'"
    m "sqlite3 '$MAC_DB' \"insert or replace into configStrings(name,value) values('ui.module','$DEFAULT_UI_MODULE'); insert or replace into configStrings(name,value) values('Mac.UI.layoutID','$CUSTOM_LAYOUT_ID');\""
  fi
  if [ "$SCENARIO" = webpanel ] && [ "${DUI:-0}" = 1 ]; then
    MAC_PREV_LAYOUT_ID="$(m "sqlite3 '$MAC_DB' \"select value from configStrings where name='Mac.UI.layoutID'\"")"
    MAC_LAYOUT_SAVED="$MAC_LOCAL_STATE/UI-Layout.txt"
    m "[ -f '$MAC_PROFILE/UI-Layout.txt' ] && cp '$MAC_PROFILE/UI-Layout.txt' '$MAC_LAYOUT_SAVED'; true"
    m "printf '%s\\n' 'splitter horizontal style=thin' ' foo_js_panel script=\"$script\"' ' web_panel' > '$MAC_PROFILE/UI-Layout.txt'"
    m "sqlite3 '$MAC_DB' \"insert or replace into configStrings(name,value) values('ui.module','$DEFAULT_UI_MODULE'); insert or replace into configStrings(name,value) values('Mac.UI.layoutID','$CUSTOM_LAYOUT_ID');\""
  fi
  if [ "$SCENARIO" = httpcache ]; then
    m "pkill -f 'LocalPort=>41799' 2>/dev/null; nohup perl -MIO::Socket::INET -e '\$s=IO::Socket::INET->new(LocalAddr=>q(127.0.0.1),LocalPort=>41799,Listen=>5,ReuseAddr=>1) or die; \$n=0; while (\$c=\$s->accept) { while (<\$c>) { last if /^\\r?\\n\$/ } \$n++; \$b=qq(hit \$n); print \$c qq(HTTP/1.1 200 OK\\r\\nContent-Type: text/plain\\r\\nCache-Control: max-age=60\\r\\nContent-Length: ).length(\$b).qq(\\r\\nConnection: close\\r\\n\\r\\n\$b); close \$c }' >/dev/null 2>&1 &"
  fi
  local start; start=$(( $(m "wc -c < '$MAC_LOG' 2>/dev/null || echo 0") + 1 ))
  mac_log() { m "tail -c +$start '$MAC_LOG' 2>/dev/null" || true; }
  say "launch foobar2000"
  mac_launch
  local ready='smoke: paint .* ticks=3'
  [ "$SCENARIO" = dragdrop ] && ready='dragdrop: ready target'
  [ "$SCENARIO" = jsp3 ] && ready='jsp3: paint'
  [ "$SCENARIO" = wsh ] && ready='wsh: timer'
  [ "$SCENARIO" = reload ] && ready='reload: generation 1'
  [ "$SCENARIO" = editor ] && ready='editor: open' && EXPECT=('foo_js_panel .* QuickJS' 'editor: open editor 42 true')
  [ "$SCENARIO" = httpcache ] && ready='httpcache: ' && EXPECT=('foo_js_panel .* QuickJS' 'httpcache: cached=true fresh=true first=hit [0-9]+')
  [ "$SCENARIO" = editor-error ] && ready='SyntaxError' && EXPECT=('foo_js_panel .* QuickJS' 'editor[.]js.*SyntaxError') && EXPECTED_ERRORS='editor[.]js'
  [ "$SCENARIO" = import ] && ready='titlebar[.]js'
  [ "$SCENARIO" = import ] && EXPECT=("${IMPORT_EXPECT[@]}")
  [ "$SCENARIO" = catrox ] && ready='Theme.js.Menu[.]js' && EXPECT=("${CATROX_EXPECT[@]}")
  [ "$SCENARIO" = reload ] && EXPECT=("${RELOAD_EXPECT[@]}")
  [ "$SCENARIO" = jsp3 ] && EXPECT=("${JSP3_EXPECT[@]}")
  [ "$SCENARIO" = wsh ] && EXPECT=("${WSH_EXPECT[@]}")
  [ "$SCENARIO" = windowless ] && ready='windowless: timer ok' && EXPECT=("${WINDOWLESS_EXPECT[@]}")
  [ "$SCENARIO" = menus ] && ready='menus: showing' && EXPECT=("${MENUS_EXPECT[@]}")
  [ "$SCENARIO" = audio ] && ready='audio: level' && EXPECT=("${AUDIO_EXPECT[@]}")
  [ "$SCENARIO" = textdisplay ] && ready='textdisplay: scrolled' && EXPECT=("${TEXTDISPLAY_EXPECT[@]}")
  [ "$SCENARIO" = features ] && ready='features: typings' && EXPECT=("${FEATURES_EXPECT[@]}")
  [ "$SCENARIO" = mcp ] && ready='mcp: ready' && EXPECT=("${MCP_EXPECT[@]}")
  [ "$SCENARIO" = webui ] && ready='webui: done' && EXPECT=("${WEBUI_EXPECT[@]}")
  [ "$SCENARIO" = webui-gf ] && ready='webui-gf: rolled back' && EXPECT=("${WEBUIGF_EXPECT[@]}")
  [ "$SCENARIO" = navidrome ] && ready='navidrome: done' && EXPECT=("${NAVIDROME_EXPECT[@]}")
  [ "$SCENARIO" = webpanel ] && ready='webpanel: mode' && EXPECT=("${WEBPANEL_EXPECT[@]}")
  [ "$SCENARIO" = layout ] && ready='layout: default' && EXPECT=('foo_js_panel .* QuickJS' 'layout: A [0-9]+' 'layout: B [0-9]+' 'layout: default [0-9]+')
  local patience=60
  [ "$SCENARIO" = navidrome ] && patience=600
  for _ in $(seq 1 "$patience"); do
    log="$(mac_log)"
    grep -aq "$ready" <<<"$log" && break
    sleep 1
  done
  if [ "$SCENARIO" = reload ]; then
    sleep 2
    m "sed -i '' 's/generation = 1/generation = 2/' '$script'"
    for _ in $(seq 1 15); do
      log="$(mac_log)"
      grep -aq 'reload: generation 2' <<<"$log" && break
      sleep 1
    done
  fi
  if [ "$SCENARIO" = webpanel ]; then
    sleep 2
    m "printf '%s\\n' '<!-- touched -->' >> '$MAC_PROFILE/webview-ui/jsp-webui-test/index.html'"
    for _ in $(seq 1 15); do
      log="$(mac_log)"
      [ "$(grep -ac 'webpanel: mode' <<<"$log")" -ge 2 ] && break
      sleep 1
    done
  fi
  if [ "$SCENARIO" = mcp ]; then
    local port url
    port="$(grep -aoE 'server listening on http://127[.]0[.]0[.]1:[0-9]+' <<<"$log" | tail -1 | sed 's/.*://')"
    [ -n "$port" ] || fail "the MCP server didn't start"
    url="http://127.0.0.1:$port/mcp"
    say "mcp-check $url"
    if [ "$PLATFORM" = mac-vm ]; then
      m "MCP_CHECK_VERBOSE=${MCP_CHECK_VERBOSE:-0} bash '$MAC_REPO/scripts/mcp-check.sh' '$url' '$MCP_TEST_TOKEN' '$MAC_LOCAL_STATE/mcp.png' '$script'" || fail "mcp-check failed"
      m "cat '$MAC_LOCAL_STATE/mcp.png'" > "$SHOTS/mac-vm-mcp-panel.png"
    else
      "$REPO/scripts/mcp-check.sh" "$url" "$MCP_TEST_TOKEN" "$SHOTS/mac-mcp-panel.png" "$script" || fail "mcp-check failed"
    fi
    say "panel screenshot from MCP: $SHOTS/$PLATFORM-mcp-panel.png"
    log="$(mac_log)"
  fi
  if [ "$SCENARIO" = webui ]; then
    local port url index="$MAC_PROFILE/webview-ui/jsp-webui-test/index.html"
    port="$(grep -aoE 'server listening on http://127[.]0[.]0[.]1:[0-9]+' <<<"$log" | tail -1 | sed 's/.*://')"
    [ -n "$port" ] || fail "the MCP server didn't start"
    url="http://127.0.0.1:$port/mcp"
    say "mcp-check (Web UI tools) $url"
    if [ "$PLATFORM" = mac-vm ]; then
      m "MCP_CHECK_WEB=1 MCP_CHECK_VERBOSE=${MCP_CHECK_VERBOSE:-0} bash '$MAC_REPO/scripts/mcp-check.sh' '$url' '$MCP_TEST_TOKEN' '$MAC_LOCAL_STATE/web.png' '$index'" || fail "mcp-check failed"
      m "cat '$MAC_LOCAL_STATE/web.png'" > "$SHOTS/mac-vm-webui-mcp.png"
    else
      MCP_CHECK_WEB=1 "$REPO/scripts/mcp-check.sh" "$url" "$MCP_TEST_TOKEN" "$SHOTS/mac-webui-mcp.png" "$index" || fail "mcp-check failed"
    fi
    say "page screenshot from MCP: $SHOTS/$PLATFORM-webui-mcp.png"
    log="$(mac_log)"
  fi
  if [ "$SCENARIO" = menus ]; then
    mac_wait() {
      for _ in $(seq 1 15); do
        log="$(mac_log)"
        grep -aEq "$1" <<<"$log" && return 0
        sleep 1
      done
      return 1
    }
    sleep 2
    "$MAC_VM" shot "$SHOTS/mac-vm-menu.png" >/dev/null 2>&1 || true
    "$MAC_VM" key esc >/dev/null
    mac_wait 'inputbox: showing' || fail "the input box never opened"
    sleep 2
    "$MAC_VM" shot "$SHOTS/mac-vm-inputbox.png" >/dev/null 2>&1 || true
    "$MAC_VM" type hi >/dev/null
    "$MAC_VM" key ret >/dev/null
    mac_wait 'inputbox: (value|cancelled)' || true
    local mw mh
    read -r mw mh < <(sips -g pixelWidth -g pixelHeight "$SHOTS/mac-vm-menu.png" 2>/dev/null | awk '/pixelWidth/{w=$2} /pixelHeight/{h=$2} END{print w, h}')
    "$MAC_VM" click $(( mw / 2 )) $(( mh / 2 )) >/dev/null
    sleep 1
    "$MAC_VM" type a >/dev/null
    mac_wait 'picker: showing' || true
    sleep 2
    "$MAC_VM" shot "$SHOTS/mac-vm-picker.png" >/dev/null 2>&1 || true
    "$MAC_VM" key cmd+w >/dev/null
    mac_wait 'properties: showing' || true
    sleep 2
    "$MAC_VM" shot "$SHOTS/mac-vm-properties.png" >/dev/null 2>&1 || true
    "$MAC_VM" key cmd+w >/dev/null
  fi
  if [ "$SCENARIO" = windowless ]; then
    sleep 2
    if [ "$PLATFORM" = mac-vm ]; then
      local size cx cy
      "$MAC_VM" shot "$SHOTS/mac-vm-windowless-before.png" >/dev/null 2>&1 || true
      size="$(sips -g pixelWidth -g pixelHeight "$SHOTS/mac-vm-windowless-before.png" 2>/dev/null | awk '/pixel/{print $2}' | tr '\n' ' ')"
      cx=$(( ${size%% *} / 2 )); cy=$(( $(awk '{print $2}' <<<"$size") / 2 ))
      "$MAC_VM" move "$cx" "$cy" >/dev/null
      "$MAC_VM" click "$cx" "$cy" >/dev/null
      "$MAC_VM" scroll "$cx" "$cy" -3 >/dev/null || true
      "$MAC_VM" type a >/dev/null
    else
      "$REPO/scripts/mac-click.sh" 200 200 || say "the click couldn't be posted"
      osascript -e 'tell application "System Events" to keystroke "a"' >/dev/null 2>&1 || say "the key couldn't be posted"
    fi
    for _ in $(seq 1 15); do
      log="$(mac_log)"
      grep -aq 'windowless: key' <<<"$log" && break
      sleep 1
    done
    if [ "$PLATFORM" = mac-vm ]; then
      EXPECT+=('windowless: menu open at [0-9]+,[0-9]+' 'windowless: menu id=1' 'windowless: caption moved' 'windowless: restored true')
      "$MAC_VM" click $(( cx + 60 )) $(( cy + 60 )) right >/dev/null
      sleep 1
      "$MAC_VM" shot "$SHOTS/mac-vm-windowless-menu.png" >/dev/null 2>&1 || true
      "$MAC_VM" key return >/dev/null
      local cap=""
      for _ in $(seq 1 15); do
        log="$(mac_log)"
        cap="$(grep -aoE 'windowless: caption at [0-9]+,[0-9]+' <<<"$log" | tail -1 | awk '{print $4}' || true)"
        [ -n "$cap" ] && break
        sleep 1
      done
      [ -n "$cap" ] && "$MAC_VM" drag "${cap%,*}" "${cap#*,}" "${cap%,*}" $(( ${cap#*,} + 120 )) >/dev/null
      for _ in $(seq 1 10); do
        log="$(mac_log)"
        grep -aq 'windowless: restored' <<<"$log" && break
        sleep 1
      done
    fi
  fi
  if [ "$SCENARIO" = dragdrop ]; then
    EXPECT=("${DRAGDROP_EXPECT[@]}" 'dragdrop: source effect=1' 'dragdrop: source effect=0')
    sleep 2
    "$REPO/scripts/mac-click.sh" 200 200 drag 200 -40 || say "the drag couldn't be posted"
    for _ in $(seq 1 15); do
      log="$(mac_log)"
      grep -aq 'dragdrop: added' <<<"$log" && break
      sleep 1
    done
    "$REPO/scripts/mac-click.sh" 200 200 drag 320 220 || say "the cancelled drag couldn't be posted"
    for _ in $(seq 1 15); do
      log="$(mac_log)"
      grep -aq 'dragdrop: source effect=0' <<<"$log" && break
      sleep 1
    done
  fi
  for _ in $(seq 1 15); do
    all_seen "$log" && break
    sleep 1
    log="$(mac_log)"
  done
  [ "$SCENARIO" = editor ] && sleep 2
  if [ "$PLATFORM" = mac-vm ]; then
    "$MAC_VM" shot "$SHOTS/mac-vm-$SCENARIO.png" >/dev/null 2>&1 && say "screenshot $SHOTS/mac-vm-$SCENARIO.png"
    if [ "$SCENARIO" = editor-error ]; then
      EXPECT+=('editor: .*editor[.]js at line 3' 'script error details copied')
      "$MAC_VM" click 277 143 >/dev/null
      sleep 1
      m pbpaste | grep -q 'Script error in editor[.]js, line 3' || fail "Copy details didn't put the error on the clipboard"
      "$MAC_VM" click 640 330 >/dev/null
      sleep 2.5
      "$MAC_VM" shot "$SHOTS/mac-vm-editor-error-opened.png" >/dev/null 2>&1 && say "screenshot $SHOTS/mac-vm-editor-error-opened.png"
      log="$(mac_log)"
    fi
    if [ "$SCENARIO" = editor ]; then
      EXPECT+=('console: answer [*] 2 = 84' 'console: name[.]toUpperCase[(][)] = "EDITOR"')
      "$MAC_VM" click 640 300 >/dev/null
      sleep 0.5
      "$MAC_VM" key f6 >/dev/null
      "$MAC_VM" type 'answer * 2' >/dev/null
      "$MAC_VM" key return >/dev/null
      "$MAC_VM" type 'name.toUpperCase()' >/dev/null
      "$MAC_VM" key return >/dev/null
      "$MAC_VM" type ':watch window.Width' >/dev/null
      "$MAC_VM" key return >/dev/null
      sleep 1.5
      "$MAC_VM" shot "$SHOTS/mac-vm-editor-console.png" >/dev/null 2>&1 && say "screenshot $SHOTS/mac-vm-editor-console.png"
      log="$(mac_log)"
    fi
    if [ "$SCENARIO" = smoke ]; then
      EXPECT+=('smoke: hover after dialog')
      local tw th
      read -r tw th < <(sips -g pixelWidth -g pixelHeight "$SHOTS/mac-vm-smoke.png" 2>/dev/null | awk '/pixelWidth/{w=$2} /pixelHeight/{h=$2} END{print w, h}')
      local i
      "$MAC_VM" move 20 $(( th / 2 )) >/dev/null
      sleep 0.5
      for i in 40 30 20 10 4 0; do "$MAC_VM" move $(( tw / 2 - i )) $(( th / 2 )) >/dev/null; sleep 0.2; done
      sleep 3
      "$MAC_VM" shot "$SHOTS/mac-vm-smoke-tooltip.png" >/dev/null 2>&1 && say "screenshot $SHOTS/mac-vm-smoke-tooltip.png"
      log="$(mac_log)"
    fi
  fi
  say "log"
  local failed=0
  [ "$SCENARIO" = navidrome ] && { nd_report "$log" || failed=1; }
  check_log "$log" || failed=1
  [ "$failed" = 0 ] || fail "$PLATFORM $SCENARIO failed"
  mac_quit
  sleep 3
  [ "$(mac_crashes)" = "$crashes_before" ] || fail "foobar2000 wrote a crash report (~/Library/Logs/DiagnosticReports)"
}

VM="${WIN11_ARM:-$REPO/../foo_navidrome/scripts/win11-arm.sh}"
VM_STAGE=""
VM_PREV=""
VM_DIRS=()
VM_WEB_SAVED=""
VM_KNOWN_SAVED=""
win11_arm_restore() {
  local web=""
  if [ -n "$VM_WEB_SAVED" ]; then
    if [ -n "$VM_PREV_MODULE" ]; then web="insert or replace into configBlobs(name,value) values('$WIN_UI_MODULE',X'$VM_PREV_MODULE');"
    else web="delete from configBlobs where name='$WIN_UI_MODULE';"; fi
    if [ -n "$VM_PREV_TEMPLATE" ]; then web+=" insert or replace into configStrings(name,value) values('$WEB_TEMPLATE','$VM_PREV_TEMPLATE');"
    else web+=" delete from configStrings where name='$WEB_TEMPLATE';"; fi
  fi
  [ -n "${VM_ND_SAVED:-}" ] && web+=" $VM_ND_RESTORE"
  if [ -n "$VM_KNOWN_SAVED" ]; then
    if [ -n "$VM_PREV_KNOWN" ]; then web+=" insert or replace into configBlobs(name,value) values('$WIN_UI_KNOWN',X'$VM_PREV_KNOWN');"
    else web+=" delete from configBlobs where name='$WIN_UI_KNOWN';"; fi
  fi
  "$VM" cfg "$web insert or replace into configStrings(name,value) values('$ACTIVE_SKIN','$VM_PREV');
             delete from configStrings where name='$DEFAULT_SCRIPT'; delete from configInts where name='$VERBOSE';
             delete from configStrings where name='$PANEL_FONTS';
             delete from configInts where name='$MCP_ENABLED'; delete from configStrings where name='$MCP_TOKEN';" >/dev/null 2>&1 || true
  [ -n "${VM_TUNNEL:-}" ] && kill "$VM_TUNNEL" 2>/dev/null
  local d
  for d in "${VM_DIRS[@]+"${VM_DIRS[@]}"}"; do "$VM" ssh "rmdir /s /q \"$d\"" >/dev/null 2>&1 || true; done
  "$VM" fb2k start >/dev/null 2>&1 || true
  [ -n "$VM_STAGE" ] && rm -rf "$VM_STAGE"
  say "restored skin '$VM_PREV'"
}

win11_arm_smoke() {
  local arch="${ARCH:-arm64ec}" dll log sql
  [ "$PLATFORM" = wine ] && arch=x64
  VM_TAG="win11-arm-$arch"; [ "$PLATFORM" = wine ] && VM_TAG=wine
  [ -x "$VM" ] || fail "no $VM (clone foo_navidrome next to this repo, or set WIN11_ARM)"
  case "$arch" in x64) dll="$REPO/build/foo_js_panel.dll" ;; *) dll="$REPO/build-$arch/foo_js_panel.dll" ;; esac
  [ -f "$dll" ] || fail "no $dll (WIN_ARCH=$arch ./build.sh)"
  local skins profile_push=''
  if [ "$PLATFORM" = wine ]; then
    profile_push='Z:/home/tester/.foobar2000/profile'
    skins="$profile_push/foo_ui_panels-skins"
    skins_win='Z:\home\tester\.foobar2000\profile\foo_ui_panels-skins'
    crashes_win='Z:\home\tester\.foobar2000\profile\crash reports'
    profile_win='Z:\home\tester\.foobar2000\profile'
    VM_DIRS=("$profile_win\\foo_ui_panels-skins\\$SKIN")
  elif [ "$arch" = x86 ]; then
    profile_push='C:/fb2k-x86/profile'
    export FB2K_ARCH=x86
    skins='C:/fb2k-x86/profile/foo_ui_panels-skins'
    skins_win='C:\fb2k-x86\profile\foo_ui_panels-skins'
    crashes_win='C:\fb2k-x86\profile\crash reports'
    profile_win='C:\fb2k-x86\profile'
    VM_DIRS=('C:\fb2k-x86\profile\user-components\foo_js_panel' "C:\\fb2k-x86\\profile\\foo_ui_panels-skins\\$SKIN")
  else
    export FB2K_ARCH=arm64ec
    skins='AppData/Roaming/foobar2000-v2/foo_ui_panels-skins'
    skins_win='%APPDATA%\foobar2000-v2\foo_ui_panels-skins'
    crashes_win='%APPDATA%\foobar2000-v2\crash reports'
    profile_win='%APPDATA%\foobar2000-v2'
    VM_DIRS=('%APPDATA%\foobar2000-v2\user-components-arm64ec\foo_js_panel' "%APPDATA%\\foobar2000-v2\\foo_ui_panels-skins\\$SKIN")
  fi
  VM_DIRS+=('%LOCALAPPDATA%\Temp\jsp-scripts')
  vm_tunnel() {
    VM_PORT="$2"
    [ "$PLATFORM" = wine ] && return 0
    ssh -p "${WIN11_SSH_PORT:-2223}" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ExitOnForwardFailure=yes -o LogLevel=ERROR \
      -N -L "$1:127.0.0.1:$2" tester@127.0.0.1 &
    VM_TUNNEL=$!
    VM_PORT="$1"
    sleep 3
  }
  vm_crashes() { "$VM" ssh "dir /b \"$crashes_win\\*.txt\"" 2>/dev/null | tr -d '\r' | grep -c . || true; }
  local crashes_before; crashes_before="$(vm_crashes)"
  VM_STAGE="$(mktemp -d)"
  local stage="$VM_STAGE" vm="$VM"
  VM_PREV="$("$vm" cfg "select value from configStrings where name='$ACTIVE_SKIN'" 2>/dev/null | tail -1 | tr -d '\r')"
  trap win11_arm_restore EXIT
  cp -R "$REPO/tests/scripts" "$stage/jsp-scripts"
  [ "$SCENARIO" = webpanel ] && cp "$REPO/tests/scripts/smoke.js" "$stage/jsp-scripts/webpanel.js"
  if [ "$SCENARIO" = catrox ]; then
    [ -f "$REPO/build/themes/src/catrox/layout/theme.fcl" ] || fail "no build/themes/src/catrox (make themes-check THEMES=catrox)"
    mkdir -p "$stage/CatroxImport"
    cp -R "$REPO/build/themes/src/catrox/layout" "$REPO/build/themes/src/catrox/packages" "$REPO/build/themes/src/catrox/fonts" "$stage/CatroxImport/"
    sed -i '' 's|CATROX_FCL|C:\\\\Users\\\\tester\\\\AppData\\\\Local\\\\Temp\\\\CatroxImport\\\\layout\\\\theme.fcl|' "$stage/jsp-scripts/catrox.js"
  fi
  say "push skin + scripts"
  "$vm" push "$REPO/tests/skins/$SKIN" "$skins" >/dev/null
  "$vm" push "$stage/jsp-scripts" AppData/Local/Temp >/dev/null
  if [ "$SCENARIO" = import ]; then
    [ -f "$MAC_PROFILE/themes/eole/columnsUI_eole.fcl" ] || fail "no Eole in $MAC_PROFILE/themes/eole to import"
    mkdir -p "$stage/EoleImport/themes" "$stage/EoleImport/wsh-data"
    cp -R "$MAC_PROFILE/themes/eole" "$stage/EoleImport/themes/"
    [ -d "$MAC_PROFILE/wsh-data/eole-settings" ] && cp -R "$MAC_PROFILE/wsh-data/eole-settings" "$stage/EoleImport/wsh-data/"
    say "push an unzipped Eole"
    "$vm" push "$stage/EoleImport" AppData/Local/Temp >/dev/null
    VM_DIRS+=('%LOCALAPPDATA%\Temp\EoleImport')
    VM_SKINS_BEFORE="$("$vm" ssh "dir /b \"$skins_win\"" 2>/dev/null | tr -d '\r')"
  fi
  if [ "$SCENARIO" = catrox ]; then
    say "push CaTRoX"
    "$vm" push "$stage/CatroxImport" AppData/Local/Temp >/dev/null
    VM_DIRS+=('%LOCALAPPDATA%\Temp\CatroxImport')
    local d
    for d in foo_spider_monkey_panel theme_settings 'foo_js_panel\fonts'; do
      "$vm" ssh "if exist \"$profile_win\\$d\" (echo yes)" 2>/dev/null | grep -q yes || VM_DIRS+=("$profile_win\\$d")
    done
    VM_SKINS_BEFORE="$("$vm" ssh "dir /b \"$skins_win\"" 2>/dev/null | tr -d '\r')"
  fi
  if [ "$SCENARIO" = import ] || [ "$SCENARIO" = catrox ] || [ "$SCENARIO" = smoke ] || [ "$SCENARIO" = mcp ] || [ "$SCENARIO" = windowless ] || [ "$SCENARIO" = webpanel ] || [ "${WINDOWLESS:-0}" = 1 ]; then
    local pui="$REPO/../foo_ui_panels/build-$arch/foo_ui_panels.dll"
    [ "$arch" = x64 ] && pui="$REPO/../foo_ui_panels/build/foo_ui_panels.dll"
    [ -f "$pui" ] || fail "no $pui (build foo_ui_panels for $arch)"
    say "deploy $(basename "$pui") ($arch)"
    "$vm" deploy "$pui" >/dev/null
  fi
  sql="insert or replace into configStrings(name,value) values('$ACTIVE_SKIN','$SKIN');
       insert or replace into configStrings(name,value) values('$DEFAULT_SCRIPT','C:\\Users\\tester\\AppData\\Local\\Temp\\jsp-scripts\\$SCENARIO.js');
       insert or replace into configInts(name,value) values('$VERBOSE',1);"
  [ "$SCENARIO" = smoke ] && sql+="
       insert or replace into configStrings(name,value) values('$PANEL_FONTS','C:\\Users\\tester\\AppData\\Local\\Temp\\jsp-scripts\\smoke.js'||char(9)||'$SMOKE_FONT'||char(10));"
  { [ "$SCENARIO" = mcp ] || [ "$SCENARIO" = webui ]; } && sql+="
       insert or replace into configInts(name,value) values('$MCP_ENABLED',1);
       insert or replace into configStrings(name,value) values('$MCP_TOKEN','$MCP_TEST_TOKEN');"
  if [ "$SCENARIO" = navidrome ]; then
    local nd_dir='%APPDATA%\foobar2000-v2\user-components-arm64ec\foo_navidrome' nd_alt='%APPDATA%\foobar2000-v2\user-components-x64\foo_navidrome'
    [ "$arch" = x86 ] && nd_dir='C:\fb2k-x86\profile\user-components\foo_navidrome' && nd_alt="$nd_dir"
    [ "$PLATFORM" = wine ] && nd_dir="$profile_win\\user-components-x64\\foo_navidrome" && nd_alt="$nd_dir"
    "$vm" ssh "if exist \"$nd_dir\\foo_navidrome.dll\" (echo yes) else if exist \"$nd_alt\\foo_navidrome.dll\" (echo yes)" 2>/dev/null | grep -q yes || fail "foo_navidrome isn't installed in the guest's foobar2000 ($nd_dir)"
    VM_ND_RESTORE="$ND_DELETE_SQL $("$vm" cfg "$ND_SAVE_SQL" 2>/dev/null | tr -d '\r' | grep -E '^insert' | tr '\n' ' ')"
    VM_ND_SAVED=1
    sql+="
       $(nd_set_sql)"
    "$vm" ssh "rmdir /s /q \"$profile_win\\foo_js_panel\\cache\\waveforms\"" >/dev/null 2>&1 || true
  fi
  if [ "$SCENARIO" = webui ] || [ "$SCENARIO" = webui-gf ] || [ "$SCENARIO" = webpanel ] || [ "$SCENARIO" = navidrome ]; then
    local webui_dest='AppData/Roaming/foobar2000-v2/webview-ui' template_win='C:\Users\tester\AppData\Roaming\foobar2000-v2\webview-ui\jsp-webui-test'
    [ -n "$profile_push" ] && webui_dest="$profile_push/webview-ui" && template_win="$profile_win\\webview-ui\\jsp-webui-test"
    VM_PREV_MODULE="$("$vm" cfg "select hex(value) from configBlobs where name='$WIN_UI_MODULE'" 2>/dev/null | tail -1 | tr -d '\r')"
    VM_PREV_TEMPLATE="$("$vm" cfg "select value from configStrings where name='$WEB_TEMPLATE'" 2>/dev/null | tail -1 | tr -d '\r')"
    VM_WEB_SAVED=1
    mkdir -p "$stage/jsp-webui-test"
    case "$SCENARIO" in
      webpanel) cp "$REPO/tests/webui-panel/"* "$stage/jsp-webui-test/" ;;
      navidrome) cp "$REPO/tests/webui-nd/"* "$stage/jsp-webui-test/" ;;
      *) cp "$REPO/tests/$SCENARIO/"* "$stage/jsp-webui-test/" ;;
    esac
    "$vm" ssh "mkdir \"$profile_win\\webview-ui\"" >/dev/null 2>&1 || true
    say "push tests/$SCENARIO as the Web UI template"
    "$vm" push "$stage/jsp-webui-test" "$webui_dest" >/dev/null
    VM_DIRS+=("$profile_win\\webview-ui\\jsp-webui-test" "$profile_win\\webview-ui\\.jsp-webui-test.old" "$profile_win\\foo_js_panel\\web-data\\jsp-webui-test")
    sql+="
       insert or replace into configStrings(name,value) values('$WEB_TEMPLATE','$template_win');"
    [ "$SCENARIO" = webpanel ] || sql+="
       insert or replace into configBlobs(name,value) values('$WIN_UI_MODULE',X'$WIN_WEB_UI_BYTES');"
  fi
  VM_PREV_KNOWN="$("$vm" cfg "select hex(value) from configBlobs where name='$WIN_UI_KNOWN'" 2>/dev/null | tail -1 | tr -d '\r')"
  VM_KNOWN_SAVED=1
  local known="$VM_PREV_KNOWN"
  if [ "${known#*"$WIN_WEB_UI_BYTES"}" = "$known" ]; then
    local count=0
    [ -n "$known" ] && count=$(( 16#${known:6:2}${known:4:2}${known:2:2}${known:0:2} + 0 ))
    known="$(printf '%02X%02X%02X%02X' $(( (count + 1) & 255 )) $(( (count + 1) >> 8 & 255 )) 0 0)$( { fold -w 32 <<<"${known:8}"; echo "$WIN_WEB_UI_BYTES"; } | grep . | LC_ALL=C sort | tr -d '\n')"
  fi
  sql+="
       insert or replace into configBlobs(name,value) values('$WIN_UI_KNOWN',X'$known');"
  "$vm" cfg "$sql" >/dev/null 2>&1
  say "deploy $(basename "$dll") ($arch)"
  "$vm" deploy "$dll" >/dev/null
  local logcmd='type "%APPDATA%\foobar2000-v2\foo_js_panel.log"'
  [ "$arch" = x86 ] && logcmd='type C:\fb2k-x86\profile\foo_js_panel.log'
  [ "$PLATFORM" = wine ] && logcmd="type \"$profile_win\\foo_js_panel.log\""
  vm_log() { "$vm" ssh "$logcmd" 2>/dev/null | awk '/==== foo_js_panel session/{b=""} {b=b $0 "\n"} END{printf "%s", b}'; }
  wait_log() {
    for _ in $(seq 1 "${2:-45}"); do
      log="$(vm_log)"
      grep -aEq "$1" <<<"$log" && return 0
      sleep 2
    done
    return 1
  }
  if [ "$SCENARIO" = menus ]; then
    EXPECT=("${MENUS_EXPECT[@]}")
    wait_log 'menus: showing' || fail "the popup menu never opened"
    sleep 2
    "$vm" shot "$SHOTS/$VM_TAG-menu.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-menu.png"
    "$vm" move 85 50 >/dev/null
    "$vm" click >/dev/null
    wait_log 'inputbox: showing' || fail "the input box never opened"
    sleep 2
    "$vm" shot "$SHOTS/$VM_TAG-inputbox.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-inputbox.png"
    "$vm" key h i ret >/dev/null
    wait_log 'inputbox: (value|cancelled)' || true
    "$vm" click >/dev/null
    sleep 1
    "$vm" key a >/dev/null
    wait_log 'menus: key_up' || true
    wait_log 'picker: showing' || true
    sleep 2
    "$vm" shot "$SHOTS/$VM_TAG-picker.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-picker.png"
    "$vm" key esc >/dev/null
    wait_log 'properties: showing' || true
    sleep 2
    "$vm" shot "$SHOTS/$VM_TAG-properties.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-properties.png"
    "$vm" key esc >/dev/null
  elif [ "$SCENARIO" = mcp ]; then
    EXPECT=("${MCP_EXPECT[@]}")
    wait_log 'mcp: ready' || fail "the panel never painted"
    local port lport=41799
    port="$(grep -aoE 'server listening on http://127[.]0[.]0[.]1:[0-9]+' <<<"$log" | tail -1 | sed 's/.*://')"
    [ -n "$port" ] || fail "the MCP server didn't start"
    vm_tunnel "$lport" "$port"
    lport="$VM_PORT"
    say "mcp-check through the tunnel to the guest's port $port"
    "$REPO/scripts/mcp-check.sh" "http://127.0.0.1:$lport/mcp" "$MCP_TEST_TOKEN" "$SHOTS/$VM_TAG-mcp-panel.png" 'C:\Users\tester\AppData\Local\Temp\jsp-scripts\mcp.js' || fail "mcp-check failed"
    kill "$VM_TUNNEL" 2>/dev/null; VM_TUNNEL=""
    "$vm" ssh "del /q \"$profile_win\\foo_js_panel\\backups\\mcp.js.*.orig\"" >/dev/null 2>&1 || true
    log="$(vm_log)"
  elif [ "$SCENARIO" = webui ] || [ "$SCENARIO" = webui-gf ]; then
    if [ "$SCENARIO" = webui ]; then
      EXPECT=("${WEBUI_EXPECT[@]/platform=macos html=platform-mac/platform=windows html=platform-windows}")
      wait_log 'webui: done' || fail "the test page never finished (a new UI module dialog waiting in the guest?)"
      local port lport=41799 index='C:\Users\tester\AppData\Roaming\foobar2000-v2\webview-ui\jsp-webui-test\index.html'
      [ -n "$profile_push" ] && index="$profile_win\\webview-ui\\jsp-webui-test\\index.html"
      port="$(grep -aoE 'server listening on http://127[.]0[.]0[.]1:[0-9]+' <<<"$log" | tail -1 | sed 's/.*://')"
      [ -n "$port" ] || fail "the MCP server didn't start"
      vm_tunnel "$lport" "$port"
      lport="$VM_PORT"
      say "mcp-check (Web UI tools) through the tunnel to the guest's port $port"
      MCP_CHECK_WEB=1 "$REPO/scripts/mcp-check.sh" "http://127.0.0.1:$lport/mcp" "$MCP_TEST_TOKEN" "$SHOTS/$VM_TAG-webui-mcp.png" "$index" || fail "mcp-check failed"
      kill "$VM_TUNNEL" 2>/dev/null; VM_TUNNEL=""
      "$vm" ssh "del /q \"$profile_win\\foo_js_panel\\backups\\index.html.*.orig\"" >/dev/null 2>&1 || true
      say "page screenshot from MCP: $SHOTS/win11-arm-$arch-webui-mcp.png"
      log="$(vm_log)"
    else
      EXPECT=("${WEBUIGF_EXPECT[@]}")
      wait_log 'webui-gf: rolled back' || fail "the test page never finished (a new UI module dialog waiting in the guest?)"
    fi
    "$vm" shot "$SHOTS/$VM_TAG-$SCENARIO.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-$SCENARIO.png"
  elif [ "$SCENARIO" = navidrome ]; then
    EXPECT=("${NAVIDROME_EXPECT[@]}")
    wait_log 'navidrome: done' 300 || fail "the test page never finished"
    "$vm" shot "$SHOTS/$VM_TAG-navidrome.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-navidrome.png"
  elif [ "$SCENARIO" = webpanel ]; then
    EXPECT=("${WEBPANEL_EXPECT[@]/html=platform-mac/html=platform-windows}")
    wait_log 'webpanel: mode' || fail "the Web Panel never reported"
    sleep 2
    "$vm" ssh "echo ^<!-- touched --^>>> \"$template_win\\index.html\"" >/dev/null
    wait_log 'reloading the Web UI' || fail "the Web Panel wasn't reloaded after its template changed"
    sleep 2
    "$vm" shot "$SHOTS/$VM_TAG-webpanel.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-webpanel.png"
  elif [ "$SCENARIO" = audio ]; then
    EXPECT=("${AUDIO_EXPECT[@]}")
    wait_log 'audio: level' || true
  elif [ "$SCENARIO" = editor ]; then
    EXPECT=('foo_js_panel .* QuickJS' 'editor.js.*SyntaxError')
    EXPECTED_ERRORS='editor[.]js'
    wait_log 'SyntaxError' || true
    sleep 2
    "$vm" shot "$SHOTS/$VM_TAG-editor-error.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-editor-error.png"
    "$vm" tap '50%,40%;wait,2500' >/dev/null
    "$vm" shot "$SHOTS/$VM_TAG-editor.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-editor.png"
    EXPECT+=('editor: .*editor[.]js at line 3' 'console: window[.]ID = [0-9]+')
    "$vm" key f6 w i n d o w dot shift-i shift-d ret >/dev/null
    "$vm" key shift-semicolon w a t c h spc w i n d o w dot shift-w i d t h ret >/dev/null
    sleep 1.5
    wait_log 'console: window' || true
    "$vm" shot "$SHOTS/$VM_TAG-editor-console.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-editor-console.png"
    "$vm" key esc >/dev/null
  elif [ "$SCENARIO" = import ] || [ "$SCENARIO" = catrox ]; then
    if [ "$SCENARIO" = catrox ]; then
      EXPECT=("${CATROX_EXPECT[@]}")
      wait_log 'Theme.js.Menu[.]js' || true
    else
      EXPECT=("${IMPORT_EXPECT[@]}")
      wait_log 'titlebar[.]js' || true
    fi
    sleep 4
    "$vm" shot "$SHOTS/$VM_TAG-$SCENARIO.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-$SCENARIO.png"
    local now d; now="$("$vm" ssh "dir /b \"$skins_win\"" 2>/dev/null | tr -d '\r')"
    while IFS= read -r d; do
      [ -n "$d" ] && ! grep -qxF "$d" <<<"$VM_SKINS_BEFORE" && VM_DIRS+=("$skins_win\\$d")
    done <<<"$now"
  elif [ "$SCENARIO" = reload ]; then
    EXPECT=("${RELOAD_EXPECT[@]}")
    wait_log 'reload: generation 1' || fail "the script never loaded"
    sleep 2
    sed -i '' 's/generation = 1/generation = 2/' "$stage/jsp-scripts/reload.js"
    "$vm" push "$stage/jsp-scripts" AppData/Local/Temp >/dev/null
    wait_log 'reload: generation 2' || true
  elif [ "$SCENARIO" = windowless ]; then
    EXPECT=("${WINDOWLESS_EXPECT[@]}" 'windowless: menu open at [0-9]+,[0-9]+' 'windowless: menu id=1' 'windowless: caption moved' 'windowless: restored true')
    wait_log 'windowless: timer ok' || fail "the windowless panel never ran"
    sleep 2
    "$vm" tap '50%,50%;wait,800;key,65;wait,800' >/dev/null
    wait_log 'windowless: key' || true
    "$vm" shot "$SHOTS/$VM_TAG-windowless.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-windowless.png"
    "$vm" tap '60%,60%,right;wait,800' >/dev/null
    "$vm" shot "$SHOTS/$VM_TAG-windowless-menu.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-windowless-menu.png"
    "$vm" tap 'key,40;key,13' >/dev/null
    wait_log 'windowless: caption at' || true
    local cap; cap="$(grep -aoE 'windowless: caption at [0-9]+,[0-9]+' <<<"$log" | tail -1 | awk '{print $4}' || true)"
    [ -n "$cap" ] && "$vm" tap "drag,$cap,${cap%,*},$(( ${cap#*,} + 120 ))" >/dev/null
    wait_log 'windowless: caption moved' || true
  elif [ "$SCENARIO" = jsp3 ]; then
    EXPECT=("${JSP3_EXPECT[@]}")
    wait_log 'jsp3: paint' || true
    "$vm" shot "$SHOTS/$VM_TAG-jsp3.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-jsp3.png"
  elif [ "$SCENARIO" = textdisplay ]; then
    EXPECT=("${TEXTDISPLAY_EXPECT[@]}")
    wait_log 'textdisplay: scrolled' || true
    "$vm" shot "$SHOTS/$VM_TAG-textdisplay.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-textdisplay.png"
  elif [ "$SCENARIO" = features ]; then
    EXPECT=("${FEATURES_EXPECT[@]}")
    wait_log 'features: typings' || true
    wait_log 'features: waveform' || true
    "$vm" shot "$SHOTS/$VM_TAG-features.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-features.png"
  elif [ "$SCENARIO" = wsh ]; then
    EXPECT=("${WSH_EXPECT[@]}")
    wait_log 'wsh: timer' || true
    "$vm" shot "$SHOTS/$VM_TAG-wsh.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-wsh.png"
  elif [ "$SCENARIO" = dragdrop ]; then
    EXPECT=("${DRAGDROP_EXPECT[@]}" 'dragdrop: source effect=1')
    wait_log 'dragdrop: ready target' || fail "the panels never loaded"
    sleep 2
    "$vm" tap "drag,50%,45%,50%,85%" >/dev/null
    wait_log 'dragdrop: added' || true
    "$vm" shot "$SHOTS/$VM_TAG-dragdrop.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-dragdrop.png"
  elif [ "$SCENARIO" = images ]; then
    EXPECT=('foo_js_panel .* QuickJS' 'images: built art=' 'images: painted')
    wait_log 'images: painted' || true
    sleep 2
    "$vm" shot "$SHOTS/$VM_TAG-images.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-images.png"
  elif [ "$SCENARIO" = wheel ]; then
    EXPECT=('foo_js_panel .* QuickJS' 'wheel: ready' 'wheel: step -1 total -1$' 'wheel: step -1 total -2$' 'wheel: step 1 total -1$')
    wait_log 'wheel: ready' || fail "the wheel script never loaded"
    sleep 2
    "$vm" tap 'wheel,50%,50%,-40,6;wheel,50%,50%,120' >/dev/null
    wait_log 'wheel: step 1 total' || true
    if grep -aq 'wheel: step 0 ' <<<"$log"; then fail "on_mouse_wheel got a 0 step"; fi
  else
    wait_log 'smoke: paint .* ticks=3' || true
    "$vm" shot "$SHOTS/$VM_TAG.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG.png"
    "$vm" tap 'hover,50%,50%;wait,1500' >/dev/null
    EXPECT+=('smoke: hover after dialog')
    "$vm" shot "$SHOTS/$VM_TAG-tooltip.png" >/dev/null 2>&1 && say "screenshot $SHOTS/$VM_TAG-tooltip.png"
  fi
  local tries=8; [ "$PLATFORM" = wine ] && tries=30
  for _ in $(seq 1 "$tries"); do
    all_seen "$log" && break
    sleep 2
    log="$(vm_log)"
  done
  say "log"
  local banner="$arch"; [ "$arch" = arm64ec ] && banner=ARM64EC
  grep -aq "($banner)" <<<"$log" || fail "the session banner isn't the $arch build"
  local failed=0
  [ "$SCENARIO" = navidrome ] && { nd_report "$log" || failed=1; }
  check_log "$log" || failed=1
  [ "$failed" = 0 ] || fail "$VM_TAG $SCENARIO failed"
  "$vm" fb2k stop >/dev/null 2>&1 || true
  sleep 3
  [ "$(vm_crashes)" = "$crashes_before" ] || fail "foobar2000 wrote a crash report ($crashes_win)"
}

case "$PLATFORM" in
  mac|mac-vm) mac_smoke ;;
  win11-arm) win11_arm_smoke ;;
  wine) VM="${WINE_LINUX:-$REPO/../foo_navidrome/scripts/wine-linux.sh}"; win11_arm_smoke ;;
  *) usage >&2; exit 2 ;;
esac
say "$PLATFORM $SCENARIO: ok"
