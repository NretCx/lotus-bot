# LotusBot + LotusLoader

> บอทสั่งซื้อหลายบัญชีสำหรับ Lotuss (Tkinter GUI ภาษาไทย + Playwright) และตัวเปิดโปรแกรมที่ป้องกันด้วยลิขสิทธิ์ KeyAuth 1.3 (C++ x64, Win32 GUI)

> LotusBot — a Thai-language, multi-account Lotuss ordering bot (Tkinter + Playwright) wrapped in a C++ x64
> **KeyAuth 1.3** license loader. Built for Windows 10/11 x64.

---

## สารบัญ / Contents

- [ภาพรวม](#ภาพรวม)
- [คุณสมบัติ](#คุณสมบัติ)
- [โครงสร้างโปรเจกต์](#โครงสร้างโปรเจกต์)
- [สิ่งที่ต้องติดตั้ง](#สิ่งที่ต้องติดตั้ง)
- [รันจากซอร์สโค้ด](#รันจากซอร์สโค้ด)
- [สร้างไฟล์ .exe ของโปรแกรมหลัก (Nuitka)](#สร้างไฟล์-exe-ของโปรแกรมหลัก-nuitka)
- [สร้าง LotusLoader.exe](#สร้าง-lotusloaderexe)
- [ตั้งค่า KeyAuth Dashboard (ทีละขั้นตอน)](#ตั้งค่า-keyauth-dashboard-ทีละขั้นตอน)
- [การอัปเดตเวอร์ชัน (invalidver)](#การอัปเดตเวอร์ชัน-invalidver)
- [ฝั่งเซิร์ฟเวอร์: โฟลเดอร์ `payload/` (Loader โหลดจากที่นี่)](#ฝั่งเซิร์ฟเวอร์-โฟลเดอร์-payload-loader-โหลดจากที่นี่)
- [hub.json: เชื่อมต่อ Lotus Admin อัตโนมัติ (เครื่องเปล่า)](#hubjson-เชื่อมต่อ-lotus-admin-อัตโนมัติ-เครื่องเปล่า)
- [วิธีใช้ (สำหรับเครื่องอื่น)](#วิธีใช้-สำหรับเครื่องอื่น)
- [ไฟล์ข้อมูล Excel (คอลัมน์ A–J)](#ไฟล์ข้อมูล-excel-คอลัมน์-aj)
- [คูปองส่วนลดและคอยน์](#คูปองส่วนลดและคอยน์)
- [ความปลอดภัย](#ความปลอดภัย)
- [ข้อจำกัดที่ทราบ](#ข้อจำกัดที่ทราบ)
- [English summary](#english-summary)

---

## ภาพรวม

โปรเจกต์นี้มี 2 ส่วน:

| ส่วน | ไฟล์ | หน้าที่ |
|---|---|---|
| โปรแกรมหลัก | `LotusBot.exe` (จาก `app_gui.py` + `lotus_bot.py`) | GUI ภาษาไทยสำหรับสั่งซื้อหลายบัญชีพร้อมกันจากไฟล์ Excel — ล็อกอิน, เลือกสาขา, ใส่สินค้า, กรอกที่อยู่, เลือกรอบส่ง, ใช้คูปอง/คอยน์, สั่งซื้อ, เขียนเลขออเดอร์กลับลง Excel |
| ตัวเปิดโปรแกรม | `LotusLoader.exe` (จาก `loader\\`) | ตรวจสอบลิขสิทธิ์ (คีย์ลิขสิทธิ์) กับ KeyAuth ก่อน แล้วจึงดาวน์โหลด/ตรวจไฟล์และเปิด `LotusBot.exe` — จากนั้น Loader จะปิดตัวเองทันที (มีระบบป้องกันดีบักเกอร์, ตรวจเวอร์ชันและอัปเดตตัวเอง) |

```
+------------------+     license / session      +-------------------+
|  LotusLoader.exe | <------------------------> |  KeyAuth API 1.3  |
|  (C++ x64 GUI)   |     init, login, check     |  keyauth.win      |
+---------+--------+                            +-------------------+
          |  after successful login
          v
  ดาวน์โหลด payload/manifest.json จากฝั่งเซิร์ฟเวอร์ (repo) → "กำลังดาวน์โหลดโปรแกรม (Downloading)..."
          |
          v
  สร้าง Desktop\LotusBotTH แล้ววาง LotusBot.exe + ไฟล์ข้อมูล (ตรวจ SHA-256 ทุกไฟล์)
          |
          v
+------------------+    Playwright (Chromium)   +-------------------+
|  LotusBot.exe    | -------------------------> |  www.lotuss.com   |
|  (Tkinter GUI)   |                            +-------------------+
+------------------+   (รันจาก Desktop\LotusBotTH)
          ^
          |  ตรวจ GitHub Releases ตอนเปิดโปรแกรม → ถ้ามีเวอร์ชันใหม่
          |  ขึ้นแถบสีเหลือง "มีโปรแกรมเวอร์ชันใหม่ ..." + ปุ่ม "อัปเดตเลย"
          |  (ดาวน์โหลด LotusBot.exe ตัวใหม่จาก payload/manifest.json)
          |
  (Loader ปิดตัวเองทันทีหลังเปิด LotusBot สำเร็จ)
```

ไฟล์ที่แจกในหน้า Releases มี **`LotusLoader.exe` ตัวเดียว** — ตัวโปรแกรมกับไฟล์ข้อมูลทั้งหมดถูกเสิร์ฟจากโฟลเดอร์ `payload/` ของ repo นี้ (เหมือน server side)

---

## คุณสมบัติ

**โปรแกรมหลัก (LotusBot.exe)**

- GUI ภาษาไทย (Tkinter) ออกแบบให้อ่านง่ายสำหรับผู้สูงอายุ: ปุ่มใหญ่ ข้อความไทยชัดเจน
- อ่านรายการบัญชี/สินค้า/ที่อยู่จากไฟล์ Excel `ข้อมูล.xlsx` (หลายแถว = หลายบัญชี/หลายคำสั่งซื้อ)
- **แท็บ “ตัวอย่างรายการในไฟล์ (ค้นหา/แก้ไข)” แสดงแถวว่างให้กรอกได้ตลอด แม้ไฟล์ `ข้อมูล.xlsx` ยังไม่มีข้อมูล:** ตารางจะแสดงแถวว่าง (เริ่มแถว 2 ขึ้นไป อย่างน้อย 12 แถว) ต่อท้ายบัญชีจริงเสมอ — คลิกแถวว่างแล้วพิมพ์ในช่องด้านล่าง หรือคลิกขวาที่หัวคอลัมน์ (A–J) เพื่อใส่ทั้งคอลัมน์ (เช่น วางหลายเบอร์ในคอลัมน์ A, ใส่สินค้าเดียวกันทั้งคอลัมน์ B) แล้วบันทึกได้เลย ไม่ต้องเปิด Excel (ไฟล์ที่แก้จะสำรองไว้ใน `backup_excel\` ก่อนทุกครั้ง; แถวใหม่ต้องมีเบอร์ในคอลัมน์ A)
- **ตาราง “ตัวอย่างรายการในไฟล์” แสดง 7 คอลัมน์ตามไฟล์จริง (A เบอร์ไอดี · B สินค้า · C ชื่อผู้รับ · D เบอร์ที่อยู่ · F รอบการส่ง · H สาขา · J วิธีรับสินค้า) — ไม่มีคอลัมน์ “แถว” แล้ว:** แถวว่างจะไม่มีค่าอะไรในตาราง (แต่ยังคลิกเพื่อกรอกแถวใหม่ได้), ช่อง F และ J แสดงเฉพาะค่าที่กรอกในไฟล์ — ถ้าเว้นว่างในไฟล์ก็ว่างในตาราง โดยตอนสั่งซื้อจริงยังใช้ค่าเริ่มต้นเดิม (F ว่าง = รอบแรกที่ว่าง, J ว่าง = ส่งวันถัดไป)
- ประมวลผลหลายบัญชีพร้อมกันได้ (จำนวน thread ปรับได้ใน GUI) — บัญชีในชุดเดียวกัน (ตามจำนวนในช่อง “ทำพร้อมกัน”) จะเปิดหน้าล็อกอินและกดปุ่ม “เข้าสู่ระบบ” **พร้อมกันเป๊ะ ๆ** (มี SyncGate ปล่อยทุกหน้าต่างออกพร้อมกันตอนกดปุ่ม; ถ้าบัญชีไหนพลาดก่อนถึงจุดนั้น บัญชีที่เหลือจะไปต่อทันที ไม่รอ)
- เลือกสาขาจาก `ลำดับที่` (คอลัมน์ H) และรอบการส่ง (คอลัมน์ F: 0/ว่าง = รอบว่างแรก, 1–4 = รอบที่กำหนด)
- วิธีรับสินค้า (คอลัมน์ J): `1` = ส่งทันที สาขาใหญ่, `1.1` = ส่งทันที โกเฟรช (ส่งใน 1 ชม.), `1.2` = ส่งทันที สาขาใหญ่ (ส่งใน 3 ชม.), `2` = ส่งวันถัดไป, อื่น ๆ/ว่าง = ส่งวันถัดไป, `3` = แพ็กเกจเก่า
- **แจ้งเตือนเบอร์ไอดีที่ไม่ถูกต้อง:** เบอร์ในคอลัมน์ A ต้องเป็นเบอร์มือถือ 10 หลัก ขึ้นต้นด้วย 0[689] (เช่น 0812345678) — ตอนแก้แถว/วางหลายเบอร์/เริ่มทำงาน/เริ่มตรวจคูปอง ถ้าใส่เบอร์ผิดรูปแบบโปรแกรมจะขึ้นกล่องเตือนบอกแถวหรือบรรทัดที่ผิด (ตอนเริ่มทำงานจะถามก่อนว่าจะข้ามแถวที่ผิดเหล่านั้นหรือไม่; เอนจินจะข้ามแถวเบอร์ผิดให้เอง)
- สั่งแบบ "รับที่ร้าน" แยกไฟล์ `ข้อมูลรับที่ร้าน.xlsx` และมีแท็บสแกนสาขา
- ใช้ **คูปองส่วนลด** ต่อบัญชี (คอลัมน์ G) ผ่านหน้าต่าง/UI ของเว็บเอง และ **คอยน์ Lotus** ผ่านสวิตช์ในตะกร้า
- ไม่เพิ่มสินค้า/จำนวนเพื่อให้ถึงขั้นต่ำคูปอง — ถ้ายอดไม่ถึงขั้นต่ำจะข้ามคูปองและแจ้ง "ราคาไม่ถึง ขั้นต่ำ … บาท ไม่สามารถใช้คูปองได้"
- เขียนเลขออเดอร์ (`EXCEL_ORDER_COLUMN = 9`, คอลัมน์ I `ออเดอร์เสร็จสิ้น`) กลับลงไฟล์ Excel
- ตรวจสอบสภาพแวดล้อม/โครเมียมอัตโนมัติ (ดาวน์โหลด Chromium ครั้งแรกให้)
- **แจ้งเตือนอัปเดตในแอป:** ตอนเปิดโปรแกรมจะเช็ก GitHub Releases (latest) แบบเบื้องหลัง ถ้ามีเวอร์ชันใหม่กว่าจะขึ้นแถบสีเหลืองใต้หัวโปรแกรม "มีโปรแกรมเวอร์ชันใหม่ vX.Y พร้อมอัปเดต" พร้อมปุ่ม **"อัปเดตเลย"** — ดาวน์โหลด `LotusBot.exe` ตัวใหม่ (จาก asset ของ release ถ้ามี หรือจาก `payload/manifest.json` ของ repo ซึ่งเป็นชุดเดียวกับที่ Loader ใช้), ตรวจ SHA-256, สลับไฟล์ (ตัวเดิมเป็น `LotusBot.exe.old` แล้วลบตอนเปิดครั้งถัดไป) และเปิดเวอร์ชันใหม่ให้เอง (เวอร์ชันปัจจุบันแสดงมุมขวาบนของหัวโปรแกรม)
- โหมดทดสอบตัวเอง: `LotusBot.exe --selftest <ไฟล์ผลลัพธ์>`

**ตัวเปิดโปรแกรม (LotusLoader.exe)**

- ตรวจลิขสิทธิ์ KeyAuth 1.3 ด้วย **คีย์ลิขสิทธิ์** อย่างเดียว (ไม่มีช่องชื่อผู้ใช้/รหัสผ่าน/สมัครสมาชิกแล้ว)
- ตรวจเวอร์ชันก่อนเรียก SDK (`preflight`) — ถ้าเซิร์ฟเวอร์ตอบ `invalidver` จะดาวน์โหลดตัวใหม่จาก `downloadLink` มาแทนที่ตัวเองแล้วเปิดใหม่ (ไม่ค้างที่กล่องข้อความของ SDK)
- ตรวจAnti-Debug: `IsDebuggerPresent`, `CheckRemoteDebuggerPresent`, `NtQueryInformationProcess` (DebugPort / DebugFlags / DebugObjectHandle), PEB `NtGlobalFlag`, ชื่อหน้าต่าง/โปรเซสของดีบักเกอร์
- **โหลดทุกอย่างจากฝั่งเซิร์ฟเวอร์ (server-side payload):** หลังล็อกอินสำเร็จ Loader จะอ่าน `payload/manifest.json` (รายชื่อไฟล์ + SHA-256 + ขนาด) แล้วดาวน์โหลดไปไว้ใน **`Desktop\LotusBotTH`** (สร้างโฟลเดอร์ให้อัตโนมัติ) พร้อมแสดงสถานะ "กำลังดาวน์โหลดโปรแกรม (Downloading)..." และแถบความคืบหน้าเป็นเปอร์เซ็นต์
  - `LotusBot.exe`: ถ้า SHA-256 ในเครื่องไม่ตรงกับ manifest จะดาวน์โหลดตัวใหม่มาแทน (อัปเดตอัตโนมัติทุกครั้งที่เปิด Loader)
  - ไฟล์ข้อมูล (`ข้อมูล.xlsx`, `ข้อมูลรับที่ร้าน.xlsx`, `checkinfo.xlsx`, `address.ini`, `อ่านก่อนใช้.txt`): ดาวน์โหลดเฉพาะเมื่อยังไม่มีไฟล์ — **ไม่เขียนทับไฟล์ของผู้ใช้เด็ดขาด**
  - ทุกไฟล์ตรวจ SHA-256 กับ manifest ก่อนบันทึก และตรวจไฟล์โปรแกรมว่าเป็น PE (`MZ`) + ขนาดขั้นต่ำ
- **บันทึกสิทธิ์ให้โปรแกรมหลัก (`license\`):** หลังล็อกอินสำเร็จ Loader สร้างโฟลเดอร์ `license\` ข้าง `LotusBot.exe` ประกอบด้วย `license.dat` (คีย์ลิขสิทธิ์แบบ XOR ไม่ใช่ข้อความตรง) และ `machine.txt` (บันทึก HWID = SID ผู้ใช้ Windows, วันที่เปิดใช้, เวลาตรวจล่าสุด) — จำว่าเครื่องนี้เคยใส่สิทธิ์แล้ว เปิด `LotusBot.exe` ตรง ๆ ได้เลย และทุกครั้งที่เปิด `LotusBot.exe` จะนำคีย์ไปตรวจกับ KeyAuth ซ้ำพร้อม HWID ปัจจุบัน
- **Loader จำคีย์ + โฟลเดอร์จำรายผู้ใช้ Windows:** หลังล็อกอินผ่านครั้งแรก Loader บันทึกคีย์ไว้ที่ `Desktop\LotusBotTH\license\` และที่ `%APPDATA%\LotusBot\` (`license.dat` + `machine.txt`) แล้วครั้งต่อไปจะเติมคีย์ให้เองและล็อกอินอัตโนมัติ (ถ้า `machine.txt` เป็น HWID ของเครื่องอื่นจะไม่เติม); `LotusBot.exe` อ่าน/เขียนสองที่เดียวกัน (`license_guard.py` → `store_dir()`)
- **เปิด `LotusBot.exe` สำเร็จแล้ว Loader จะปิดตัวเองทันที** (ไม่ย่อค้างไว้) — โปรแกรมหลักทำงานต่อได้เอง
- Single instance (เปิดได้ทีละตัว), watchdog
- ข้อความสำคัญในไบนารีถูกเข้ารหัสตอนคอมไพล์ (`skCrypt` / `enable_secure_strings()`)

---

## โครงสร้างโปรเจกต์

```
lotus-bot/
├── app_gui.py               # GUI ภาษาไทย (Tkinter)
├── lotus_bot.py             # เอนจิน: อ่าน Excel, ล็อกอิน, ตะกร้า, ที่อยู่, รอบส่ง, คูปอง, คอยน์, สั่งซื้อ
├── updater.py               # ตรวจ GitHub Releases + แจ้งเตือน/ดาวน์โหลด/สลับไฟล์อัปเดตในแอป
├── license_guard.py         # ตรวจ License + HWID (SID) กับ KeyAuth ทุกครั้งที่เปิดโปรแกรม (อ่านคีย์จาก license\license.dat + เทียบ HWID ใน license\machine.txt)
├── runtime_guard.py         # Anti-Debug watchdog ในตัวโปรแกรมหลัก (IsDebuggerPresent / เครื่องมือ debug)
├── lotus.ico                # ไอคอนโปรแกรม
├── ข้อมูล.xlsx              # (ผู้ใช้เตรียมเอง) รายการสั่งซื้อ — ไม่อยู่ใน repo
├── ข้อมูลรับที่ร้าน.xlsx      # (ผู้ใช้เตรียมเอง) รายการรับที่ร้าน — ไม่อยู่ใน repo
├── address.ini              # (ผู้ใช้เตรียมเอง) ค่าตั้งที่อยู่ — ไม่อยู่ใน repo
├── build.bat                # สคริปต์ build แบบ PyInstaller (ทางเลือก)
├── LotusBot.spec            # สเปก PyInstaller
├── payload/                 # ฝั่งเซิร์ฟเวอร์ (Loader ดาวน์โหลดจากที่นี่)
│   ├── manifest.json        # รายชื่อไฟล์ + SHA-256 + ขนาด (base_url ชี้มาที่โฟลเดอร์นี้)
│   ├── LotusBot.exe         # โปรแกรมหลักเวอร์ชันล่าสุด
│   ├── ข้อมูล.xlsx           # ไฟล์ตัวอย่าง (หัวคอลัมน์ A–J ไม่มีข้อมูลจริง)
│   ├── ข้อมูลรับที่ร้าน.xlsx  # ไฟล์ตัวอย่างโหมดรับที่ร้าน
│   ├── checkinfo.xlsx       # ไฟล์ตัวอย่างหน้าต่างตรวจคูปอง
│   ├── address.ini          # ตัวอย่างค่าตั้งที่อยู่ (เว้นว่าง)
│   └── อ่านก่อนใช้.txt        # คู่มือเริ่มต้น
├── loader/
│   ├── main.cpp             # LotusLoader (Win32 GUI, KeyAuth, self-update, payload manifest, selftest)
│   ├── anti_debug.h / .cpp  # ตัวตรวจดีบักเกอร์และ watchdog
│   ├── config.h             # ค่าตั้งค่าแอป (App Name / Owner ID / Version / URL / PAYLOAD_MANIFEST_URL)
│   ├── resource.rc          # ไอคอน + version info
│   ├── build_loader.bat     # สคริปต์ build (VS2022 x64, static libs)
│   └── sdk/                 # KeyAuth C++ SDK 1.3 (x64, ต้องดาวน์โหลดแยก)
└── docs/                    # เอกสารเพิ่มเติม (ถ้ามี)
```

> **หมายเหตุ:**
> - repo นี้มี **ซอร์สโค้ดของ Loader** (`loader/`), **payload** (`payload/`) และเอกสาร — หน้า Releases มีแค่ `LotusLoader.exe`
> - **ไม่มี** ไฟล์ข้อมูลผู้ใช้จริง (`ข้อมูล.xlsx`, `ข้อมูลรับที่ร้าน.xlsx`, `address.ini`, `gui_prefs.json`, `checkinfo.xlsx`, `backup_excel/`) — ไฟล์ใน `payload/` เป็นไฟล์ตัวอย่างที่สร้างใหม่ (ไม่มีเบอร์/ชื่อ/ที่อยู่จริง) และไม่มีคีย์ลิขสิทธิ์/รหัสผ่าน/Application Secret ใด ๆ
> - โฟลเดอร์ `loader/sdk/` (KeyAuth C++ SDK 1.3, ไลบรารีของบุคคลที่สาม) ไม่ได้แนบมา — ดาวน์โหลดจาก KeyAuth แล้ววางไว้ที่ `loader/sdk/` ก่อน build
> - ซอร์สโค้ดของโปรแกรมหลัก (`app_gui.py`, `lotus_bot.py`, `updater.py`) เป็นโค้ดภายในของผู้พัฒนา ไม่ได้เผยแพร่ใน repo นี้ — ผู้ใช้ทั่วไปดาวน์โหลด `LotusLoader.exe` จาก Releases แล้วให้ Loader โหลดโปรแกรม/ข้อมูลจาก `payload/` ให้เอง

---

## สิ่งที่ต้องติดตั้ง

| เครื่องมือ | เวอร์ชันที่ทดสอบ | หมายเหตุ |
|---|---|---|
| Windows | 10/11 x64 | |
| Python | 3.12.x | ติ๊ก "Add python.exe to PATH" |
| pip packages | `playwright`, `openpyxl`, `uiautomation`, `comtypes`, `pywin32` | `python -m pip install -r requirements.txt` |
| Nuitka | 4.4.3 (+ `zstandard`, `ordered_set`) | สำหรับ build exe โปรแกรมหลัก |
| Visual Studio 2022 Build Tools | MSVC 14.5 + Windows SDK | สำหรับ build Loader และ Nuitka (`--msvc=latest`) |
| Chromium (Playwright) | ติดตั้งอัตโนมัติ | `python -m playwright install chromium` (~200 MB) |

`requirements.txt` ตัวอย่าง:

```text
playwright
openpyxl
uiautomation
comtypes
pywin32
```

---

## รันจากซอร์สโค้ด

```powershell
python -m pip install -r requirements.txt
python -m playwright install chromium
python app_gui.py
```

วาง `ข้อมูล.xlsx`, `address.ini` (ถ้ามี) ไว้ข้าง `app_gui.py`

---

## สร้างไฟล์ .exe ของโปรแกรมหลัก (Nuitka)

ทดสอบด้วย Nuitka 4.4.3 + MSVC 14.5 (onefile, ไม่มีหน้าต่าง console):

```powershell
$driver = python -c "import sysconfig, pathlib; print(pathlib.Path(sysconfig.get_paths()['purelib'])/'playwright'/'driver')"

python -m nuitka --onefile --msvc=latest --low-memory `
  --enable-plugin=tk-inter --windows-console-mode=disable `
  --windows-icon-from-ico=lotus.ico `
  --output-dir=build_nuitka --output-filename=LotusBot.exe `
  --assume-yes-for-downloads `
  --include-package=playwright --include-package=openpyxl --include-package=et_xmlfile `
  --nofollow-import-to=pytest --nofollow-import-to=numpy `
  --nofollow-import-to=matplotlib --nofollow-import-to=PIL.ImageTk `
  --company-name=LotusBot --product-name=LotusBot `
  --file-version=1.6.0.0 --product-version=1.6.0.0 `
  --file-description=LotusBot app_gui.py
```

ผลลัพธ์: `build_nuitka\\LotusBot.exe`

- ครั้งแรกจะดาวน์โหลด dependency cache (`depends.exe`) และใช้เวลาคอมไพล์นาน (~10 นาทีบนเครื่อง RAM 8 GB)
- ถ้าหน่วยความจำไม่พอ ให้เพิ่ม `--low-memory` (คอมไพล์ทีละไฟล์) — แนะนำสำหรับเครื่อง RAM 8 GB
- โปรแกรมหลักค้นหา `node.exe` ของ Playwright จาก `playwright/driver` ในตัว exe เอง (Nuitka รวม package data ให้) และอ่านไฟล์ผู้ใช้ (`ข้อมูล.xlsx`, `address.ini`, `gui_prefs.json`) จาก **โฟลเดอร์เดียวกับ LotusBot.exe**
- ทดสอบว่า exe ทำงาน: `LotusBot.exe --selftest selftest.txt` แล้วดูไฟล์ `selftest.txt` ต้องลงท้ายด้วย `SELFTEST: PASS`

---

## สร้าง LotusLoader.exe

ต้องมี Visual Studio 2022 (Community/Build Tools) ที่มี MSVC x64 และ Windows SDK และวาง KeyAuth C++ SDK 1.3 (x64) ไว้ที่ `loader\\sdk\\` (ไฟล์ `auth.hpp`, `library_x64.lib`, `lib/`, ฯลฯ จาก KeyAuth)

```bat
cd loader
build_loader.bat
```

สคริปต์จะเรียก `vcvarsall.bat x64`, คอมไพล์ `resource.rc`, แล้วคอมไพล์ `main.cpp` + `anti_debug.cpp` เป็น:

```
loader\\bin\\LotusLoader.exe
```

ค่าตั้งค่าหลักอยู่ใน `loader\\config.h` (แก้แล้ว build ใหม่):

```cpp
#define KA_APP_NAME      "ชื่อแอปใน KeyAuth"
#define KA_OWNER_ID      "Owner ID ของแอป"
#define KA_APP_VERSION   "1.6"                         // ต้องตรงกับ Application Version ใน Dashboard
#define KA_API_URL       "https://keyauth.win/api/1.3/"
#define KA_PATH          ""

#define PAYLOAD_EXE_NAME     L"LotusBot.exe"
#define PAYLOAD_MANIFEST_URL L"https://raw.githubusercontent.com/NretCx/lotus-bot/main/payload/manifest.json"
#define PAYLOAD_SHA256       ""                        // (ทางเลือก) ตรวจ LotusBot.exe ซ้ำอีกชั้น
```

> ทุกครั้งที่ build `LotusBot.exe` ใหม่: อัปเดต `payload/LotusBot.exe` + `payload/manifest.json` (SHA-256/ขนาด) ใน repo แล้วผู้ใช้ทุกคนจะได้เวอร์ชันใหม่ทันทีที่เปิด Loader หรือกด "อัปเดตเลย" ในแอป — ไม่ต้อง build Loader ใหม่ถ้าไม่ได้แก้ตัว Loader

ทดสอบ Loader แบบไม่มีหน้าต่าง:

```powershell
# selftest จะโหลด manifest จากฝั่งเซิร์ฟเวอร์จริง แล้วติดตั้งลงโฟลเดอร์ที่กำหนด
$env:LOTUS_TEST_LICENSE_FILE = "C:\\path\\to\\license.txt"
$env:LOTUS_TEST_LAUNCH = "0"
$env:LOTUS_INSTALL_DIR = "C:\\Temp\\LotusBotTH_test"      # ถ้าไม่ตั้ง = Desktop\LotusBotTH
.\\LotusLoader.exe --selftest selftest_loader.txt
Get-Content selftest_loader.txt     # ต้องลงท้ายด้วย RESULT: PASS
```

ตัวแปรสภาพแวดล้อมที่ใช้ได้:

| ตัวแปร | ความหมาย |
|---|---|
| `LOTUS_TEST_LICENSE` / `LOTUS_TEST_LICENSE_FILE` | คีย์ลิขสิทธิ์สำหรับ selftest |
| `LOTUS_TEST_LAUNCH=0` | ไม่ต้องเปิดโปรแกรมหลักหลังล็อกอินสำเร็จ |
| `LOTUS_INSTALL_DIR` | เปลี่ยนโฟลเดอร์ปลายทาง (ค่าเริ่มต้น `Desktop\LotusBotTH`) |
| `LOTUS_PAYLOAD_MANIFEST_URL` | ทับค่า `PAYLOAD_MANIFEST_URL` ในตอนรัน (เช่น ชี้ไปเซิร์ฟเวอร์ทดสอบในเครื่อง) |
| `LOTUS_PAYLOAD_SHA256` | ทับค่า `PAYLOAD_SHA256` ในตอนรัน |
| `LOTUS_SELFTEST_OUT` | ใช้ภายใน: ส่งต่อ path ผล selftest ไปยังตัวที่อัปเดตแล้ว |

---

## ตั้งค่า KeyAuth Dashboard (ทีละขั้นตอน)

1. **สมัคร/เข้าสู่ระบบ** ที่ <https://keyauth.cc> แล้วเลือกแพลน (Tester ใช้ทดสอบได้)
2. **Manage Apps → สร้างแอป** ตั้งชื่อแอป, จด **Owner ID** (Account Owner ID) และ **Application Name**
   - Application Secret **ไม่ต้องใช้** กับ KeyAuth 1.3 (SDK 1.3 ใช้แค่ App Name, Owner ID, Version, URL, Path) — อย่าใส่ Secret ลงในไคลเอนต์หรือ repo
3. **Settings → App Config**
   - `Application Version` ใส่ `1.6` (ต้องตรงกับ `KA_APP_VERSION` ใน `loader\\config.h` ทุกครั้งที่ออกเวอร์ชันใหม่)
   - `Auto-Update Download Link` ใส่ลิงก์ตรงไปยัง `LotusLoader.exe` เวอร์ชันใหม่ (เช่น GitHub Releases asset) — ใช้เมื่อ Dashboard แจ้ง `invalidver`
4. **Licenses → สร้างคีย์** (เช่น Expiry 30 วัน, จำนวน 1) แล้วคัดลอกคีย์เก็บไว้ให้ผู้ใช้ (อย่าแชร์คีย์ต่อสาธารณะ)
5. (ทางเลือก) **Sessions** ดูเซสชันที่ล็อกอินอยู่
6. **แก้ `loader\\config.h`** ให้ `KA_APP_NAME`, `KA_OWNER_ID`, `KA_APP_VERSION` ตรงกับข้อ 2–3 แล้ว build ใหม่ด้วย `loader\\build_loader.bat`

> แพลน Tester: เมนู Files / Variables / Webhooks / Rules / Subscriptions เป็นของแพลน Premium — ในโปรเจกต์นี้จึงไม่พึ่ง Files/Variables ของ KeyAuth แต่ใช้ **GitHub Releases** หรือไฟล์ข้าง Loader แทน

---

## การอัปเดตเวอร์ชัน (invalidver)

1. เปลี่ยน `KA_APP_VERSION` ใน `loader\\config.h` เป็นเวอร์ชันใหม่ (เช่น `1.6`) แล้ว build `LotusLoader.exe`
2. อัปโหลด `LotusLoader.exe` ตัวใหม่ขึ้น Releases แล้วนำลิงก์ตรง (เช่น `https://github.com/<owner>/<repo>/releases/latest/download/LotusLoader.exe`) ไปใส่ `Settings → App Config → Auto-Update Download Link`
3. เปลี่ยน `Application Version` ใน Dashboard เป็นเวอร์ชันเดียวกัน
4. เมื่อผู้ใช้เปิด Loader เก่า: Loader จะเช็กเวอร์ชันกับ API เองก่อน (`type=init`) เห็น `invalidver` → ดาวน์โหลดตัวใหม่ → เปลี่ยนชื่อไฟล์เดิมเป็น `.old` → วางไฟล์ใหม่ → เปิดตัวใหม่แล้วปิดตัวเก่า (ตัวใหม่จะลบ `.old` ให้เอง)
5. ถ้า Dashboard ยังไม่ได้ใส่ Download Link จะขึ้นข้อความไทยแจ้งว่ายังไม่ได้ตั้งค่า (ไม่ค้าง)

---

## ฝั่งเซิร์ฟเวอร์: โฟลเดอร์ `payload/` (Loader โหลดจากที่นี่)

หน้า Releases มีแค่ **`LotusLoader.exe`** ส่วนโปรแกรมกับไฟล์ข้อมูลถูกเสิร์ฟจากโฟลเดอร์ `payload/` ของ repo (branch `main`):

```
payload/
├── manifest.json
├── LotusBot.exe
├── ข้อมูล.xlsx
├── ข้อมูลรับที่ร้าน.xlsx
├── checkinfo.xlsx
├── address.ini
└── อ่านก่อนใช้.txt
```

`manifest.json`:

```json
{
  "version": "1.6",
  "base_url": "https://raw.githubusercontent.com/NretCx/lotus-bot/main/payload/",
  "files": [
    { "name": "LotusBot.exe", "mode": "exe", "size": 69810688, "sha256": "…" },
    { "name": "ข้อมูล.xlsx", "mode": "data", "size": 5262, "sha256": "…" }
  ]
}
```

- `mode: "exe"` → Loader เทียบ SHA-256 ในเครื่องกับ manifest ไม่ตรงเมื่อไหร่ = ดาวน์โหลดตัวใหม่มาแทนทันที
- `mode: "data"` → ดาวน์โหลดเฉพาะเมื่อยังไม่มีไฟล์ (ไม่แตะไฟล์ของผู้ใช้)
- ไฟล์ทุกไฟล์ถูกตรวจ SHA-256 กับ manifest ก่อนบันทึก และ URL ไฟล์สร้างจาก `base_url` + ชื่อไฟล์ (percent-encode ชื่อภาษาไทยอัตโนมัติ)

### ขั้นตอนออกอัปเดตให้ผู้ใช้ (ผู้พัฒนา)

1. แก้ `APP_VERSION` ใน `updater.py` เป็นเวอร์ชันใหม่ (เช่น `"1.6"`) แล้ว build `LotusBot.exe` (Nuitka) — ใส่ `--file-version`/`--product-version` ตามเวอร์ชัน
2. อัปโหลด `LotusBot.exe` ใหม่ + `manifest.json` (อัปเดต `sha256`/`size`/`version`) ขึ้นโฟลเดอร์ `payload/` ของ repo
3. สร้าง GitHub Release ใหม่ (tag ตัวเลขนำหน้า เช่น `v1.6` — โปรแกรมเทียบเวอร์ชันจาก tag) แนบ **`LotusLoader.exe`** (ถ้ามีการแก้ Loader)
4. ผู้ใช้: เปิด Loader → Loader เห็น SHA-256 ไม่ตรง → ดาวน์โหลด `LotusBot.exe` ใหม่แทนให้ทันที; หรือระหว่างใช้งานแอปจะขึ้นแถบสีเหลือง **"มีโปรแกรมเวอร์ชันใหม่ v1.6 พร้อมอัปเดต"** กด **"อัปเดตเลย"** → ดาวน์โหลด (จาก `payload/manifest.json`), ตรวจ SHA-256, สลับไฟล์ (`LotusBot.exe.old` ถูกลบตอนเปิดครั้งถัดไป) และเปิดเวอร์ชันใหม่ให้เอง
5. ถ้าแก้ตัว Loader: เปลี่ยน `KA_APP_VERSION` ใน `loader\\config.h`, build, อัปเดต `Application Version` + `Auto-Update Download Link` ใน KeyAuth Dashboard, อัปโหลด `LotusLoader.exe` ขึ้น Release ใหม่

---

## hub.json: เชื่อมต่อ Lotus Admin อัตโนมัติ (เครื่องเปล่า)

ไฟล์ `hub.json` ที่ราก repo เก็บที่อยู่ของ **Lotus Admin Hub** (URL สาธารณะผ่านCloudflare Quick Tunnel) และ token สำหรับส่งข้อมูล:

```json
{
  "hub_url": "https://<ชื่อสุ่ม>.trycloudflare.com",
  "token": "…"
}
```

- **เครื่องใหม่ที่ยังไม่เคยตั้งค่า** (ไม่มี `%APPDATA%\LotusBot\admin_sync.json`) จะอ่าน `hub.json` จาก `https://raw.githubusercontent.com/NretCx/lotus-bot/main/hub.json` ทุกครั้งที่เปิดโปรแกรม → เชื่อมต่อ hub ได้เอง **จากเน็ตไหนก็ได้** (ไม่ต้องใช้ Tailscale/Radmin/VPN ไม่ต้องตั้งค่าเครื่อง)
- ประวัติการสแกน (เซสชัน/บัญชี/scans) และประวัติออเดอร์จะถูกส่งเข้า Admin อัตโนมัติ — ไม่ใช่การควบคุมหน้าจอ/คีย์บอร์ด/ไฟล์
- ถ้าอ่าน `hub.json` ไม่ได้ (ออฟไลน์) → fallback ไปค้นหา hub ในวง LAN เดียวกันเอง (`/api/discover`)
- ถ้าเครื่องมีไฟล์ `admin_sync.json` ที่ตั้ง `"enabled": false` ไว้ → **ปิดสนิท** ไม่ส่งข้อมูลออก
- URL ของ Quick Tunnel เปลี่ยนทุกครั้งที่ cloudflared เริ่มใหม่ — สคริปต์ `start_tunnel.ps1` (Startup + Scheduled Task ทุก 15 นาที บนเครื่อง hub) จะอัปเดต `hub.json` ให้เอง

> ⚠️ ไฟล์ `hub.json` เป็นสาธารณะ (อยู่ใน repo public) — token ในนั้นไม่ใช่ความลับระดับสูง ใช้แค่ยืนยันว่าเป็นโปรแกรมของเราที่ส่งข้อมูลเข้า hub ถ้าไม่สบายใจให้เปลี่ยน/หมุน token ที่ Admin Hub แล้วอัปเดต `hub.json`

---

## วิธีใช้ (สำหรับเครื่องอื่น)

1. ดาวน์โหลด **`LotusLoader.exe`** จากหน้า Releases (ไฟล์เดียว) วางไว้ที่ไหนก็ได้ แล้วดับเบิลคลิก
2. กรอก **คีย์ลิขสิทธิ์** แล้วกด "เข้าสู่ระบบด้วยคีย์ลิขสิทธิ์"
3. Loader ตรวจสิทธิ์ → ขึ้น **"กำลังดาวน์โหลดโปรแกรม (Downloading)..."** + แถบความคืบหน้า → ดาวน์โหลด `LotusBot.exe` และไฟล์ข้อมูลจาก `payload/` → สร้าง **`Desktop\LotusBotTH`** แล้ววางไฟล์ทั้งหมด (ตรวจ SHA-256 ทุกไฟล์)
4. ดาวน์โหลดเสร็จ โปรแกรม LotusBot จะเปิดขึ้นมาเอง แล้ว Loader ปิดตัวเองทันที
5. ไฟล์ข้อมูลทั้งหมด (`ข้อมูล.xlsx`, `address.ini`, `gui_prefs.json` ฯลฯ) อยู่ข้าง `LotusBot.exe` ใน `Desktop\LotusBotTH` เสมอ — คัดลอกโฟลเดอร์ไปเครื่องอื่นได้ทั้งโฟลเดอร์

```
Desktop\LotusBotTH\
├── LotusBot.exe
├── ข้อมูล.xlsx               (หัวคอลัมน์ A–J เตรียมไว้แล้ว ยังไม่มีข้อมูล)
├── ข้อมูลรับที่ร้าน.xlsx      (โหมด "รับที่ร้าน" — หัวคอลัมน์พร้อม)
├── checkinfo.xlsx            (หน้าต่าง "ตัวตรวจคูปอง")
├── address.ini               (ค่าตั้งที่อยู่ — แก้เป็นที่อยู่ของผู้ใช้)
├── อ่านก่อนใช้.txt
└── gui_prefs.json            (จะถูกสร้างอัตโนมัติ)
```

> ไฟล์ใน `payload/` เป็นไฟล์ตัวอย่างที่สร้างใหม่ (ไม่มีข้อมูลผู้ใช้จริง) — ต้องมีอินเทอร์เน็ตตอนเปิด Loader และครั้งแรกที่รันจะดาวน์โหลด Chromium ของ Playwright (~200 MB) ให้อัตโนมัติ

---

## ไฟล์ข้อมูล Excel (คอลัมน์ A–J)

ไฟล์ `ข้อมูล.xlsx` (แถวแรกเป็นหัวตาราง ข้อมูลเริ่มแถว 2):

| คอลัมน์ | ดัชนี | ความหมาย |
|---|---|---|
| A | 1 | เบอร์ไอดี (เบอร์ล็อกอินบัญชี Lotuss) |
| B | 2 | ลิงก์สินค้า (ใส่หลายรายการได้) |
| C | 3 | ชื่อผู้รับ |
| D | 4 | เบอร์ที่อยู่ (เบอร์ติดต่อผู้รับ) |
| E | 5 | อีเมล |
| F | 6 | รอบการส่ง: `0`/ว่าง = รอบว่างแรก, `1`–`4` = รอบที่กำหนด |
| G | 7 | คูปองส่วนลด (โค้ดคูปองของบัญชีนั้น) |
| H | 8 | สาขาที่ (ลำดับที่ของสาขา) |
| I | 9 | ออเดอร์เสร็จสิ้น (เลขออเดอร์ — โปรแกรมเขียนกลับ) |
| J | 10 | วิธีรับสินค้า: `1` = ส่งทันที สาขาใหญ่, `1.1` = ส่งทันที โกเฟรช (ส่งใน 1 ชม.), `1.2` = ส่งทันที สาขาใหญ่ (ส่งใน 3 ชม.), `2` = ส่งวันถัดไป, `3` = แพ็กเกจเก่า/รับที่ร้าน, อื่น ๆ/ว่าง = ส่งวันถัดไป |

ไฟล์ `ข้อมูลรับที่ร้าน.xlsx` ใช้สำหรับโหมด "รับที่ร้าน" (แยกต่างหาก)

---

## คูปองส่วนลดและคอยน์

- **คูปอง:** โปรแกรมจะเปิดหน้าต่างคูปองของเว็บเอง (หรือเรียก API ในเซสชันเดียวกัน) เลือกคูปองตามโค้ดในคอลัมน์ G — ถ้าไม่พบ/ใช้ไม่ได้ จะบันทึกคำเตือนและทำงานต่อโดยไม่ล้ม
- **คอยน์ Lotus:** ใช้สวิตช์ "ใช้คอยน์" ในตะกร้าเหมือนที่เว็บทำ — ถ้ายอดคอยน์เป็น 0 หรือใช้กับตะกร้านี้ไม่ได้ จะข้ามและแจ้งเหตุผล
- **ไม่เพิ่มสินค้า/จำนวนในตะกร้าเพื่อให้ถึงขั้นต่ำของคูปองเด็ดขาด** — ถ้าราคาไม่ถึงขั้นต่ำ จะไม่ใช้คูปองและแสดงข้อความ `ราคาไม่ถึง ขั้นต่ำ … บาท ไม่สามารถใช้คูปองได้`

---

## ความปลอดภัย

- **ห้าม** commit คีย์ลิขสิทธิ์, Application Secret, รหัสผ่าน, เบอร์โทร หรือไฟล์ข้อมูลผู้ใช้ (`ข้อมูล.xlsx`, `address.ini`, `gui_prefs.json`, `checkinfo.xlsx`) ลง repo สาธารณะ
- Application Secret ของ KeyAuth ไม่ถูกใช้ในไคลเอนต์เวอร์ชัน 1.3 — เก็บไว้ใน Dashboard เท่านั้น
- แจกจ่ายเฉพาะ `LotusLoader.exe` + `LotusBot.exe` + ไฟล์ข้อมูลตัวอย่างที่สร้างขึ้นใหม่ (ห้ามใช้ไฟล์จริง)
- ใช้โปรแกรมกับบัญชีและข้อมูลที่คุณมีสิทธิ์เท่านั้น และปฏิบัติตามข้อกำหนดการใช้งานของเว็บไซต์เป้าหมาย

---

## ข้อจำกัดที่ทราบ

- KeyAuth แพลน Tester: ฟีเจอร์ Files / Variables / Webhooks / Rules เป็น Premium — ใช้ GitHub Releases หรือไฟล์ข้าง Loader แทน
- `LotusBot.exe` ต้องมี Chromium ของ Playwright (ติดตั้งอัตโนมัติครั้งแรก ~200 MB)
- Loader เป็น x64 เท่านั้น และ build ด้วย MSVC (ต้องมี VS2022 Build Tools)
- แถบแจ้งเตือนอัปเดตในแอปต้องต่ออินเทอร์เน็ต (GitHub API) — ถ้าออฟไลน์หรือ GitHub ล่ม โปรแกรมจะทำงานต่อตามปกติโดยไม่แจ้งเตือน
- Release tag ต้องเป็นตัวเลขนำหน้า (เช่น `v1.6`) เพื่อให้เทียบเวอร์ชันได้; Loader ปิดตัวเองหลังเปิดโปรแกรมหลักแล้ว จึงไม่มีการตรวจสิทธิ์ซ้ำระหว่างใช้งาน
- ยังไม่ได้ทดสอบกับบัญชี Lotuss จริง (ทดสอบเฉพาะออฟไลน์/แบบจำลอง)

---

## English summary

**LotusBot** is a Thai-language, multi-account ordering bot for Lotuss built with Python (Tkinter + Playwright + openpyxl). It reads rows from an Excel workbook (columns A–J: login phone, product links, recipient name/phone/email, delivery slot, coupon code, store index, order id, delivery method), logs in to each account, fills the cart and address, picks the delivery slot and store, applies the account's coupon and Lotus coins through the site's own UI/API when applicable (never inflating cart quantity to reach a minimum), places the order, and writes the order id back to the workbook.

**In-app updates:** on start-up `LotusBot.exe` asks the GitHub Releases API for the latest release; when the tag is newer than the embedded `APP_VERSION` a yellow notice bar appears under the header with an "อัปเดตเลย" (Update now) button. Clicking it downloads `LotusBot.exe` (the release asset if present, otherwise the one listed in `payload/manifest.json`), verifies its SHA-256, swaps the running exe (the old one is renamed to `LotusBot.exe.old` and removed on the next start), launches the new version and closes the old window. Only releases of the fixed repository are ever used.

**Server-side payload:** the release page only ships `LotusLoader.exe`. After a successful license login the loader reads `payload/manifest.json` from the repository, shows "กำลังดาวน์โหลดโปรแกรม (Downloading)..." with a percentage progress bar, downloads `LotusBot.exe` and the data files into `Desktop\LotusBotTH` (folder created automatically), verifies every file's SHA-256, launches the program and closes itself. `LotusBot.exe` is replaced whenever its local SHA-256 differs from the manifest; data files are only downloaded when missing, so user data is never overwritten.

**LotusLoader.exe** is a Win32 x64 C++ launcher that authenticates the user with KeyAuth 1.3 using a license key, detects `invalidver` with its own pre-flight request and self-updates from the dashboard's Auto-Update Download Link, runs anti-debug checks, installs the server-side payload as described above and then closes itself while `LotusBot.exe` keeps running.

KeyAuth 1.3 needs only App Name, Owner ID, Version, URL (`https://keyauth.win/api/1.3/`) and path — **the Application Secret is not used by the client** and must never be committed. Because the KeyAuth Tester plan does not include the Files/Variables features, the payload is served from the repository's `payload/` folder and the release page carries only `LotusLoader.exe`. The current release is **v1.5**.

Build: `python -m nuitka --onefile ... app_gui.py` for the main program; `loader\\build_loader.bat` (VS2022 x64) for the loader. See the Thai sections above for the full walkthrough.


---

## ลิงก์ที่เกี่ยวข้อง

- Repository: <https://github.com/NretCx/lotus-bot>
- Project board (LotusBot Roadmap): <https://github.com/users/NretCx/projects/1>
- Releases (ไฟล์ `.exe` ที่ build แล้ว ถ้ามี): <https://github.com/NretCx/lotus-bot/releases>

