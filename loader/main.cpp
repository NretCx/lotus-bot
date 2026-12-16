// ============================================================================
//  LotusBot Loader  (Win32 GUI, x64)
//  - KeyAuth 1.3 login (license key / username+password / register)
//  - Version check: "invalidver" -> download the new loader and replace itself
//  - Anti-debug watchdog (IsDebuggerPresent, PEB, NtQueryInformationProcess, tools)
//  - After login: verify session, download/refresh LotusBot.exe (optional URL),
//    start it, re-check the session every 60 s and stop the payload when the
//    session becomes invalid.
//  - "--selftest <file>" runs a windowless end-to-end check for build testing.
// ============================================================================

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include "auth.hpp"
#include "auth_guard.hpp"
#include "json.hpp"
#include "skStr.h"

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shellapi.h>
#include <urlmon.h>
#include <winhttp.h>
#include <bcrypt.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cwctype>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "anti_debug.h"
#include "config.h"

#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#pragma comment(lib, "comctl32.lib")

namespace {

// ---------------------------------------------------------------------------
//  Small string / path helpers
// ---------------------------------------------------------------------------

std::wstring widen_utf8(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), out.data(), n);
    return out;
}

std::string narrow_utf8(const std::wstring& s) {
    if (s.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring trim(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && (iswspace(s[a]) || s[a] == 0xFEFF)) ++a;
    while (b > a && iswspace(s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::wstring exe_path() {
    wchar_t buf[MAX_PATH * 4] = {};
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof(buf) / sizeof(buf[0]) - 1));
    return std::wstring(buf, n);
}

std::wstring exe_dir() {
    std::wstring p = exe_path();
    size_t pos = p.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"." : p.substr(0, pos);
}

std::wstring temp_dir() {
    wchar_t buf[MAX_PATH * 4] = {};
    DWORD n = GetTempPathW((DWORD)(sizeof(buf) / sizeof(buf[0])), buf);
    std::wstring t(buf, n);
    if (!t.empty() && t.back() == L'\\') t.pop_back();
    return t;
}

std::wstring temp_file(const wchar_t* prefix) {
    return temp_dir() + L"\\" + prefix + std::to_wstring(GetCurrentProcessId()) + L"_" +
           std::to_wstring((unsigned long long)GetTickCount64() & 0xFFFFF) + L".exe";
}

bool file_exists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

unsigned long long file_size(const std::wstring& p) {
    WIN32_FILE_ATTRIBUTE_DATA d{};
    if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d)) return 0;
    return ((unsigned long long)d.nFileSizeHigh << 32) | d.nFileSizeLow;
}

bool has_mz_header(const std::wstring& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    char mz[2] = {};
    f.read(mz, 2);
    return f && mz[0] == 'M' && mz[1] == 'Z';
}

std::wstring env_string(const wchar_t* name) {
    wchar_t buf[4096];
    DWORD n = GetEnvironmentVariableW(name, buf, 4095);
    if (n == 0 || n >= 4095) return L"";
    buf[n] = 0;
    return std::wstring(buf, n);
}

std::string read_text_file_utf8(const std::wstring& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return "";
    std::ostringstream ss;
    ss << f.rdbuf();
    std::string s = ss.str();
    if (s.size() >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF)
        s.erase(0, 3);
    // strip trailing newlines
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
}

std::string sha256_file_hex(const std::wstring& path) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return "";
    DWORD obj_len = 0, cb = 0, hash_len = 0;
    BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&obj_len, sizeof(obj_len), &cb, 0);
    BCryptGetProperty(alg, BCRYPT_HASH_LENGTH, (PUCHAR)&hash_len, sizeof(hash_len), &cb, 0);
    std::vector<UCHAR> obj(obj_len), hash(hash_len);
    BCRYPT_HASH_HANDLE h = nullptr;
    BCryptCreateHash(alg, &h, obj.data(), obj_len, nullptr, 0, 0);
    std::ifstream f(path, std::ios::binary);
    if (f) {
        std::vector<char> buf(1 << 16);
        while (f) {
            f.read(buf.data(), (std::streamsize)buf.size());
            std::streamsize got = f.gcount();
            if (got > 0) BCryptHashData(h, (PUCHAR)buf.data(), (ULONG)got, 0);
        }
    }
    BCryptFinishHash(h, hash.data(), hash_len, 0);
    BCryptDestroyHash(h);
    BCryptCloseAlgorithmProvider(alg, 0);
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (UCHAR c : hash) {
        out.push_back(hex[c >> 4]);
        out.push_back(hex[c & 15]);
    }
    return out;
}

// ---------------------------------------------------------------------------
//  Network helpers
// ---------------------------------------------------------------------------

bool http_content_length(const std::wstring& url, unsigned long long& len) {
    len = 0;
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {}, path[4096] = {};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 4095;
    if (!WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &uc)) return false;

    HINTERNET hSession = WinHttpOpen(L"LotusLoader/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;
    WinHttpSetTimeouts(hSession, 15000, 15000, 15000, 20000);
    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect));

    bool ok = false;
    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (hConnect) {
        DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"HEAD", path, nullptr, WINHTTP_NO_REFERER,
                                                WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (hRequest) {
            if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) &&
                WinHttpReceiveResponse(hRequest, nullptr)) {
                DWORD status = 0, sl = sizeof(status);
                WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &sl, WINHTTP_NO_HEADER_INDEX);
                wchar_t cl[64] = {};
                DWORD cl_len = sizeof(cl);
                if (status == 200 &&
                    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                                        cl, &cl_len, WINHTTP_NO_HEADER_INDEX)) {
                    len = _wcstoui64(cl, nullptr, 10);
                    ok = len > 0;
                }
            }
            WinHttpCloseHandle(hRequest);
        }
        WinHttpCloseHandle(hConnect);
    }
    WinHttpCloseHandle(hSession);
    return ok;
}

bool download_to_file(const std::wstring& url, const std::wstring& dest, std::wstring& err) {
    DeleteFileW(dest.c_str());
    HRESULT hr = URLDownloadToFileW(nullptr, url.c_str(), dest.c_str(), 0, nullptr);
    if (hr != S_OK || !file_exists(dest)) {
        wchar_t buf[64];
        wsprintfW(buf, L"0x%08X", (unsigned)hr);
        err = std::wstring(L"ดาวน์โหลดไฟล์ไม่สำเร็จ (") + buf + L")";
        return false;
    }
    return true;
}

std::string url_encode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back((char)c);
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        }
    }
    return out;
}

bool http_post(const std::wstring& url, const std::string& body, std::string& response) {
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {}, path[4096] = {};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 4095;
    if (!WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &uc)) return false;

    HINTERNET hSession = WinHttpOpen(L"LotusLoader/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;
    WinHttpSetTimeouts(hSession, 15000, 15000, 15000, 20000);

    bool ok = false;
    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (hConnect) {
        DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", path, nullptr, WINHTTP_NO_REFERER,
                                                WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (hRequest) {
            const wchar_t* hdr = L"Content-Type: application/x-www-form-urlencoded\r\n";
            if (WinHttpSendRequest(hRequest, hdr, (DWORD)-1L, (LPVOID)body.data(), (DWORD)body.size(),
                                   (DWORD)body.size(), 0) &&
                WinHttpReceiveResponse(hRequest, nullptr)) {
                DWORD status = 0, sl = sizeof(status);
                WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &sl, WINHTTP_NO_HEADER_INDEX);
                if (status == 200) {
                    DWORD avail = 0;
                    while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                        std::string chunk(avail, '\0');
                        DWORD got = 0;
                        if (!WinHttpReadData(hRequest, chunk.data(), avail, &got) || got == 0) break;
                        response.append(chunk.data(), got);
                        if (response.size() > 65536) break;
                    }
                    ok = !response.empty();
                }
            }
            WinHttpCloseHandle(hRequest);
        }
        WinHttpCloseHandle(hConnect);
    }
    WinHttpCloseHandle(hSession);
    return ok;
}

// Pre-flight the version check ourselves: the stock KeyAuth 1.3 SDK shows a
// blocking MessageBox and calls exit(0) when it sees "invalidver", which makes
// it impossible for the loader to download and replace itself. Asking the API
// first lets us handle the update inside our own UI.
bool preflight_invalid_version(std::wstring& download_link) {
    std::string name = skCrypt(KA_APP_NAME).decrypt();
    std::string ownerid = skCrypt(KA_OWNER_ID).decrypt();
    std::string version = skCrypt(KA_APP_VERSION).decrypt();
    std::string url = skCrypt(KA_API_URL).decrypt();
    std::string body = "type=init&ver=" + url_encode(version) + "&name=" + url_encode(name) +
                       "&ownerid=" + url_encode(ownerid);
    std::string resp;
    bool is_invalid = false;
    if (http_post(widen_utf8(url), body, resp)) {
        try {
            auto j = nlohmann::json::parse(resp);
            if (j.contains("message") && j["message"].is_string() &&
                j["message"].get<std::string>() == "invalidver") {
                is_invalid = true;
                if (j.contains("download") && j["download"].is_string()) {
                    download_link = widen_utf8(j["download"].get<std::string>());
                }
            }
        } catch (...) {
            // not JSON / unexpected reply: let the SDK handle the init normally
        }
    }
    if (!name.empty()) SecureZeroMemory(name.data(), name.size());
    if (!ownerid.empty()) SecureZeroMemory(ownerid.data(), ownerid.size());
    if (!version.empty()) SecureZeroMemory(version.data(), version.size());
    if (!url.empty()) SecureZeroMemory(url.data(), url.size());
    return is_invalid;
}

// ---------------------------------------------------------------------------
//  KeyAuth state
// ---------------------------------------------------------------------------

std::unique_ptr<KeyAuth::api> g_app;
std::atomic<bool> g_session_lost{false};
HANDLE g_payload = nullptr;
std::mutex g_payload_mutex;
std::atomic<bool> g_worker_busy{false};
std::wstring g_update_link;  // from the pre-flight "invalidver" reply

std::wstring payload_url() {
    // Test/deployment override: LOTUS_PAYLOAD_URL, otherwise the value in config.h
    std::wstring env = env_string(L"LOTUS_PAYLOAD_URL");
    if (!env.empty()) return env;
    return PAYLOAD_URL;
}

std::wstring map_auth_message(const std::string& raw) {
    const std::wstring msg = widen_utf8(raw);
    std::wstring lower = msg;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](wchar_t c) { return (wchar_t)towlower(c); });
    if (lower.find(L"invalid license") != std::wstring::npos)
        return L"คีย์ลิขสิทธิ์ไม่ถูกต้อง หรือหมดอายุแล้ว";
    if (lower.find(L"already used") != std::wstring::npos || lower.find(L"hardware") != std::wstring::npos ||
        lower.find(L"hwid") != std::wstring::npos)
        return L"คีย์ลิขสิทธิ์นี้ถูกใช้งานกับเครื่องอื่นไปแล้ว";
    if (lower.find(L"invalid username") != std::wstring::npos || lower.find(L"invalid password") != std::wstring::npos ||
        lower.find(L"incorrect") != std::wstring::npos)
        return L"ชื่อผู้ใช้หรือรหัสผ่านไม่ถูกต้อง";
    if (lower.find(L"username taken") != std::wstring::npos || lower.find(L"already exists") != std::wstring::npos ||
        lower.find(L"username exists") != std::wstring::npos)
        return L"ชื่อผู้ใช้นี้มีคนใช้แล้ว";
    if (msg.empty()) return L"ไม่ทราบสาเหตุ";
    return msg;
}

bool init_keyauth(int& init_state, std::wstring& err) {
    // init_state: 0 = ok, 1 = invalidver, -1 = error
    init_state = -1;

    // Check the version ourselves first so an outdated loader can update
    // itself (the SDK's own invalidver branch just shows a MessageBox and
    // calls exit, which bypasses our download/self-replace code).
    std::wstring dl;
    if (preflight_invalid_version(dl)) {
        g_update_link = dl;
        init_state = 1;
        err = L"พบโปรแกรมเวอร์ชันใหม่กว่าที่ติดตั้งอยู่";
        return false;
    }

    std::string name = skCrypt(KA_APP_NAME).decrypt();
    std::string ownerid = skCrypt(KA_OWNER_ID).decrypt();
    std::string version = skCrypt(KA_APP_VERSION).decrypt();
    std::string url = skCrypt(KA_API_URL).decrypt();
    std::string path = skCrypt(KA_PATH).decrypt();

    g_app = std::make_unique<KeyAuth::api>(name, ownerid, version, url, path);
    g_app->enable_secure_strings();
    for (std::string* s : {&name, &ownerid, &version, &url, &path}) {
        if (!s->empty()) SecureZeroMemory(s->data(), s->size());
        s->clear();
    }

    g_app->init();
    if (g_app->response.success) {
        init_state = 0;
        return true;
    }
    if (g_app->response.message == "invalidver") {
        init_state = 1;
        err = L"พบโปรแกรมเวอร์ชันใหม่กว่าที่ติดตั้งอยู่";
        return false;
    }
    err = L"เชื่อมต่อเซิร์ฟเวอร์ยืนยันสิทธิ์ไม่สำเร็จ: " + map_auth_message(g_app->response.message);
    return false;
}

bool login_with(int mode, const std::wstring& license_key, const std::wstring& username,
                const std::wstring& password, std::wstring& err) {
    // mode: 0 = license key, 1 = username + password, 2 = register (username + password + license)
    if (mode == 0) {
        std::string key = narrow_utf8(license_key);
        g_app->license(key, "");
        SecureZeroMemory(key.data(), key.size());
    } else if (mode == 1) {
        std::string u = narrow_utf8(username), p = narrow_utf8(password);
        g_app->login(u, p, "");
        SecureZeroMemory(u.data(), u.size());
        SecureZeroMemory(p.data(), p.size());
    } else {
        std::string u = narrow_utf8(username), p = narrow_utf8(password), key = narrow_utf8(license_key);
        g_app->regstr(u, p, key);
        SecureZeroMemory(u.data(), u.size());
        SecureZeroMemory(p.data(), p.size());
        SecureZeroMemory(key.data(), key.size());
    }
    if (!g_app->response.success) {
        err = L"เข้าสู่ระบบไม่สำเร็จ: " + map_auth_message(g_app->response.message);
        return false;
    }
    if (!checkAuthenticated(*g_app)) {
        err = L"ยืนยันสิทธิ์หลังเข้าสู่ระบบไม่สำเร็จ: " + map_auth_message(g_app->response.message);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
//  Payload handling (LotusBot.exe)
// ---------------------------------------------------------------------------

using StatusFn = void (*)(const wchar_t*);

bool ensure_payload(const std::wstring& file_name_in, std::wstring& out_path, std::wstring& err, StatusFn status) {
    // A test build can choose another file name with LOTUS_TEST_PAYLOAD_NAME.
    std::wstring file_name = env_string(L"LOTUS_TEST_PAYLOAD_NAME");
    if (file_name.empty()) file_name = file_name_in;
    out_path = exe_dir() + L"\\" + file_name;

    const std::wstring url = payload_url();
    if (!url.empty()) {
        unsigned long long remote_len = 0;
        const bool known_remote = http_content_length(url, remote_len);
        const bool local_ok = file_exists(out_path) && has_mz_header(out_path) && file_size(out_path) > 512 * 1024;
        if (local_ok && known_remote && file_size(out_path) == remote_len) {
            // already up to date
        } else {
            if (status) status(L"กำลังดาวน์โหลดโปรแกรม...");
            const std::wstring tmp = temp_file(L"LotusBot_payload_");
            if (!download_to_file(url, tmp, err)) {
                DeleteFileW(tmp.c_str());
                return false;
            }
            if (!has_mz_header(tmp) || file_size(tmp) < 256 * 1024) {
                DeleteFileW(tmp.c_str());
                err = L"ไฟล์โปรแกรมที่ดาวน์โหลดมาไม่ถูกต้อง";
                return false;
            }
            if (!MoveFileExW(tmp.c_str(), out_path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                DeleteFileW(tmp.c_str());
                err = L"บันทึกไฟล์ " + file_name + L" ไม่สำเร็จ (ปิดโปรแกรมที่เปิดอยู่ หรือย้ายโฟลเดอร์ไปไว้ที่ที่เขียนไฟล์ได้)";
                return false;
            }
        }
    } else if (std::string(PAYLOAD_FILE_ID).size() > 0) {
        // KeyAuth Dashboard -> Files (needs the "File (download)" function enabled).
        if (status) status(L"กำลังดาวน์โหลดโปรแกรมจาก KeyAuth...");
        auto bytes = g_app->download(std::string(PAYLOAD_FILE_ID));
        if (bytes.size() > 1024 && bytes[0] == 'M' && bytes[1] == 'Z') {
            const std::wstring tmp = temp_file(L"LotusBot_payload_");
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            f.write(reinterpret_cast<const char*>(bytes.data()), (std::streamsize)bytes.size());
            f.close();
            if (!MoveFileExW(tmp.c_str(), out_path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                DeleteFileW(tmp.c_str());
                err = L"บันทึกไฟล์ " + file_name + L" ไม่สำเร็จ (ปิดโปรแกรมที่เปิดอยู่)";
                return false;
            }
        } else if (g_app->response.message.size() > 0 && bytes.empty() && !g_app->response.success) {
            err = L"ดาวน์โหลดโปรแกรมจาก KeyAuth ไม่สำเร็จ: " + map_auth_message(g_app->response.message);
            return false;
        }
    }

    if (!file_exists(out_path)) {
        err = L"ไม่พบไฟล์ " + file_name + L" ในโฟลเดอร์เดียวกับ Loader\n"
              L"กรุณาวางไฟล์โปรแกรมไว้ข้างกัน หรือตั้งค่า PAYLOAD_URL ใน config.h";
        return false;
    }
    if (!has_mz_header(out_path)) {
        err = L"ไฟล์ " + file_name + L" ไม่ใช่โปรแกรม (.exe) ที่ถูกต้อง";
        return false;
    }
    const std::wstring want_sha = env_string(L"LOTUS_PAYLOAD_SHA256").empty()
                                      ? std::wstring(L"" PAYLOAD_SHA256)
                                      : env_string(L"LOTUS_PAYLOAD_SHA256");
    if (!want_sha.empty()) {
        std::wstring got = widen_utf8(sha256_file_hex(out_path));
        std::wstring want = want_sha;
        std::transform(want.begin(), want.end(), want.begin(), [](wchar_t c) { return (wchar_t)towlower(c); });
        if (got != want) {
            err = L"ไฟล์โปรแกรมไม่ตรงกับเวอร์ชันที่กำหนด (SHA-256 ไม่ตรงกัน)";
            return false;
        }
    }
    return true;
}

HANDLE launch_payload(const std::wstring& path, std::wstring& err) {
    std::wstring cmd = L"\"" + path + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring cwd = exe_dir();
    if (!CreateProcessW(path.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, cwd.c_str(), &si, &pi)) {
        wchar_t buf[32];
        wsprintfW(buf, L"%lu", GetLastError());
        err = std::wstring(L"เปิดโปรแกรมไม่สำเร็จ (รหัส ") + buf + L")";
        return nullptr;
    }
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

// Replace the running loader exe with the freshly downloaded one and restart.
bool apply_self_update(const std::wstring& new_exe, std::wstring& err) {
    const std::wstring cur = exe_path();
    const std::wstring old = cur + L".old";
    DeleteFileW(old.c_str());

    // Windows allows renaming a running executable on the same volume.
    if (!MoveFileExW(cur.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        err = L"อัปเดตตัวเองไม่สำเร็จ: เปลี่ยนชื่อไฟล์เดิมไม่ได้ (รันจากโฟลเดอร์ที่เขียนไฟล์ได้ เช่น Desktop)";
        return false;
    }
    if (!MoveFileExW(new_exe.c_str(), cur.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExW(old.c_str(), cur.c_str(), MOVEFILE_REPLACE_EXISTING);
        err = L"อัปเดตตัวเองไม่สำเร็จ: วางไฟล์ใหม่ไม่ได้";
        return false;
    }

    // Keep selftest arguments when we are running under --selftest.
    std::wstring cmd = L"\"" + cur + L"\"";
    const std::wstring st_out = env_string(L"LOTUS_SELFTEST_OUT");
    if (!st_out.empty()) cmd += L" \"--selftest\" \"" + st_out + L"\"";

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(cur.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, exe_dir().c_str(), &si, &pi)) {
        err = L"อัปเดตแล้ว แต่เปิดโปรแกรมเวอร์ชันใหม่ไม่สำเร็จ";
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool handle_invalid_version(std::wstring& err) {
    if (g_update_link.empty()) {
        err = L"โปรแกรมเวอร์ชันในเครื่องไม่ตรงกับเซิร์ฟเวอร์ และยังไม่ได้ตั้งค่า "
              L"Auto-Update Download Link ในหน้า Settings ของ KeyAuth";
        return false;
    }
    const std::wstring url = g_update_link;
    if (url.rfind(L"http://", 0) != 0 && url.rfind(L"https://", 0) != 0) {
        err = L"Auto-Update Download Link ในหน้า Settings ของ KeyAuth ไม่ใช่ลิงก์ http/https ที่ถูกต้อง";
        return false;
    }
    const std::wstring tmp = temp_file(L"LotusLoader_update_");
    if (!download_to_file(url, tmp, err)) return false;
    if (!has_mz_header(tmp) || file_size(tmp) < 200 * 1024) {
        DeleteFileW(tmp.c_str());
        err = L"ไฟล์อัปเดตที่ดาวน์โหลดมาไม่ถูกต้อง";
        return false;
    }
    return apply_self_update(tmp, err);
}

// ---------------------------------------------------------------------------
//  UI
// ---------------------------------------------------------------------------

constexpr UINT WM_APP_STATUS = WM_APP + 1;  // lparam = new wchar_t* (owned by UI)
constexpr UINT WM_APP_ERROR = WM_APP + 2;
constexpr UINT WM_APP_OK = WM_APP + 3;
constexpr UINT WM_APP_PAYLOAD_EXIT = WM_APP + 4;
constexpr UINT WM_APP_SESSION_LOST = WM_APP + 5;

constexpr int IDC_LICENSE = 101;
constexpr int IDC_BTN_KEY = 102;
constexpr int IDC_USER = 103;
constexpr int IDC_PASS = 104;
constexpr int IDC_BTN_LOGIN = 105;
constexpr int IDC_BTN_REG = 106;
constexpr int IDC_STATUS = 107;
constexpr int IDC_PROGRESS = 108;

HINSTANCE g_inst = nullptr;
HWND g_hwnd = nullptr, g_license = nullptr, g_user = nullptr, g_pass = nullptr;
HWND g_btnKey = nullptr, g_btnLogin = nullptr, g_btnReg = nullptr;
HWND g_status = nullptr, g_progress = nullptr, g_title = nullptr, g_sub = nullptr, g_or = nullptr;
HWND g_lblKey = nullptr, g_lblUser = nullptr, g_lblPass = nullptr, g_lblHint = nullptr;
HFONT g_fTitle = nullptr, g_fSub = nullptr, g_fLabel = nullptr, g_fEdit = nullptr, g_fKeyBtn = nullptr, g_fSmallBtn = nullptr, g_fStatus = nullptr, g_fHint = nullptr;
HBRUSH g_bg = nullptr;
int g_dpi = 96;
bool g_busy = false;

COLORREF kBlue = RGB(11, 78, 162);
COLORREF kText = RGB(31, 41, 55);
COLORREF kMuted = RGB(91, 101, 115);

int S(int v) { return MulDiv(v, g_dpi, 96); }

void post_msg(UINT msg, const std::wstring& text) {
    auto* copy = new wchar_t[text.size() + 1];
    wcscpy_s(copy, text.size() + 1, text.c_str());
    if (!PostMessageW(g_hwnd, msg, 0, reinterpret_cast<LPARAM>(copy))) delete[] copy;
}

void set_status_ui(const std::wstring& text) { SetWindowTextW(g_status, text.c_str()); }

void set_busy_ui(bool busy) {
    g_busy = busy;
    for (HWND h : {g_license, g_user, g_pass, g_btnKey, g_btnLogin, g_btnReg}) EnableWindow(h, !busy);
    SendMessageW(g_progress, PBM_SETMARQUEE, busy ? TRUE : FALSE, 0);
}

LRESULT CALLBACK edit_subclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR) {
    if (msg == WM_KEYDOWN && wparam == VK_RETURN) {
        const int id = GetDlgCtrlID(hwnd);
        const int button = (id == IDC_LICENSE) ? IDC_BTN_KEY : IDC_BTN_LOGIN;
        PostMessageW(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(button, BN_CLICKED), 0);
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wparam, lparam);
}

// ---------------------------------------------------------------------------
//  Worker threads
// ---------------------------------------------------------------------------

void worker_thread(int mode, std::wstring license_key, std::wstring username, std::wstring password) {
    g_worker_busy = true;
    auto finish_error = [](const std::wstring& msg) {
        post_msg(WM_APP_ERROR, msg);
        g_worker_busy = false;
    };

    int init_state = -1;
    std::wstring err;
    if (!init_keyauth(init_state, err)) {
        if (init_state == 1) {
            post_msg(WM_APP_STATUS, L"พบเวอร์ชันใหม่ กำลังอัปเดตโปรแกรม...");
            if (handle_invalid_version(err)) {
                // The updated loader has been started; this old process exits.
                ExitProcess(0);
            }
            finish_error(err);
            return;
        }
        KeyAuth::api::init_fail_delay();
        finish_error(err);
        return;
    }

    post_msg(WM_APP_STATUS, L"กำลังตรวจสอบสิทธิ์การใช้งาน...");
    if (!login_with(mode, license_key, username, password, err)) {
        SecureZeroMemory(password.data(), password.size() * sizeof(wchar_t));
        SecureZeroMemory(license_key.data(), license_key.size() * sizeof(wchar_t));
        finish_error(err);
        return;
    }
    SecureZeroMemory(password.data(), password.size() * sizeof(wchar_t));
    SecureZeroMemory(license_key.data(), license_key.size() * sizeof(wchar_t));

    post_msg(WM_APP_STATUS, L"เข้าสู่ระบบสำเร็จ กำลังตรวจสอบไฟล์โปรแกรม...");
    std::wstring payload;
    if (!ensure_payload(PAYLOAD_EXE_NAME, payload, err, [](const wchar_t* s) { post_msg(WM_APP_STATUS, s); })) {
        finish_error(err);
        return;
    }

    post_msg(WM_APP_STATUS, L"กำลังเปิดโปรแกรม...");
    HANDLE proc = launch_payload(payload, err);
    if (!proc) {
        finish_error(err);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(g_payload_mutex);
        g_payload = proc;
    }
    g_worker_busy = false;
    post_msg(WM_APP_OK, L"");
    return;
}

void monitor_thread() {
    // Re-check the KeyAuth session every 60 s while the payload is running.
    for (;;) {
        HANDLE payload = nullptr;
        {
            std::lock_guard<std::mutex> lock(g_payload_mutex);
            payload = g_payload;
        }
        if (!payload || g_session_lost) return;
        DWORD w = WaitForSingleObject(payload, 60000);
        if (g_session_lost) return;
        if (w == WAIT_OBJECT_0) {
            // The user closed LotusBot: close the loader too instead of
            // leaving it minimized forever.
            {
                std::lock_guard<std::mutex> lock(g_payload_mutex);
                if (g_payload) {
                    CloseHandle(g_payload);
                    g_payload = nullptr;
                }
            }
            PostMessageW(g_hwnd, WM_APP_PAYLOAD_EXIT, 0, 0);
            return;
        }
        if (!g_app) return;
        g_app->check();
        if (!g_app->response.success || !g_app->authenticated()) {
            g_session_lost = true;
            {
                std::lock_guard<std::mutex> lock(g_payload_mutex);
                if (g_payload) TerminateProcess(g_payload, 1);
            }
            PostMessageW(g_hwnd, WM_APP_SESSION_LOST, 0, 0);
            return;
        }
    }
}

void on_click(int mode) {
    if (g_busy) return;
    wchar_t lic[512] = {}, user[256] = {}, pass[256] = {};
    GetWindowTextW(g_license, lic, 511);
    GetWindowTextW(g_user, user, 255);
    GetWindowTextW(g_pass, pass, 255);
    std::wstring license_key = trim(lic);
    std::wstring username = trim(user);
    std::wstring password = trim(pass);
    SecureZeroMemory(pass, sizeof(pass));

    if (mode == 0 && license_key.empty()) {
        set_status_ui(L"กรุณาใส่คีย์ลิขสิทธิ์ก่อนครับ");
        SetFocus(g_license);
        return;
    }
    if (mode == 1 && (username.empty() || password.empty())) {
        set_status_ui(L"กรุณาใส่ชื่อผู้ใช้และรหัสผ่านก่อนครับ");
        SetFocus(username.empty() ? g_user : g_pass);
        return;
    }
    if (mode == 2 && (license_key.empty() || username.empty() || password.empty() || username.size() < 4)) {
        set_status_ui(L"สมัครสมาชิกต้องกรอกคีย์ลิขสิทธิ์ ชื่อผู้ใช้ (4 ตัวขึ้นไป) และรหัสผ่านให้ครบครับ");
        return;
    }
    set_busy_ui(true);
    set_status_ui(L"กำลังเชื่อมต่อเซิร์ฟเวอร์...");
    std::thread(worker_thread, mode, license_key, username, password).detach();
}

void paint_centered_line(HDC dc, const std::wstring& text, COLORREF color, HFONT font, int x, int y, int w, int h) {
    SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    RECT rc{x, y, x + w, y + h};
    DrawTextW(dc, text.c_str(), (int)text.size(), &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
    case WM_CREATE: {
        g_hwnd = hwnd;
        HDC dc = GetDC(hwnd);
        g_dpi = GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(hwnd, dc);
        if (g_dpi < 96) g_dpi = 96;
        g_bg = CreateSolidBrush(RGB(255, 255, 255));

        auto make_font = [](int pt, int weight) {
            return CreateFontW(-MulDiv(pt, g_dpi, 72), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, VARIABLE_PITCH,
                               L"Leelawadee UI");
        };
        g_fTitle = make_font(21, FW_BOLD);
        g_fSub = make_font(12, FW_NORMAL);
        g_fLabel = make_font(12, FW_NORMAL);
        g_fEdit = make_font(14, FW_NORMAL);
        g_fKeyBtn = make_font(15, FW_BOLD);
        g_fSmallBtn = make_font(11, FW_NORMAL);
        g_fStatus = make_font(11, FW_NORMAL);
        g_fHint = make_font(9, FW_NORMAL);

        auto label = [&](const wchar_t* text, int x, int y, int w, int h) {
            HWND c = CreateWindowExW(0, L"STATIC", text, WS_CHILD | WS_VISIBLE | SS_LEFT, S(x), S(y), S(w), S(h), hwnd, nullptr, g_inst, nullptr);
            SendMessageW(c, WM_SETFONT, (WPARAM)g_fLabel, TRUE);
            return c;
        };
        auto button = [&](const wchar_t* text, int id, int x, int y, int w, int h) {
            HWND c = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, S(x), S(y), S(w), S(h), hwnd, (HMENU)(INT_PTR)id, g_inst, nullptr);
            return c;
        };

        g_title = label(L"LotusBot", 28, 18, 464, 34);
        SendMessageW(g_title, WM_SETFONT, (WPARAM)g_fTitle, TRUE);
        g_sub = label(L"โปรแกรมช่วยสั่งสินค้าโลตัส — กรุณาเข้าสู่ระบบก่อนใช้งาน", 28, 54, 484, 24);
        SendMessageW(g_sub, WM_SETFONT, (WPARAM)g_fSub, TRUE);

        g_lblKey = label(L"คีย์ลิขสิทธิ์ (License Key)", 28, 92, 484, 22);
        g_license = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_LEFT,
                                    S(28), S(116), S(484), S(34), hwnd, (HMENU)(INT_PTR)IDC_LICENSE, g_inst, nullptr);
        SendMessageW(g_license, WM_SETFONT, (WPARAM)g_fEdit, TRUE);
        SetWindowSubclass(g_license, edit_subclass, 1, 0);
        SendMessageW(g_license, EM_SETCUEBANNER, TRUE, (LPARAM)L"กรอกคีย์ที่ได้รับ เช่น KEYAUTH-XXXXX-XXXX-XXXX-XXXX");

        g_btnKey = button(L"เข้าสู่ระบบด้วยคีย์ลิขสิทธิ์", IDC_BTN_KEY, 28, 160, 484, 42);
        SendMessageW(g_btnKey, WM_SETFONT, (WPARAM)g_fKeyBtn, TRUE);

        g_or = label(L"หรือใช้บัญชีชื่อผู้ใช้ (สำหรับผู้ที่สมัครสมาชิกไว้แล้ว)", 28, 214, 484, 20);
        SendMessageW(g_or, WM_SETFONT, (WPARAM)g_fLabel, TRUE);

        g_lblUser = label(L"ชื่อผู้ใช้", 28, 246, 84, 28);
        g_user = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                 S(116), S(242), S(396), S(32), hwnd, (HMENU)(INT_PTR)IDC_USER, g_inst, nullptr);
        SendMessageW(g_user, WM_SETFONT, (WPARAM)g_fEdit, TRUE);
        SetWindowSubclass(g_user, edit_subclass, 2, 0);

        g_lblPass = label(L"รหัสผ่าน", 28, 284, 84, 28);
        g_pass = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_PASSWORD,
                                 S(116), S(280), S(396), S(32), hwnd, (HMENU)(INT_PTR)IDC_PASS, g_inst, nullptr);
        SendMessageW(g_pass, WM_SETFONT, (WPARAM)g_fEdit, TRUE);
        SetWindowSubclass(g_pass, edit_subclass, 3, 0);

        g_btnLogin = button(L"เข้าสู่ระบบ", IDC_BTN_LOGIN, 28, 320, 232, 36);
        SendMessageW(g_btnLogin, WM_SETFONT, (WPARAM)g_fSmallBtn, TRUE);
        g_btnReg = button(L"สมัครสมาชิก (ใช้คีย์ด้านบน)", IDC_BTN_REG, 268, 320, 244, 36);
        SendMessageW(g_btnReg, WM_SETFONT, (WPARAM)g_fSmallBtn, TRUE);

        g_status = CreateWindowExW(0, L"STATIC", L"พร้อมทำงาน", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                                   S(28), S(366), S(484), S(34), hwnd, (HMENU)(INT_PTR)IDC_STATUS, g_inst, nullptr);
        SendMessageW(g_status, WM_SETFONT, (WPARAM)g_fStatus, TRUE);

        g_progress = CreateWindowExW(0, PROGRESS_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | PBS_MARQUEE,
                                     S(28), S(404), S(484), S(12), hwnd, (HMENU)(INT_PTR)IDC_PROGRESS, g_inst, nullptr);
        SendMessageW(g_progress, PBM_SETMARQUEE, FALSE, 0);
        SendMessageW(g_progress, PBM_SETBARCOLOR, 0, kBlue);

        g_lblHint = label(L"Loader ไม่เก็บรหัสผ่านของคุณ · ต้องมีอินเทอร์เน็ตเพื่อตรวจสอบสิทธิ์", 28, 424, 484, 18);
        SendMessageW(g_lblHint, WM_SETFONT, (WPARAM)g_fHint, TRUE);

        SetFocus(g_license);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wparam;
        HWND ctl = (HWND)lparam;
        SetBkColor(dc, RGB(255, 255, 255));
        if (ctl == g_title) SetTextColor(dc, kBlue);
        else if (ctl == g_status) SetTextColor(dc, kText);
        else if (ctl == g_lblHint || ctl == g_or) SetTextColor(dc, kMuted);
        else SetTextColor(dc, kText);
        return (INT_PTR)g_bg;
    }
    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)wparam;
        SetBkColor(dc, RGB(255, 255, 255));
        SetTextColor(dc, kText);
        return (INT_PTR)g_bg;
    }
    case WM_COMMAND: {
        const int id = LOWORD(wparam);
        if (HIWORD(wparam) == BN_CLICKED) {
            if (id == IDC_BTN_KEY) on_click(0);
            else if (id == IDC_BTN_LOGIN) on_click(1);
            else if (id == IDC_BTN_REG) on_click(2);
            else if (id == IDCANCEL) PostMessageW(hwnd, WM_CLOSE, 0, 0);
        }
        return 0;
    }
    case WM_APP_STATUS: {
        auto* text = reinterpret_cast<wchar_t*>(lparam);
        if (text) {
            set_status_ui(text);
            delete[] text;
        }
        return 0;
    }
    case WM_APP_ERROR: {
        auto* text = reinterpret_cast<wchar_t*>(lparam);
        std::wstring msg = text ? text : L"";
        delete[] text;
        set_busy_ui(false);
        set_status_ui(L"ไม่สำเร็จ — " + msg);
        MessageBoxW(hwnd, msg.c_str(), L"LotusBot Loader", MB_OK | MB_ICONERROR);
        return 0;
    }
    case WM_APP_OK: {
        set_busy_ui(false);
        set_status_ui(L"โปรแกรมทำงานอยู่ — กรุณาอย่าปิดหน้าต่างนี้");
        SetWindowTextW(hwnd, L"LotusBot Loader — กำลังทำงาน");
        for (HWND h : {g_license, g_user, g_pass, g_btnKey, g_btnLogin, g_btnReg}) EnableWindow(h, FALSE);
        // keep the loader alive for the session watchdog, but get it out of the way
        ShowWindow(hwnd, SW_MINIMIZE);
        std::thread(monitor_thread).detach();
        return 0;
    }
    case WM_APP_PAYLOAD_EXIT: {
        DestroyWindow(hwnd);
        return 0;
    }
    case WM_APP_SESSION_LOST: {
        ShowWindow(hwnd, SW_RESTORE);
        set_status_ui(L"สิทธิ์การใช้งานสิ้นสุดลง — โปรแกรมถูกปิด");
        MessageBoxW(hwnd, L"สิทธิ์การใช้งานของคุณหมดอายุหรือถูกยกเลิก กรุณาเข้าสู่ระบบใหม่", L"LotusBot Loader", MB_OK | MB_ICONWARNING);
        DestroyWindow(hwnd);
        return 0;
    }
    case WM_CLOSE: {
        HANDLE payload = nullptr;
        {
            std::lock_guard<std::mutex> lock(g_payload_mutex);
            payload = g_payload;
        }
        if (payload) {
            const int r = MessageBoxW(hwnd, L"โปรแกรมกำลังทำงานอยู่ ต้องการปิดทั้ง Loader และโปรแกรมหรือไม่?", L"LotusBot Loader", MB_YESNO | MB_ICONQUESTION);
            if (r != IDYES) return 0;
            TerminateProcess(payload, 0);
        }
        DestroyWindow(hwnd);
        return 0;
    }
    case WM_DESTROY: {
        {
            std::lock_guard<std::mutex> lock(g_payload_mutex);
            if (g_payload) {
                CloseHandle(g_payload);
                g_payload = nullptr;
            }
        }
        PostQuitMessage(0);
        return 0;
    }
    case WM_DPICHANGED:
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

int run_gui() {
    // A self-update leaves "<loader>.exe.old" (the old running file) behind
    // until that process has fully exited. Retry deleting it in the background.
    std::thread([]() {
        const std::wstring old = exe_path() + L".old";
        for (int i = 0; i < 150; ++i) {
            if (DeleteFileW(old.c_str()) || !file_exists(old)) return;
            Sleep(100);
        }
    }).detach();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = g_inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(g_inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = LoadIconW(g_inst, MAKEINTRESOURCEW(1));
    wc.hbrBackground = (HBRUSH)GetStockObject(WHITE_BRUSH);
    wc.lpszClassName = L"LotusBotLoaderWnd";
    RegisterClassExW(&wc);

    HDC screen = GetDC(nullptr);
    g_dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(nullptr, screen);
    if (g_dpi < 96) g_dpi = 96;

    RECT rc{0, 0, S(540), S(456)};
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRectEx(&rc, style, FALSE, 0);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"LotusBot Loader", style, CW_USEDEFAULT, CW_USEDEFAULT,
                                rc.right - rc.left, rc.bottom - rc.top, nullptr, nullptr, g_inst, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return (int)msg.wParam;
}

// ---------------------------------------------------------------------------
//  Self-test (windowless, used to verify the build on the build machine)
// ---------------------------------------------------------------------------

void write_log(const std::wstring& path, const std::wstring& text) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    std::string utf8 = narrow_utf8(text);
    f.write(utf8.data(), (std::streamsize)utf8.size());
}

int run_selftest(const std::wstring& out_path) {
    std::wstring log;
    auto add = [&](const std::wstring& line) {
        log += line + L"\n";
        write_log(out_path, log);
    };
    add(L"LotusBot Loader selftest");
    add(L"exe: " + exe_path());
    add(L"payload url source: " + std::wstring(payload_url().empty() ? L"(empty - local file)" : L"(configured)"));

    std::wstring reason;
    add(std::wstring(L"anti-debug: ") + (guard::detected(&reason) ? (L"DETECTED " + reason) : L"clean"));

    int init_state = -1;
    std::wstring err;
    bool ok = init_keyauth(init_state, err);
    add(L"init: ok=" + std::wstring(ok ? L"true" : L"false") + L" state=" + std::to_wstring(init_state) +
        L" message=" + widen_utf8(g_app ? g_app->response.message : std::string("?")));
    if (init_state == 1) {
        add(L"invalidver: detected by preflight");
        add(L"invalidver: downloadLink present=" + std::wstring(g_update_link.empty() ? L"false" : L"true"));
        bool started = false;
        if (!g_update_link.empty()) {
            // Tell the restarted (updated) loader where to write its selftest log.
            SetEnvironmentVariableW(L"LOTUS_SELFTEST_OUT", out_path.c_str());
            std::wstring uerr;
            started = handle_invalid_version(uerr);
            if (!started) add(L"invalidver: update error=" + uerr);
        }
        add(L"invalidver: update_started=" + std::wstring(started ? L"true" : L"false"));
        add(L"invalidver: old loader exiting; the updated loader continues this selftest");
        write_log(out_path, log);
        return started ? 0 : 1;
    }
    if (!ok) {
        add(L"RESULT: FAIL (init)");
        return 1;
    }

    std::wstring key = env_string(L"LOTUS_TEST_LICENSE");
    if (key.empty()) {
        std::wstring key_file = env_string(L"LOTUS_TEST_LICENSE_FILE");
        if (!key_file.empty()) key = trim(widen_utf8(read_text_file_utf8(key_file)));
    }
    add(L"license key provided: " + std::wstring(key.empty() ? L"false" : L"true"));
    if (key.empty()) {
        add(L"RESULT: FAIL (no test license; set LOTUS_TEST_LICENSE or LOTUS_TEST_LICENSE_FILE)");
        return 1;
    }
    if (!login_with(0, key, L"", L"", err)) {
        add(L"license login: FAIL " + err);
        add(L"RESULT: FAIL (login)");
        return 1;
    }
    add(L"license login: success (message=" + widen_utf8(g_app->response.message) + L")");
    add(L"authenticated: true");

    std::wstring payload;
    ok = ensure_payload(PAYLOAD_EXE_NAME, payload, err, nullptr);
    if (!ok) {
        add(L"payload: FAIL " + err);
        add(L"RESULT: FAIL (payload)");
        return 1;
    }
    add(L"payload ready: " + std::wstring(env_string(L"LOTUS_TEST_PAYLOAD_NAME").empty() ? std::wstring(PAYLOAD_EXE_NAME) : env_string(L"LOTUS_TEST_PAYLOAD_NAME")) +
        L" size=" + std::to_wstring(file_size(payload)) + L" sha256=" + widen_utf8(sha256_file_hex(payload)));

    if (env_string(L"LOTUS_TEST_LAUNCH") != L"0") {
        HANDLE proc = launch_payload(payload, err);
        if (!proc) {
            add(L"launch: FAIL " + err);
            add(L"RESULT: FAIL (launch)");
            return 1;
        }
        DWORD wait = WaitForSingleObject(proc, 15000);
        DWORD code = 0;
        GetExitCodeProcess(proc, &code);
        CloseHandle(proc);
        add(L"launch: ok wait=" + std::to_wstring(wait) + L" exit=" + std::to_wstring(code));
    } else {
        add(L"launch: skipped (LOTUS_TEST_LAUNCH=0)");
    }

    g_app->check();
    add(L"session check: success=" + std::wstring(g_app->response.success ? L"true" : L"false") + L" message=" + widen_utf8(g_app->response.message));
    add(L"RESULT: PASS");
    write_log(out_path, log);
    return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    g_inst = inst;
    typedef BOOL(WINAPI * SetDpiCtxFn)(DPI_AWARENESS_CONTEXT);
    if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        if (auto fn = (SetDpiCtxFn)GetProcAddress(user32, "SetProcessDpiAwarenessContext")) {
            fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        }
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    // ---- selftest mode ------------------------------------------------------
    std::wstring cmdline = GetCommandLineW();
    if (env_string(L"LOTUS_SELFTEST_OUT").empty() == false && cmdline.find(L"--selftest") == std::wstring::npos) {
        // allow updating path from the old process via environment only
    }
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            if (std::wstring(argv[i]) == L"--selftest") {
                std::wstring out = (i + 1 < argc) ? argv[i + 1] : (temp_dir() + L"\\lotus_loader_selftest.txt");
                LocalFree(argv);
                int rc = run_selftest(out);
                CoUninitialize();
                return rc;
            }
        }
        LocalFree(argv);
    }

    // ---- normal GUI mode ----------------------------------------------------
    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\LotusBotLoader_SingleInstance");
    if (single && GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr, L"โปรแกรม Loader กำลังเปิดอยู่แล้ว", L"LotusBot Loader", MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    guard::start_watchdog([]() {
        if (g_payload) TerminateProcess(g_payload, 0);
    });

    int rc = run_gui();
    if (single) CloseHandle(single);
    CoUninitialize();
    return rc;
}
