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
- [การปล่อยไฟล์ LotusBot.exe ผ่าน GitHub Releases](#การปล่อยไฟล์-lotusbotexe-ผ่าน-github-releases)
- [วิธีใช้ (แพ็กเกจพกพา)](#วิธีใช้-แพ็กเกจพกพา)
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
| ตัวเปิดโปรแกรม | `LotusLoader.exe` (จาก `loader\\`) | ตรวจสอบลิขสิทธิ์กับ KeyAuth ก่อน แล้วจึงดาวน์โหลด/เปิด `LotusBot.exe` — มีระบบป้องกันดีบักเกอร์, ตรวจเวอร์ชันและอัปเดตตัวเอง, ตรวจสิทธิ์ซ้ำทุก 60 วินาที |

```
+------------------+     license / session      +-------------------+
|  LotusLoader.exe | <------------------------> |  KeyAuth API 1.3  |
|  (C++ x64 GUI)   |     init, login, check     |  keyauth.win      |
+---------+--------+                            +-------------------+
          |  after successful login
          v
  ดาวน์โหลด/ตรวจสอบ LotusBot.exe (ในโฟลเดอร์เดียวกัน หรือตาม PAYLOAD_URL)
          |
          v
+------------------+    Playwright (Chromium)   +-------------------+
|  LotusBot.exe    | -------------------------> |  www.lotuss.com   |
|  (Tkinter GUI)   |                            +-------------------+
+------------------+
```

---

## คุณสมบัติ

**โปรแกรมหลัก (LotusBot.exe)**

- GUI ภาษาไทย (Tkinter) ออกแบบให้อ่านง่ายสำหรับผู้สูงอายุ: ปุ่มใหญ่ ข้อความไทยชัดเจน
- อ่านรายการบัญชี/สินค้า/ที่อยู่จากไฟล์ Excel `ข้อมูล.xlsx` (หลายแถว = หลายบัญชี/หลายคำสั่งซื้อ)
- ประมวลผลหลายบัญชีพร้อมกันได้ (จำนวน thread ปรับได้ใน GUI)
- เลือกสาขาจาก `ลำดับที่` (คอลัมน์ H) และรอบการส่ง (คอลัมน์ F: 0/ว่าง = รอบว่างแรก, 1–4 = รอบที่กำหนด)
- วิธีรับสินค้า (คอลัมน์ J): `1` = ส่งทันที, `2` = ส่งวันถัดไป, อื่น ๆ/ว่าง = ส่งวันถัดไป, `3` = แพ็กเกจเก่า
- สั่งแบบ "รับที่ร้าน" แยกไฟล์ `ข้อมูลรับที่ร้าน.xlsx` และมีแท็บสแกนสาขา
- ใช้ **คูปองส่วนลด** ต่อบัญชี (คอลัมน์ G) ผ่านหน้าต่าง/UI ของเว็บเอง และ **คอยน์ Lotus** ผ่านสวิตช์ในตะกร้า
- ไม่เพิ่มสินค้า/จำนวนเพื่อให้ถึงขั้นต่ำคูปอง — ถ้ายอดไม่ถึงขั้นต่ำจะข้ามคูปองและแจ้ง "ราคาไม่ถึง ขั้นต่ำ … บาท ไม่สามารถใช้คูปองได้"
- เขียนเลขออเดอร์ (`EXCEL_ORDER_COLUMN = 9`, คอลัมน์ I `ออเดอร์เสร็จสิ้น`) กลับลงไฟล์ Excel
- ตรวจสอบสภาพแวดล้อม/โครเมียมอัตโนมัติ (ดาวน์โหลด Chromium ครั้งแรกให้)
- โหมดทดสอบตัวเอง: `LotusBot.exe --selftest <ไฟล์ผลลัพธ์>`

**ตัวเปิดโปรแกรม (LotusLoader.exe)**

- ตรวจลิขสิทธิ์ KeyAuth 1.3: **คีย์ลิขสิทธิ์**, **ชื่อผู้ใช้ + รหัสผ่าน**, หรือ **สมัครสมาชิก** (ใช้คีย์ด้านบน)
- ตรวจเวอร์ชันก่อนเรียก SDK (`preflight`) — ถ้าเซิร์ฟเวอร์ตอบ `invalidver` จะดาวน์โหลดตัวใหม่จาก `downloadLink` มาแทนที่ตัวเองแล้วเปิดใหม่ (ไม่ค้างที่กล่องข้อความของ SDK)
- ตรวจAnti-Debug: `IsDebuggerPresent`, `CheckRemoteDebuggerPresent`, `NtQueryInformationProcess` (DebugPort / DebugFlags / DebugObjectHandle), PEB `NtGlobalFlag`, ชื่อหน้าต่าง/โปรเซสของดีบักเกอร์
- ตรวจไฟล์ `LotusBot.exe` ก่อนเปิด: ต้องเป็นไฟล์ PE (`MZ`) และมีขนาดขั้นต่ำ, ถ้าตั้ง `PAYLOAD_URL` จะเทียบขนาดกับเซิร์ฟเวอร์และดาวน์โหลดใหม่เมื่อไม่ตรง, ตรวจ SHA-256 ได้ถ้าตั้ง `PAYLOAD_SHA256`
- ตรวจสิทธิ์ซ้ำทุก 60 วินาที — ถ้าสิทธิ์หมด/ถูกเพิกถอน จะปิด `LotusBot.exe` และแสดงสถานะบน Loader
- Single instance (เปิดได้ทีละตัว), watchdog, ย่อหน้าต่างลง auto เมื่อโปรแกรมหลักทำงาน, ปิด Loader พร้อมโปรแกรมหลัก
- ข้อความสำคัญในไบนารีถูกเข้ารหัสตอนคอมไพล์ (`skCrypt` / `enable_secure_strings()`)

---

## โครงสร้างโปรเจกต์

```
lotus-bot/
├── app_gui.py               # GUI ภาษาไทย (Tkinter)
├── lotus_bot.py             # เอนจิน: อ่าน Excel, ล็อกอิน, ตะกร้า, ที่อยู่, รอบส่ง, คูปอง, คอยน์, สั่งซื้อ
├── lotus.ico                # ไอคอนโปรแกรม
├── ข้อมูล.xlsx              # (ผู้ใช้เตรียมเอง) รายการสั่งซื้อ — ไม่อยู่ใน repo
├── ข้อมูลรับที่ร้าน.xlsx      # (ผู้ใช้เตรียมเอง) รายการรับที่ร้าน — ไม่อยู่ใน repo
├── address.ini              # (ผู้ใช้เตรียมเอง) ค่าตั้งที่อยู่ — ไม่อยู่ใน repo
├── build.bat                # สคริปต์ build แบบ PyInstaller (ทางเลือก)
├── LotusBot.spec            # สเปก PyInstaller
├── loader/
│   ├── main.cpp             # LotusLoader (Win32 GUI, KeyAuth, self-update, payload, selftest)
│   ├── anti_debug.h / .cpp  # ตัวตรวจดีบักเกอร์และ watchdog
│   ├── config.h             # ค่าตั้งค่าแอป (App Name / Owner ID / Version / URL / PAYLOAD_*)
│   ├── resource.rc          # ไอคอน + version info
│   ├── build_loader.bat     # สคริปต์ build (VS2022 x64, static libs)
│   └── sdk/                 # KeyAuth C++ SDK 1.3 (x64, ต้องดาวน์โหลดแยก)
└── docs/                    # เอกสารเพิ่มเติม (ถ้ามี)
```

> **หมายเหตุ:**
> - repo นี้มี **ซอร์สโค้ดของ Loader** (`loader/`) และเอกสาร — ไฟล์ `.exe` ที่ build แล้วจะแจกจ่ายผ่าน Releases (ถ้ามี)
> - **ไม่มี** ไฟล์ข้อมูลผู้ใช้ (`ข้อมูล.xlsx`, `ข้อมูลรับที่ร้าน.xlsx`, `address.ini`, `gui_prefs.json`, `checkinfo.xlsx`, `backup_excel/`) และไม่มีคีย์ลิขสิทธิ์/รหัสผ่าน/Application Secret ใด ๆ
> - โฟลเดอร์ `loader/sdk/` (KeyAuth C++ SDK 1.3, ไลบรารีของบุคคลที่สาม) ไม่ได้แนบมา — ดาวน์โหลดจาก KeyAuth แล้ววางไว้ที่ `loader/sdk/` ก่อน build
> - ซอร์สโค้ดของโปรแกรมหลัก (`app_gui.py`, `lotus_bot.py`) เป็นโค้ดภายในของผู้พัฒนา ไม่ได้เผยแพร่ใน repo นี้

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
  --file-version=1.0.0.0 --product-version=1.0.0.0 `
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
#define KA_APP_VERSION   "1.0"                         // ต้องตรงกับ Application Version ใน Dashboard
#define KA_API_URL       "https://keyauth.win/api/1.3/"
#define KA_PATH          ""

#define PAYLOAD_EXE_NAME L"LotusBot.exe"               // ชื่อไฟล์โปรแกรมหลักที่อยู่ข้าง Loader
#define PAYLOAD_URL      L""                           // ลิงก์ตรงไปยัง LotusBot.exe (เว้นว่าง = ใช้ไฟล์ข้าง Loader)
#define PAYLOAD_FILE_ID  ""                            // (ทางเลือก) file id สำหรับ KeyAuth Files
#define PAYLOAD_SHA256   ""                            // (ทางเลือก) SHA-256 ของ LotusBot.exe ที่คาดหวัง
```

ทดสอบ Loader แบบไม่มีหน้าต่าง:

```powershell
# ต้องมีไฟล์ LotusBot.exe อยู่ในโฟลเดอร์เดียวกับ LotusLoader.exe
$env:LOTUS_TEST_LICENSE_FILE = "C:\\path\\to\\license.txt"
$env:LOTUS_TEST_LAUNCH = "0"
.\\LotusLoader.exe --selftest selftest_loader.txt
Get-Content selftest_loader.txt     # ต้องลงท้ายด้วย RESULT: PASS
```

ตัวแปรสภาพแวดล้อมที่ใช้ได้:

| ตัวแปร | ความหมาย |
|---|---|
| `LOTUS_TEST_LICENSE` / `LOTUS_TEST_LICENSE_FILE` | คีย์ลิขสิทธิ์สำหรับ selftest |
| `LOTUS_TEST_LAUNCH=0` | ไม่ต้องเปิดโปรแกรมหลักหลังล็อกอินสำเร็จ |
| `LOTUS_TEST_PAYLOAD_NAME` | เปลี่ยนชื่อไฟล์โปรแกรมหลักที่ใช้ทดสอบ |
| `LOTUS_PAYLOAD_URL` | ทับค่า `PAYLOAD_URL` ในตอนรัน |
| `LOTUS_PAYLOAD_SHA256` | ทับค่า `PAYLOAD_SHA256` ในตอนรัน |
| `LOTUS_SELFTEST_OUT` | ใช้ภายใน: ส่งต่อ path ผล selftest ไปยังตัวที่อัปเดตแล้ว |

---

## ตั้งค่า KeyAuth Dashboard (ทีละขั้นตอน)

1. **สมัคร/เข้าสู่ระบบ** ที่ <https://keyauth.cc> แล้วเลือกแพลน (Tester ใช้ทดสอบได้)
2. **Manage Apps → สร้างแอป** ตั้งชื่อแอป, จด **Owner ID** (Account Owner ID) และ **Application Name**
   - Application Secret **ไม่ต้องใช้** กับ KeyAuth 1.3 (SDK 1.3 ใช้แค่ App Name, Owner ID, Version, URL, Path) — อย่าใส่ Secret ลงในไคลเอนต์หรือ repo
3. **Settings → App Config**
   - `Application Version` ใส่ `1.0` (ต้องตรงกับ `KA_APP_VERSION` ใน `loader\\config.h` ทุกครั้งที่ออกเวอร์ชันใหม่)
   - `Auto-Update Download Link` ใส่ลิงก์ตรงไปยัง `LotusLoader.exe` เวอร์ชันใหม่ (เช่น GitHub Releases asset) — ใช้เมื่อ Dashboard แจ้ง `invalidver`
4. **Licenses → สร้างคีย์** (เช่น Expiry 30 วัน, จำนวน 1) แล้วคัดลอกคีย์เก็บไว้ให้ผู้ใช้ (อย่าแชร์คีย์ต่อสาธารณะ)
5. (ทางเลือก) **Users** ดูผู้ใช้ที่สมัครผ่าน Loader, **Sessions** ดูเซสชันที่ล็อกอินอยู่
6. **แก้ `loader\\config.h`** ให้ `KA_APP_NAME`, `KA_OWNER_ID`, `KA_APP_VERSION` ตรงกับข้อ 2–3 แล้ว build ใหม่ด้วย `loader\\build_loader.bat`

> แพลน Tester: เมนู Files / Variables / Webhooks / Rules / Subscriptions เป็นของแพลน Premium — ในโปรเจกต์นี้จึงไม่พึ่ง Files/Variables ของ KeyAuth แต่ใช้ **GitHub Releases** หรือไฟล์ข้าง Loader แทน

---

## การอัปเดตเวอร์ชัน (invalidver)

1. เปลี่ยน `KA_APP_VERSION` ใน `loader\\config.h` เป็นเวอร์ชันใหม่ (เช่น `1.1`) แล้ว build `LotusLoader.exe`
2. อัปโหลด `LotusLoader.exe` ตัวใหม่ขึ้น Releases แล้วนำลิงก์ตรง (เช่น `https://github.com/<owner>/<repo>/releases/latest/download/LotusLoader.exe`) ไปใส่ `Settings → App Config → Auto-Update Download Link`
3. เปลี่ยน `Application Version` ใน Dashboard เป็นเวอร์ชันเดียวกัน
4. เมื่อผู้ใช้เปิด Loader เก่า: Loader จะเช็กเวอร์ชันกับ API เองก่อน (`type=init`) เห็น `invalidver` → ดาวน์โหลดตัวใหม่ → เปลี่ยนชื่อไฟล์เดิมเป็น `.old` → วางไฟล์ใหม่ → เปิดตัวใหม่แล้วปิดตัวเก่า (ตัวใหม่จะลบ `.old` ให้เอง)
5. ถ้า Dashboard ยังไม่ได้ใส่ Download Link จะขึ้นข้อความไทยแจ้งว่ายังไม่ได้ตั้งค่า (ไม่ค้าง)

---

## การปล่อยไฟล์ LotusBot.exe ผ่าน GitHub Releases

Loader ดาวน์โหลด `LotusBot.exe` อัตโนมัติได้เมื่อตั้ง `PAYLOAD_URL` (ไม่ต้องใช้ KeyAuth Files):

1. สร้าง Release ใหม่ (เช่น tag `v1.0`) แล้วแนบไฟล์ `LotusBot.exe`
2. คัดลอกลิงก์ตรงของ asset: `https://github.com/<owner>/<repo>/releases/latest/download/LotusBot.exe`
3. ใส่ใน `loader\\config.h`:
   ```cpp
   #define PAYLOAD_URL L"https://github.com/<owner>/<repo>/releases/latest/download/LotusBot.exe"
   ```
   (หรือใส่ `PAYLOAD_SHA256` เป็น SHA-256 ของไฟล์เพื่อตรวจความถูกต้อง)
4. build Loader ใหม่ — ตอนรัน Loader จะเช็กขนาดไฟล์กับเซิร์ฟเวอร์ (HEAD) และดาวน์โหลดใหม่เมื่อขนาดไม่ตรง, ตรวจไฟล์ว่าเป็น PE และขนาดขั้นต่ำก่อนเปิด

> ถ้าไม่ตั้ง `PAYLOAD_URL` Loader จะเปิด `LotusBot.exe` ที่อยู่ในโฟลเดอร์เดียวกับ `LotusLoader.exe` (ตรวจไฟล์ก่อนเปิดเหมือนกัน)

---

## วิธีใช้ (แพ็กเกจพกพา)

วางไฟล์เหล่านี้ไว้ในโฟลเดอร์เดียวกัน:

```
LotusBot\\
├── LotusLoader.exe
├── LotusBot.exe
├── ข้อมูล.xlsx               (หรือ ข้อมูลรับที่ร้าน.xlsx)
├── address.ini
└── gui_prefs.json            (จะถูกสร้างอัตโนมัติ)
```

1. เปิด `LotusLoader.exe`
2. กรอก **คีย์ลิขสิทธิ์** แล้วกด "เข้าสู่ระบบด้วยคีย์ลิขสิทธิ์" (หรือใช้ชื่อผู้ใช้/รหัสผ่าน หรือสมัครสมาชิกด้วยคีย์)
3. Loader ตรวจสิทธิ์ → ตรวจ/ดาวน์โหลด `LotusBot.exe` → เปิดโปรแกรมหลักแล้วย่อตัวลง
4. ใช้งานใน GUI ของ LotusBot ตามปกติ
5. เมื่อปิด LotusBot หน้าต่าง Loader จะปิดตาม; ถ้าปิด Loader ระหว่างทำงานจะถามยืนยันก่อนปิดทั้งสองโปรแกรม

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
| J | 10 | วิธีรับสินค้า: `1` = ส่งทันที, `2` = ส่งวันถัดไป, `3` = แพ็กเกจเก่า/รับที่ร้าน, อื่น ๆ/ว่าง = ส่งวันถัดไป |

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

---

## English summary

**LotusBot** is a Thai-language, multi-account ordering bot for Lotuss built with Python (Tkinter + Playwright + openpyxl). It reads rows from an Excel workbook (columns A–J: login phone, product links, recipient name/phone/email, delivery slot, coupon code, store index, order id, delivery method), logs in to each account, fills the cart and address, picks the delivery slot and store, applies the account's coupon and Lotus coins through the site's own UI/API when applicable (never inflating cart quantity to reach a minimum), places the order, and writes the order id back to the workbook.

**LotusLoader.exe** is a Win32 x64 C++ launcher that authenticates the user with KeyAuth 1.3 (license key, username/password, or registration), detects `invalidver` with its own pre-flight request and self-updates from the dashboard's Auto-Update Download Link, runs anti-debug checks, verifies the payload (MZ header, minimum size, optional URL size check and SHA-256), launches `LotusBot.exe` from the same folder (or downloads it from `PAYLOAD_URL`), re-checks the session every 60 seconds, and stops the payload if the license becomes invalid.

KeyAuth 1.3 needs only App Name, Owner ID, Version, URL (`https://keyauth.win/api/1.3/`) and path — **the Application Secret is not used by the client** and must never be committed. Because the KeyAuth Tester plan does not include the Files/Variables features, the payload is distributed next to the loader or via GitHub Releases.

Build: `python -m nuitka --onefile ... app_gui.py` for the main program; `loader\\build_loader.bat` (VS2022 x64) for the loader. See the Thai sections above for the full walkthrough.


---

## ลิงก์ที่เกี่ยวข้อง

- Repository: <https://github.com/NretCx/lotus-bot>
- Project board (LotusBot Roadmap): <https://github.com/users/NretCx/projects/1>
- Releases (ไฟล์ `.exe` ที่ build แล้ว ถ้ามี): <https://github.com/NretCx/lotus-bot/releases>
