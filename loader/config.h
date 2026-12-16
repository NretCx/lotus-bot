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
#define KA_APP_VERSION  "1.0"
#endif
#ifndef KA_API_URL
#define KA_API_URL      "https://keyauth.win/api/1.3/"
#endif
#ifndef KA_PATH
#define KA_PATH         ""
#endif

// ---- Payload (the Python app that the loader starts after login) -----------
// The loader looks for LotusBot.exe in the SAME folder as LotusBotLoader.exe.
#ifndef PAYLOAD_EXE_NAME
#define PAYLOAD_EXE_NAME   L"LotusBot.exe"
#endif

// Optional: direct link to a newer LotusBot.exe (GitHub Release asset, your own
// server, ...). Leave empty ("") to use the LotusBot.exe that sits next to the
// loader. When set, the loader compares the remote file size with the local
// file and downloads/replaces LotusBot.exe only when they differ.
// Example: L"https://github.com/<user>/<repo>/releases/latest/download/LotusBot.exe"
#ifndef PAYLOAD_URL
#define PAYLOAD_URL        L""
#endif

// Optional: KeyAuth Dashboard -> Files -> file ID (needs a paid KeyAuth plan
// with the "File (download)" function enabled). Used only when PAYLOAD_URL is
// empty. Leave empty to disable.
#ifndef PAYLOAD_FILE_ID
#define PAYLOAD_FILE_ID    ""
#endif

// Optional: if non-empty, the downloaded/loaded payload's SHA-256 (lowercase
// hex) must match exactly, otherwise the loader refuses to start it.
#ifndef PAYLOAD_SHA256
#define PAYLOAD_SHA256     ""
#endif
