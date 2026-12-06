/**
 * 7-day analysis (README section 5).
 * Delegates to the shared reference implementation in analyzer/plantAnalyzer.ts.
 */
import { analyzePlant } from '../../analyzer/plantAnalyzer';
import type { Analysis, Current, Reading } from './types';

export function analyze(now: Current, logs: Reading[]): Analysis {
  const nowSec = Math.floor((now.t || Date.now()) / 1000);
  const res = analyzePlant(
    {
      temperature: now.temp,
      humidity: now.hum,
      soil_moisture: now.soil,
      updated_at: nowSec,
    },
    logs.map((l) => ({
      temp: l.temp,
      hum: l.hum,
      soil: l.soil,
      timestamp: Math.floor(l.t / 1000),
    })),
    nowSec,
  );

  return {
    code: res.led_status,
    dryRatePerDay: res.soil_drying_rate_per_day,
    heatHours: res.heat_stress_hours_7d,
    soil: res.soil,
    temp: res.temp,
    hum: res.humidity,
  };
}
