// gen_parity_cases.ts — makes test cases for the C++ port, using P3's
// plantAnalyzer.ts as the "correct answer".
//
// Run from the repo root:
//   node --experimental-strip-types esp32/test/gen_parity_cases.ts > esp32/test/parity_cases.txt
//
// Output format (plain text, easy to read in C++):
//   CASE <name>
//   CUR <temperature> <humidity> <soil_moisture> <nowSec> <prevLed or -1>
//   LOGS <n>
//   <temp> <hum> <soil> <timestamp>      (n lines, unsorted, may include old logs)
//   EXP <rate7d> <rateRecent> <heatHours> <wetStreak> <water> <shade> <overwatered> <led> <logCount>
import { readFileSync } from "node:fs";
import { analyzePlant, type HistoryLog, type LedCode } from "../../analyzer/plantAnalyzer.ts";

// Small deterministic random generator, so the file is the same on every run.
let seed = 42;
function rand(): number {
  seed = (seed * 1103515245 + 12345) % 2147483648;
  return seed / 2147483648;
}
const pick = <T,>(arr: T[]): T => arr[Math.floor(rand() * arr.length)];
const r1 = (x: number) => Math.round(x * 10) / 10;

const out: string[] = [];
function emit(name: string, cur: { temperature: number; humidity: number; soil_moisture: number },
              logs: HistoryLog[], now: number, prevLed?: LedCode) {
  const r = analyzePlant({ ...cur, updated_at: now }, logs, now, prevLed);
  out.push(`CASE ${name}`);
  out.push(`CUR ${cur.temperature} ${cur.humidity} ${cur.soil_moisture} ${now} ${prevLed ?? -1}`);
  out.push(`LOGS ${logs.length}`);
  for (const l of logs) out.push(`${l.temp} ${l.hum} ${l.soil} ${l.timestamp}`);
  out.push(`EXP ${r.soil_drying_rate_per_day} ${r.recent_drying_rate_per_day} ${r.heat_stress_hours_7d} ` +
           `${r.overwatered_streak_hours} ${+r.recommend_water} ${+r.recommend_shade} ${+r.overwatered} ` +
           `${r.led_status} ${r.logCount}`);
}

// 1) The team's mock data, exactly as P3 tests it.
const mock = JSON.parse(readFileSync(new URL("../../firebase/mock/mock_data.json", import.meta.url), "utf8"));
const mockLogs = Object.values(mock.history_logs) as HistoryLog[];
const mockNow = Math.max(...mockLogs.map((l) => l.timestamp));
emit("mock_data", mock.current_status, mockLogs, mockNow);
emit("mock_data_prev_shade", mock.current_status, mockLogs, mockNow, 2);

// 2) Random weeks that hit every rule: heat waves, waterings, offline gaps,
//    soggy soil, logs older than 7 days, shuffled order.
const NOW = 1795000000;
for (let c = 0; c < 400; c++) {
  const hours = 20 + Math.floor(rand() * 200);          // some go past 7 days
  const baseTemp = 24 + rand() * 12;
  const dryPerHour = rand() * 1.2;
  const fastAtEnd = rand() < 0.3;
  let soil = 30 + rand() * 65;
  const logs: HistoryLog[] = [];
  let t = NOW - hours * 3600;
  for (let h = 0; h < hours; h++) {
    if (rand() < 0.03) t += 3600 * (2 + Math.floor(rand() * 4));   // offline gap
    t += 3600;
    if (t > NOW) break;
    const recent = NOW - t < 48 * 3600;
    soil -= dryPerHour * (fastAtEnd && recent ? 2.5 : 1) * (0.5 + rand());
    if (rand() < 0.02) soil += 15 + rand() * 40;                    // watering
    soil = Math.max(0, Math.min(100, soil));
    const temp = baseTemp + 6 * Math.sin((t / 3600 / 24) * 2 * Math.PI) + rand() * 3;
    logs.push({ temp: r1(temp), hum: r1(30 + rand() * 60), soil: r1(soil), timestamp: t });
  }
  // shuffle so the C++ side must sort exactly like JS
  for (let i = logs.length - 1; i > 0; i--) {
    const j = Math.floor(rand() * (i + 1));
    [logs[i], logs[j]] = [logs[j], logs[i]];
  }
  const cur = {
    temperature: pick([25, 31, 32, 33, 33.5, 34, 35, baseTemp + rand() * 6]),
    humidity: pick([35, 39, 40, 55, 70]),
    soil_moisture: pick([20, 34.9, 35, 36, 37.9, 38, 42, 42.1, 43, 44.9, 45, 60, 77, 78, 80, 81, 90, r1(soil)]),
  };
  const prev = pick<LedCode | undefined>([undefined, undefined, 0, 1, 2, 3, 4]);
  emit(`random_${c}`, { ...cur, temperature: r1(cur.temperature) }, logs, NOW, prev);
}

// 3) Soggy soil around 80 % with occasional gaps -> exercises the purple rule
for (let c = 0; c < 60; c++) {
  const hours = 30 + Math.floor(rand() * 60);
  const logs: HistoryLog[] = [];
  let t = NOW - hours * 3600;
  for (let h = 0; h < hours && t < NOW; h++) {
    t += rand() < 0.008 ? 3600 * 4 : 3600;
    if (t > NOW) break;
    logs.push({ temp: r1(26 + rand() * 4), hum: 70, soil: rand() < 0.008 ? 79 : r1(80.1 + rand() * 6), timestamp: t });
  }
  const soil = pick([77, 77.1, 78, 79, 80, 80.1, 85, 33]);
  const prev = pick<LedCode | undefined>([undefined, 0, 4, 4]);  // 4 -> overwatered hysteresis
  emit(`soggy_${c}`, { temperature: 28, humidity: 70, soil_moisture: soil }, logs, NOW, prev);
}

// 4) P3's vectors 1-13 from docs/p2-test-vectors.md.
//    Besides the C++ comparison, we also check that TS gives the LED the doc promises,
//    so a wrong preset here can't silently weaken the test.
const week = (f: (h: number) => { temp: number; hum: number; soil: number }): HistoryLog[] =>
  Array.from({ length: 168 }, (_, i) => ({ ...f(i), timestamp: NOW - (167 - i) * 3600 }));
const normalWeek = week((h) => ({ temp: 28, hum: 60, soil: 80 - 0.25 * h }));
const fastWeek = week((h) => ({ temp: 28, hum: 60, soil: h < 120 ? 80 - 0.2 * h : 56 - 0.6 * (h - 120) }));
const hotWeek = week((h) => ({ temp: h % 24 < 3 ? 35 : 28, hum: 60, soil: 80 - 0.25 * h }));
const wetWeek = week((h) => ({ temp: 27, hum: 70, soil: h >= 108 ? 85 : 60 }));

const vectors: [string, number, number, number, HistoryLog[], LedCode | undefined, LedCode][] = [
  ["v1_normal", 28, 60, 55, normalWeek, undefined, 0],
  ["v2_dry", 28, 60, 30, normalWeek, undefined, 1],
  ["v3_fast_drying", 29, 60, 40, fastWeek, undefined, 1],
  ["v4_40pct_normal_speed", 28, 60, 40, normalWeek, undefined, 0],
  ["v5_hot", 35, 60, 55, normalWeek, undefined, 2],
  ["v6_warm_dry_air", 33, 35, 55, normalWeek, undefined, 2],
  ["v7_warm_heat_stress", 33, 60, 55, hotWeek, undefined, 2],
  ["v8_critical", 36, 50, 25, normalWeek, undefined, 3],
  ["v9_overwatered", 27, 70, 85, wetWeek, undefined, 4],
  ["v10_shade_hold", 32, 60, 55, normalWeek, 2, 2],
  ["v10_shade_hold_from_red", 32, 60, 55, normalWeek, 3, 2],
  ["v10_shade_exit", 31, 60, 55, normalWeek, 2, 0],
  ["v11_dry_hold", 28, 60, 36, normalWeek, 1, 1],
  ["v11_dry_hold_from_red", 28, 60, 36, normalWeek, 3, 1],
  ["v11_dry_exit", 28, 60, 38, normalWeek, 1, 0],
  ["v12_fastdry_hold", 29, 60, 43, fastWeek, 1, 1],
  ["v12_fastdry_exit", 29, 60, 45, fastWeek, 1, 0],
  ["v13_wet_hold", 27, 70, 78, wetWeek, 4, 4],
  ["v13_wet_exit", 27, 70, 77, wetWeek, 4, 0],
];
for (const [name, temperature, humidity, soil_moisture, logs, prev, expected] of vectors) {
  const got = analyzePlant({ temperature, humidity, soil_moisture, updated_at: NOW }, logs, NOW, prev).led_status;
  if (got !== expected) throw new Error(`${name}: plantAnalyzer.ts gave ${got}, docs/p2-test-vectors.md says ${expected}`);
  emit(name, { temperature, humidity, soil_moisture }, logs, NOW, prev);
}

// 5) Edge cases
emit("empty_history", { temperature: 30, humidity: 60, soil_moisture: 50 }, [], NOW);
emit("future_log_ignored", { temperature: 30, humidity: 60, soil_moisture: 50 },
     [{ temp: 40, hum: 50, soil: 50, timestamp: NOW + 10 }], NOW);

console.log(out.join("\n"));
