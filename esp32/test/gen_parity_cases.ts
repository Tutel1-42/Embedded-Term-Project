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
    soil_moisture: pick([20, 34.9, 35, 38, 42, 42.1, 60, 80, 81, 90, r1(soil)]),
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
  emit(`soggy_${c}`, { temperature: 28, humidity: 70, soil_moisture: pick([79, 80, 80.1, 85, 33]) }, logs, NOW);
}

// 4) Edge cases
emit("empty_history", { temperature: 30, humidity: 60, soil_moisture: 50 }, [], NOW);
emit("future_log_ignored", { temperature: 30, humidity: 60, soil_moisture: 50 },
     [{ temp: 40, hum: 50, soil: 50, timestamp: NOW + 10 }], NOW);

console.log(out.join("\n"));
