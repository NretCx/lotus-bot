#pragma once

// ============================================================================
//  LotusBot Loader - configuration
//  KeyAuth 1.3 API uses: App Name, Owner ID, Version, API URL, Path
//  (the Application Secret is NOT used by the 1.3 loader SDK)
//
//  Every setting below can be overridden at compile time with /DNAME=value
//  (used for testing, e.g. /DKA_APP_VERSION="0.9").
// ============================================================================

#ifndef KA_APP_NAME
#define KA_APP_NAME     "Pholwatp's Application"
#endif
#ifndef KA_OWNER_ID
#define KA_OWNER_ID     "pioqZKkj9z"
#endif
#ifndef KA_APP_VERSION
// Must match: KeyAuth Dashboard -> Settings -> App Config -> Application Version
#define KA_APP_VERSION  "1.5"
#endif
#ifndef KA_API_URL
#define KA_API_URL      "https://keyauth.win/api/1.3/"
#endif
#ifndef KA_PATH
#define KA_PATH         ""
#endif

// ---- Payload (server-side manifest: program + data files) ------------------
// After login the loader downloads the payload manifest and installs everything
// into  <Desktop>\LotusBotTH  (created automatically):
//   - LotusBot.exe                (mode "exe":  replaced whenever sha256 differs)
//   - data ไฟล์: ข้อมูล.xlsx, ข้อมูลรับที่ร้าน.xlsx, checkinfo.xlsx,
//     address.ini, อ่านก่อนใช้.txt   (mode "data": downloaded only when missing,
//     an existing file is never overwritten because it holds the user's data)
// Then it starts  <Desktop>\LotusBotTH\LotusBot.exe.
//
// The file is hosted in the GitHub repository (payload/ folder):
//   https://raw.githubusercontent.com/<user>/<repo>/main/payload/manifest.json
// manifest.json format:
//   { "version": "1.1",
//     "base_url": "https://raw.githubusercontent.com/<user>/<repo>/main/payload/",
//     "files": [ { "name": "LotusBot.exe", "sha256": "...", "size": 69810688, "mode": "exe" }, ... ] }
#ifndef PAYLOAD_EXE_NAME
#define PAYLOAD_EXE_NAME   L"LotusBot.exe"
#endif

#ifndef PAYLOAD_MANIFEST_URL
#define PAYLOAD_MANIFEST_URL L"https://raw.githubusercontent.com/NretCx/lotus-bot/main/payload/manifest.json"
#endif

// Optional extra check for LotusBot.exe (lowercase hex). The manifest already
// carries a sha256 per file; this is only an additional local override.
#ifndef PAYLOAD_SHA256
#define PAYLOAD_SHA256     ""
#endif
