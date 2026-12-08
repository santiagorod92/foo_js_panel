let painted = 0;
function on_paint(gr) {
    gr.FillSolidRect(0, 0, window.Width, window.Height, 0xff303030);
    if (++painted === 1) console.log('mcp: ready ' + window.Width + 'x' + window.Height);
}
