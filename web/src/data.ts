import { initializeApp } from 'firebase/app';
import { getDatabase, limitToLast, onValue, orderByChild, query, ref } from 'firebase/database';
import { FIREBASE_CONFIG, FIREBASE_READY, HISTORY_DAYS, MS_PER_DAY, MS_PER_HOUR } from './config';
import type { DashboardState, Reading } from './types';

/** Shapes stored in Firebase (README section 6.2). */
interface RawCurrent { temperature: number; humidity: number; soil_moisture: number; updated_at?: number }
interface RawLog { temp: number; hum: number; soil: number; timestamp: number }

const LOGS_TO_FETCH = HISTORY_DAYS * 24 * 4; // enough for 15-minute logging

function toState(raw: RawCurrent | null, rawLogs: Record<string, RawLog | null> | null): DashboardState {
  const all: Reading[] = Object.values(rawLogs ?? {})
    .filter((r): r is RawLog => Boolean(r && typeof r === 'object'))
    .map((r) => ({ t: (Number(r.timestamp) || 0) * 1000, temp: +r.temp, hum: +r.hum, soil: +r.soil }))
    .filter((r) => r.t > 0 && Number.isFinite(r.soil) && Number.isFinite(r.temp) && Number.isFinite(r.hum))
    .sort((a, b) => a.t - b.t);

  const latest: Reading = all[all.length - 1] ?? { t: 0, temp: NaN, hum: NaN, soil: NaN };
  const current: Reading = raw
    ? {
        soil: Number.isFinite(+raw.soil_moisture) ? +raw.soil_moisture : latest.soil,
        temp: Number.isFinite(+raw.temperature) ? +raw.temperature : latest.temp,
        hum: Number.isFinite(+raw.humidity) ? +raw.humidity : latest.hum,
        t: (Number.isFinite(Number(raw.updated_at)) && Number(raw.updated_at) > 0
          ? Number(raw.updated_at) * 1000
          : latest.t),
      }
    : latest;

  const cutoff = (latest.t || Date.now()) - HISTORY_DAYS * MS_PER_DAY;
  return { current, logs: all.filter((l) => l.t >= cutoff) };
}

/** Generated demo data: 7 days, hourly, with daily temperature swings and watering resets. */
export function demoState(): DashboardState {
  const now = Date.now();
  const logs: Record<string, RawLog> = {};
  let soil = 78;
  for (let i = HISTORY_DAYS * 24; i >= 0; i--) {
    const time = now - i * MS_PER_HOUR;
    const hour = new Date(time).getHours();
    const day = Math.floor(i / 24);
    const temp = 28.5 + 4.2 * Math.sin(((hour - 9) / 24) * 2 * Math.PI) + (day % 3 === 0 ? 1.2 : 0) + Math.sin(i * 1.7) * 0.4;
    const hum = Math.round(62 - (temp - 28) * 3 + Math.sin(i) * 3);
    soil -= 0.35 + Math.max(0, temp - 29) * 0.07;
    if (soil < 34) soil += 38; // simulated watering
    logs['k' + i] = { temp: +temp.toFixed(1), hum, soil: +soil.toFixed(0), timestamp: Math.floor(time / 1000) };
  }
  const last = logs.k0;
  return toState({ temperature: last.temp, humidity: last.hum, soil_moisture: last.soil, updated_at: last.timestamp }, logs);
}

/**
 * Calls onData whenever fresh data arrives. Uses Firebase when configured,
 * otherwise (or on any error) falls back to demo data.
 */
export function subscribe(onData: (state: DashboardState) => void) {
  const useDemo = () => onData(demoState());
  if (!FIREBASE_READY) return useDemo();

  try {
    const db = getDatabase(initializeApp(FIREBASE_CONFIG));
    let current: RawCurrent | null = null;
    let logs: Record<string, RawLog> | null = null;
    let logsLoaded = false;

    const publish = () => {
      if (!logsLoaded) return;
      const state = toState(current, logs);
      if (state.logs.length) onData(state);
      else useDemo();
    };

    const onErr = (err: unknown) => {
      console.error(err);
      useDemo();
    };

    onValue(ref(db, 'current_status'), (snap) => { current = snap.val(); publish(); }, onErr);
    onValue(
      query(ref(db, 'history_logs'), orderByChild('timestamp'), limitToLast(LOGS_TO_FETCH)),
      (snap) => { logs = snap.val(); logsLoaded = true; publish(); },
      onErr,
    );
  } catch (err) {
    console.error(err);
    useDemo();
  }
}
