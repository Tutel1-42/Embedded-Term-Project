"""Generate 7 days of hourly mock data for the Smart Plant Care Firebase RTDB.

Usage:
  python generate_mock_data.py                             -> writes mock_data.json
  python generate_mock_data.py --preset demo-heat-stress   -> writes demo_heat_stress.json

Import: Firebase console > Realtime Database > Data > (three dots) > Import JSON

Presets:
  * default:
      - Day 1      : soil > 80%      -> overwatered case
      - Days 3-4   : heat wave, > 12 h above 33 C -> 7-day heat stress
      - Last 48 h  : soil drops fast, ends ~40%   -> fast-drying case (35-42%)
  * demo-heat-stress (anchored to 2026-12-08 09:00 +07:00 for presentation day):
      - Days 2, 4, 5 afternoons: hot (> 33 C) -> ~20 h heat stress (> 12 h)
      - Healthy soil cycles (48-74%), ends at temp 33.0 C, hum 55.0%, soil 58.0%
      - Current values alone would be Green (0), proving 7-day heat stress triggers Yellow (2)

Timestamps are UNIX SECONDS (not milliseconds). Keys use Asia/Bangkok local time.
"""
import argparse
import json
import math
import random
from datetime import datetime, timedelta, timezone
from pathlib import Path

BKK = timezone(timedelta(hours=7))
HOURS = 168
SCRIPT_DIR = Path(__file__).resolve().parent


def drying_rate_per_day(vals: list[dict]) -> float:
    """Mirror plantAnalyzer.ts dryingRatePerDay exactly."""
    total_drop = 0.0
    total_hours = 0.0
    for i in range(1, len(vals)):
        a, b = vals[i - 1], vals[i]
        hours = (b["timestamp"] - a["timestamp"]) / 3600.0
        if hours <= 0 or hours > 3:
            continue
        if b["soil"] - a["soil"] > 10:
            continue
        total_drop += a["soil"] - b["soil"]
        total_hours += hours
    if total_hours == 0:
        return 0.0
    return round((total_drop / total_hours) * 24.0, 1)


def generate_default(end_time: datetime) -> dict:
    random.seed(42)
    start = end_time - timedelta(hours=HOURS - 1)

    logs = {}
    soil = 85.0
    for i in range(HOURS):
        t = start + timedelta(hours=i)
        day = i // 24  # 0..6
        hour = t.hour

        # Temperature: daily sine wave, peak ~14:00
        base = 28.5 + 4.5 * math.sin((hour - 8) / 24 * 2 * math.pi)
        if day in (3, 4) and 11 <= hour <= 17:      # heat wave afternoons
            base += 4.0
        temp = round(base + random.uniform(-0.6, 0.6), 1)

        # Humidity: inverse of temperature
        hum = round(max(30, min(90, 110 - 1.6 * temp + random.uniform(-3, 3))), 1)

        # Soil moisture: drying with occasional watering
        hours_left = HOURS - i
        if hours_left <= 48:
            rate = 0.85                   # fast drying at the end
        elif temp > 33:
            rate = 0.6
        else:
            rate = 0.25
        if day == 0:
            rate = 0.05                   # stays soggy on day 1 (overwatered)
        soil -= rate
        if i in (40, 100):                # watering events
            soil = 72.0
        if hours_left == 48:
            soil = 80.0                   # watering, then fast drying for 48 h
        soil = round(max(0, min(100, soil + random.uniform(-0.3, 0.3))), 1)

        key = t.strftime("%Y-%m-%d_%H-%M")
        logs[key] = {"temp": temp, "hum": hum, "soil": soil,
                     "timestamp": int(t.timestamp())}

    vals = list(logs.values())
    temps = [v["temp"] for v in vals]
    soils = [v["soil"] for v in vals]
    last = vals[-1]

    return {
        "current_status": {
            "temperature": last["temp"],
            "humidity": last["hum"],
            "soil_moisture": last["soil"],
            "led_status": 0,                 # 0-4, written by ESP32 (see D2)
            "recommend_water": False,
            "recommend_shade": False,
            "action_message": "mock data - waiting for plantAnalyzer",
            "updated_at": last["timestamp"],
        },
        "weekly_summary": {
            "temp_min": min(temps),
            "temp_max": max(temps),
            "temp_avg": round(sum(temps) / len(temps), 1),
            "soil_min": min(soils),
            "soil_max": max(soils),
            "soil_avg": round(sum(soils) / len(soils), 1),
            "soil_drying_rate_per_day": None,  # plantAnalyzer computes this
            "heat_stress_hours_7d": sum(1 for x in temps if x > 33),
        },
        "history_logs": logs,
    }


def generate_demo_heat_stress(end_time: datetime) -> dict:
    random.seed(108)
    start = end_time - timedelta(hours=HOURS - 1)

    logs = {}
    soil = 72.0
    for i in range(HOURS):
        t = start + timedelta(hours=i)
        day = i // 24  # 0..6
        hour = t.hour

        if i == HOURS - 1:
            # Final reading at presentation time: warm (33 C), normal RH (55%), healthy soil (58%).
            # Alone this would be Green (0), so Yellow (2) is triggered purely by 7-day heat stress.
            temp = 33.0
            hum = 55.0
            soil = 58.0
        else:
            # Daily sine wave, peak ~14:00, with hot afternoons on days 2, 4, 5
            base = 28.0 + 4.0 * math.sin((hour - 8) / 24 * 2 * math.pi)
            if day in (2, 4, 5) and 11 <= hour <= 17:
                base += 4.2
            temp = round(base + random.uniform(-0.5, 0.5), 1)
            hum = round(max(42, min(85, 108 - 1.5 * temp + random.uniform(-2.5, 2.5))), 1)

            # Steady healthy watering cycles (~48%..74%), no overwatered streak, no fast-drying
            rate = 0.45 if temp > 33 else 0.30
            soil -= rate
            if i in (48, 108, 144):
                soil = 74.0
            soil = round(max(46, min(76, soil + random.uniform(-0.2, 0.2))), 1)

        key = t.strftime("%Y-%m-%d_%H-%M")
        logs[key] = {"temp": temp, "hum": hum, "soil": soil,
                     "timestamp": int(t.timestamp())}

    vals = list(logs.values())
    temps = [v["temp"] for v in vals]
    soils = [v["soil"] for v in vals]
    last = vals[-1]
    heat_hours = sum(1 for x in temps if x > 33)
    rate_7d = drying_rate_per_day(vals)

    return {
        "current_status": {
            "temperature": last["temp"],
            "humidity": last["hum"],
            "soil_moisture": last["soil"],
            "led_status": 2,
            "recommend_water": False,
            "recommend_shade": True,
            "action_message": "ควรย้ายต้นไม้เข้าที่ร่ม (อุณหภูมิสูง/ความร้อนสะสม)",
            "updated_at": last["timestamp"],
        },
        "weekly_summary": {
            "temp_min": min(temps),
            "temp_max": max(temps),
            "temp_avg": round(sum(temps) / len(temps), 1),
            "soil_min": min(soils),
            "soil_max": max(soils),
            "soil_avg": round(sum(soils) / len(soils), 1),
            "soil_drying_rate_per_day": rate_7d,
            "heat_stress_hours_7d": heat_hours,
        },
        "history_logs": logs,
    }


def main() -> None:
    parser = argparse.ArgumentParser(description="Generate 7-day mock/demo data for Smart Plant Care.")
    parser.add_argument(
        "--preset",
        choices=["default", "demo-heat-stress"],
        default="default",
        help="Dataset preset to generate (default: default)",
    )
    parser.add_argument(
        "--end",
        help="End timestamp in Asia/Bangkok time, format YYYY-MM-DDTHH:MM",
    )
    parser.add_argument(
        "--out",
        help="Output filename (defaults to mock_data.json or demo_heat_stress.json in firebase/mock/)",
    )
    args = parser.parse_args()

    if args.end:
        end_time = datetime.strptime(args.end, "%Y-%m-%dT%H:%M").replace(tzinfo=BKK)
    elif args.preset == "demo-heat-stress":
        end_time = datetime(2026, 12, 8, 9, 0, tzinfo=BKK)
    else:
        end_time = datetime.now(BKK).replace(minute=0, second=0, microsecond=0)

    if args.preset == "demo-heat-stress":
        data = generate_demo_heat_stress(end_time)
        default_name = "demo_heat_stress.json"
    else:
        data = generate_default(end_time)
        default_name = "mock_data.json"

    out_path = Path(args.out) if args.out else SCRIPT_DIR / default_name
    with open(out_path, "w", encoding="utf-8") as f:
        json.dump(data, f, ensure_ascii=False, indent=2)

    cur = data["current_status"]
    ws = data["weekly_summary"]
    print(
        f"[{args.preset}] {len(data['history_logs'])} logs -> {out_path} | "
        f"heat>33C hours: {ws['heat_stress_hours_7d']} | "
        f"drying: {ws['soil_drying_rate_per_day']}%/day | "
        f"current: {cur['temp' if 'temp' in cur else 'temperature']}C, "
        f"{cur['humidity']}%RH, soil {cur['soil_moisture']}% | led_status: {cur['led_status']}"
    )


if __name__ == "__main__":
    main()
