include(fb.ComponentPath + 'docs\\Codepages.js');
include(fb.ComponentPath + 'docs/Helpers.js');
console.log('features: docs codepage=' + convertCharsetToCodepage('utf-8') + ' rgb=' + (RGB(1, 2, 3) >>> 0).toString(16));
import('jsp:ui').then(ui => {
    const bar = new ui.Scrollbar();
    bar.set(100, 10);
    console.log('features: ui visible=' + bar.visible);
}, err => console.log('features: ui error ' + err.message));
fb.RegisterMainMenuCommand(7, 'Features command', 'Runs the features check');
function on_main_menu_dynamic(id) { console.log('features: dynamic ' + id); }
const featuresItems = plman.GetPlaylistItems(plman.ActivePlaylist);
if (featuresItems.Count) {
    const started = Date.now();
    utils.GetWaveformAsyncV2(featuresItems[0], 800).then(w => {
        console.log('features: waveform points=' + w.peaks.length + ' rms=' + w.rms.length + ' finite=' + w.peaks.every(Number.isFinite) + ' ms=' + (Date.now() - started));
    }, err => console.log('features: waveform error ' + err.message));
    let parts = 0;
    utils.GetWaveformAsync(featuresItems[0], 300, 0, 0.5, (values, from) => { if (values instanceof Float32Array && from >= 0) parts++; })
        .then(w => console.log('features: jsplitter points=' + w.length + ' float32=' + (w instanceof Float32Array) + ' finite=' + w.every(Number.isFinite) + ' progress=' + (parts > 0)),
            err => console.log('features: jsplitter error ' + err.message));
} else console.log('features: waveform error no tracks in the active playlist');
setTimeout(() => {
    console.log('features: run=' + fb.RunMainMenuCommand('View/JS Panel/Panel commands/' + window.Name + '/Features command'));
    const typings = fb.ProfilePath + 'foo_js_panel/typings/jsp.d.ts';
    const ran = fb.RunMainMenuCommand('View/JS Panel/Write API typings for code editors');
    console.log('features: typings=' + (ran && utils.IsFile(typings) && utils.ReadTextFile(typings).includes("declare module 'jsp:ui'")));
}, 1000);
