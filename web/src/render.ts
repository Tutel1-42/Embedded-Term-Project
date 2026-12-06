import { THRESHOLDS as K } from './config';
import { analyze } from './analyzer';
import { drawChart } from './chart';
import { STATUSES, getLang, t, TEXT, type TextKey } from './i18n';
import type { DashboardState, Stats } from './types';

const el = <T extends HTMLElement | SVGElement = HTMLElement>(id: string) => document.getElementById(id) as unknown as T;
const f1 = (x: number) => (Number.isFinite(x) ? x.toFixed(1) : '–');

/** Fills all fixed text (labels, legend, guide table) for the current language. */
function renderStaticText() {
  const lang = getLang();
  document.documentElement.lang = lang;
  document.querySelectorAll<HTMLElement>('[data-i]').forEach((node) => (node.textContent = t(node.dataset.i as TextKey)));
  document.querySelectorAll<HTMLElement>('[data-lang]').forEach((b) => b.setAttribute('aria-pressed', String(b.dataset.lang === lang)));
  el('chart').setAttribute('aria-label', t('chartAria'));
  el('tip').textContent = t('tipHint');
  const guideHtml = Object.values(STATUSES)
    .map((s) => `<tr><td><i class="dot" style="background:${s.color}"></i></td><td><b>${s.name[lang]}</b><small>${s.action[lang]}</small></td><td class="colname">${s.colorName[lang]}</td></tr>`)
    .join('');
  document.querySelectorAll<HTMLTableElement>('.guide').forEach((table) => (table.innerHTML = guideHtml));
}

function renderMinAvgMax(id: string, s: Stats, unit: string) {
  el(id).innerHTML = (['min', 'avg', 'max'] as const).map((k) => `<span>${t(k)}<b>${f1(s[k])}${unit}</b></span>`).join('');
}

function renderRangeChip(id: string, value: number, low: number, high: number, unit: string) {
  const chip = el(id);
  if (!Number.isFinite(value)) {
    chip.className = 'chip';
    chip.textContent = '–';
    return;
  }
  const ok = value >= low && value <= high;
  chip.className = 'chip ' + (ok ? 'ok' : 'warn');
  chip.textContent = ok ? `${t('inRange')} (${low}–${high}${unit})` : value < low ? `${t('below')} ${low}${unit}` : `${t('above')} ${high}${unit}`;
}

export function render(state: DashboardState | null) {
  renderStaticText();
  if (!state) return;

  const { current, logs } = state;
  const a = analyze(current, logs);
  const status = STATUSES[a.code];
  const lang = getLang();

  document.documentElement.style.setProperty('--led', status.color);
  el('led').classList.toggle('blink', a.code === 3);
  el('bTitle').textContent = status.name[lang];
  el('bAct').textContent = status.action[lang];
  const updatedText =
    Number.isFinite(current.t) && current.t > 0
      ? new Date(current.t).toLocaleString(TEXT[lang].locale, { dateStyle: 'medium', timeStyle: 'short' })
      : '–';
  el('upd').textContent = `${t('updated')}: ${updatedText}`;

  el('vSoil').textContent = f1(current.soil);
  el('vTemp').textContent = f1(current.temp);
  el('vHum').textContent = f1(current.hum);
  renderRangeChip('cSoil', current.soil, K.soilLow, K.soilHigh, '%');
  renderRangeChip('cTemp', current.temp, K.tempOkLow, K.tempOkHigh, '°C');
  renderRangeChip('cHum', current.hum, K.humLow, K.humHigh, '%');
  renderMinAvgMax('mSoil', a.soil, '%');
  renderMinAvgMax('mTemp', a.temp, '°');
  renderMinAvgMax('mHum', a.hum, '%');

  el('vDry').textContent = f1(a.dryRatePerDay);
  el('vHeat').textContent = f1(a.heatHours);
  el('pDry').textContent = a.dryRatePerDay > 0 ? t('dryYes') : t('dryNo');

  drawChart(el<SVGSVGElement>('chart'), el('tip'), logs, TEXT[lang].locale);
}
