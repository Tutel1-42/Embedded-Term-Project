import { HISTORY_DAYS, MS_PER_DAY, MS_PER_HOUR } from './config';
import { t } from './i18n';
import type { Reading } from './types';

const W = 760, H = 300;
const PAD = { left: 40, right: 40, top: 14, bottom: 30 };
const X_MIN = PAD.left, X_MAX = W - PAD.right;
const Y_TOP = PAD.top, Y_BOTTOM = H - PAD.bottom;
const TEMP_RANGE = { min: 10, max: 45 }; // right axis
const SOIL_BAND = { low: 35, high: 75 };
const HEAT_LINE = 33;
const COLORS = { soil: '#2f7d4a', temp: '#d9822b', band: '#cfe8d6', grid: '#dbe7dd', cursor: '#16301f' };

const f1 = (x: number) => (Number.isFinite(x) ? x.toFixed(1) : '–');

/** Draws the 7-day chart into the <svg> and wires hover/touch readout into tipEl. */
export function drawChart(svg: SVGSVGElement, tipEl: HTMLElement, logs: Reading[], locale: string) {
  if (!logs.length) {
    svg.onpointermove = null;
    svg.onpointerdown = null;
    svg.onpointerleave = null;
    svg.innerHTML = `<text x="${W / 2}" y="${H / 2}" text-anchor="middle">${t('noData')}</text>`;
    return;
  }

  const t0 = logs[0].t;
  const t1 = logs[logs.length - 1].t || t0 + 1;
  const x = (time: number) => X_MIN + ((time - t0) / (t1 - t0 || 1)) * (X_MAX - X_MIN);
  const ySoil = (v: number) => Y_BOTTOM - (v / 100) * (Y_BOTTOM - Y_TOP);
  const yTemp = (v: number) => Y_BOTTOM - ((v - TEMP_RANGE.min) / (TEMP_RANGE.max - TEMP_RANGE.min)) * (Y_BOTTOM - Y_TOP);
  const line = (key: 'soil' | 'temp', y: (v: number) => number) =>
    'M' + logs.map((l) => `${x(l.t).toFixed(1)} ${y(l[key]).toFixed(1)}`).join('L');

  let g = `<rect x="${X_MIN}" y="${ySoil(SOIL_BAND.high)}" width="${X_MAX - X_MIN}" height="${ySoil(SOIL_BAND.low) - ySoil(SOIL_BAND.high)}" fill="${COLORS.band}" opacity=".7"/>`;
  for (const v of [0, 25, 50, 75, 100]) {
    g += `<line x1="${X_MIN}" x2="${X_MAX}" y1="${ySoil(v)}" y2="${ySoil(v)}" stroke="${COLORS.grid}"/><text x="${X_MIN - 6}" y="${ySoil(v) + 4}" text-anchor="end">${v}%</text>`;
  }
  for (const v of [10, 20, 30, 40]) g += `<text x="${X_MAX + 6}" y="${yTemp(v) + 4}">${v}°</text>`;
  g += `<line x1="${X_MIN}" x2="${X_MAX}" y1="${yTemp(HEAT_LINE)}" y2="${yTemp(HEAT_LINE)}" stroke="${COLORS.temp}" stroke-dasharray="4 4" opacity=".6"/>`;

  for (let d = 0; d < HISTORY_DAYS; d++) {
    const time = t1 - (HISTORY_DAYS - 1 - d) * MS_PER_DAY;
    if (time < t0 - MS_PER_HOUR) continue;
    const label = new Date(time).toLocaleDateString(locale, { weekday: 'short', day: 'numeric' });
    g += `<text x="${Math.max(X_MIN + 14, x(time))}" y="${H - 8}" text-anchor="middle">${label}</text>`;
  }

  g += `<path d="${line('temp', yTemp)}" fill="none" stroke="${COLORS.temp}" stroke-width="2.2" stroke-linejoin="round"/>`;
  g += `<path d="${line('soil', ySoil)}" fill="none" stroke="${COLORS.soil}" stroke-width="2.8" stroke-linejoin="round"/>`;
  g += `<line id="cursor" y1="${Y_TOP}" y2="${Y_BOTTOM}" stroke="${COLORS.cursor}" opacity="0"/>`;
  g += `<circle id="dotSoil" r="5" fill="${COLORS.soil}" stroke="#fff" stroke-width="2" opacity="0"/>`;
  g += `<circle id="dotTemp" r="5" fill="${COLORS.temp}" stroke="#fff" stroke-width="2" opacity="0"/>`;
  svg.innerHTML = g;

  const cursor = svg.querySelector('#cursor')!;
  const dotSoil = svg.querySelector('#dotSoil')!;
  const dotTemp = svg.querySelector('#dotTemp')!;

  const showNearest = (e: PointerEvent) => {
    const box = svg.getBoundingClientRect();
    if (!box.width) return;
    const px = ((e.clientX - box.left) / box.width) * W;
    const time = t0 + ((px - X_MIN) / (X_MAX - X_MIN)) * (t1 - t0);
    const near = logs.reduce((best, l) => (Math.abs(l.t - time) < Math.abs(best.t - time) ? l : best), logs[0]);

    cursor.setAttribute('x1', String(x(near.t)));
    cursor.setAttribute('x2', String(x(near.t)));
    cursor.setAttribute('opacity', '.25');
    dotSoil.setAttribute('cx', String(x(near.t)));
    dotSoil.setAttribute('cy', String(ySoil(near.soil)));
    dotSoil.setAttribute('opacity', '1');
    dotTemp.setAttribute('cx', String(x(near.t)));
    dotTemp.setAttribute('cy', String(yTemp(near.temp)));
    dotTemp.setAttribute('opacity', '1');

    const when = new Date(near.t).toLocaleString(locale, { weekday: 'short', day: 'numeric', month: 'short', hour: '2-digit', minute: '2-digit' });
    tipEl.innerHTML = `<b>${when}</b> · ${t('tipSoil')} ${f1(near.soil)}% · ${t('tipTemp')} ${f1(near.temp)}°C · ${t('tipHum')} ${f1(near.hum)}% RH`;
  };
  svg.onpointermove = showNearest;
  svg.onpointerdown = showNearest;
  svg.onpointerleave = () => {
    cursor.setAttribute('opacity', '0');
    dotSoil.setAttribute('opacity', '0');
    dotTemp.setAttribute('opacity', '0');
    tipEl.textContent = t('tipHint');
  };
}
