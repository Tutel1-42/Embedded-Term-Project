/**
 * 7-day analysis (README section 5).
 * Pure functions, no DOM. To use analyzer/plantAnalyzer.ts instead,
 * replace the body of analyze() with a call to it and keep this return shape.
 */
import { THRESHOLDS as K, MS_PER_HOUR } from './config';
import type { Analysis, Current, Reading, Stats, StatusCode } from './types';

/** Typical gap between logs, in hours (median). Used to turn counts into hours. */
function logIntervalHours(logs: Reading[]): number {
  const gaps = logs
    .slice(1)
    .map((l, i) => (l.t - logs[i].t) / MS_PER_HOUR)
    .filter((g) => g > 0)
    .sort((a, b) => a - b);
  return gaps.length ? gaps[Math.floor(gaps.length / 2)] : 1;
}

/** Average soil drying rate in %/day, only counting steps where soil dropped. */
function dryingRatePerDay(logs: Reading[], since = 0): number {
  let dropped = 0;
  let hours = 0;
  for (let i = 1; i < logs.length; i++) {
    if (logs[i].t < since) continue;
    const dt = (logs[i].t - logs[i - 1].t) / MS_PER_HOUR;
    const change = logs[i].soil - logs[i - 1].soil;
    const isDryingStep = dt > 0 && dt <= 3 && change < 0; // skips gaps and watering jumps
    if (isDryingStep) {
      dropped -= change;
      hours += dt;
    }
  }
  return hours ? (dropped / hours) * 24 : 0;
}

function statsOf(logs: Reading[], key: 'soil' | 'temp' | 'hum'): Stats {
  if (!logs.length) return { min: NaN, avg: NaN, max: NaN };
  let min = Infinity;
  let max = -Infinity;
  let sum = 0;
  for (const l of logs) {
    const v = l[key];
    if (v < min) min = v;
    if (v > max) max = v;
    sum += v;
  }
  return { min, avg: sum / logs.length, max };
}

function needsWater(now: Current, weeklyRate: number, recentRate: number): boolean {
  if (now.soil < K.soilLow) return true;
  const fastDrying = weeklyRate > 0 && recentRate > K.fastDryFactor * weeklyRate;
  return now.soil <= K.soilWatchMax && fastDrying;
}

function needsShade(now: Current, heatHours: number): boolean {
  const veryHot = now.temp > K.tempHot;
  const hotAndDry = now.temp > K.tempWarm && now.hum < K.humLow;
  const warmWithHeatHistory = now.temp >= K.tempWarm && heatHours > K.heatHoursMax;
  return veryHot || hotAndDry || warmWithHeatHistory;
}

function toCode(water: boolean, shade: boolean, overwatered: boolean): StatusCode {
  if (water && shade) return 3;
  if (water) return 1;
  if (shade) return 2;
  return overwatered ? 4 : 0;
}

export function analyze(now: Current, logs: Reading[]): Analysis {
  const step = logIntervalHours(logs);
  const lastLogTime = logs.length ? logs[logs.length - 1].t : Date.now();

  const weeklyRate = dryingRatePerDay(logs);
  const recentRate = dryingRatePerDay(logs, lastLogTime - K.recentHours * MS_PER_HOUR);
  const heatHours = logs.filter((l) => l.temp > K.heatLine).length * step;
  const wetHours = logs.filter((l) => l.soil > K.soilOverwatered).length * step;

  const water = needsWater(now, weeklyRate, recentRate);
  const shade = needsShade(now, heatHours);
  const overwatered = !water && !shade && wetHours > K.overwateredHours;

  return {
    code: toCode(water, shade, overwatered),
    dryRatePerDay: weeklyRate,
    heatHours,
    soil: statsOf(logs, 'soil'),
    temp: statsOf(logs, 'temp'),
    hum: statsOf(logs, 'hum'),
  };
}
