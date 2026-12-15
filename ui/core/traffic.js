import { clamp, readingText } from './util.js';

export function rangeDuration(milliseconds) {
    const seconds = Math.round(milliseconds / 1000);
    if (!seconds) return '<1s';
    const m = Math.floor(seconds / 60), s = seconds % 60;
    return (m ? m + 'm' : '') + (s ? s + 's' : '');
}

// Use the original measurement windows, never rendered pixels or decimated
// vertices. Only the two edges of an interval need fractional attribution.
export function rangeBytes(points, start, end) {
    let bytes = 0, covered = 0;
    for (const p of points) {
        if (p.t <= start || !Number.isFinite(p.bytes) || !(p.from < p.t)) continue;
        if (p.from >= end) break;
        const overlap = Math.min(end, p.t) - Math.max(start, p.from);
        bytes += p.bytes * overlap / (p.t - p.from);
        covered += overlap;
    }
    return { bytes: covered > 0 ? Math.round(bytes) : null, partial: covered + .01 < end - start };
}

// A catalog refresh or focus change can rebuild canvases during live sampling.
// Associate the interval with the widget without writing it into the preset.
const ranges = new WeakMap();
export class TrafficSelection {
    get range() { return ranges.get(this.widget); }
    set range(value) { ranges.set(this.widget, value); }
    constructor(chart, output, openMenu, widget) {
        this.widget = widget;
        this.chart = chart;
        this.output = output;
        this.events = new AbortController();
        const { canvas } = chart, { signal } = this.events;
        const xOf = e => e.clientX - canvas.getBoundingClientRect().left;
        canvas.addEventListener('pointerdown', e => {
            const p = chart.plot;
            if (e.button !== 2 || !p || !chart.timeAt) return;
            const x = xOf(e), y = e.clientY - canvas.getBoundingClientRect().top;
            if (x < p.x || x > p.x + p.width || y < p.y || y > p.y + p.height) return;
            this.drag = { id: e.pointerId, x, time: chart.timeAt(x), original: this.range };
            canvas.setPointerCapture(e.pointerId);
        }, { signal });
        const move = e => {
            const d = this.drag;
            if (!d || e.pointerId !== d.id) return;
            const x = xOf(e);
            if (!d.moved && Math.abs(x - d.x) < 4) return;
            d.moved = true;
            const time = chart.timeAt(x);
            const start = Math.min(d.time, time), end = Math.max(d.time, time);
            this.range = end > start ? { start, end, totals: chart.lines.map(l => rangeBytes(l.points, start, end)) } : null;
            chart.schedule();
        };
        // The native host has Win32 capture. WebView2 can drop its DOM
        // capture on a stray no-button move before the real release arrives.
        window.addEventListener('pointermove', e => {
            if (e.buttons & 2) move(e);
        }, { signal });
        window.addEventListener('pointerup', e => {
            const d = this.drag;
            if (!d || e.pointerId !== d.id) return;
            move(e);
            this.drag = null;
            if (d.moved) this.suppressUntil = performance.now() + 400;
            else if (d.earlyMenu) openMenu(e.clientX, e.clientY);
        }, { signal });
        // WebView2 can send contextmenu on release, Chromium on press.
        // Capture also covers a drag that ends outside this pane.
        const cancel = () => {
            if (!this.drag) return;
            this.range = this.drag.original;
            this.drag = null;
            chart.schedule();
        };
        window.addEventListener('pointerdown', () => {
            cancel();
            this.suppressUntil = 0;
        }, { capture: true, signal });
        window.addEventListener('contextmenu', e => {
            if (e.button !== 2 || (!this.drag && !(performance.now() < this.suppressUntil))) return;
            e.preventDefault();
            e.stopPropagation();
            if (this.drag) this.drag.earlyMenu = true;
            this.suppressUntil = 0;
        }, { capture: true, signal });
        window.addEventListener('pointercancel', cancel, { signal });
        window.addEventListener('blur', cancel, { signal });
        output.addEventListener('click', () => this.clear(), { signal });
    }
    clear() {
        if (!this.drag && !this.range) return false;
        if (this.drag) this.suppressUntil = performance.now() + 400;
        this.drag = this.range = null;
        this.chart.schedule();
        return true;
    }
    drawDuration(ctx, plot, X, read) {
        const r = this.range;
        if (!r || plot.width < 18 || plot.height < 18) return;
        // Center the label on the visible band, including on compressed axes.
        // Its duration always describes the entire selection, like the totals.
        const label = rangeDuration(r.end - r.start);
        const middle = (X(r.start) + X(r.end)) / 2;
        ctx.save();
        ctx.font = '600 11px "Segoe UI", sans-serif';
        const width = Math.min(plot.width - 2, Math.ceil(ctx.measureText(label).width) + 10);
        const left = Math.round(clamp(middle - width / 2, plot.x + 1, plot.x + plot.width - width - 1));
        const top = plot.y + 2;
        ctx.beginPath();
        ctx.roundRect(left + .5, top + .5, width - 1, 15, 4);
        ctx.fillStyle = read('panel', '#0a1625');
        ctx.fill();
        ctx.strokeStyle = read('accent', '#42baff');
        ctx.globalAlpha = .5;
        ctx.lineWidth = 1;
        ctx.stroke();
        ctx.globalAlpha = 1;
        ctx.fillStyle = read('text', '#e6edf8');
        ctx.textAlign = 'center';
        ctx.textBaseline = 'middle';
        ctx.fillText(label, left + width / 2, top + 8, width - 8);
        ctx.restore();
        return { left, right: left + width, bottom: top + 16 };
    }
    draw(ctx, plot, X, color) {
        if (this.range && (this.range.end <= plot.start || this.range.start > plot.end)) this.range = null;
        const r = this.range;
        if (this.displayed !== r) {
            this.displayed = r;
            this.output.hidden = !r;
            if (r) {
                const [down, up] = r.totals;
                const format = part => readingText(part.bytes, 'bytes');
                this.output.querySelector('.range-down').textContent = '↓ ' + format(down);
                this.output.querySelector('.range-up').textContent = '↑ ' + format(up);
                const partial = down.partial || up.partial;
                this.output.querySelector('.range-gap').hidden = !partial;
                const time = t => new Date(t).toLocaleTimeString([], { hour12: false });
                this.output.title = time(r.start) + ' – ' + time(r.end) + ' · ' + ((r.end - r.start) / 1000).toFixed(2) + ' s'
                    + (partial ? ' · Partial data' : '') + ' · Click or Esc to clear';
            }
        }
        if (!r) return;
        const l = X(r.start), h = X(r.end);
        ctx.save();
        ctx.fillStyle = color;
        ctx.globalAlpha = .17;
        ctx.fillRect(l, plot.y, h - l, plot.height);
        ctx.globalAlpha = .9;
        for (const x of [l, h]) {
            ctx.fillRect(x - .5, plot.y, 1, plot.height);
            ctx.fillRect(x - 1.5, plot.y, 3, 5);
        }
        ctx.restore();
    }
}
