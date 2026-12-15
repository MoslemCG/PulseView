/** Timestamped history. Never invent intermediate measurements or backfill native history. */
export class HistoryStore {
    constructor(retention = 600, maxPerMetric = 14400) { this.retention = retention; this.maxPerMetric = maxPerMetric; this.series = new Map(); this.lastTime = 0; }
    add(snapshot) {
        const t = Number(snapshot.timestamp);
        if (!Number.isFinite(t))
            return;
        // A system clock rollback must not leave the live edge in the future.
        if (t < this.lastTime) this.clear();
        this.lastTime = t;
        for (const [id, value] of Object.entries(snapshot.values || {})) {
            const v = typeof value === 'number' && Number.isFinite(value) ? value : null;
            let a = this.series.get(id);
            if (!a) {
                a = [];
                this.series.set(id, a);
            }
            if (a.at(-1)?.t === t) a.pop();
            const point = { t, v };
            if (v !== null && id.startsWith('net.') && /\.(download|upload)$/.test(id)) {
                // A rate belongs to the interval ending at this sample. ETW
                // buckets and the UI clock can have slightly different lengths.
                const seconds = id.startsWith('net.internet.') ? snapshot.internetSeconds : snapshot.elapsedSeconds;
                const prev = a.at(-1);
                if (Number.isFinite(seconds) && seconds > 0) {
                    point.bytes = v * seconds;
                    const from = t - seconds * 1000;
                    // Align adjacent samples, but never span a pause or lost update.
                    point.from = prev && prev.t >= from - 80 ? prev.t : from;
                } else if (prev && prev.v !== null) {
                    point.from = prev.t;
                    point.bytes = v * (t - prev.t) / 1000;
                }
            }
            a.push(point);
            const cutoff = t - this.retention * 1000;
            let start = 0;
            while (start < a.length && a[start].t < cutoff)
                start++;
            if (start || a.length > this.maxPerMetric)
                a.splice(0, Math.max(start, a.length - this.maxPerMetric));
        }
    }
    get(id, seconds = 120, now = this.lastTime) { return (this.series.get(id) || []).filter(p => p.t >= now - seconds * 1000 && p.t <= now); }
    value(id) {
        const point = this.series.get(id)?.at(-1);
        return point?.t === this.lastTime ? point.v : null;
    }
    clear() { this.series.clear(); this.lastTime = 0; }
}
