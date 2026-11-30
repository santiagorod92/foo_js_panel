let checkStage = 0;
const samplePaint = on_paint;
on_paint = function (gr) {
    samplePaint(gr);
    if (checkStage === 0 && lines.length) {
        checkStage = 1;
        console.log('textdisplay: lines=' + lines.length + ' bar=' + hasBar() + ' max=' + maxOffset());
        setTimeout(() => on_mouse_wheel(-2), 500);
    } else if (checkStage === 1 && offset > 0) {
        checkStage = 2;
        console.log('textdisplay: scrolled offset=' + offset + ' first=' + lines[Math.max(0, Math.floor((offset - margin) / lineH))]);
    }
};
