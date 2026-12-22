// ============================================================================
//  LotusBot Loader  (Win32 GUI, x64)
//  - KeyAuth 1.3 login (license key / username+password / register)
//  - Version check: "invalidver" -> download the new loader and replace itself
//  - Anti-debug watchdog (IsDebuggerPresent, PEB, NtQueryInformationProcess, tools)
//  - After login: download payload/manifest.json, install LotusBot.exe + data
//    files into <Desktop>\LotusBotTH, start it, then close the loader itself
//    (LotusBot keeps running).
//  - "--selftest <file>" runs a windowless end-to-end check for build testing.
// ============================================================================

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include "auth.hpp"
#include "auth_guard.hpp"
#include "json.hpp"
#include "skStr.h"
#include "utils.hpp"

#include <windows.h>
#include <windowsx.h>
#include <tlhelp32.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <urlmon.h>
#include <winhttp.h>
#include <bcrypt.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cwctype>
#include <fstream>
#include <functional>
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

// Download with progress (WinHTTP streaming, follows redirects).
// on_progress receives 0..100; expect_size == 0 falls back to Content-Length.
bool download_with_progress(const std::wstring& url, const std::wstring& dest, unsigned long long expect_size,
                            const std::function<void(int)>& on_progress, std::wstring& err) {
    DeleteFileW(dest.c_str());
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {}, path[4096] = {};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 4095;
    if (!WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &uc)) {
        err = L"ลิงก์ดาวน์โหลดไม่ถูกต้อง";
        return false;
    }
    HINTERNET hSession = WinHttpOpen(L"LotusLoader/1.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        err = L"เปิดการเชื่อมต่ออินเทอร์เน็ตไม่สำเร็จ";
        return false;
    }
    WinHttpSetTimeouts(hSession, 15000, 15000, 30000, 60000);
    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect));

    bool ok = false;
    err.clear();
    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (hConnect) {
        DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                                WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (hRequest) {
            if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) &&
                WinHttpReceiveResponse(hRequest, nullptr)) {
                DWORD status = 0, sl = sizeof(status);
                WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &sl, WINHTTP_NO_HEADER_INDEX);
                if (status == 200) {
                    unsigned long long total = expect_size;
                    if (total == 0) {
                        wchar_t cl[64] = {};
                        DWORD cl_len = sizeof(cl);
                        if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                                                cl, &cl_len, WINHTTP_NO_HEADER_INDEX)) {
                            total = _wcstoui64(cl, nullptr, 10);
                        }
                    }
                    std::ofstream f(dest, std::ios::binary | std::ios::trunc);
                    if (!f) {
                        err = L"สร้างไฟล์ชั่วคราวไม่สำเร็จ";
                    } else {
                        unsigned long long written = 0;
                        int last_pct = -1;
                        bool read_ok = true;
                        DWORD avail = 0;
                        while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                            std::string chunk(avail, '\0');
                            DWORD got = 0;
                            if (!WinHttpReadData(hRequest, chunk.data(), avail, &got) || got == 0) {
                                read_ok = false;
                                break;
                            }
                            f.write(chunk.data(), (std::streamsize)got);
                            written += got;
                            if (total > 0 && on_progress) {
                                int pct = (int)(written * 100 / total);
                                if (pct > 100) pct = 100;
                                if (pct != last_pct) {
                                    last_pct = pct;
                                    on_progress(pct);
                                }
                            }
                        }
                        f.close();
                        if (!read_ok) {
                            err = L"การเชื่อมต่อขาดหายระหว่างดาวน์โหลด";
                        } else if (written == 0) {
                            err = L"ไฟล์ที่ดาวน์โหลดมาว่างเปล่า";
                        } else if (expect_size > 0 && written != expect_size) {
                            err = L"ไฟล์ที่ดาวน์โหลดมาไม่ครบถ้วน";
                        } else if (!f || file_size(dest) != written) {
                            // the bytes arrived but the file on disk is not what
                            // was written: an antivirus / security software is
                            // usually holding, truncating or deleting it
                            err = L"บันทึกไฟล์ลงเครื่องไม่ครบ (" + std::to_wstring(file_size(dest)) + L" จาก " +
                                  std::to_wstring(written) + L" ไบต์ — อาจถูกโปรแกรมป้องกันไวรัสบล็อกไฟล์)";
                        } else {
                            ok = true;
                        }
                    }
                } else {
                    wchar_t buf[64];
                    wsprintfW(buf, L"HTTP %lu", status);
                    err = std::wstring(L"เซิร์ฟเวอร์ตอบกลับ ") + buf;
                }
            } else {
                err = L"ดาวน์โหลดไฟล์ไม่สำเร็จ (เชื่อมต่อเซิร์ฟเวอร์ไม่ได้)";
            }
            WinHttpCloseHandle(hRequest);
        } else {
            err = L"ดาวน์โหลดไฟล์ไม่สำเร็จ (สร้างคำขอไม่ได้)";
        }
        WinHttpCloseHandle(hConnect);
    } else {
        err = L"ดาวน์โหลดไฟล์ไม่สำเร็จ (เชื่อมต่อเซิร์ฟเวอร์ไม่ได้)";
    }
    WinHttpCloseHandle(hSession);
    if (!ok) DeleteFileW(dest.c_str());
    return ok;
}

// Small text GET (manifest.json); follows redirects.
bool http_get_string(const std::wstring& url, std::string& out, std::wstring& err, size_t max_bytes = 512 * 1024) {
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {}, path[4096] = {};
    uc.lpszHostName = host;
    uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 4095;
    if (!WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &uc)) {
        err = L"ลิงก์รายการไฟล์ไม่ถูกต้อง";
        return false;
    }
    HINTERNET hSession = WinHttpOpen(L"LotusLoader/1.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        err = L"เปิดการเชื่อมต่ออินเทอร์เน็ตไม่สำเร็จ";
        return false;
    }
    WinHttpSetTimeouts(hSession, 15000, 15000, 15000, 20000);
    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(hSession, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect));

    bool ok = false;
    HINTERNET hConnect = WinHttpConnect(hSession, host, uc.nPort, 0);
    if (hConnect) {
        DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                                WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (hRequest) {
            if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) &&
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
                        out.append(chunk.data(), got);
                        if (out.size() > max_bytes) break;
                    }
                    ok = !out.empty();
                } else {
                    wchar_t buf[64];
                    wsprintfW(buf, L"HTTP %lu", status);
                    err = std::wstring(L"อ่านรายการไฟล์ไม่สำเร็จ (") + buf + L")";
                }
            } else {
                err = L"อ่านรายการไฟล์จากเซิร์ฟเวอร์ไม่สำเร็จ (เชื่อมต่อไม่ได้)";
            }
            WinHttpCloseHandle(hRequest);
        }
        WinHttpCloseHandle(hConnect);
    } else {
        err = L"อ่านรายการไฟล์จากเซิร์ฟเวอร์ไม่สำเร็จ (เชื่อมต่อไม่ได้)";
    }
    WinHttpCloseHandle(hSession);
    return ok;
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
std::atomic<bool> g_worker_busy{false};
std::wstring g_update_link;  // from the pre-flight "invalidver" reply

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
//  Payload handling (server-side manifest -> <Desktop>\LotusBotTH)
// ---------------------------------------------------------------------------

using StatusFn = void (*)(const wchar_t*);
using ProgressFn = void (*)(int percent);

std::wstring strip_trailing_slashes(std::wstring p) {
    while (p.size() > 3 && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
    return p;
}

// The Desktop of the *current Windows user*, wherever Windows says it is:
// works with OneDrive-redirected Desktops, Thai/Unicode user names and any
// folder the loader itself happens to be started from.
std::wstring default_desktop_dir() {
    // 1) Known folder: respects folder redirection (OneDrive, GPO, localized names).
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &p)) && p) {
        std::wstring d = p;
        CoTaskMemFree(p);
        if (!d.empty()) return strip_trailing_slashes(d);
    }
    // 2) %USERPROFILE%\Desktop
    std::wstring up = env_string(L"USERPROFILE");
    if (!up.empty()) return strip_trailing_slashes(up) + L"\\Desktop";
    // 3) %HOMEDRIVE%%HOMEPATH%\Desktop
    std::wstring hd = env_string(L"HOMEDRIVE");
    std::wstring hp = env_string(L"HOMEPATH");
    if (!hd.empty() || !hp.empty()) return strip_trailing_slashes(hd + hp) + L"\\Desktop";
    // 4) last resort: next to the loader
    return exe_dir() + L"\\Desktop";
}

std::wstring desktop_install_dir() {
    // Test override: LOTUS_INSTALL_DIR points at the final install folder.
    std::wstring env = env_string(L"LOTUS_INSTALL_DIR");
    if (!env.empty()) return strip_trailing_slashes(env);
    // The program folder is always created on the user's Desktop, no matter
    // where the loader exe sits (Downloads, Desktop, USB drive...).
    return default_desktop_dir() + L"\\LotusBotTH";
}

std::wstring manifest_url() {
    std::wstring env = env_string(L"LOTUS_PAYLOAD_MANIFEST_URL");
    if (!env.empty()) return env;
    return PAYLOAD_MANIFEST_URL;
}

std::wstring dir_of_url(const std::wstring& url) {
    size_t q = url.find_first_of(L"?#");
    std::wstring u = (q == std::wstring::npos) ? url : url.substr(0, q);
    size_t pos = u.find_last_of(L'/');
    return (pos == std::wstring::npos) ? u : u.substr(0, pos + 1);
}

bool safe_file_name(const std::wstring& name) {
    if (name.empty() || name.size() > 120) return false;
    if (name == L"." || name == L"..") return false;
    if (name.find(L'/') != std::wstring::npos || name.find(L'\\') != std::wstring::npos) return false;
    if (name.find(L':') != std::wstring::npos || name.find(L"..") != std::wstring::npos) return false;
    return true;
}

// ---- license.dat ticket (read by LotusBot's license_guard.py) --------------
// Format: "v1:" + lowercase hex of (license key UTF-8 bytes XOR "LotusBot").
// LotusBot asks KeyAuth again with this key + the current user's SID as HWID
// every time it starts, so the exe cannot be used without a licence bound to
// this Windows user / machine.
const unsigned char kTicketXor[] = {'L', 'o', 't', 'u', 's', 'B', 'o', 't'};

std::string ticket_encode(const std::wstring& key) {
    const std::string raw = narrow_utf8(key);
    static const char* kHex = "0123456789abcdef";
    std::string out = "v1:";
    for (size_t i = 0; i < raw.size(); ++i) {
        unsigned char c = (unsigned char)raw[i] ^ kTicketXor[i % sizeof(kTicketXor)];
        out.push_back(kHex[c >> 4]);
        out.push_back(kHex[c & 0x0F]);
    }
    return out;
}

bool ensure_dir(const std::wstring& dir);  // defined below

bool write_text_file(const std::wstring& path, const std::string& data) {
    const std::wstring tmp = path + L".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(data.data(), (std::streamsize)data.size());
        f.flush();
        if (!f.good()) return false;
    }
    return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

std::string local_time_text() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    char buf[32];
    snprintf(buf, sizeof(buf), "%04u-%02u-%02u %02u:%02u:%02u",
             st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return std::string(buf);
}

std::string current_hwid() {
    std::string h = utils::get_hwid();
    return h == "none" ? "" : h;
}

// Reads one "key=value" line from <ldir>\machine.txt ("" when absent).
std::string machine_value(const std::wstring& ldir, const std::string& key) {
    std::istringstream ss(read_text_file_utf8(ldir + L"\\machine.txt"));
    std::string line;
    while (std::getline(ss, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.compare(0, key.size(), key) == 0 && line.size() > key.size() && line[key.size()] == '=') {
            return line.substr(key.size() + 1);
        }
    }
    return "";
}

// Writes the memory folder (same layout as license_guard.py):
//   <ldir>\license.dat   - the licence key (XOR ticket)
//   <ldir>\machine.txt   - hwid=SID, activated=<first time>, last_check=<now>
bool write_memory_dir(const std::wstring& ldir, const std::wstring& key) {
    if (!ensure_dir(ldir)) return false;
    if (!write_text_file(ldir + L"\\license.dat", ticket_encode(key))) return false;
    const std::string hwid = current_hwid();
    const std::string now = local_time_text();
    std::string activated = machine_value(ldir, "activated");
    const std::string old_hwid = machine_value(ldir, "hwid");
    if (activated.empty() || (!old_hwid.empty() && old_hwid != hwid)) activated = now;
    const std::string machine = "hwid=" + hwid + "\nactivated=" + activated + "\nlast_check=" + now + "\n";
    return write_text_file(ldir + L"\\machine.txt", machine);
}

// Two places remember the licence on this Windows user's machine:
//   1) <Desktop>\LotusBotTH\license\        (memory folder next to LotusBot.exe)
//   2) %APPDATA%\LotusBot\                  (per-Windows-user store; works even
//                                            if the Desktop folder is missing)
std::wstring appdata_store_dir() {
    std::wstring env = env_string(L"LOTUS_LICENSE_STORE_DIR");  // test override
    if (!env.empty()) return strip_trailing_slashes(env);
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p)) && p) {
        std::wstring d = p;
        CoTaskMemFree(p);
        if (!d.empty()) return strip_trailing_slashes(d) + L"\\LotusBot";
    }
    std::wstring ad = env_string(L"APPDATA");
    if (!ad.empty()) return strip_trailing_slashes(ad) + L"\\LotusBot";
    return exe_dir() + L"\\LotusBot";
}

std::wstring license_store_dir() { return desktop_install_dir() + L"\\license"; }

// Writes the memory folder into both places (Desktop required, %APPDATA% best effort).
bool save_license_ticket(const std::wstring& dir, const std::wstring& key) {
    const bool desktop_ok = write_memory_dir(dir + L"\\license", key);
    write_memory_dir(appdata_store_dir(), key);
    return desktop_ok;
}

// Called right after a successful login: the key is remembered immediately,
// even if the download fails afterwards.
void remember_license_now(const std::wstring& key) {
    write_memory_dir(license_store_dir(), key);
    write_memory_dir(appdata_store_dir(), key);
}

std::wstring ticket_decode(const std::string& text) {
    if (text.size() < 4 || text.compare(0, 3, "v1:") != 0) return L"";
    const std::string hex = text.substr(3);
    if (hex.size() % 2 != 0) return L"";
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    std::string raw;
    raw.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        int hi = nibble(hex[i]), lo = nibble(hex[i + 1]);
        if (hi < 0 || lo < 0) return L"";
        unsigned char c = (unsigned char)((hi << 4) | lo) ^ kTicketXor[(i / 2) % sizeof(kTicketXor)];
        raw.push_back((char)c);
    }
    return trim(widen_utf8(raw));
}

// Reads the remembered key. A folder whose machine.txt belongs to another
// Windows user / PC is ignored (never auto-filled there).
std::wstring load_remembered_key_from(const std::wstring& ldir) {
    std::wstring key = ticket_decode(read_text_file_utf8(ldir + L"\\license.dat"));
    if (key.empty()) return L"";
    const std::string stored = machine_value(ldir, "hwid");
    const std::string hwid = current_hwid();
    if (!stored.empty() && !hwid.empty() && stored != hwid) return L"";
    return key;
}

std::wstring load_remembered_license() {
    std::wstring key = load_remembered_key_from(appdata_store_dir());
    if (key.empty()) key = load_remembered_key_from(license_store_dir());
    return key;
}

bool ensure_dir(const std::wstring& dir) {
    DWORD a = GetFileAttributesW(dir.c_str());
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) return true;
    int rc = SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    if (rc == ERROR_SUCCESS || rc == ERROR_ALREADY_EXISTS || rc == ERROR_FILE_EXISTS) return true;
    // Fallback: create each missing component with plain CreateDirectoryW
    // (also creates the Desktop folder itself if it does not exist yet).
    std::wstring cur;
    for (size_t i = 0; i < dir.size(); ++i) {
        wchar_t c = dir[i];
        cur.push_back(c);
        if (c == L'\\' || c == L'/' || i + 1 == dir.size()) {
            if (cur.size() > 3 || (cur.size() == 3 && cur[1] == L':')) {
                if (cur.size() >= 3 && cur[1] == L':' && cur[2] == L'\\' && cur.size() == 3) continue;
                CreateDirectoryW(strip_trailing_slashes(cur).c_str(), nullptr);
            }
        }
    }
    a = GetFileAttributesW(dir.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

struct PayloadFile {
    std::wstring name;
    std::string sha256;
    unsigned long long size = 0;
    bool is_exe = false;
};

// Installs LotusBot.exe + the data files into `dir` from the server-side manifest.
// - LotusBot.exe : replaced whenever the local SHA-256 differs from the manifest
// - data files   : downloaded only when missing (never overwrites user data)
bool install_payload(const std::wstring& dir, std::wstring& exe_out, std::wstring& err, StatusFn status, ProgressFn progress) {
    // Small plain-text download log (%TEMP%\lotus_loader_dl.txt): URL, sizes
    // and SHA-256 values only - never the license key. Used to diagnose a
    // failed download on another PC.
    std::wstring diag;
    auto diag_add = [&](const std::wstring& line) {
        diag += line;
        diag += L"\r\n";
        write_text_file(temp_dir() + L"\\lotus_loader_dl.txt", narrow_utf8(diag));
    };
    diag_add(L"LotusBot Loader - payload download log");
    diag_add(L"time: " + widen_utf8(local_time_text()));
    if (status) status(L"กำลังดาวน์โหลดรายการไฟล์จากเซิร์ฟเวอร์...");
    const std::wstring man_url = manifest_url();
    // cache-buster: the manifest is replaced on the server for every new version
    const std::wstring man_fetch = man_url + (man_url.find(L'?') == std::wstring::npos ? L"?" : L"&") +
                                   L"t=" + std::to_wstring(GetTickCount64());
    diag_add(L"manifest-url: " + man_fetch);
    std::string body;
    if (!http_get_string(man_fetch, body, err)) {
        diag_add(L"manifest-error: " + err);
        return false;
    }
    diag_add(L"manifest-bytes: " + std::to_wstring(body.size()));

    std::vector<PayloadFile> files;
    std::wstring base;
    std::wstring version;
    try {
        auto j = nlohmann::json::parse(body);
        if (j.contains("version") && j["version"].is_string()) version = widen_utf8(j["version"].get<std::string>());
        if (j.contains("base_url") && j["base_url"].is_string()) base = widen_utf8(j["base_url"].get<std::string>());
        if (!j.contains("files") || !j["files"].is_array()) {
            err = L"รายการไฟล์จากเซิร์ฟเวอร์ไม่ถูกต้อง";
            return false;
        }
        for (const auto& it : j["files"]) {
            if (!it.is_object()) continue;
            PayloadFile pf;
            if (it.contains("name") && it["name"].is_string()) pf.name = widen_utf8(it["name"].get<std::string>());
            if (it.contains("sha256") && it["sha256"].is_string()) pf.sha256 = it["sha256"].get<std::string>();
            if (it.contains("size") && it["size"].is_number_unsigned()) pf.size = it["size"].get<unsigned long long>();
            else if (it.contains("size") && it["size"].is_number_integer()) pf.size = (unsigned long long)it["size"].get<long long>();
            pf.is_exe = (pf.name == PAYLOAD_EXE_NAME);
            files.push_back(pf);
        }
    } catch (...) {
        err = L"อ่านรายการไฟล์จากเซิร์ฟเวอร์ไม่สำเร็จ (รูปแบบไม่ถูกต้อง)";
        return false;
    }
    if (base.empty()) base = dir_of_url(man_url);
    if (base.back() != L'/') base += L'/';
    diag_add(L"manifest-version: " + version + L" base: " + base);

    bool have_exe = false;
    int data_total = 0;
    for (const auto& pf : files) {
        if (pf.is_exe) have_exe = true;
        else ++data_total;
    }
    if (!have_exe) {
        err = L"ไม่พบโปรแกรมหลัก (LotusBot.exe) ในรายการไฟล์จากเซิร์ฟเวอร์";
        return false;
    }
    if (!ensure_dir(dir)) {
        err = L"สร้างโฟลเดอร์ " + dir + L" ไม่สำเร็จ";
        return false;
    }

    int data_index = 0;
    for (const auto& pf : files) {
        if (!safe_file_name(pf.name)) continue;
        const std::wstring dest = dir + L"\\" + pf.name;

        if (!pf.is_exe) {
            ++data_index;
            if (file_exists(dest)) continue;  // user data: never overwrite
        } else if (file_exists(dest) && has_mz_header(dest) && !pf.sha256.empty() &&
                   sha256_file_hex(dest) == pf.sha256) {
            continue;  // already the latest program
        }

        std::wstring label;
        if (pf.is_exe) {
            label = L"กำลังดาวน์โหลดโปรแกรม (Downloading)...";
        } else {
            label = L"กำลังดาวน์โหลดข้อมูล (" + std::to_wstring(data_index) + L"/" + std::to_wstring(data_total) + L")...";
        }
        if (status) status(label.c_str());
        if (progress) progress(0);

        // Cache busters for the raw-CDN copy of the file:
        //   ?v=<version>  the app version
        //   &h=<sha256 first 12>  the exact build -> a rebuilt LotusBot.exe with
        //       the SAME version number still gets a brand-new URL, so the CDN
        //       never serves the previous build's file (that made "SHA-256 not
        //       matching" right after a rebuild).
        //   &r=<try>      only on a retry after a mismatch
        std::wstring sha_tag;
        if (!pf.sha256.empty()) {
            std::string low = pf.sha256;
            std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return (char)tolower(c); });
            sha_tag = std::wstring(L"h=") + widen_utf8(low.substr(0, 12));
        }
        const std::wstring base_url = base + widen_utf8(url_encode(narrow_utf8(pf.name)));
        std::wstring common_query = version.empty() ? L"" : L"v=" + widen_utf8(url_encode(narrow_utf8(version)));
        if (!sha_tag.empty()) common_query += (common_query.empty() ? L"" : L"&") + sha_tag;

        bool saved = false;
        for (int try_no = 0; try_no < 3 && !saved; ++try_no) {
            std::wstring url = base_url;
            std::wstring query = common_query;
            if (!sha_tag.empty()) {
                if (!query.empty()) query += L"&";
                query += L"r=";
                query += std::to_wstring(try_no);
            }
            if (!query.empty()) url += L"?" + query;
            diag_add(L"try " + std::to_wstring(try_no) + L": get " + url + L" (want " + std::to_wstring(pf.size) +
                     L" bytes, sha " + widen_utf8(pf.sha256.substr(0, 12)) + L")");
            const std::wstring tmp = temp_dir() + L"\\lotusdl_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
                                     std::to_wstring((unsigned long long)GetTickCount64() & 0xFFFFF) + L".part";
            if (!download_with_progress(url, tmp, pf.size, [&](int pct) { if (progress) progress(pct); }, err)) {
                diag_add(L"  download-error: " + err);
                err = L"ดาวน์โหลด " + pf.name + L" ไม่สำเร็จ: " + err;
                return false;
            }
            bool bad = false;
            if (!pf.sha256.empty()) {
                std::string got = sha256_file_hex(tmp);
                std::string want = pf.sha256;
                std::transform(want.begin(), want.end(), want.begin(), [](unsigned char c) { return (char)tolower(c); });
                if (got != want) {
                    unsigned long long got_size = file_size(tmp);
                    diag_add(L"  sha-mismatch: got " + widen_utf8(got.substr(0, 12)) + L" (" + std::to_wstring(got_size) +
                             L" bytes) want " + widen_utf8(want.substr(0, 12)) + L" (" + std::to_wstring(pf.size) + L" bytes)");
                    DeleteFileW(tmp.c_str());
                    if (try_no < 2) {
                        if (status) status(L"ไฟล์ที่ดาวน์โหลดมาไม่ตรงกับเซิร์ฟเวอร์ - กำลังดาวน์โหลดใหม่อีกครั้ง...");
                        Sleep(1500);
                        bad = true;
                    } else {
                        err = L"ไฟล์ " + pf.name + L" ที่ดาวน์โหลดมาไม่ตรงกับเซิร์ฟเวอร์ (SHA-256 ไม่ตรงกัน — ได้ " +
                              widen_utf8(got.substr(0, 8)) + L"… ขนาด " + std::to_wstring(got_size) +
                              L" ต้องได้ " + widen_utf8(want.substr(0, 8)) + L"… ขนาด " + std::to_wstring(pf.size) + L")";
                        return false;
                    }
                }
            }
            if (bad) continue;
            if (pf.is_exe && (!has_mz_header(tmp) || file_size(tmp) < 256 * 1024)) {
                DeleteFileW(tmp.c_str());
                if (try_no < 2) { Sleep(1500); continue; }
                err = L"ไฟล์โปรแกรมที่ดาวน์โหลดมาไม่ถูกต้อง";
                return false;
            }
            if (!MoveFileExW(tmp.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                DeleteFileW(tmp.c_str());
                if (pf.is_exe)
                    err = L"บันทึกไฟล์ " + pf.name + L" ไม่สำเร็จ — ถ้าโปรแกรม LotusBot เปิดอยู่ กรุณาปิดก่อนแล้วลองใหม่";
                else
                    err = L"บันทึกไฟล์ " + pf.name + L" ไม่สำเร็จ (เขียนไฟล์ในโฟลเดอร์ " + dir + L" ไม่ได้)";
                return false;
            }
            saved = true;
        }
    }

    exe_out = dir + L"\\" + PAYLOAD_EXE_NAME;
    if (!file_exists(exe_out) || !has_mz_header(exe_out)) {
        err = L"ไม่พบไฟล์โปรแกรม " + std::wstring(PAYLOAD_EXE_NAME) + L" ใน " + dir;
        return false;
    }
    const std::wstring want_sha = env_string(L"LOTUS_PAYLOAD_SHA256").empty() ? std::wstring(L"" PAYLOAD_SHA256)
                                                                               : env_string(L"LOTUS_PAYLOAD_SHA256");
    if (!want_sha.empty()) {
        std::wstring got = widen_utf8(sha256_file_hex(exe_out));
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
    size_t slash = path.find_last_of(L"\\/");
    std::wstring cwd = slash == std::wstring::npos ? exe_dir() : path.substr(0, slash);
    if (!CreateProcessW(path.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, cwd.c_str(), &si, &pi)) {
        wchar_t buf[32];
        wsprintfW(buf, L"%lu", GetLastError());
        err = std::wstring(L"เปิดโปรแกรมไม่สำเร็จ (รหัส ") + buf + L")";
        return nullptr;
    }
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

// True when `<exe>` (any process with that file name) currently has a visible
// top-level window - i.e. the LotusBot GUI actually came up.
struct WinSearch {
    const wchar_t* exe;
    bool found;
};

BOOL CALLBACK enum_win_for_exe(HWND hwnd, LPARAM lp) {
    auto* c = reinterpret_cast<WinSearch*>(lp);
    if (!IsWindowVisible(hwnd)) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!pid) return TRUE;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return TRUE;
    wchar_t path[1024];
    DWORD n = 1024;
    bool match = false;
    if (QueryFullProcessImageNameW(h, 0, path, &n)) {
        const wchar_t* base = wcsrchr(path, L'\\');
        base = base ? base + 1 : path;
        match = _wcsicmp(base, c->exe) == 0;
    }
    CloseHandle(h);
    if (match) {
        c->found = true;
        return FALSE;
    }
    return TRUE;
}

bool visible_window_for_exe(const wchar_t* exe) {
    WinSearch c{exe, false};
    EnumWindows(enum_win_for_exe, reinterpret_cast<LPARAM>(&c));
    return c.found;
}

bool process_name_running(const wchar_t* exe) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    bool found = false;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, exe) == 0) {
                found = true;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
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
constexpr UINT WM_APP_OK = WM_APP + 3;      // payload started: the loader closes itself
constexpr UINT WM_APP_PROGRESS = WM_APP + 4; // lp
constexpr UINT WM_APP_AUTOLOGIN = WM_APP + 5; // remembered key filled in: log inaram = percent 0..100 (progress bar)

constexpr int IDC_LICENSE = 101;
constexpr int IDC_BTN_KEY = 102;
constexpr int IDC_STATUS = 107;
constexpr int IDC_PROGRESS = 108;

HINSTANCE g_inst = nullptr;
HWND g_hwnd = nullptr, g_license = nullptr;
HWND g_btnKey = nullptr;
HWND g_status = nullptr, g_progress = nullptr, g_title = nullptr, g_sub = nullptr;
HWND g_lblKey = nullptr, g_lblHint = nullptr;
HFONT g_fTitle = nullptr, g_fSub = nullptr, g_fLabel = nullptr, g_fEdit = nullptr, g_fKeyBtn = nullptr, g_fStatus = nullptr, g_fHint = nullptr;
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
    for (HWND h : {g_license, g_btnKey}) EnableWindow(h, !busy);
    SendMessageW(g_progress, PBM_SETMARQUEE, busy ? TRUE : FALSE, 0);
}

LRESULT CALLBACK edit_subclass(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR) {
    if (msg == WM_KEYDOWN && wparam == VK_RETURN) {
        if (GetDlgCtrlID(hwnd) == IDC_LICENSE) {
            PostMessageW(GetParent(hwnd), WM_COMMAND, MAKEWPARAM(IDC_BTN_KEY, BN_CLICKED), 0);
            return 0;
        }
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

    // Remember the verified key right away (Desktop\LotusBotTH\license\ +
    // %APPDATA%\LotusBot\) so the user never has to type it again.
    const std::wstring install_dir = desktop_install_dir();
    remember_license_now(license_key);

    post_msg(WM_APP_STATUS, L"เข้าสู่ระบบสำเร็จ กำลังตรวจสอบไฟล์จากเซิร์ฟเวอร์...");
    std::wstring payload;
    auto on_status = [](const wchar_t* s) { post_msg(WM_APP_STATUS, s); };
    auto on_progress = [](int pct) { PostMessageW(g_hwnd, WM_APP_PROGRESS, 0, (LPARAM)pct); };
    if (!install_payload(install_dir, payload, err, on_status, on_progress)) {
        SecureZeroMemory(license_key.data(), license_key.size() * sizeof(wchar_t));
        finish_error(err);
        return;
    }
    // Hand the verified licence to LotusBot (it re-checks licence + HWID on start).
    if (!save_license_ticket(install_dir, license_key)) {
        SecureZeroMemory(license_key.data(), license_key.size() * sizeof(wchar_t));
        finish_error(L"บันทึกข้อมูลลิขสิทธิ์ไม่สำเร็จ (เขียนไฟล์ license.dat ใน " + install_dir + L" ไม่ได้)");
        return;
    }
    SecureZeroMemory(license_key.data(), license_key.size() * sizeof(wchar_t));

    post_msg(WM_APP_STATUS, L"ดาวน์โหลดเสร็จแล้ว กำลังเปิดโปรแกรม...");
    HANDLE proc = launch_payload(payload, err);
    std::wstring launch_diag;
    auto ldiag = [&](const std::wstring& line) {
        launch_diag += line;
        launch_diag += L"\r\n";
        // append to the same download/diagnostic log (%TEMP%\lotus_loader_dl.txt)
        std::string text = narrow_utf8(line + L"\r\n");
        std::ofstream f(temp_dir() + L"\\lotus_loader_dl.txt", std::ios::binary | std::ios::app);
        if (f) f.write(text.data(), (std::streamsize)text.size());
    };
    ldiag(L"launch: exe=" + payload + L" exists=" + std::wstring(file_exists(payload) ? L"yes" : L"no") +
          L" size=" + std::to_wstring(file_size(payload)) + L" sha=" + widen_utf8(sha256_file_hex(payload).substr(0, 12)));
    if (!proc) {
        ldiag(L"launch-failed: " + err);
        finish_error(err);
        return;
    }
    DWORD lpid = GetProcessId(proc);
    ldiag(L"launched pid=" + std::to_wstring(lpid) + L" - waiting for the LotusBot window...");
    // Keep the loader visible while the program starts: the first start of a
    // onefile build unpacks ~95 MB and can take 10-40 seconds (longer when the
    // antivirus scans it). Only close the loader once the window is actually up.
    post_msg(WM_APP_STATUS, L"กำลังเปิดโปรแกรม (ครั้งแรกอาจใช้เวลาสักครู่)...");
    bool window_up = false;
    bool exited = false;
    DWORD exit_code = 0;
    for (int i = 0; i < 120 && !window_up && !exited; ++i) {   // up to 60 s
        Sleep(500);
        if (visible_window_for_exe(L"LotusBot.exe")) {
            window_up = true;
            break;
        }
        DWORD code = 0;
        if (GetExitCodeProcess(proc, &code) && code != STILL_ACTIVE) {
            exit_code = code;
            exited = true;
        }
    }
    if (!window_up && exited) {
        // The starter process ended: maybe the onefile bootstrap handed over to
        // a child that is still unpacking / starting - give it a few seconds.
        for (int i = 0; i < 16 && !window_up; ++i) {
            Sleep(500);
            if (visible_window_for_exe(L"LotusBot.exe")) {
                window_up = true;
                break;
            }
        }
    }
    if (!window_up && !exited && !visible_window_for_exe(L"LotusBot.exe")) {
        // still alive after 60 s: maybe slow disk/antivirus - look again
        exited = false;
    }
    ldiag(L"watch result: window=" + std::wstring(window_up ? L"yes" : L"no") +
          L" starter-exited=" + std::wstring(exited ? L"yes" : L"no") +
          L" exit-code=0x" + widen_utf8([&]() {
              char b[16];
              snprintf(b, sizeof(b), "%08lX", (unsigned long)exit_code);
              return std::string(b);
          }()) +
          L" lotusbot-running=" + std::wstring(process_name_running(L"LotusBot.exe") ? L"yes" : L"no") +
          L" exe-exists-after=" + std::wstring(file_exists(payload) ? L"yes" : L"no"));
    CloseHandle(proc);
    if (!window_up && exited && !process_name_running(L"LotusBot.exe")) {
        wchar_t codebuf[16];
        wsprintfW(codebuf, L"%lu", (unsigned long)exit_code);
        std::wstring msg = std::wstring(L"โปรแกรม LotusBot เปิดขึ้นแล้วปิดทันที (รหัสออก ") + codebuf + L")";
        if (!file_exists(payload))
            msg += L"\n\nไฟล์ LotusBot.exe หายไปหลังเปิด — น่าจะถูกโปรแกรมป้องกันไวรัส/Windows Defender ลบ";
        else
            msg += L"\n\nสาเหตุที่พบบ่อย: Windows Defender / โปรแกรมป้องกันไวรัสบล็อกไฟล์ (ลองเพิ่มโฟลเดอร์ LotusBotTH ในรายการยกเว้น) หรือไฟล์เสีย";
        msg += L"\n\nรายละเอียดถูกบันทึกไว้ที่ %TEMP%\\lotus_loader_dl.txt";
        finish_error(msg);
        return;
    }
    // LotusBot is up: the loader closes itself now (WM_APP_OK -> DestroyWindow).
    g_worker_busy = false;
    post_msg(WM_APP_OK, L"");
    return;
}

void on_click() {
    if (g_busy) return;
    wchar_t lic[512] = {};
    GetWindowTextW(g_license, lic, 511);
    std::wstring license_key = trim(lic);
    SecureZeroMemory(lic, sizeof(lic));

    if (license_key.empty()) {
        set_status_ui(L"กรุณาใส่คีย์ลิขสิทธิ์ก่อนครับ");
        SetFocus(g_license);
        return;
    }
    set_busy_ui(true);
    set_status_ui(L"กำลังเชื่อมต่อเซิร์ฟเวอร์...");
    std::thread(worker_thread, 0, license_key, std::wstring(), std::wstring()).detach();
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

        g_status = CreateWindowExW(0, L"STATIC", L"พร้อมทำงาน", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                                   S(28), S(216), S(484), S(40), hwnd, (HMENU)(INT_PTR)IDC_STATUS, g_inst, nullptr);
        SendMessageW(g_status, WM_SETFONT, (WPARAM)g_fStatus, TRUE);

        g_progress = CreateWindowExW(0, PROGRESS_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | PBS_MARQUEE,
                                     S(28), S(262), S(484), S(12), hwnd, (HMENU)(INT_PTR)IDC_PROGRESS, g_inst, nullptr);
        SendMessageW(g_progress, PBM_SETMARQUEE, FALSE, 0);
        SendMessageW(g_progress, PBM_SETBARCOLOR, 0, kBlue);

        g_lblHint = label(L"Loader จำคีย์ลิขสิทธิ์ไว้ในเครื่องนี้ · ต้องมีอินเทอร์เน็ตเพื่อตรวจสอบสิทธิ์", 28, 282, 484, 18);
        SendMessageW(g_lblHint, WM_SETFONT, (WPARAM)g_fHint, TRUE);

        // Remembered key (license\ folder / %APPDATA%\LotusBot\license.dat):
        // fill the box; then log in automatically unless disabled for tests.
        std::wstring saved = load_remembered_license();
        if (!saved.empty()) {
            SetWindowTextW(g_license, saved.c_str());
            SecureZeroMemory(saved.data(), saved.size() * sizeof(wchar_t));
            if (env_string(L"LOTUS_NO_AUTOLOGIN") != L"1") PostMessageW(hwnd, WM_APP_AUTOLOGIN, 0, 0);
        }

        SetFocus(g_license);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wparam;
        HWND ctl = (HWND)lparam;
        SetBkColor(dc, RGB(255, 255, 255));
        if (ctl == g_title) SetTextColor(dc, kBlue);
        else if (ctl == g_status) SetTextColor(dc, kText);
        else if (ctl == g_lblHint) SetTextColor(dc, kMuted);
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
            if (id == IDC_BTN_KEY) on_click();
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
    case WM_APP_PROGRESS: {
        const int pct = (int)lparam;
        if (pct < 0) {
            SendMessageW(g_progress, PBM_SETPOS, 0, 0);
            SendMessageW(g_progress, PBM_SETMARQUEE, TRUE, 0);
        } else {
            SendMessageW(g_progress, PBM_SETMARQUEE, FALSE, 0);
            SendMessageW(g_progress, PBM_SETRANGE32, 0, 100);
            SendMessageW(g_progress, PBM_SETPOS, (WPARAM)(pct > 100 ? 100 : pct), 0);
        }
        return 0;
    }
    case WM_APP_AUTOLOGIN: {
        if (!g_busy) {
            set_status_ui(L"พบคีย์ที่บันทึกไว้ กำลังเข้าสู่ระบบอัตโนมัติ...");
            on_click();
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
        // LotusBot is running: close the loader right away.
        DestroyWindow(hwnd);
        return 0;
    }
    case WM_CLOSE: {
        DestroyWindow(hwnd);
        return 0;
    }
    case WM_DESTROY: {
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

    RECT rc{0, 0, S(540), S(320)};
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
    add(L"version: " + widen_utf8(skCrypt(KA_APP_VERSION).decrypt()));
    add(L"exe: " + exe_path());
    add(L"desktop dir (auto): " + default_desktop_dir());
    add(L"install dir: " + desktop_install_dir());
    add(L"manifest url: " + manifest_url());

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
    const std::wstring install_dir = desktop_install_dir();
    ok = install_payload(install_dir, payload, err, nullptr, nullptr);
    if (!ok) {
        add(L"payload: FAIL " + err);
        add(L"RESULT: FAIL (payload)");
        return 1;
    }
    add(L"payload ready: " + payload + L" size=" + std::to_wstring(file_size(payload)) +
        L" sha256=" + widen_utf8(sha256_file_hex(payload)));
    {
        WIN32_FIND_DATAW fd{};
        HANDLE hf = FindFirstFileW((install_dir + L"\\*").c_str(), &fd);
        int count = 0;
        std::wstring names;
        if (hf != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                    ++count;
                    if (!names.empty()) names += L", ";
                    names += fd.cFileName;
                }
            } while (FindNextFileW(hf, &fd));
            FindClose(hf);
        }
        add(L"installed files (" + std::to_wstring(count) + L"): " + names);
    }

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

    guard::start_watchdog([]() {});

    int rc = run_gui();
    if (single) CloseHandle(single);
    CoUninitialize();
    return rc;
}
