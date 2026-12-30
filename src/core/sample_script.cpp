#include "sample_script.h"
#include <cstdio>
#include <cstdlib>

namespace jsp {

const char* sample_script() {
    return R"JS(
function RGB(r, g, b) { return 0xff000000 | (r << 16) | (g << 8) | b; }
function RGBA(r, g, b, a) { return ((a << 24) | (r << 16) | (g << 8) | b) >>> 0; }

const DT_CENTER = 0x1, DT_VCENTER = 0x4, DT_SINGLELINE = 0x20, DT_END_ELLIPSIS = 0x8000;
const ui = window.GetFontDUI(0);
const fontTitle = gdi.Font(ui.Name, Math.round(ui.Size * 5 / 3), 1);
const fontInfo = gdi.Font(ui.Name, Math.round(ui.Size * 7 / 6), 0);
const fontHint = gdi.Font(ui.Name, ui.Size, 2);
const tfTitle = fb.TitleFormat("%title%");
const tfInfo = fb.TitleFormat("[%artist%][ - %album%]");
let hover = false;
let ticker = 0;

function format_time(s) {
    s = Math.max(0, Math.floor(s));
    return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0");
}

function on_paint(gr) {
    const w = window.Width, h = window.Height;
    gr.FillGradRect(0, 0, w, h, 90, RGB(40, 44, 52), RGB(22, 24, 28));
    const flags = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS;
    if (fb.IsPlaying) {
        gr.GdiDrawText(tfTitle.Eval(), fontTitle, RGB(240, 240, 240), 10, h / 2 - 48, w - 20, 30, flags);
        gr.GdiDrawText(tfInfo.Eval(), fontInfo, RGB(170, 180, 190), 10, h / 2 - 16, w - 20, 22, flags);
        const len = fb.PlaybackLength, pos = fb.PlaybackTime;
        const bw = Math.max(0, w - 40);
        gr.FillRoundRect(20, h / 2 + 16, bw, 6, 3, 3, RGB(60, 64, 72));
        if (len > 0) gr.FillRoundRect(20, h / 2 + 16, Math.round(bw * pos / len), 6, 3, 3, RGB(90, 160, 255));
        gr.GdiDrawText(format_time(pos) + " / " + format_time(len), fontInfo, RGB(150, 155, 165),
                       10, h / 2 + 28, w - 20, 22, flags);
    } else {
        gr.GdiDrawText("JS Panel", fontTitle, RGB(240, 240, 240), 10, h / 2 - 40, w - 20, 30, flags);
        gr.GdiDrawText("Nothing playing. Click to play.", fontInfo, RGB(170, 180, 190), 10, h / 2 - 6, w - 20, 22, flags);
    }
    if (hover) gr.DrawRect(1, 1, w - 3, h - 3, 1, RGBA(90, 160, 255, 255));
    gr.GdiDrawText("Right-click: choose a script file", fontHint, RGB(110, 115, 125), 10, h - 26, w - 20, 20, flags);
}

function on_mouse_move() { if (!hover) { hover = true; window.Repaint(); } }
function on_mouse_leave() { hover = false; window.Repaint(); }
function on_mouse_lbtn_up() { fb.PlayOrPause(); }
function on_playback_new_track() { window.Repaint(); }
function on_playback_stop() { window.Repaint(); }
function on_playback_pause() { window.Repaint(); }
function on_playback_time() { window.Repaint(); }
)JS";
}


namespace {

const char* const kAlbumArt = R"JS(
window.DefineScript('Album art', { author: 'JS Panel' });
const font = gdi.Font('Segoe UI', 14, 0);
let art = null, loaded = false;

function load() {
    art = null;
    loaded = false;
    const h = fb.GetNowPlaying() || fb.GetFocusItem();
    if (h) utils.GetAlbumArtAsync(window.ID, h, 0);
    else loaded = true;
    window.Repaint();
}

function on_get_album_art_done(handle, id, image) {
    art = image;
    loaded = true;
    window.Repaint();
}

function on_paint(gr) {
    const w = window.Width, h = window.Height;
    gr.FillSolidRect(0, 0, w, h, window.GetColourDUI(1));
    if (art) {
        const s = Math.min(w / art.Width, h / art.Height);
        const iw = Math.round(art.Width * s), ih = Math.round(art.Height * s);
        gr.DrawImage(art, Math.round((w - iw) / 2), Math.round((h - ih) / 2), iw, ih, 0, 0, art.Width, art.Height);
    } else {
        gr.GdiDrawText(loaded ? 'No cover' : 'Loading…', font, window.GetColourDUI(0), 0, 0, w, h, 0x1 | 0x4 | 0x20);
    }
}

function on_playback_new_track() { load(); }
function on_playback_stop(reason) { if (reason !== 2) load(); }
function on_item_focus_change() { if (!fb.IsPlaying) load(); }
function on_colours_changed() { window.Repaint(); }
load();
)JS";

const char* const kPlaylist = R"JS(
window.DefineScript('Playlist', { author: 'JS Panel' });
const VK_DELETE = 0x2E, VK_UP = 0x26, VK_DOWN = 0x28, VK_RETURN = 0x0D, MK_CONTROL = 8, MK_SHIFT = 4;
const font = gdi.Font('Segoe UI', 13, 0), bold = gdi.Font('Segoe UI', 13, 1);
const tfLeft = fb.TitleFormat('[%tracknumber%. ]%title%[  ·  %artist%]'), tfRight = fb.TitleFormat('%length%');
const rowH = 24;
let rows = [], top = 0, anchor = -1, dropRow = -1, downAt = null;

function colour(i) { return window.GetColourDUI(i); }
function playlist() { return plman.ActivePlaylist; }
function visible() { return Math.max(1, Math.floor(window.Height / rowH)); }
function clamp_top() { top = Math.max(0, Math.min(top, rows.length - visible())); }

function refresh() {
    const p = playlist();
    const items = p >= 0 ? plman.GetPlaylistItems(p) : fb.CreateHandleList();
    const left = tfLeft.EvalWithMetadbs(items), right = tfRight.EvalWithMetadbs(items);
    rows = left.map((t, i) => [t, right[i]]);
    clamp_top();
    window.Repaint();
}

function row_at(y) {
    const r = top + Math.floor(y / rowH);
    return r >= 0 && r < rows.length ? r : -1;
}

function on_paint(gr) {
    const w = window.Width, h = window.Height, p = playlist();
    gr.FillSolidRect(0, 0, w, h, colour(1));
    if (p < 0 || !rows.length) {
        gr.GdiDrawText(p < 0 ? 'No playlist' : 'Empty playlist: drop files here', font, colour(0), 0, 0, w, h, 0x1 | 0x4 | 0x20);
        return;
    }
    const playing = plman.GetPlayingItemLocation();
    const focus = plman.GetPlaylistFocusItemIndex(p);
    for (let i = top, y = 0; i < rows.length && y < h; ++i, y += rowH) {
        const selected = plman.IsPlaylistItemSelected(p, i);
        if (selected) gr.FillSolidRect(0, y, w, rowH, colour(3));
        if (i === focus) gr.DrawRect(0, y, w - 1, rowH - 1, 1, colour(2));
        const isPlaying = playing.IsValid && playing.PlaylistIndex === p && playing.PlaylistItemIndex === i;
        const f = isPlaying ? bold : font;
        gr.GdiDrawText(rows[i][1], f, colour(0), w - 70, y, 62, rowH, 0x2 | 0x4 | 0x20);
        gr.GdiDrawText(rows[i][0], f, isPlaying ? colour(2) : colour(0), 8, y, w - 86, rowH, 0x4 | 0x20 | 0x8000);
    }
    if (dropRow >= 0) gr.FillSolidRect(0, (dropRow - top) * rowH - 1, w, 2, colour(2));
}

function select_row(r, mask) {
    const p = playlist();
    if (mask & MK_SHIFT && anchor >= 0) {
        const a = Math.min(anchor, r), b = Math.max(anchor, r), rng = [];
        for (let i = a; i <= b; ++i) rng.push(i);
        plman.ClearPlaylistSelection(p);
        plman.SetPlaylistSelection(p, rng, true);
    } else if (mask & MK_CONTROL) {
        plman.SetPlaylistSelectionSingle(p, r, !plman.IsPlaylistItemSelected(p, r));
        anchor = r;
    } else if (!plman.IsPlaylistItemSelected(p, r)) {
        plman.ClearPlaylistSelection(p);
        plman.SetPlaylistSelectionSingle(p, r, true);
        anchor = r;
    }
    plman.SetPlaylistFocusItem(p, r);
}

function on_mouse_lbtn_down(x, y, mask) {
    const r = row_at(y);
    downAt = r >= 0 ? { x, y } : null;
    if (r < 0) {
        plman.ClearPlaylistSelection(playlist());
        return;
    }
    select_row(r, mask);
}

function on_mouse_lbtn_up(x, y, mask) {
    const r = row_at(y);
    if (downAt && r >= 0 && !(mask & (MK_CONTROL | MK_SHIFT))) {
        plman.ClearPlaylistSelection(playlist());
        plman.SetPlaylistSelectionSingle(playlist(), r, true);
        anchor = r;
    }
    downAt = null;
}

function on_mouse_move(x, y, mask) {
    if (!downAt || !(mask & 1) || Math.abs(x - downAt.x) + Math.abs(y - downAt.y) < 6) return;
    downAt = null;
    const items = plman.GetPlaylistSelectedItems(playlist());
    if (items.Count) fb.DoDragDrop(window.ID, items, 1, {});
}

function on_mouse_lbtn_dblclk(x, y) {
    const r = row_at(y);
    if (r >= 0) plman.ExecutePlaylistDefaultAction(playlist(), r);
}

function on_mouse_wheel(step) {
    top -= step * 3;
    clamp_top();
    window.Repaint();
}

function on_key_down(vk) {
    const p = playlist();
    if (p < 0) return false;
    const focus = plman.GetPlaylistFocusItemIndex(p);
    if (vk === VK_DELETE) {
        plman.UndoBackup(p);
        plman.RemovePlaylistSelection(p, false);
        return true;
    }
    if (vk === VK_RETURN && focus >= 0) {
        plman.ExecutePlaylistDefaultAction(p, focus);
        return true;
    }
    if ((vk === VK_UP || vk === VK_DOWN) && rows.length) {
        const r = Math.max(0, Math.min(rows.length - 1, focus + (vk === VK_UP ? -1 : 1)));
        select_row(r, utils.IsKeyPressed(0x10) ? MK_SHIFT : 0);
        if (r < top) top = r;
        if (r >= top + visible()) top = r - visible() + 1;
        window.Repaint();
        return true;
    }
    return false;
}

function drop_row(y) {
    const r = top + Math.round(y / rowH);
    return Math.max(0, Math.min(rows.length, r));
}

function on_drag_enter(action, x, y) { on_drag_over(action, x, y); }
function on_drag_over(action, x, y) {
    if (playlist() < 0 || plman.IsPlaylistLocked(playlist())) { action.Effect = 0; return; }
    action.Effect = 1;
    dropRow = drop_row(y);
    window.Repaint();
}
function on_drag_leave() { dropRow = -1; window.Repaint(); }
function on_drag_drop(action, x, y) {
    const p = playlist();
    if (p < 0 || plman.IsPlaylistLocked(p)) { action.Effect = 0; return; }
    plman.UndoBackup(p);
    action.Playlist = p;
    action.Base = drop_row(y);
    action.ToSelect = true;
    action.Effect = 1;
    dropRow = -1;
    window.Repaint();
}

function on_size() { clamp_top(); }
function on_playlist_switch() { top = 0; anchor = -1; refresh(); }
function on_playlist_items_added(p) { if (p === playlist()) refresh(); }
function on_playlist_items_removed(p) { if (p === playlist()) refresh(); }
function on_playlist_items_reordered(p) { if (p === playlist()) refresh(); }
function on_playlist_items_selection_change() { window.Repaint(); }
function on_item_focus_change() { window.Repaint(); }
function on_metadb_changed() { refresh(); }
function on_playback_new_track() { window.Repaint(); }
function on_playback_stop() { window.Repaint(); }
function on_colours_changed() { window.Repaint(); }
refresh();
)JS";

const char* const kSeekbar = R"JS(
window.DefineScript('Seekbar and volume', { author: 'JS Panel' });
const font = gdi.Font('Segoe UI', 12, 0);
let drag = null;

function pos2vol(p) { return 50 * Math.log(0.99 * p + 0.01) / Math.LN10; }
function vol2pos(v) { return (Math.pow(10, v / 50) - 0.01) / 0.99; }
function format_time(s) {
    s = Math.max(0, Math.floor(s));
    return Math.floor(s / 60) + ':' + String(s % 60).padStart(2, '0');
}
function layout() {
    const w = window.Width, h = window.Height, vw = Math.min(140, Math.floor(w * 0.3));
    return { seek: { x: 52, y: Math.floor(h / 2) - 3, w: Math.max(0, w - vw - 120), h: 6 },
             vol: { x: w - vw - 12, y: Math.floor(h / 2) - 3, w: vw, h: 6 } };
}

function bar(gr, r, frac) {
    gr.FillRoundRect(r.x, r.y, r.w, r.h, 3, 3, window.GetColourDUI(3));
    if (frac > 0) gr.FillRoundRect(r.x, r.y, Math.max(r.h, Math.round(r.w * Math.min(1, frac))), r.h, 3, 3, window.GetColourDUI(2));
}

function on_paint(gr) {
    const w = window.Width, h = window.Height, l = layout(), text = window.GetColourDUI(0);
    gr.FillSolidRect(0, 0, w, h, window.GetColourDUI(1));
    const len = fb.PlaybackLength, pos = fb.PlaybackTime;
    gr.GdiDrawText(format_time(pos), font, text, 4, 0, 44, h, 0x2 | 0x4 | 0x20);
    gr.GdiDrawText(len > 0 ? format_time(len) : '--:--', font, text, l.seek.x + l.seek.w + 6, 0, 44, h, 0x4 | 0x20);
    bar(gr, l.seek, len > 0 ? pos / len : 0);
    bar(gr, l.vol, vol2pos(fb.Volume));
}

function apply(x) {
    const l = layout();
    const r = drag === 'seek' ? l.seek : l.vol;
    const f = Math.max(0, Math.min(1, (x - r.x) / Math.max(1, r.w)));
    if (drag === 'seek') { if (fb.PlaybackLength > 0) fb.PlaybackTime = f * fb.PlaybackLength; }
    else fb.Volume = pos2vol(f);
    window.Repaint();
}

function hit(r, x, y) { return x >= r.x - 4 && x <= r.x + r.w + 4 && y >= r.y - 10 && y <= r.y + r.h + 10; }
function on_mouse_lbtn_down(x, y) {
    const l = layout();
    drag = hit(l.seek, x, y) ? 'seek' : hit(l.vol, x, y) ? 'vol' : null;
    if (drag) apply(x);
}
function on_mouse_move(x) { if (drag) apply(x); }
function on_mouse_lbtn_up() { drag = null; }
function on_mouse_wheel(step) { fb.Volume = Math.max(-100, Math.min(0, fb.Volume + step)); }
function on_playback_time() { window.Repaint(); }
function on_playback_seek() { window.Repaint(); }
function on_playback_stop() { window.Repaint(); }
function on_playback_new_track() { window.Repaint(); }
function on_volume_change() { window.Repaint(); }
function on_colours_changed() { window.Repaint(); }
)JS";

const char* const kTextDisplay = R"JS(
window.DefineScript('Text display', { author: 'JS Panel' });
const text = String.raw`
[%title%$crlf()]
[%artist%$crlf()]
[%album%[ '('%date%')']$crlf()]
[$crlf()%comment%$crlf()]
[$crlf()Lyrics:$crlf()%lyrics%]
`;
const MK_SHIFT = 4, DT_NOPREFIX = 0x800, DT_LEFT = 0, DT_SINGLELINE = 0x20, DT_CENTER = 0x1, DT_VCENTER = 0x4;
const margin = 8, barW = 10, minThumb = 24;
const tf = fb.TitleFormat(text.replace(/\r?\n/g, ''));
let followSelected = window.GetProperty('Follow the selected track', false);
let source = '', lines = [], wrapKey = '', lineH = 16, offset = 0, dragFrom = null;

function colour(i) { return window.GetColourDUI(i); }
function font() { return window.GetFontDUI(0) || gdi.Font('Segoe UI', 14, 0); }
function selected() { return fb.GetSelection() || fb.GetFocusItem(); }
function track() { return followSelected ? selected() || fb.GetNowPlaying() : fb.GetNowPlaying() || selected(); }

function refresh(keepOffset) {
    const h = track(), playing = fb.GetNowPlaying();
    source = !h ? '' : playing && h.Compare(playing) ? tf.Eval() : tf.EvalWithMetadb(h);
    wrapKey = '';
    if (!keepOffset) offset = 0;
    window.Repaint();
}

function total() { return lines.length * lineH + margin * 2; }
function maxOffset() { return Math.max(0, total() - window.Height); }
function clamp() { offset = Math.max(0, Math.min(offset, maxOffset())); }
function hasBar() { return maxOffset() > 0; }
function thumb() {
    const h = window.Height, th = Math.max(minThumb, Math.round(h * h / total()));
    return { y: Math.round(offset / maxOffset() * (h - th)), h: th };
}

function wrap(gr) {
    const f = font(), w = window.Width - margin * 2 - barW;
    const key = [source, w, f.Name, f.Size, f.Style].join('|');
    if (key === wrapKey) return;
    wrapKey = key;
    lineH = Math.max(1, gr.CalcTextHeight('Ag', f));
    lines = [];
    for (const para of source.split(/\r?\n/)) {
        if (!para.trim()) { lines.push(''); continue; }
        const parts = gr.EstimateLineWrap(para, f, Math.max(1, w));
        for (let i = 0; i < parts.length; i += 2) lines.push(parts[i]);
    }
    while (lines.length && !lines[lines.length - 1]) lines.pop();
    clamp();
}

function on_paint(gr) {
    const w = window.Width, h = window.Height, f = font();
    gr.FillSolidRect(0, 0, w, h, colour(1));
    if (!source.trim()) {
        gr.GdiDrawText(track() ? 'Nothing to show for this track' : 'Nothing playing or selected', f, colour(0), 0, 0, w, h, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        return;
    }
    wrap(gr);
    const first = Math.max(0, Math.floor((offset - margin) / lineH));
    for (let i = first, y = margin + i * lineH - offset; i < lines.length && y < h; ++i, y += lineH)
        if (lines[i]) gr.GdiDrawText(lines[i], f, colour(0), margin, y, w - margin * 2 - barW, lineH, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
    if (hasBar()) {
        const t = thumb(), c = colour(0) & 0xffffff;
        gr.FillSolidRect(w - barW, 0, barW, h, (0x18 << 24) | c);
        gr.FillSolidRect(w - barW + 2, t.y + 2, barW - 4, t.h - 4, ((dragFrom ? 0xa0 : 0x60) << 24) | c);
    }
}

function scroll_to(o) { offset = o; clamp(); window.Repaint(); }
function on_bar(x) { return hasBar() && x >= window.Width - barW; }

function on_mouse_wheel(step) { scroll_to(offset - step * lineH * 3); }

function on_mouse_lbtn_down(x, y) {
    if (!on_bar(x)) return;
    const t = thumb();
    if (y >= t.y && y < t.y + t.h) {
        dragFrom = { y, offset };
        window.Repaint();
    } else scroll_to(offset + (y < t.y ? -1 : 1) * (window.Height - lineH));
}

function on_mouse_move(x, y) {
    if (!dragFrom) return;
    const t = thumb(), room = window.Height - t.h;
    if (room > 0) scroll_to(dragFrom.offset + (y - dragFrom.y) * maxOffset() / room);
}

function on_mouse_lbtn_up() { if (dragFrom) { dragFrom = null; window.Repaint(); } }

function on_mouse_rbtn_up(x, y, mask) {
    if (mask & MK_SHIFT) return false;
    const m = window.CreatePopupMenu();
    m.AppendMenuItem(0, 1, 'Edit text…');
    m.AppendMenuItem(0, 2, 'Follow the selected track');
    m.CheckMenuItem(2, followSelected);
    m.AppendMenuSeparator();
    m.AppendMenuItem(0x1, 3, 'Shift+right-click: JS Panel menu');
    const id = m.TrackPopupMenu(x, y);
    if (id === 1) window.EditScript();
    if (id === 2) {
        followSelected = !followSelected;
        window.SetProperty('Follow the selected track', followSelected);
        refresh(false);
    }
    return true;
}

function on_size() { clamp(); }
function on_playback_new_track() { refresh(false); }
function on_playback_stop(reason) { if (reason !== 2) refresh(false); }
function on_playback_dynamic_info_track() { refresh(true); }
function on_item_focus_change() { if (followSelected || !fb.IsPlaying) refresh(false); }
function on_playlist_switch() { if (followSelected || !fb.IsPlaying) refresh(false); }
function on_selection_changed() { if (followSelected || !fb.IsPlaying) refresh(false); }
function on_metadb_changed() { refresh(true); }
function on_font_changed() { wrapKey = ''; window.Repaint(); }
function on_colours_changed() { window.Repaint(); }
refresh(false);
)JS";

const char* const kWaveform = R"JS(
window.DefineScript('Waveform seekbar', { author: 'JS Panel' });
const DT_CENTER = 0x1, DT_RIGHT = 0x2, DT_VCENTER = 0x4, DT_SINGLELINE = 0x20, DT_NOPREFIX = 0x800;
const points = 800, font = gdi.Font('Segoe UI', 12, 0);
let wave = null, message = '', token = 0, seeking = false, hoverX = -1;

function colour(i) { return window.GetColourDUI(i); }
function mix(a, b, t) {
    const c = s => Math.round(((a >> s) & 0xff) * (1 - t) + ((b >> s) & 0xff) * t);
    return (0xff000000 | (c(16) << 16) | (c(8) << 8) | c(0)) >>> 0;
}
function format_time(s) {
    s = Math.max(0, Math.floor(s));
    return Math.floor(s / 60) + ':' + String(s % 60).padStart(2, '0');
}

function load() {
    const h = fb.GetNowPlaying(), id = ++token;
    wave = null;
    message = h ? 'Reading the waveform…' : 'Nothing playing';
    window.Repaint();
    if (!h) return;
    utils.GetWaveformAsyncV2(h, points).then(w => {
        if (id !== token) return;
        wave = w;
        message = '';
        window.Repaint();
    }, err => {
        if (id !== token) return;
        message = 'No waveform: ' + err.message;
        window.Repaint();
    });
}

function progress() { return fb.PlaybackLength > 0 ? Math.min(1, fb.PlaybackTime / fb.PlaybackLength) : 0; }

function on_paint(gr) {
    const w = window.Width, h = window.Height, back = colour(1), text = colour(0), accent = colour(2);
    gr.FillSolidRect(0, 0, w, h, back);
    const played = Math.round(progress() * w);
    if (!wave) {
        gr.FillSolidRect(0, Math.floor(h / 2), played, 1, accent);
        gr.GdiDrawText(message, font, mix(text, back, 0.4), 0, 0, w, h, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        return;
    }
    const mid = Math.floor(h / 2), half = Math.max(1, mid - 2), n = wave.peaks.length;
    const faint = [mix(accent, back, 0.45), mix(text, back, 0.75)], strong = [accent, mix(text, back, 0.45)];
    for (let x = 0; x < w; x += 2) {
        const i = Math.min(n - 1, Math.floor(x * n / w)), k = x < played ? 0 : 1;
        const ph = Math.max(1, Math.round(wave.peaks[i] * half)), rh = Math.max(1, Math.round(wave.rms[i] * half));
        gr.FillSolidRect(x, mid - ph, 1, ph * 2, faint[k]);
        gr.FillSolidRect(x, mid - rh, 1, rh * 2, strong[k]);
    }
    if (fb.PlaybackLength > 0) {
        gr.GdiDrawText(format_time(fb.PlaybackTime), font, text, 4, 2, 60, 16, DT_SINGLELINE | DT_NOPREFIX);
        gr.GdiDrawText(format_time(fb.PlaybackLength), font, text, w - 64, 2, 60, 16, DT_RIGHT | DT_SINGLELINE | DT_NOPREFIX);
    }
    if (hoverX >= 0 && fb.PlaybackLength > 0) {
        gr.FillSolidRect(hoverX, 0, 1, h, text);
        gr.GdiDrawText(format_time(hoverX / w * fb.PlaybackLength), font, text, Math.min(hoverX + 4, w - 48), h - 18, 44, 16, DT_SINGLELINE | DT_NOPREFIX);
    }
}

function seek(x) {
    if (fb.PlaybackLength > 0) fb.PlaybackTime = Math.max(0, Math.min(1, x / Math.max(1, window.Width))) * fb.PlaybackLength;
    window.Repaint();
}
function on_mouse_lbtn_down(x) { seeking = true; seek(x); }
function on_mouse_move(x) {
    hoverX = x;
    if (seeking) seek(x);
    else window.Repaint();
}
function on_mouse_lbtn_up() { seeking = false; }
function on_mouse_leave() { hoverX = -1; window.Repaint(); }
function on_playback_new_track() { load(); }
function on_playback_stop(reason) { if (reason !== 2) load(); }
function on_playback_time() { window.Repaint(); }
function on_playback_seek() { window.Repaint(); }
function on_colours_changed() { window.Repaint(); }
load();
)JS";

const char* const kLyrics = R"JS(
import { Scrollbar } from 'jsp:ui';
window.DefineScript('Lyrics', { author: 'JS Panel' });
const DT_CENTER = 0x1, DT_VCENTER = 0x4, DT_SINGLELINE = 0x20, DT_NOPREFIX = 0x800;
const tags = fb.TitleFormat('$if3(%syncedlyrics%,%lyrics%,%unsyncedlyrics%,%unsynced lyrics%)');
const margin = 8;
const bar = new Scrollbar({ onScroll: () => window.Repaint() });
let lyrics = { synced: false, lines: [] }, status = '', from = '', token = 0;
let rows = [], wrapKey = '', lineH = 20, current = -1;

export function parse_lrc(text) {
    let offset = 0;
    const timed = [], plain = [];
    for (const raw of String(text).split(/\r?\n/)) {
        const off = /^\s*\[offset:\s*([+-]?\d+)\s*\]/i.exec(raw);
        if (off) { offset = +off[1]; continue; }
        const stamps = [];
        let rest = raw.trim(), m;
        while ((m = /^\[(\d+):(\d+(?:[.:]\d+)?)\]/.exec(rest))) {
            stamps.push(Math.round((+m[1] * 60 + parseFloat(m[2].replace(':', '.'))) * 1000));
            rest = rest.slice(m[0].length);
        }
        if (stamps.length) for (const t of stamps) timed.push({ time: t, text: rest.trim() });
        else if (!/^\[[a-z]+:.*\]$/i.test(rest)) plain.push(rest);
    }
    if (timed.length) {
        timed.sort((a, b) => a.time - b.time);
        for (const l of timed) l.time = Math.max(0, l.time - offset);
        return { synced: true, lines: timed };
    }
    while (plain.length && !plain[plain.length - 1]) plain.pop();
    while (plain.length && !plain[0]) plain.shift();
    return { synced: false, lines: plain.map(text => ({ time: -1, text })) };
}

function colour(i) { return window.GetColourDUI(i); }
function font() { return window.GetFontDUI(0) || gdi.Font('Segoe UI', 14, 0); }
function mix(a, b, t) {
    const c = s => Math.round(((a >> s) & 0xff) * (1 - t) + ((b >> s) & 0xff) * t);
    return (0xff000000 | (c(16) << 16) | (c(8) << 8) | c(0)) >>> 0;
}

function show(result, where) {
    lyrics = result;
    from = where;
    status = result.lines.length ? '' : 'No lyrics for this track';
    wrapKey = '';
    current = -1;
    bar.scrollTo(0);
    tick();
    window.Repaint();
}

function lrc_path(h) {
    const p = h.Path;
    const dot = p.lastIndexOf('.'), sep = Math.max(p.lastIndexOf('/'), p.lastIndexOf('\\'));
    return (dot > sep ? p.slice(0, dot) : p) + '.lrc';
}

function load() {
    const h = fb.GetNowPlaying(), id = ++token;
    lyrics = { synced: false, lines: [] };
    rows = [];
    wrapKey = '';
    if (!h) { status = 'Nothing playing'; window.Repaint(); return; }
    const file = h.Path ? lrc_path(h) : '';
    if (file && utils.IsFile(file)) return show(parse_lrc(utils.ReadTextFile(file)), 'file');
    const tagged = tags.EvalWithMetadb(h);
    if (tagged.trim()) return show(parse_lrc(tagged), 'tags');
    if (typeof navidrome === 'undefined' || !navidrome.IsAvailable) return show({ synced: false, lines: [] }, '');
    status = 'Asking Navidrome…';
    window.Repaint();
    navidrome.GetLyricsAsync(h).then(r => {
        if (id !== token) return;
        show(r ? { synced: r.Synced, lines: r.Lines.map(l => ({ time: r.Synced ? l.Time : -1, text: l.Text })) } : { synced: false, lines: [] }, 'Navidrome');
    }, err => {
        if (id !== token) return;
        status = 'Navidrome: ' + err.message;
        window.Repaint();
    });
}

function line_at(ms) {
    let lo = 0, hi = lyrics.lines.length - 1, found = -1;
    while (lo <= hi) {
        const mid = (lo + hi) >> 1;
        if (lyrics.lines[mid].time <= ms) { found = mid; lo = mid + 1; } else hi = mid - 1;
    }
    return found;
}

function tick() {
    if (!lyrics.synced) return;
    const at = line_at(fb.PlaybackTime * 1000);
    if (at !== current) {
        current = at;
        window.Repaint();
    }
}

function wrap(gr) {
    const f = font(), w = Math.max(1, window.Width - margin * 2 - bar.width);
    const key = [token, lyrics.lines.length, w, f.Name, f.Size].join('|');
    if (key === wrapKey) return;
    wrapKey = key;
    lineH = Math.max(1, gr.CalcTextHeight('Ag', f)) + 4;
    rows = [];
    lyrics.lines.forEach((l, index) => {
        if (!l.text) { rows.push({ index, text: '' }); return; }
        const parts = gr.EstimateLineWrap(l.text, f, w);
        for (let i = 0; i < parts.length; i += 2) rows.push({ index, text: parts[i] });
    });
}

export function on_paint(gr) {
    const w = window.Width, h = window.Height, f = font(), text = colour(0), back = colour(1);
    gr.FillSolidRect(0, 0, w, h, back);
    if (status) {
        gr.GdiDrawText(status, f, mix(text, back, 0.4), 0, 0, w, h, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        return;
    }
    wrap(gr);
    const tw = w - bar.width;
    let top;
    if (lyrics.synced) {
        const first = Math.max(0, rows.findIndex(r => r.index === Math.max(0, current)));
        top = Math.round(h / 2 - lineH / 2 - first * lineH);
    } else {
        bar.set(rows.length * lineH + margin * 2, h);
        bar.layout(w - bar.width, 0, h);
        top = margin - bar.offset;
    }
    const dim = mix(text, back, 0.55);
    rows.forEach((r, i) => {
        const y = top + i * lineH;
        if (y + lineH < 0 || y > h || !r.text) return;
        const c = !lyrics.synced || r.index === current ? text : dim;
        gr.GdiDrawText(r.text, f, c, margin, y, tw - margin * 2, lineH, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    });
    if (!lyrics.synced) bar.paint(gr, text);
    if (from) gr.GdiDrawText(from, gdi.Font('Segoe UI', 10, 0), dim, 0, h - 14, tw - 4, 14, 0x2 | DT_SINGLELINE | DT_NOPREFIX);
}

export function on_mouse_wheel(step) { if (!lyrics.synced && bar.wheel(step, lineH)) window.Repaint(); }
export function on_mouse_lbtn_down(x, y) { if (bar.down(x, y)) window.Repaint(); }
export function on_mouse_move(x, y) { if (bar.move(x, y)) window.Repaint(); }
export function on_mouse_lbtn_up() { if (bar.up()) window.Repaint(); }
export function on_playback_new_track() { load(); }
export function on_playback_stop(reason) { if (reason !== 2) load(); }
export function on_playback_seek() { tick(); }
export function on_playback_time() { tick(); }
export function on_size() { wrapKey = ''; }
export function on_font_changed() { wrapKey = ''; window.Repaint(); }
export function on_colours_changed() { window.Repaint(); }
setInterval(() => { if (fb.IsPlaying && !fb.IsPaused) tick(); }, 100);
load();
)JS";

}

const std::vector<Sample>& samples() {
    static const std::vector<Sample> list = {
        { "Now playing", "now_playing.js", sample_script() },
        { "Album art", "album_art.js", kAlbumArt },
        { "Playlist", "playlist.js", kPlaylist },
        { "Seekbar and volume", "seekbar.js", kSeekbar },
        { "Text display", "text_display.js", kTextDisplay },
        { "Waveform seekbar", "waveform_seekbar.js", kWaveform },
        { "Lyrics", "lyrics.js", kLyrics },
    };
    return list;
}

std::string sample_text(const Sample& sample) {
    std::string text = sample.source;
    if (!text.empty() && text[0] == '\n') text.erase(0, 1);
    return text;
}

unsigned long long sample_hash(std::string_view text) {
    unsigned long long h = 1469598103934665603ull;
    for (unsigned char c : text) {
        if (c == '\r') continue;
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

namespace {

const std::multimap<std::string_view, unsigned long long> kShippedBeforeRecords = {
    { "now_playing.js", 0xe9efede7888d66dcull },
    { "album_art.js", 0x550ffa52ca4c156dull },
    { "playlist.js", 0x725a20f8775ecdaaull },
    { "seekbar.js", 0x305c6ec11865078dull },
    { "text_display.js", 0x9362905655822877ull },
    { "text_display.js", 0x8398bc3f8dbf3588ull },
};

}

SampleCopy classify_sample_copy(const Sample& sample, std::string_view content, const SampleHashes& written) {
    const unsigned long long h = sample_hash(content);
    if (h == sample_hash(sample_text(sample))) return SampleCopy::Current;
    auto it = written.find(sample.file);
    if (it != written.end()) return it->second == h ? SampleCopy::Stale : SampleCopy::Edited;
    auto [from, to] = kShippedBeforeRecords.equal_range(sample.file);
    for (; from != to; ++from)
        if (from->second == h) return SampleCopy::Stale;
    return SampleCopy::Edited;
}

SampleHashes parse_sample_hashes(std::string_view text) {
    SampleHashes out;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
        const size_t sp = line.find(' ');
        if (sp == std::string_view::npos || sp == 0) continue;
        const std::string hex(line.substr(sp + 1));
        char* stop = nullptr;
        const unsigned long long h = std::strtoull(hex.c_str(), &stop, 16);
        if (stop != hex.c_str() && (*stop == '\0' || *stop == '\r')) out[std::string(line.substr(0, sp))] = h;
    }
    return out;
}

std::string format_sample_hashes(const SampleHashes& hashes) {
    std::string out;
    char hex[20];
    for (const auto& [file, h] : hashes) {
        snprintf(hex, sizeof hex, "%016llx", h);
        out += file + " " + hex + "\n";
    }
    return out;
}

}
