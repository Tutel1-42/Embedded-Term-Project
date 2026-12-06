/** Firebase settings come from .env (local) or Vercel environment variables. */
export const FIREBASE_CONFIG = {
  apiKey: import.meta.env.VITE_FIREBASE_API_KEY as string | undefined,
  authDomain: import.meta.env.VITE_FIREBASE_AUTH_DOMAIN as string | undefined,
  databaseURL: import.meta.env.VITE_FIREBASE_DATABASE_URL as string | undefined,
  projectId: import.meta.env.VITE_FIREBASE_PROJECT_ID as string | undefined,
  appId: import.meta.env.VITE_FIREBASE_APP_ID as string | undefined,
};

/** When false, the page shows generated demo data. */
export const FIREBASE_READY = Boolean(FIREBASE_CONFIG.apiKey && FIREBASE_CONFIG.databaseURL);

/** Decision thresholds from README section 5. Change them here only. */
export const THRESHOLDS = {
  soilLow: 35, // below this: water now
  soilHigh: 75, // top of the optimal soil band
  soilWatchMax: 42, // 35-42%: water early if drying fast
  fastDryFactor: 1.5, // recent drying rate vs weekly average
  recentHours: 36, // window for the "recent" drying rate
  soilOverwatered: 80, // above this for too long: overwatered
  overwateredHours: 48,
  tempOkLow: 18,
  tempOkHigh: 32,
  tempHot: 34, // above this: move out of the sun
  tempWarm: 32, // warm + low humidity, or warm + heat history
  heatLine: 33, // hours above this accumulate as heat stress
  heatHoursMax: 12,
  humLow: 40,
  humHigh: 80,
} as const;

export const HISTORY_DAYS = 7;
export const MS_PER_HOUR = 36e5;
export const MS_PER_DAY = 864e5;
