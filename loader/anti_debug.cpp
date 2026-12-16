#include "anti_debug.h"

#include <windows.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cwctype>
#include <thread>
#include <vector>

namespace {

typedef LONG(NTAPI* NtQueryInformationProcessFn)(HANDLE, ULONG, PVOID, ULONG, PULONG);

bool debug_port_present() {
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return false;
    auto fn = reinterpret_cast<NtQueryInformationProcessFn>(GetProcAddress(ntdll, "NtQueryInformationProcess"));
    if (!fn) return false;

    // ProcessDebugPort (7): non-zero when a debugger is attached.
    ULONG_PTR debug_port = 0;
    ULONG ret_len = 0;
    if (fn(GetCurrentProcess(), 7, &debug_port, sizeof(debug_port), &ret_len) == 0 && debug_port != 0) {
        return true;
    }

    // ProcessDebugFlags (0x1F): 0 means "being debugged".
    ULONG debug_flags = 1;
    if (fn(GetCurrentProcess(), 0x1F, &debug_flags, sizeof(debug_flags), &ret_len) == 0 && debug_flags == 0) {
        return true;
    }

    // ProcessDebugObjectHandle (0x1E): a valid handle means a debug object exists.
    HANDLE debug_object = nullptr;
    if (fn(GetCurrentProcess(), 0x1E, &debug_object, sizeof(debug_object), &ret_len) == 0 && debug_object != nullptr) {
        CloseHandle(debug_object);
        return true;
    }
    return false;
}

bool peb_flags_set() {
#if defined(_M_X64)
    // PEB->NtGlobalFlag at offset 0xBC on x64. Bits 0x70 are only set when the
    // process was created under a debugger with heap checking enabled.
    const auto peb = reinterpret_cast<const unsigned char*>(__readgsqword(0x60));
    if (!peb) return false;
    const DWORD flags = *reinterpret_cast<const DWORD*>(peb + 0xBC);
    return (flags & 0x70) != 0;
#else
    return false;
#endif
}

std::wstring lower_ascii(const std::wstring& in) {
    std::wstring out = in;
    std::transform(out.begin(), out.end(), out.begin(), [](wchar_t c) { return (wchar_t)towlower(c); });
    return out;
}

bool title_is_tool(const std::wstring& title_lower) {
    // Only real debuggers / process-memory dumpers are listed here. Network
    // tools (Fiddler, mitmproxy, Charles...) and text/hex editors were removed
    // on purpose: people often keep them open for unrelated work and they do
    // not inspect this process, so flagging them only caused false positives.
    static const wchar_t* kTools[] = {
        L"x64dbg", L"x32dbg", L"x96dbg", L"ollydbg", L"ida pro", L"ida freeware", L"ida - ",
        L"ida64", L"ghidra", L"windbg", L"cheat engine", L"scylla", L"immunity debugger",
        L"process hacker", L"processhacker", L"system informer",
    };
    for (const wchar_t* tool : kTools) {
        if (title_lower.find(tool) != std::wstring::npos) return true;
    }
    return false;
}

struct EnumCtx {
    bool found = false;
    std::wstring name;
};

BOOL CALLBACK enum_windows_proc(HWND hwnd, LPARAM lparam) {
    auto* ctx = reinterpret_cast<EnumCtx*>(lparam);
    if (ctx->found || !IsWindowVisible(hwnd)) return TRUE;
    wchar_t title[512] = {};
    const int n = GetWindowTextW(hwnd, title, 511);
    if (n <= 0) return TRUE;
    const std::wstring lower = lower_ascii(title);
    if (title_is_tool(lower)) {
        ctx->found = true;
        ctx->name = title;
        return FALSE;
    }
    return TRUE;
}

bool tool_window_running(std::wstring* name) {
    EnumCtx ctx;
    EnumWindows(enum_windows_proc, reinterpret_cast<LPARAM>(&ctx));
    if (ctx.found && name) *name = ctx.name;
    return ctx.found;
}

bool tool_process_running(std::wstring* name) {
    static const wchar_t* kProcs[] = {
        L"x64dbg.exe", L"x32dbg.exe", L"x96dbg.exe", L"ollydbg.exe", L"ida.exe", L"ida64.exe",
        L"windbg.exe", L"cheatengine-x86_64.exe", L"cheatengine-x86.exe", L"cheatengine-x64.exe",
        L"cheat engine.exe", L"processhacker.exe", L"systeminformer.exe",
        L"scylla.exe", L"immunitydebugger.exe",
    };
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    bool found = false;
    if (Process32FirstW(snap, &pe)) {
        do {
            const std::wstring exe = lower_ascii(pe.szExeFile);
            for (const wchar_t* tool : kProcs) {
                if (exe == tool) {
                    found = true;
                    if (name) *name = pe.szExeFile;
                    break;
                }
            }
        } while (!found && Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}

} // namespace

namespace guard {

bool detected(std::wstring* reason) {
    if (IsDebuggerPresent()) {
        if (reason) *reason = L"IsDebuggerPresent";
        return true;
    }
    BOOL remote = FALSE;
    if (CheckRemoteDebuggerPresent(GetCurrentProcess(), &remote) && remote) {
        if (reason) *reason = L"CheckRemoteDebuggerPresent";
        return true;
    }
    if (debug_port_present()) {
        if (reason) *reason = L"NtQueryInformationProcess";
        return true;
    }
    if (peb_flags_set()) {
        if (reason) *reason = L"PEB.NtGlobalFlag";
        return true;
    }
    std::wstring name;
    if (tool_window_running(&name)) {
        if (reason) *reason = L"window: " + name;
        return true;
    }
    if (tool_process_running(&name)) {
        if (reason) *reason = L"process: " + name;
        return true;
    }
    return false;
}

void start_watchdog(void (*on_detect)()) {
    static bool started = false;
    if (started) return;
    started = true;
    std::thread([on_detect]() {
        for (;;) {
            Sleep(1200);
            if (detected()) {
                if (on_detect) on_detect();
                ExitProcess(0);
            }
        }
    }).detach();
}

} // namespace guard
