# esp32 — P2: ESP32-S3 WiFi Bridge

ESP32-S3 เป็น "สะพาน" ระหว่างบอร์ด STM32 (P1) กับ Firebase (P3/P4) และตามมติ **D1** ใน
[`docs/integration-decisions.md`](../docs/integration-decisions.md) ยังเป็น **ตัวตัดสินสถานะไฟ LED จากแนวโน้ม 7 วัน** ด้วย

> 📖 อยากเข้าใจลึกว่าแต่ละส่วนทำงานอย่างไรและทำไมออกแบบแบบนี้ อ่าน **[LEARN.md](LEARN.md)**

```mermaid
flowchart LR
    STM["STM32 (P1)"] -- "UART 115200\nT31H65S48L0E\\n" --> ESP
    ESP["ESP32-S3 (P2)\n1 parse\n2 analyze 7 วัน\n3 ส่ง C กลับ\n4 sync cloud"] -- "C2\\n" --> STM
    ESP -- "HTTPS REST\nPATCH / PUT / GET" --> FB[("Firebase RTDB")]
    FB --> WEB["Web (P4)"]
```

## สิ่งที่บอร์ดนี้ทำ (ทุกรอบ `loop()`)
| # | งาน | รายละเอียด |
|---|---|---|
| 1 | **รับ UART** | อ่านทีละ byte จาก `Serial1` ประกอบเป็นบรรทัด แล้ว parse `T<temp>H<hum>S<soil>L<led>E` (ไม่สนใจ `\r` ใช้ได้ทั้ง `\r\n` และ `\n` → ปิดประเด็น B1) |
| 2 | **วิเคราะห์** | ใช้ `plant_analyzer.cpp` (port จาก `plantAnalyzer.ts` ของ P3) รวมค่าปัจจุบันกับ log 7 วัน ได้สถานะ 0–4 |
| 3 | **ส่งคำสั่งกลับ** | ส่ง `C<n>\n` ไป STM32 **เมื่อสถานะเปลี่ยน** และส่งซ้ำ **ทุก 5 นาที** (ข้อเสนอ C1) |
| 4 | **Cloud** | `PATCH /current_status` ทุก 10 วิ, `PUT /history_logs/<YYYY-MM-DD_HH-00>` ชั่วโมงละ 1 ครั้ง (ค่าเฉลี่ยของชั่วโมงนั้น), `PATCH /weekly_summary`, ลบ log เก่ากว่า 7 วัน |

### ข้อมูลที่ ESP32 เขียน (ตาม D3)
| Path | Fields |
|---|---|
| `/current_status` | `temperature`, `humidity`, `soil_moisture`, `led_status` (0–4), `recommend_water`, `recommend_shade`, `updated_at` (UNIX **วินาที**) |
| `/weekly_summary` | `heat_stress_hours_7d`, `soil_drying_rate_per_day` |
| `/history_logs/<key>` | `{ temp, hum, soil, timestamp }` key เป็นเวลาไทย เช่น `2026-12-02_14-00` |

> ใช้ **PATCH** (อัปเดตเฉพาะ field ที่ส่ง) ไม่ใช่ PUT (เขียนทับทั้ง node) เพื่อไม่ลบ field ของคนอื่น เช่น `action_message` ของ P4

## โครงสร้างไฟล์
```
esp32/
├── esp32_bridge/              ← เปิดโฟลเดอร์นี้ใน Arduino IDE (ชื่อโฟลเดอร์ = ชื่อ .ino)
│   ├── esp32_bridge.ino       ← main: setup/loop, WiFi, NTP, งาน cloud, คำสั่งใน Serial Monitor
│   ├── config.h               ← ขา UART, ช่วงเวลา, FB_ROOT, DELETE_OLD_LOGS
│   ├── secrets.example.h      ← template → copy เป็น secrets.h (ไม่ขึ้น git)
│   ├── packet_parser.h/.cpp   ← แกะ/สร้าง packet UART (C++ ล้วน ทดสอบบนคอมได้)
│   ├── plant_analyzer.h/.cpp  ← port ของ plantAnalyzer.ts (C++ ล้วน)
│   └── firebase_rest.h/.cpp   ← login Firebase + GET/PUT/PATCH ผ่าน HTTPS
└── test/
    ├── host_tests.cpp         ← unit test parser + parity test (รันบนคอม)
    └── gen_parity_cases.ts    ← ใช้ plantAnalyzer.ts ของ P3 สร้าง "เฉลย"
```
**ทำไมแยก `packet_parser` กับ `plant_analyzer` ออกมาและไม่ include `Arduino.h`:** โค้ดชุดเดียวกันจะ compile ได้ทั้งบน ESP32 และบนคอม จึงทดสอบ logic ได้โดยไม่ต้องใช้บอร์ด

---

## 🛠️ Setup (P2 ทำเองทีละขั้น)

### ขั้นที่ A: ติดตั้ง Arduino IDE + ESP32
1. ดาวน์โหลด **Arduino IDE 2.x** จาก https://www.arduino.cc/en/software แล้วติดตั้ง
2. **Boards Manager** (ไอคอนบอร์ดด้านซ้าย) → ค้น `esp32` → ติดตั้ง **"esp32 by Espressif Systems"** เวอร์ชัน **3.x**
3. **Library Manager** → ค้น `ArduinoJson` → ติดตั้ง **"ArduinoJson by Benoit Blanchon"** เวอร์ชัน **7.x**
4. `Tools` → Board → **ESP32S3 Dev Module** แล้วตั้งค่า:
   - **USB CDC On Boot: Enabled** (ให้ `Serial` ออกทาง USB)
   - Port: COM ของบอร์ด
   - ถ้าบอร์ดมี USB-C สองช่อง (`USB` กับ `COM/UART`): ใช้ช่อง **USB** คู่กับ CDC On Boot = Enabled หรือใช้ช่อง **COM** แล้วตั้ง CDC On Boot = **Disabled**
5. ลอง upload ตัวอย่าง `File → Examples → 01.Basics → Blink` ก่อน เพื่อเช็กว่า driver และ port ใช้ได้ (ถ้า upload ไม่ขึ้น: กดปุ่ม **BOOT** ค้าง แล้วกด **RST** หนึ่งครั้ง)

### ขั้นที่ B: ขอข้อมูล Firebase จาก P3
ขอจาก P3 (เจ้าของโปรเจกต์ Firebase) 3 อย่าง:
| ต้องการ | P3 หาได้ที่ |
|---|---|
| **Web API Key** | Firebase console → ⚙️ Project settings → General → *Web API Key* |
| **Database URL** | Realtime Database → URL ด้านบน เช่น `https://xxx-default-rtdb.asia-southeast1.firebasedatabase.app` |
| **บัญชีสำหรับอุปกรณ์** (email + password) | Authentication → Sign-in method → เปิด **Email/Password** → แท็บ Users → **Add user** เช่น `esp32@plant.local` |

> **ทำไมต้องมีบัญชี:** rules ใน [`firebase/database.rules.json`](../firebase/database.rules.json) กำหนด `".write": "auth != null"` ใครก็อ่านได้ แต่จะเขียนได้ต้อง login ก่อน ESP32 จะ login ด้วย email/password ได้ **idToken** (อายุ 1 ชม.) แล้วแนบไปกับทุก request เป็น `?auth=<idToken>` และโค้ดจะ login ใหม่ให้เองก่อน token หมดอายุ

### ขั้นที่ C: เตรียม WiFi
- ใช้ **hotspot มือถือ** (gap A3: ChulaWiFi ต้อง login ผ่านหน้าเว็บ ซึ่ง ESP32 ทำไม่ได้)
- ESP32 ใช้ได้เฉพาะ **2.4 GHz** บน iPhone ให้เปิด *Maximize Compatibility*

### ขั้นที่ D: สร้าง `secrets.h`
คัดลอก `esp32_bridge/secrets.example.h` เป็น `esp32_bridge/secrets.h` แล้วใส่ค่าจากขั้น B และ C ไฟล์นี้อยู่ใน `.gitignore` จึง**ไม่ขึ้น GitHub** อย่าใส่รหัสลงไฟล์อื่น

### ขั้นที่ E (แนะนำ): ลองยิง REST ด้วยมือก่อน
ทดสอบก่อนว่าบัญชีกับ URL ถูกต้อง (PowerShell):
```powershell
$key = "<API_KEY>"; $db = "<DATABASE_URL>"
$login = Invoke-RestMethod -Method Post -Uri "https://identitytoolkit.googleapis.com/v1/accounts:signInWithPassword?key=$key" -ContentType "application/json" -Body '{"email":"<EMAIL>","password":"<PASSWORD>","returnSecureToken":true}'
Invoke-RestMethod -Method Patch -Uri "$db/dev_p2/current_status.json?auth=$($login.idToken)" -ContentType "application/json" -Body '{"temperature":31}'
```
ถ้าเห็น `temperature : 31` แสดงว่า**ทุกอย่างพร้อม** ESP32 จะส่ง request แบบเดียวกันนี้ทุกประการ (ลบ node `dev_p2` ทิ้งได้ใน Firebase console)

---

## ▶️ ทดสอบ (ไม่ต้องมี STM32)
1. แนะนำให้ตั้ง `FB_ROOT` ใน `config.h` เป็น `"dev_p2/"` ก่อน เพื่อไม่เขียนทับข้อมูลของทีม แล้ว upload
2. เปิด **Serial Monitor** ที่ 115200, line ending = **Newline** จะเห็นประมาณนี้:
   ```
   [wifi] connected, IP 172.20.10.3
   [time] NTP synced: 2026-12-02_14-05 Bangkok
   [auth] signed in as esp32@plant.local (token valid 3600 s)
   [fb] history: 0 logs in the last 7 days, 0 older
   ```
3. พิมพ์ packet ทดสอบ:
   | พิมพ์ | ผลที่ควรได้ |
   |---|---|
   | `T31H65S48L0E` | `C0` 🟢 |
   | `T30H60S20L1E` | `C1` 🔵 ดินแห้ง |
   | `T35H50S60L2E` | `C2` 🟡 ร้อน |
   | `T35H40S25L3E` | `C3` 🔴 แห้งและร้อน |
   | `T33H38S60L0E` | `C2` 🟡 (> 32 °C และอากาศแห้ง < 40 %) |
   | `hello` | `? unknown or invalid` (ต้องไม่ crash) |
4. เปิด Firebase console แล้วดูว่า `current_status` เปลี่ยนตาม
5. คำสั่งอื่นใน Serial Monitor: `sim on` (สร้างค่าสุ่มทุก 5 วิ), `status`, `log` (เขียน history ทันที), `refresh`, `help`
6. ทดสอบ hysteresis (กันไฟกระพริบ):
   - ความร้อน: `T35H50S60L0E` (เหลือง) → `T33H50S60L0E` และ `T32H50S60L0E` ควรยัง**เหลือง** → `T31H50S60L0E` จึงกลับเป็นเขียว
   - ดินแห้ง: `T30H60S30L0E` (น้ำเงิน) → `T30H60S36L0E` ควรยัง**น้ำเงิน** → `T30H60S38L0E` จึงกลับเป็นเขียว

### Unit test บนคอม (ไม่ต้องมีบอร์ด)
ต้องมี Node 22+ และ g++ (รันจาก root ของ repo):
```powershell
node --experimental-strip-types esp32/test/gen_parity_cases.ts > esp32/test/parity_cases.txt
```
```powershell
g++ -std=c++17 -Wall -Iesp32/esp32_bridge esp32/test/host_tests.cpp esp32/esp32_bridge/packet_parser.cpp esp32/esp32_bridge/plant_analyzer.cpp -o esp32/test/host_tests.exe
```
```powershell
./esp32/test/host_tests.exe
```
ผลที่ควรได้: `parity: 483 cases, 0 mismatched` และ `PASSED`
**Parity test** คือการพิสูจน์ว่า C++ ให้คำตอบ**เหมือน** `plantAnalyzer.ts` ของ P3 ทุกค่า ตามที่ D1 กำหนด ถ้า P3 แก้ threshold ให้แก้ `plant_analyzer.h` ตาม แล้วรันทั้ง 3 คำสั่งนี้ใหม่

---

## 🗣️ เรื่องที่ P2 ต้องคุย/ยืนยันกับทีม
| ID | คุยกับ | สิ่งที่โค้ดนี้ทำไว้ | ต้องการให้อีกฝ่ายทำ |
|---|---|---|---|
| B1 | P1 | รับได้ทั้ง `\n` และ `\r\n` | ส่ง `\n` ตามมาตรฐาน |
| B2 | P1 | 115200 baud | ตั้ง UART ฝั่ง STM32 เป็น 115200 |
| B3 | P3 | log **ชั่วโมงละ 1** (ค่าเฉลี่ยของชั่วโมง) | ยืนยันว่า heat-stress = จำนวน log > 33 °C |
| C1 | P1 | ส่ง `C<n>` ตอนสถานะเปลี่ยน + ซ้ำทุก 5 นาที (`COMMAND_RESEND_MS` ต้องน้อยกว่า 10 นาที) | 🟢 P1 ทำแล้ว: `REMOTE_TIMEOUT_MS` 10 นาที แล้วกลับไปใช้ `L` ของตัวเอง |
| D-1 | P1 | — | 🟢 P1 ใช้ **USART1 (PA9 TX / PA10 RX)** ต่อกับ ESP32 และใช้ USART2 (ST-LINK USB) สำหรับ debug |
| DHT | P1 | ถ้า packet มี `T0` และ `H0` (STM32 อ่าน DHT11 ไม่ได้) จะใช้ T/H ที่ดีค่าล่าสุดแทน ค่าดินยังใช้ตามจริง | — |
| D-2 | — | ESP32 ใช้ `Serial1` บน GPIO17 (TX) / GPIO18 (RX) | — |
| E3 | P3, P4 | `DELETE_OLD_LOGS = true`: ลบ log ที่เก่ากว่า 7 วันทุกครั้งที่โหลด history (rolling 7-day window) | ลบ mock `history_logs` ใน Firebase console ในวัน integration เพื่อไม่ให้ปนกับข้อมูลจริง |
| — | P4 | เขียน `current_status` ทุก 10 วิ | รู้ไว้ว่าเมื่อ ESP32 เปิดที่ `FB_ROOT=""` ค่า mock ใน `current_status` จะถูกทับ |

## 🔌 Integration Day checklist
- [ ] ตั้ง `FB_ROOT` กลับเป็น `""` (`DELETE_OLD_LOGS = true` เปิดไว้แล้ว) และลบ mock `/history_logs` ใน Firebase console
- [ ] ต่อสาย: **ESP GPIO17 (TX) → STM32 RX**, **ESP GPIO18 (RX) ← STM32 TX**, **GND ↔ GND** (TX ต้องไขว้ไป RX เสมอ ทั้งสองบอร์ดใช้ไฟ 3.3 V จึงต่อตรงได้)
- [ ] เห็น `[stm32] T=.. H=.. S=..` ใน Serial Monitor (ถ้าเห็น `ignored bad line` ให้เช็ก baud และรูปแบบ packet)
- [ ] สีไฟ LED บน STM32 เปลี่ยนตาม `C<n>` ที่ ESP32 ส่ง
- [ ] เว็บของ P4 แสดงค่าจริง และ `updated_at` ขยับทุก ~10 วิ
- [ ] ทิ้งให้ทำงานต่อเนื่อง ≥ 7 วันก่อน demo (gap A1)

## 📝 หัวข้อสำหรับเขียนรายงานส่วน P2 (Gateway Architecture)
- **บทบาท:** gateway + edge analytics (ทำไมต้องคำนวณบน ESP32: เว็บทำงานเฉพาะตอนมีคนเปิด และ Cloud Functions ต้องใช้แผน Blaze ที่เสียเงิน)
- **UART protocol:** รูปแบบ packet, การตรวจความถูกต้อง (ลำดับ field, ช่วงค่า, ความยาว), การทิ้งบรรทัดที่เสีย
- **Firebase REST + Auth:** idToken, PATCH เทียบกับ PUT, ส่ง current ทุก 10 วิเพื่อประหยัด quota, เก็บ log เป็นค่าเฉลี่ยรายชั่วโมงเพื่อลด noise ของ DHT11
- **ความทนทาน:** WiFi หลุดแล้ว reconnect เอง, ตอนยังไม่มีเวลา NTP จะวิเคราะห์จากค่าปัจจุบันอย่างเดียว, ส่ง `C` ซ้ำทุก 5 นาที, hysteresis กันไฟกระพริบเปลี่ยนสี
- **การทดสอบ:** parity test 483 กรณี (รวม test vectors ของ P3 ใน `docs/p2-test-vectors.md`) เทียบกับ reference ของ P3 และ unit test ของ parser
