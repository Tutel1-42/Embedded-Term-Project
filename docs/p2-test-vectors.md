# P2 Test Vectors — ESP32 C++ Parity with `plantAnalyzer.ts`

Per Decision **D1** (`docs/integration-decisions.md`), the ESP32 (P2) computes the 7-day trend and final `led_status` (0–4). Your C++ implementation must match `analyzer/plantAnalyzer.ts` on all vectors below.

All thresholds are in `THRESHOLDS` at the top of `analyzer/plantAnalyzer.ts` (= table **D5** in `docs/integration-decisions.md`).

---

## Vector 0: `firebase/mock/mock_data.json` (Required Parity Check)

Run your C++ analyzer on `firebase/mock/mock_data.json` with `nowSec = max(history_logs.*.timestamp)` (`1796216400`) and `prevLed` unset (`0` / none):

| Field | Expected Value |
| :--- | :--- |
| `logCount` (within 7 days) | `168` |
| `soil_drying_rate_per_day` | `11.3` |
| `recent_drying_rate_per_day` | `20.5` |
| `heat_stress_hours_7d` | `19` |
| `overwatered_streak_hours` | `0` |
| `recommend_water` | `true` |
| `recommend_shade` | `false` |
| `overwatered` | `false` |
| `led_status` | `1` (Blue — Needs water) |
| Reason | `fast drying: 20.5%/day vs 7-day 11.3%/day at soil 40%` |

---

## Vectors 1–13: Core Rules & Hysteresis Cases

These match `analyzer/plantAnalyzer.test.ts`.
- **Normal week**: 168 hourly logs, `temp = 28`, `hum = 60`, `soil` drying at `0.25 %/h` (`6.0 %/day`).
- **Fast-drying week**: 168 hourly logs, `0.2 %/h` for days 1–5, `0.6 %/h` (`14.4 %/day`) for the last 48 h.
- **Hot week**: 168 hourly logs, `35 °C` for 3 h/day (`heat_stress_hours_7d = 21`), `28 °C` otherwise.
- **Overwatered week**: 168 hourly logs, `soil = 85 %` for the last 60 h (`overwatered_streak_hours = 60`), `60 %` before that.

| # | Scenario | Current (`temp`, `hum`, `soil`) | History Preset | `prevLed` | Expected `led_status` | Flags (`water`, `shade`, `overwatered`) |
| :---: | :--- | :--- | :--- | :---: | :---: | :--- |
| 1 | Normal | `28 °C`, `60 %`, `55 %` | Normal week | — | **`0` (Green)** | `false, false, false` |
| 2 | Dry soil (`< 35%`) | `28 °C`, `60 %`, `30 %` | Normal week | — | **`1` (Blue)** | `true, false, false` |
| 3 | Fast drying (`35–42%`) | `29 °C`, `60 %`, `40 %` | Fast-drying week | — | **`1` (Blue)** | `true, false, false` |
| 4 | `40%` soil, normal speed | `28 °C`, `60 %`, `40 %` | Normal week | — | **`0` (Green)** | `false, false, false` |
| 5 | Hot (`> 34 °C`) | `35 °C`, `60 %`, `55 %` | Normal week | — | **`2` (Yellow)** | `false, true, false` |
| 6 | Warm + dry air (`> 32 °C`, `< 40% RH`) | `33 °C`, `35 %`, `55 %` | Normal week | — | **`2` (Yellow)** | `false, true, false` |
| 7 | Warm + 7d heat stress (`> 12 h`) | `33 °C`, `60 %`, `55 %` | Hot week (`21 h`) | — | **`2` (Yellow)** | `false, true, false` |
| 8 | Dry + Hot (Critical) | `36 °C`, `50 %`, `25 %` | Normal week | — | **`3` (Red)** | `true, true, false` |
| 9 | Overwatered (`> 80%`; 48 h rule off, `OVERWATERED_HOURS = 0`) | `27 °C`, `70 %`, `85 %` | Overwatered week (`60 h`) | — | **`4` (Purple)** | `false, false, true` |
| 10 | Shade hysteresis (hold / exit) | `32 °C` / `31 °C`, `60 %`, `55 %` | Normal week | `2` (or `3`) | **`2` / `0`** | `shade: true` at `32 °C`, `false` at `31 °C` |
| 11 | Soil dry hysteresis (hold / exit) | `28 °C`, `60 %`, `36 %` / `38 %` | Normal week | `1` (or `3`) | **`1` / `0`** | `water: true` at `36 %`, `false` at `38 %` |
| 12 | Fast-dry hysteresis (hold / exit) | `29 °C`, `60 %`, `43 %` / `45 %` | Fast-drying week | `1` (or `3`) | **`1` / `0`** | `water: true` at `43 %`, `false` at `45 %` |
| 13 | Overwatered hysteresis (hold / exit) | `27 °C`, `70 %`, `78 %` / `77 %` | Overwatered week (`60 h`) | `4` | **`4` / `0`** | `overwatered: true` at `78 %`, `false` at `77 %` |

---

## C++ Porting Checklist for P2

1. **Timestamps are UNIX seconds** (D4). Filter `/history_logs` to `timestamp >= nowSec - 7 * 86400 && timestamp <= nowSec` and sort ascending by `timestamp`.
2. **Drying rate**: skip consecutive pairs where `hours <= 0 || hours > 3` (offline gap) or `b.soil - a.soil > 10` (watering jump). Round to 1 decimal place (`round(x * 10.0) / 10.0`).
3. **Keep `prevLed` in RAM** across 5-second cycles so hysteresis prevents LED flicker when sensors jitter on a threshold.
4. **UART command to STM32**: send `C<led_status>\n` whenever `led_status` changes, plus a periodic heartbeat every 5 minutes (per Gap C1) so the STM32's 10-minute override window stays active.
