export type Lang = 'th' | 'en';

/** One logged sensor snapshot (history_logs entry). */
export interface Reading {
  t: number; // ms since epoch
  temp: number; // °C
  hum: number; // % RH
  soil: number; // %
}

/** Latest values (current_status). Same shape as a reading. */
export type Current = Reading;

export interface Stats {
  min: number;
  avg: number;
  max: number;
}

/** LED / advice code, matches the UART "L" and "C" values in the README. */
export type StatusCode = 0 | 1 | 2 | 3 | 4;

export interface Analysis {
  code: StatusCode;
  dryRatePerDay: number; // %/day, average over the week
  heatHours: number; // hours above the heat line
  soil: Stats;
  temp: Stats;
  hum: Stats;
}

export interface DashboardState {
  current: Current;
  logs: Reading[];
}
