#include "ui_module.h"

namespace jsp {

std::string_view ui_module_js() {
    return R"JS(
export function hit(r, x, y) { return !!r && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h; }

const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
const tint = (c, a) => ((a & 0xff) << 24 | (c & 0xffffff)) >>> 0;

export class Scrollbar {
    constructor({ width = 10, minThumb = 24, onScroll = null } = {}) {
        Object.assign(this, { width, minThumb, onScroll, offset: 0, total: 0, view: 0, rect: { x: 0, y: 0, w: 0, h: 0 }, drag: null });
    }
    get max() { return Math.max(0, this.total - this.view); }
    get visible() { return this.max > 0; }
    set(total, view) {
        this.total = Math.max(0, total);
        this.view = Math.max(0, view);
        this.offset = clamp(this.offset, 0, this.max);
    }
    layout(x, y, h) { this.rect = { x, y, w: this.width, h }; }
    scrollTo(offset) {
        const next = clamp(Math.round(offset), 0, this.max);
        if (next === this.offset) return false;
        this.offset = next;
        if (this.onScroll) this.onScroll(next);
        return true;
    }
    scrollBy(delta) { return this.scrollTo(this.offset + delta); }
    wheel(step, line = 16) { return this.scrollBy(-step * line * 3); }
    thumb() {
        const r = this.rect, h = Math.max(this.minThumb, Math.round(r.h * this.view / Math.max(1, this.total)));
        const room = Math.max(0, r.h - h);
        return { x: r.x, y: r.y + (this.max ? Math.round(this.offset / this.max * room) : 0), w: r.w, h: Math.min(h, r.h) };
    }
    paint(gr, colour) {
        if (!this.visible) return;
        const r = this.rect, t = this.thumb();
        gr.FillSolidRect(r.x, r.y, r.w, r.h, tint(colour, 0x18));
        gr.FillSolidRect(t.x + 2, t.y + 2, Math.max(0, t.w - 4), Math.max(0, t.h - 4), tint(colour, this.drag ? 0xa0 : 0x60));
    }
    down(x, y) {
        if (!this.visible || !hit(this.rect, x, y)) return false;
        const t = this.thumb();
        if (y >= t.y && y < t.y + t.h) this.drag = { y, offset: this.offset };
        else this.scrollBy((y < t.y ? -1 : 1) * this.view);
        return true;
    }
    move(x, y) {
        if (!this.drag) return false;
        const room = this.rect.h - this.thumb().h;
        if (room > 0) this.scrollTo(this.drag.offset + (y - this.drag.y) * this.max / room);
        return true;
    }
    up() {
        if (!this.drag) return false;
        this.drag = null;
        return true;
    }
}

export class Slider {
    constructor({ value = 0, onChange = null, onCommit = null } = {}) {
        Object.assign(this, { value, onChange, onCommit, rect: { x: 0, y: 0, w: 0, h: 0 }, dragging: false });
    }
    layout(x, y, w, h) { this.rect = { x, y, w, h }; }
    valueAt(x) { return clamp((x - this.rect.x) / Math.max(1, this.rect.w), 0, 1); }
    paint(gr, back, fore) {
        const r = this.rect, rad = Math.floor(r.h / 2), w = Math.round(r.w * clamp(this.value, 0, 1));
        gr.FillRoundRect(r.x, r.y, r.w, r.h, rad, rad, back);
        if (w > 0) gr.FillRoundRect(r.x, r.y, Math.max(r.h, w), r.h, rad, rad, fore);
    }
    set(x) {
        this.value = this.valueAt(x);
        if (this.onChange) this.onChange(this.value);
    }
    down(x, y, slop = 6) {
        const r = this.rect;
        if (!hit({ x: r.x - slop, y: r.y - slop, w: r.w + slop * 2, h: r.h + slop * 2 }, x, y)) return false;
        this.dragging = true;
        this.set(x);
        return true;
    }
    move(x) {
        if (!this.dragging) return false;
        this.set(x);
        return true;
    }
    up() {
        if (!this.dragging) return false;
        this.dragging = false;
        if (this.onCommit) this.onCommit(this.value);
        return true;
    }
}

export class Button {
    constructor({ text = '', font = null, onClick = null } = {}) {
        Object.assign(this, { text, font, onClick, rect: { x: 0, y: 0, w: 0, h: 0 }, hover: false, pressed: false });
    }
    layout(x, y, w, h) { this.rect = { x, y, w, h }; }
    paint(gr, text, back) {
        const r = this.rect;
        if (this.hover || this.pressed) gr.FillRoundRect(r.x, r.y, r.w, r.h, 4, 4, tint(back, this.pressed ? 0x60 : 0x30));
        if (this.text) gr.GdiDrawText(this.text, this.font || gdi.Font('Segoe UI', 12, 0), text, r.x, r.y, r.w, r.h, 0x1 | 0x4 | 0x20 | 0x800);
    }
    move(x, y) {
        const over = hit(this.rect, x, y);
        if (over === this.hover) return false;
        this.hover = over;
        return true;
    }
    leave() { return this.move(-1, -1); }
    down(x, y) {
        if (!hit(this.rect, x, y)) return false;
        this.pressed = true;
        return true;
    }
    up(x, y) {
        if (!this.pressed) return false;
        this.pressed = false;
        if (hit(this.rect, x, y) && this.onClick) this.onClick();
        return true;
    }
}
)JS";
}

}
