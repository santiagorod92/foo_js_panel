const url = 'http://127.0.0.1:41799/cached-' + Date.now();
(async () => {
    try {
        const first = await (await fetch(url)).text();
        const second = await (await fetch(url)).text();
        const other = await (await fetch(url + '-other')).text();
        console.log(`httpcache: cached=${first === second} fresh=${other !== first} first=${first}`);
    } catch (e) {
        console.log('httpcache: failed ' + e);
    }
})();
function on_paint(gr) { gr.FillSolidRect(0, 0, window.Width, window.Height, 0xff203040); }
