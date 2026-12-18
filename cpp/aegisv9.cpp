// AEGIS-LOCK v9.0 - Universal DDC/CI Monitor Support + Alternate Trigger + Native Win32 Settings UI
// Harici kutuphane gerektirmez (Qt / ImGui yok; saf Win32 & Windows SDK - TDM-GCC 9.2.0+ ve MSVC Uyumlu).
//
// Derleme (MSVC - Developer Command Prompt):
//   cl /EHsc /std:c++17 /O2 /utf-8 /DUNICODE /D_UNICODE aegisv9.cpp /link /SUBSYSTEM:WINDOWS dxva2.lib
//
// Derleme (TDM-GCC / MinGW-w64):
//   g++.exe aegisv9.cpp -o aegisv9.exe -std=c++17 -DUNICODE -D_UNICODE -static -municode -mwindows ^
//       -ldxva2 -liphlpapi -lole32 -loleaut32 -luuid -lws2_32 -lshell32 -lgdi32 -luser32 -ladvapi32 -static-libgcc

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601 // Windows 7+ (KnownFolders, GetAdaptersAddresses Gateways)
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <tlhelp32.h>
#include <windows.h>
#include <shellapi.h>
#include <highlevelmonitorconfigurationapi.h>
#include <initguid.h>
#include <netfw.h>
#include <oleauto.h>
#include <shlobj.h>
#include <knownfolders.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <optional>
#include <queue>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "dxva2.lib")
#endif

#ifndef IDI_SHIELD
#define IDI_SHIELD MAKEINTRESOURCEW(32518)
#endif

// MinGW/TDM-GCC eksik Sabit Tanimlari
#ifndef PROC_THREAD_ATTRIBUTE_PARENT_PROCESS
#define PROC_THREAD_ATTRIBUTE_PARENT_PROCESS 0x00020000
#endif
#ifndef EXTENDED_STARTUPINFO_PRESENT
#define EXTENDED_STARTUPINFO_PRESENT 0x00080000
#endif
#ifndef MOD_NOREPEAT
#define MOD_NOREPEAT 0x4000
#endif

namespace fs = std::filesystem;

// ============================================================================
// TDM-GCC / Eski MinGW SDK Uyumluluk Tanimlari (Low-Level VCP / dxva2.dll & ntdll)
// ============================================================================
enum AEGIS_MC_VCP_CODE_TYPE {
    AEGIS_MC_MOMENTARY = 0,
    AEGIS_MC_SET_PARAMETER = 1
};

using GetVCPFeatureFn = BOOL(WINAPI*)(
    HANDLE hMonitor,
    BYTE bVCPCode,
    AEGIS_MC_VCP_CODE_TYPE* pvct,
    DWORD* pdwCurrentValue,
    DWORD* pdwMaximumValue
);

using NtSuspendProcessFn = LONG(NTAPI*)(HANDLE ProcessHandle);
using NtResumeProcessFn  = LONG(NTAPI*)(HANDLE ProcessHandle);

GetVCPFeatureFn resolveGetVcpFeature() {
    static GetVCPFeatureFn fn = []() -> GetVCPFeatureFn {
        HMODULE hDxva2 = GetModuleHandleW(L"dxva2.dll");
        if (!hDxva2) hDxva2 = LoadLibraryW(L"dxva2.dll");
        if (!hDxva2) return nullptr;
        return reinterpret_cast<GetVCPFeatureFn>(
            GetProcAddress(hDxva2, "GetVCPFeatureAndVCPFeatureReply"));
    }();
    return fn;
}

NtSuspendProcessFn resolveNtSuspendProcess() {
    static NtSuspendProcessFn fn = []() -> NtSuspendProcessFn {
        HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
        if (!hNtdll) return nullptr;
        return reinterpret_cast<NtSuspendProcessFn>(GetProcAddress(hNtdll, "NtSuspendProcess"));
    }();
    return fn;
}

NtResumeProcessFn resolveNtResumeProcess() {
    static NtResumeProcessFn fn = []() -> NtResumeProcessFn {
        HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
        if (!hNtdll) return nullptr;
        return reinterpret_cast<NtResumeProcessFn>(GetProcAddress(hNtdll, "NtResumeProcess"));
    }();
    return fn;
}

// ============================================================================
// Ozel Pencere Mesajlari, Kisayollar ve Kontrol Kimlikleri
// ============================================================================
constexpr UINT WM_AEGIS_LOG    = WM_APP + 1;
constexpr UINT WM_AEGIS_STATE  = WM_APP + 2;
constexpr UINT WM_AEGIS_STATS  = WM_APP + 3;
constexpr UINT WM_AEGIS_TRAY   = WM_APP + 4;

constexpr int HOTKEY_PANIC_ID  = 9001;
constexpr int HOTKEY_STEALTH_ID= 9002; // Ctrl+Alt+H -> Hayalet Mod (Tepsiye aninda gizle/goster)
constexpr int HOTKEY_ALT_ID    = 9003; // Alternatif tetikleyici (varsayilan F8 / Fn+F8)

constexpr int IDC_BTN_TOGGLE   = 1001;
constexpr int IDC_BTN_PURGE    = 1002;
constexpr int IDC_BTN_CONFIG   = 1003;
constexpr int IDC_BTN_RELOAD   = 1004;
constexpr int IDC_BTN_CLEAR    = 1005;
constexpr int IDC_BTN_TRAY     = 1006;
constexpr int IDC_EDIT_LOG     = 1007;
constexpr int IDC_BTN_MONITOR  = 1008;

// Ayar penceresi kontrolleri
constexpr int IDC_SET_NEUTRALIZE = 3001;
constexpr int IDC_SET_SUSPEND    = 3002;
constexpr int IDC_SET_UDP        = 3003;
constexpr int IDC_SET_SMARTLAN   = 3004;
constexpr int IDC_SET_STRICT     = 3005;
constexpr int IDC_SET_BRIGHTNESS = 3006;
constexpr int IDC_SET_WATCHDOG   = 3010;
constexpr int IDC_SET_POLICY     = 3011;
constexpr int IDC_SET_LOCK       = 3012;
constexpr int IDC_SET_UNLOCK     = 3013;
constexpr int IDC_SET_POLL       = 3014;
constexpr int IDC_SET_ALTKEY     = 3015;
constexpr int IDC_SET_EXES       = 3020;
constexpr int IDC_SET_DIRS       = 3021;
constexpr int IDC_SET_IPS        = 3022;
constexpr int IDC_SET_SAVE       = 3030;
constexpr int IDC_SET_CANCEL     = 3031;
constexpr int IDC_SET_DEFAULTS   = 3032;
constexpr int IDC_SET_OPENINI    = 3033;
constexpr int IDC_SET_MONITOR    = 3034;

// Monitor secim penceresi kontrolleri
constexpr int IDC_MON_LIST   = 3201;
constexpr int IDC_MON_RESCAN = 3202;
constexpr int IDC_MON_SELECT = 3203;
constexpr int IDC_MON_CANCEL = 3204;

constexpr const wchar_t* AEGIS_SETTINGS_CLASS = L"AEGIS_LOCK_V9_SETTINGS";
constexpr const wchar_t* AEGIS_MONITOR_CLASS  = L"AEGIS_LOCK_V9_MONITOR";

constexpr int IDM_TRAY_SHOW    = 2001;
constexpr int IDM_TRAY_TOGGLE  = 2002;
constexpr int IDM_TRAY_RELOAD  = 2003;
constexpr int IDM_TRAY_EXIT    = 2004;

// Koyu Tema Renk Paleti (Modern Dark UI)
constexpr COLORREF CLR_BG         = RGB(13, 17, 23);   // Ana arka plan (#0D1117)
constexpr COLORREF CLR_SURFACE    = RGB(22, 27, 34);   // Kart / log arka plani (#161B22)
constexpr COLORREF CLR_BORDER     = RGB(48, 54, 61);   // Ince kenarlik (#30363D)
constexpr COLORREF CLR_TEXT       = RGB(230, 237, 243);// Ana metin (#E6EDF3)
constexpr COLORREF CLR_MUTED      = RGB(139, 148, 158);// Ikincil metin (#8B949E)
constexpr COLORREF CLR_ACCENT     = RGB(31, 111, 235); // Kilit Baslat (Mavi)
constexpr COLORREF CLR_ACCENT_DN  = RGB(24, 88, 190);  // Basili Mavi
constexpr COLORREF CLR_DANGER     = RGB(218, 54, 51);  // Kilit Kaldir (Kirmizi)
constexpr COLORREF CLR_DANGER_DN  = RGB(182, 35, 36);  // Basili Kirmizi
constexpr COLORREF CLR_SUCCESS    = RGB(35, 134, 54);  // Koruma Aktif Yesili
constexpr COLORREF CLR_WARN       = RGB(210, 153, 34); // Islemde Turuncusu
constexpr COLORREF CLR_BTN_SEC    = RGB(33, 38, 45);   // Ikincil buton
constexpr COLORREF CLR_BTN_SEC_DN = RGB(48, 54, 61);   // Ikincil buton basili

enum class ShieldState : int {
    Idle = 0,
    Busy = 1,
    Locked = 2
};

enum class WorkerCmd {
    Lock,
    Unlock,
    PurgeOnly,
    ReloadConfig,
    Shutdown
};

struct AegisStats {
    size_t jailedApps = 0;
    size_t neutralizedProcs = 0; // Dondurulan veya sonlandirilan surec sayisi
    size_t bannedIps = 0;
    size_t tornSessions = 0;
};

struct BrightnessReading {
    int percent = 0;
    std::wstring monitorName;
    std::wstring method;
    std::wstring monitorId;
};

struct HotkeySpec {
    bool enabled = false;
    bool valid = true;
    UINT modifiers = 0;
    UINT vk = 0;
    std::wstring canonical;
};

// ============================================================================
// RAII Yardimcilari (WSA, COM, BSTR)
// ============================================================================
class WsaGuard {
public:
    WsaGuard() {
        WSADATA wsa{};
        ok_ = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
    }
    ~WsaGuard() {
        if (ok_) WSACleanup();
    }
    WsaGuard(const WsaGuard&) = delete;
    WsaGuard& operator=(const WsaGuard&) = delete;
    bool ok() const { return ok_; }

private:
    bool ok_ = false;
};

class ComGuard {
public:
    ComGuard() {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        ok_ = SUCCEEDED(hr);
    }
    ~ComGuard() {
        if (ok_) CoUninitialize();
    }
    ComGuard(const ComGuard&) = delete;
    ComGuard& operator=(const ComGuard&) = delete;
    bool ok() const { return ok_; }

private:
    bool ok_ = false;
};

template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    ~ComPtr() { reset(); }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;

    T* get() const { return ptr_; }
    T** put() {
        reset();
        return &ptr_;
    }
    T* operator->() const { return ptr_; }
    explicit operator bool() const { return ptr_ != nullptr; }

    void reset() {
        if (ptr_) {
            ptr_->Release();
            ptr_ = nullptr;
        }
    }

private:
    T* ptr_ = nullptr;
};

class BstrGuard {
public:
    explicit BstrGuard(const std::wstring& s) : bstr_(SysAllocString(s.c_str())) {}
    ~BstrGuard() {
        if (bstr_) SysFreeString(bstr_);
    }
    BstrGuard(const BstrGuard&) = delete;
    BstrGuard& operator=(const BstrGuard&) = delete;
    BSTR get() const { return bstr_; }

private:
    BSTR bstr_ = nullptr;
};

// ============================================================================
// String, UTF-8, Hash ve Sistem Yardimcilari
// ============================================================================
void copyWideStr(wchar_t* dst, size_t cap, const wchar_t* src) {
    if (!dst || cap == 0) return;
    size_t i = 0;
    if (src) {
        for (; i + 1 < cap && src[i] != L'\0'; ++i) {
            dst[i] = src[i];
        }
    }
    dst[i] = L'\0';
}

std::wstring toLowerW(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return s;
}

std::wstring trimW(const std::wstring& s) {
    size_t start = s.find_first_not_of(L" \t\r\n");
    if (start == std::wstring::npos) return L"";
    size_t end = s.find_last_not_of(L" \t\r\n");
    return s.substr(start, end - start + 1);
}

std::string wideToUtf8(const std::wstring& wstr) {
    if (wstr.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), static_cast<int>(wstr.size()),
                                     nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), static_cast<int>(wstr.size()),
                        out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring utf8ToWide(const std::string& str) {
    if (str.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), static_cast<int>(str.size()),
                                     nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), static_cast<int>(str.size()),
                        out.data(), needed);
    return out;
}

std::wstring fnv1aHex(const std::wstring& input) {
    uint64_t hash = 14695981039346656037ULL;
    for (wchar_t c : input) {
        hash ^= static_cast<uint64_t>(c);
        hash *= 1099511628211ULL;
    }
    std::wstringstream ss;
    ss << std::hex << std::setw(16) << std::setfill(L'0') << hash;
    return ss.str();
}

fs::path getExecutablePath() {
    std::wstring buf(4096, L'\0');
    DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    if (len == 0) return fs::current_path() / L"aegis_v9.exe";
    buf.resize(len);
    return fs::path(buf);
}

bool isAdmin() {
    BOOL isRunAsAdmin = FALSE;
    PSID adminGroup = nullptr;
    SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
    if (AllocateAndInitializeSid(&ntAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                 DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &adminGroup)) {
        CheckTokenMembership(nullptr, adminGroup, &isRunAsAdmin);
        FreeSid(adminGroup);
    }
    return isRunAsAdmin == TRUE;
}

// SeDebugPrivilege etkinlestirme (Korumali servis sureclerini askiya almak / sonlandirmak icin)
bool enableDebugPrivilege() {
    HANDLE hToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) {
        return false;
    }
    TOKEN_PRIVILEGES tp{};
    LUID luid{};
    if (!LookupPrivilegeValueW(nullptr, SE_DEBUG_NAME, &luid)) {
        CloseHandle(hToken);
        return false;
    }
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Luid = luid;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    BOOL ok = AdjustTokenPrivileges(hToken, FALSE, &tp, sizeof(TOKEN_PRIVILEGES), nullptr, nullptr);
    DWORD err = GetLastError();
    CloseHandle(hToken);
    return (ok == TRUE && err == ERROR_SUCCESS);
}

// Guvenlik Yamasi: Administrator yetkili uygulamadan Not Defteri'ni STANDART (Explorer) yetkisiyle baslatma
// UAC Privilege Escalation (Not Defteri Dosya->Ac uzerinden admin cmd acma) acigini tamamen kapatir.
bool launchUnelevatedNotepad(const fs::path& filePath) {
    HWND shellWnd = GetShellWindow();
    if (!shellWnd) return false;

    DWORD explorerPid = 0;
    GetWindowThreadProcessId(shellWnd, &explorerPid);
    if (explorerPid == 0) return false;

    HANDLE hExplorer = OpenProcess(PROCESS_CREATE_PROCESS, FALSE, explorerPid);
    if (!hExplorer) return false;

    SIZE_T attrSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attrSize);
    std::vector<BYTE> attrBuf(attrSize);
    auto* attrList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrBuf.data());

    if (!InitializeProcThreadAttributeList(attrList, 1, 0, &attrSize)) {
        CloseHandle(hExplorer);
        return false;
    }

    if (!UpdateProcThreadAttribute(attrList, 0, PROC_THREAD_ATTRIBUTE_PARENT_PROCESS,
                                   &hExplorer, sizeof(HANDLE), nullptr, nullptr)) {
        DeleteProcThreadAttributeList(attrList);
        CloseHandle(hExplorer);
        return false;
    }

    STARTUPINFOEXW siex{};
    siex.StartupInfo.cb = sizeof(STARTUPINFOEXW);
    siex.lpAttributeList = attrList;

    std::wstring cmdLine = L"notepad.exe \"" + filePath.wstring() + L"\"";
    std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back(L'\0');

    PROCESS_INFORMATION pi{};
    BOOL created = CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE,
                                  EXTENDED_STARTUPINFO_PRESENT | CREATE_NEW_CONSOLE,
                                  nullptr, nullptr, &siex.StartupInfo, &pi);

    if (created) {
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }

    DeleteProcThreadAttributeList(attrList);
    CloseHandle(hExplorer);
    return created == TRUE;
}

void enableDpiAwareness() {
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        using SetDpiCtxFn = BOOL(WINAPI*)(HANDLE);
        auto fn = reinterpret_cast<SetDpiCtxFn>(GetProcAddress(hUser32, "SetProcessDpiAwarenessContext"));
        if (fn) {
            if (fn(reinterpret_cast<HANDLE>(static_cast<intptr_t>(-4)))) return;
        }
    }
    SetProcessDPIAware();
}

void enableDarkTitleBar(HWND hwnd) {
    HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");
    if (!hDwm) return;
    using DwmSetAttrFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    auto fn = reinterpret_cast<DwmSetAttrFn>(GetProcAddress(hDwm, "DwmSetWindowAttribute"));
    if (fn) {
        BOOL dark = TRUE;
        if (FAILED(fn(hwnd, 20, &dark, sizeof(dark)))) {
            fn(hwnd, 19, &dark, sizeof(dark));
        }
    }
    FreeLibrary(hDwm);
}

void applyDarkControlTheme(HWND hwnd) {
    if (!hwnd) return;
    using SetWindowThemeFn = HRESULT(WINAPI*)(HWND, LPCWSTR, LPCWSTR);
    static SetWindowThemeFn fn = []() -> SetWindowThemeFn {
        HMODULE hUx = LoadLibraryW(L"uxtheme.dll");
        if (!hUx) return nullptr;
        return reinterpret_cast<SetWindowThemeFn>(GetProcAddress(hUx, "SetWindowTheme"));
    }();
    if (fn) fn(hwnd, L"DarkMode_Explorer", nullptr);
}

HICON loadShieldIcon() {
    HICON hIcon = LoadIconW(nullptr, IDI_SHIELD);
    if (!hIcon) hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    return hIcon;
}

// ============================================================================
// Evrensel DDC/CI Monitor Tarayicisi (Tum bagli monitorler + kalici kimlik)
// ============================================================================
struct MonitorEntry {
    std::wstring id;            // \\.\DISPLAY1|Lenovo E24-28|0
    std::wstring deviceName;    // \\.\DISPLAY1
    std::wstring description;   // PHYSICAL_MONITOR dostu ad
    int indexOnDevice = 0;
    bool ddcCiCapable = false;
    bool brightnessReadable = false;
    int brightnessPercent = 0;
    std::wstring method;
};

std::wstring makeMonitorId(const std::wstring& deviceName, const std::wstring& desc, int indexOnDevice) {
    return (deviceName.empty() ? L"?" : deviceName) + L"|" + desc + L"|" + std::to_wstring(indexOnDevice);
}

std::wstring prettyMonitorLabel(const std::wstring& value) {
    std::wstring v = trimW(value);
    if (v.empty()) return L"Otomatik (ilk okunabilen DDC/CI monitor)";
    size_t p1 = v.find(L'|');
    if (p1 != std::wstring::npos) {
        size_t p2 = v.find(L'|', p1 + 1);
        if (p2 != std::wstring::npos) {
            std::wstring dev = v.substr(0, p1);
            std::wstring desc = v.substr(p1 + 1, p2 - p1 - 1);
            if (!desc.empty()) {
                return dev.empty() || dev == L"?" ? desc : desc + L" (" + dev + L")";
            }
        }
    }
    return v;
}

bool monitorMatchesPreference(const MonitorEntry& m, const std::wstring& prefLower) {
    if (prefLower.empty()) return true;
    if (toLowerW(m.id) == prefLower) return true;
    if (toLowerW(m.deviceName) == prefLower) return true;
    return toLowerW(m.description).find(prefLower) != std::wstring::npos;
}

bool queryBrightnessOnPhysical(HANDLE hPhys, int& pctOut, std::wstring& methodOut) {
    DWORD minB = 0, curB = 0, maxB = 0;
    if (GetMonitorBrightness(hPhys, &minB, &curB, &maxB)) {
        if (maxB > minB) {
            pctOut = static_cast<int>(
                ((static_cast<uint64_t>(curB - minB)) * 100ULL + ((maxB - minB) / 2ULL)) /
                static_cast<uint64_t>(maxB - minB));
        } else {
            pctOut = static_cast<int>(curB);
        }
        methodOut = L"High-Level DDC/CI";
        return true;
    }

    GetVCPFeatureFn pGetVCP = resolveGetVcpFeature();
    if (pGetVCP != nullptr) {
        AEGIS_MC_VCP_CODE_TYPE vcpType = AEGIS_MC_MOMENTARY;
        DWORD vcpCur = 0, vcpMax = 0;
        if (pGetVCP(hPhys, 0x10, &vcpType, &vcpCur, &vcpMax)) {
            if (vcpMax > 0) {
                pctOut = static_cast<int>(
                    (static_cast<uint64_t>(vcpCur) * 100ULL + (vcpMax / 2ULL)) /
                    static_cast<uint64_t>(vcpMax));
            } else {
                pctOut = static_cast<int>(vcpCur);
            }
            methodOut = L"Low-Level VCP 0x10";
            return true;
        }
    }
    return false;
}

std::mutex g_monitorScanMutex;
std::unordered_map<std::wstring, bool> g_ddcCapabilityCache;

struct MonitorScanCtx {
    std::vector<MonitorEntry>* out = nullptr;
    std::wstring preferredLower;
    bool stopWhenMatched = false;
};

BOOL CALLBACK EnumDdcMonitorsProc(HMONITOR hMon, HDC, LPRECT, LPARAM lp) {
    auto* ctx = reinterpret_cast<MonitorScanCtx*>(lp);

    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(MONITORINFOEXW);
    std::wstring deviceName;
    if (GetMonitorInfoW(hMon, &mi)) {
        deviceName = mi.szDevice;
    }

    DWORD numPhysical = 0;
    if (!GetNumberOfPhysicalMonitorsFromHMONITOR(hMon, &numPhysical) || numPhysical == 0) {
        return TRUE;
    }

    std::vector<PHYSICAL_MONITOR> monitors(numPhysical);
    if (!GetPhysicalMonitorsFromHMONITOR(hMon, numPhysical, monitors.data())) {
        return TRUE;
    }

    GetVCPFeatureFn pGetVCP = resolveGetVcpFeature();
    bool stopEnumeration = false;

    for (DWORD i = 0; i < numPhysical; ++i) {
        MonitorEntry e;
        e.deviceName = deviceName;
        e.indexOnDevice = static_cast<int>(i);
        e.description = trimW(monitors[i].szPhysicalMonitorDescription);
        if (e.description.empty()) e.description = L"Monitor #" + std::to_wstring(i + 1);
        e.id = makeMonitorId(e.deviceName, e.description, e.indexOnDevice);

        HANDLE hPhys = monitors[i].hPhysicalMonitor;
        e.brightnessReadable = queryBrightnessOnPhysical(hPhys, e.brightnessPercent, e.method);

        if (e.brightnessReadable) {
            e.ddcCiCapable = true;
            g_ddcCapabilityCache[e.id] = true;
        } else {
            auto cached = g_ddcCapabilityCache.find(e.id);
            if (cached != g_ddcCapabilityCache.end()) {
                e.ddcCiCapable = cached->second;
            } else {
                bool capable = false;
                DWORD caps = 0, colorTemps = 0;
                if (GetMonitorCapabilities(hPhys, &caps, &colorTemps)) {
                    capable = true;
                }
                if (!capable && pGetVCP != nullptr) {
                    const BYTE probeCodes[] = {0xDF, 0x02};
                    for (BYTE code : probeCodes) {
                        AEGIS_MC_VCP_CODE_TYPE vcpType = AEGIS_MC_MOMENTARY;
                        DWORD cur = 0, max = 0;
                        if (pGetVCP(hPhys, code, &vcpType, &cur, &max)) {
                            capable = true;
                            break;
                        }
                    }
                }
                g_ddcCapabilityCache[e.id] = capable;
                e.ddcCiCapable = capable;
            }
        }

        if (!e.ddcCiCapable) continue;
        ctx->out->push_back(e);

        if (ctx->stopWhenMatched && e.brightnessReadable &&
            monitorMatchesPreference(e, ctx->preferredLower)) {
            stopEnumeration = true;
            break;
        }
    }

    DestroyPhysicalMonitors(numPhysical, monitors.data());
    return stopEnumeration ? FALSE : TRUE;
}

void scanDdcMonitorsImpl(const std::wstring& preferred,
                         bool stopWhenMatched,
                         bool refreshCapabilities,
                         std::vector<MonitorEntry>& out) {
    std::lock_guard<std::mutex> lock(g_monitorScanMutex);
    if (refreshCapabilities) g_ddcCapabilityCache.clear();

    MonitorScanCtx ctx;
    ctx.out = &out;
    ctx.preferredLower = toLowerW(trimW(preferred));
    ctx.stopWhenMatched = stopWhenMatched;

    EnumDisplayMonitors(nullptr, nullptr, EnumDdcMonitorsProc, reinterpret_cast<LPARAM>(&ctx));
}

std::vector<MonitorEntry> scanDdcMonitors(bool refreshCapabilities = false) {
    std::vector<MonitorEntry> out;
    scanDdcMonitorsImpl(L"", false, refreshCapabilities, out);
    return out;
}

std::optional<BrightnessReading> selectBrightnessReading(const std::vector<MonitorEntry>& monitors,
                                                         const std::wstring& preferred,
                                                         std::wstring* failureReasonOut = nullptr) {
    std::wstring prefLower = toLowerW(trimW(preferred));
    auto makeReading = [](const MonitorEntry& m) {
        return BrightnessReading{m.brightnessPercent, m.description, m.method, m.id};
    };
    auto setReason = [&](const std::wstring& reason) {
        if (failureReasonOut) *failureReasonOut = reason;
    };

    if (prefLower.empty()) {
        for (const auto& m : monitors) {
            if (m.brightnessReadable) {
                return makeReading(m);
            }
        }
        if (monitors.empty()) {
            setReason(L"DDC/CI destekli monitor bulunamadi");
        } else {
            setReason(L"DDC/CI monitor bulundu ancak parlaklik okunamiyor");
        }
        return std::nullopt;
    }

    bool anyMatch = false;
    const MonitorEntry* firstUnreadableMatch = nullptr;
    for (const auto& m : monitors) {
        if (!monitorMatchesPreference(m, prefLower)) continue;
        anyMatch = true;
        if (m.brightnessReadable) {
            return makeReading(m);
        }
        if (!firstUnreadableMatch) firstUnreadableMatch = &m;
    }

    if (firstUnreadableMatch) {
        setReason(L"Secili monitorde parlaklik okunamiyor: " + firstUnreadableMatch->description);
    } else if (anyMatch) {
        setReason(L"Secili monitorun parlakligi okunamiyor: " + preferred);
    } else if (monitors.empty()) {
        setReason(L"DDC/CI destekli monitor bulunamadi (secili: " + preferred + L")");
    } else {
        setReason(L"Secili monitor bulunamadi: " + preferred);
    }
    return std::nullopt;
}

std::optional<BrightnessReading> tryGetMonitorBrightness(const std::wstring& preferredMonitorFilter,
                                                         std::wstring* failureReasonOut = nullptr) {
    std::wstring pref = trimW(preferredMonitorFilter);
    std::vector<MonitorEntry> monitors;
    scanDdcMonitorsImpl(pref, true, false, monitors);
    return selectBrightnessReading(monitors, pref, failureReasonOut);
}

// ============================================================================
// Global Kisayol Ayristirici (Alternatif Tetikleyici: F8 / Fn+F8 / Ctrl+Alt+B)
// ============================================================================
std::wstring keyNameFromVk(UINT vk) {
    if (vk >= VK_F1 && vk <= VK_F24) return L"F" + std::to_wstring(vk - VK_F1 + 1);
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::wstring(1, static_cast<wchar_t>(vk));
    switch (vk) {
        case VK_SPACE: return L"Space";
        case VK_RETURN: return L"Enter";
        case VK_TAB: return L"Tab";
        case VK_ESCAPE: return L"Esc";
        case VK_BACK: return L"Backspace";
        case VK_DELETE: return L"Delete";
        case VK_INSERT: return L"Insert";
        case VK_HOME: return L"Home";
        case VK_END: return L"End";
        case VK_PRIOR: return L"PgUp";
        case VK_NEXT: return L"PgDn";
        case VK_LEFT: return L"Left";
        case VK_RIGHT: return L"Right";
        case VK_UP: return L"Up";
        case VK_DOWN: return L"Down";
        case VK_SNAPSHOT: return L"PrintScreen";
        case VK_PAUSE: return L"Pause";
        case VK_SCROLL: return L"ScrollLock";
        case VK_NUMLOCK: return L"NumLock";
        case VK_CAPITAL: return L"CapsLock";
        default: return L"";
    }
}

std::optional<UINT> vkFromKeyName(const std::wstring& token) {
    std::wstring t = toLowerW(trimW(token));
    if (t.empty()) return std::nullopt;
    if (t.size() >= 2 && t[0] == L'f') {
        bool digitsOnly = true;
        for (size_t i = 1; i < t.size(); ++i) {
            if (t[i] < L'0' || t[i] > L'9') { digitsOnly = false; break; }
        }
        if (digitsOnly) {
            int n = 0;
            try { n = std::stoi(t.substr(1)); } catch (...) { return std::nullopt; }
            if (n >= 1 && n <= 24) return static_cast<UINT>(VK_F1 + n - 1);
            return std::nullopt;
        }
    }
    if (t.size() == 1) {
        wchar_t c = t[0];
        if (c >= L'a' && c <= L'z') return static_cast<UINT>(std::towupper(c));
        if (c >= L'0' && c <= L'9') return static_cast<UINT>(c);
    }
    if (t == L"space") return VK_SPACE;
    if (t == L"enter" || t == L"return") return VK_RETURN;
    if (t == L"tab") return VK_TAB;
    if (t == L"esc" || t == L"escape") return VK_ESCAPE;
    if (t == L"backspace" || t == L"back") return VK_BACK;
    if (t == L"delete" || t == L"del") return VK_DELETE;
    if (t == L"insert" || t == L"ins") return VK_INSERT;
    if (t == L"home") return VK_HOME;
    if (t == L"end") return VK_END;
    if (t == L"pgup" || t == L"pageup") return VK_PRIOR;
    if (t == L"pgdn" || t == L"pagedown") return VK_NEXT;
    if (t == L"left") return VK_LEFT;
    if (t == L"right") return VK_RIGHT;
    if (t == L"up") return VK_UP;
    if (t == L"down") return VK_DOWN;
    if (t == L"printscreen" || t == L"prtsc") return VK_SNAPSHOT;
    if (t == L"pause") return VK_PAUSE;
    if (t == L"scrolllock") return VK_SCROLL;
    if (t == L"numlock") return VK_NUMLOCK;
    if (t == L"capslock") return VK_CAPITAL;
    return std::nullopt;
}

bool parseHotkeySpec(const std::wstring& raw, HotkeySpec& out) {
    out = HotkeySpec{};
    std::wstring text = trimW(raw);
    std::wstring lowerAll = toLowerW(text);
    if (text.empty() || lowerAll == L"none" || lowerAll == L"off" || lowerAll == L"kapali" ||
        lowerAll == L"yok") {
        out.enabled = false;
        out.valid = true;
        out.canonical = L"Kapali";
        return true;
    }

    size_t pos = 0;
    bool hasKey = false;
    UINT mods = 0;
    UINT vk = 0;
    while (pos <= text.size()) {
        size_t plus = text.find(L'+', pos);
        std::wstring tok = trimW(plus == std::wstring::npos ? text.substr(pos) : text.substr(pos, plus - pos));
        if (tok.empty()) {
            out.valid = false;
            out.canonical = text;
            return false;
        }
        std::wstring tl = toLowerW(tok);
        if (tl == L"ctrl" || tl == L"control" || tl == L"kontrol") {
            mods |= MOD_CONTROL;
        } else if (tl == L"alt") {
            mods |= MOD_ALT;
        } else if (tl == L"shift") {
            mods |= MOD_SHIFT;
        } else if (tl == L"win" || tl == L"windows" || tl == L"meta") {
            mods |= MOD_WIN;
        } else if (tl == L"fn") {
            // Fn donanim katmanindan gelir; Windows'a genellikle F8 olarak ulasir.
        } else {
            auto parsedVk = vkFromKeyName(tok);
            if (!parsedVk.has_value() || hasKey) {
                out.valid = false;
                out.canonical = text;
                return false;
            }
            vk = parsedVk.value();
            hasKey = true;
        }
        if (plus == std::wstring::npos) break;
        pos = plus + 1;
    }

    if (!hasKey) {
        out.valid = false;
        out.canonical = text;
        return false;
    }

    std::wstring keyName = keyNameFromVk(vk);
    if (keyName.empty()) {
        out.valid = false;
        out.canonical = text;
        return false;
    }

    out.enabled = true;
    out.valid = true;
    out.modifiers = mods;
    out.vk = vk;
    out.canonical = L"";
    if (mods & MOD_CONTROL) out.canonical += L"Ctrl+";
    if (mods & MOD_ALT) out.canonical += L"Alt+";
    if (mods & MOD_SHIFT) out.canonical += L"Shift+";
    if (mods & MOD_WIN) out.canonical += L"Win+";
    out.canonical += keyName;
    return true;
}

std::wstring hotkeyDisplayName(const std::wstring& raw) {
    HotkeySpec spec;
    if (!parseHotkeySpec(raw, spec)) return trimW(raw) + L" (gecersiz)";
    if (!spec.enabled) return L"Kapali";
    return spec.canonical;
}

std::vector<fs::path> getScanBaseDirectories() {
    const KNOWNFOLDERID folderIds[] = {
        FOLDERID_ProgramFiles,
        FOLDERID_ProgramFilesX86,
        FOLDERID_ProgramData,
        FOLDERID_LocalAppData,
        FOLDERID_RoamingAppData
    };
    std::vector<fs::path> result;
    std::unordered_set<std::wstring> seen;
    for (const auto& fid : folderIds) {
        PWSTR pathPtr = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(fid, 0, nullptr, &pathPtr)) && pathPtr) {
            fs::path p(pathPtr);
            CoTaskMemFree(pathPtr);
            if (seen.insert(toLowerW(p.wstring())).second) {
                result.push_back(std::move(p));
            }
        }
    }
    return result;
}

// ============================================================================
// Thread-Safe Logger (Dosya + GUI Canli Log Akisi)
// ============================================================================
class GuiLogger {
public:
    explicit GuiLogger(const fs::path& logPath) {
        file_.open(logPath, std::ios::out | std::ios::app);
    }

    void attachWindow(HWND hwnd) {
        hwnd_.store(hwnd);
    }

    void log(const std::wstring& level, const std::wstring& msg) {
        std::wstring line = L"[" + currentTimestamp() + L"] [" + level + L"] " + msg;
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (file_.is_open()) {
                file_ << wideToUtf8(line) << "\n";
                file_.flush();
            }
        }
        HWND target = hwnd_.load();
        if (target && IsWindow(target)) {
            auto* heapStr = new std::wstring(std::move(line));
            if (!PostMessageW(target, WM_AEGIS_LOG, 0, reinterpret_cast<LPARAM>(heapStr))) {
                delete heapStr;
            }
        }
    }

private:
    static std::wstring currentTimestamp() {
        auto now = std::chrono::system_clock::now();
        std::time_t t = std::chrono::system_clock::to_time_t(now);
        std::tm localTm{};
        localtime_s(&localTm, &t);
        std::wstringstream ss;
        ss << std::put_time(&localTm, L"%H:%M:%S");
        return ss.str();
    }

    std::atomic<HWND> hwnd_{nullptr};
    std::mutex mtx_;
    std::ofstream file_;
};

// ============================================================================
// Harici Konfigurasyon (aegis.ini)
// ============================================================================
struct AegisConfig {
    std::unordered_set<std::wstring> targetExes = {
        L"client32.exe",
        L"runplugin.exe",
        L"remcmdstub.exe",
        L"pcicfgui.exe",
        L"insthlp.exe",
        L"veyon-service.exe",
        L"veyon-worker.exe",
        L"veyon-server.exe",
        L"lskhlp.exe",
        L"student.exe",
        L"tvnserver.exe",
        L"winvnc.exe",
        L"anydesk.exe",
        L"teamviewer.exe",
        L"teamviewer_service.exe",
        L"rustdesk.exe"
    };

    std::vector<std::wstring> targetDirs = {
        L"netsupport", L"veyon", L"lanschool", L"tightvnc",
        L"ultravnc", L"anydesk", L"teamviewer", L"rustdesk"
    };

    std::unordered_set<std::wstring> extraWhitelistIPs;
    int watchdogIntervalMs = 400;
    int policyCheckCycles = 4;

    // Surec Yonetimi Modu:
    // true  = NtSuspendProcess ile dondur (SCM servisi yeniden baslatamaz, sessiz etkisizlestirme - ONERILEN)
    // false = TerminateProcess ile dogrudan sonlandir
    bool suspendInsteadOfKill = true;
    bool neutralizeTargetProcesses = true;
    bool blockTargetUdpPorts = true;

    // Akilli LAN Korumasi:
    // true  = Yerel agda sadece hedef ajan PID'lerine ait veya izinsiz SYN_RCVD baglantilarini kes (SMB/Yazici bozulmaz)
    // false = Yerel agdaki tum ESTABLISHED baglantilari kes (Siki/Paranoyak Mod)
    bool smartLanProtection = true;

    // Firewall Blok Modu:
    // false = Akilli kural bazli blok (DHCP ve yerel ag kesilmez)
    // true  = BlockAllInboundTraffic aktif (Tum gelen trafigi kilitler)
    bool strictBlockAllInbound = false;

    // Cift yonlu parlaklik tetikleyici ayarlari
    bool brightnessTriggerEnabled = true;
    int lockBrightness = 67;
    int unlockBrightness = -1;
    int brightnessPollMs = 1000;
    // Bos = Otomatik (ilk parlakligi okunabilen DDC/CI monitor).
    // Aksi halde Monitor Sec penceresinin yazdigi kalici kimlik veya eski usul model alt dizgisi.
    std::wstring preferredMonitor;
    // Parlaklik okunamayan monitorler icin global alternatif tetikleyici (orn. F8, Fn+F8, Ctrl+Alt+B).
    // Bos / none / off = devre disi.
    std::wstring alternateTriggerKey = L"F8";
};

bool writeConfig(const fs::path& cfgPath, const AegisConfig& cfg) {
    std::ofstream out(cfgPath, std::ios::out | std::ios::trunc);
    if (!out.is_open()) return false;
    out << "# AEGIS-LOCK v9.0 Yapilandirma Dosyasi\n"
        << "# Bu dosyayi arayuzdeki 'Ayarlar' penceresinden veya elle duzenleyebilirsiniz.\n\n"
        << "[Settings]\n"
        << "WatchdogIntervalMs=" << cfg.watchdogIntervalMs << "\n"
        << "PolicyCheckCycles=" << cfg.policyCheckCycles << "\n"
        << "NeutralizeTargetProcesses=" << (cfg.neutralizeTargetProcesses ? 1 : 0) << "\n"
        << "SuspendInsteadOfKill=" << (cfg.suspendInsteadOfKill ? 1 : 0) << "\n"
        << "BlockTargetUdpPorts=" << (cfg.blockTargetUdpPorts ? 1 : 0) << "\n"
        << "SmartLanProtection=" << (cfg.smartLanProtection ? 1 : 0) << "\n"
        << "StrictBlockAllInbound=" << (cfg.strictBlockAllInbound ? 1 : 0) << "\n"
        << "BrightnessTriggerEnabled=" << (cfg.brightnessTriggerEnabled ? 1 : 0) << "\n"
        << "LockBrightness=" << cfg.lockBrightness << "\n"
        << "UnlockBrightness=" << cfg.unlockBrightness << "\n"
        << "BrightnessPollMs=" << cfg.brightnessPollMs << "\n"
        << "PreferredMonitor=" << wideToUtf8(cfg.preferredMonitor) << "\n"
        << "AlternateTriggerKey=" << wideToUtf8(cfg.alternateTriggerKey) << "\n\n"
        << "[TargetExes]\n";
    std::vector<std::wstring> exes(cfg.targetExes.begin(), cfg.targetExes.end());
    std::sort(exes.begin(), exes.end());
    for (const auto& exe : exes) out << wideToUtf8(exe) << "\n";
    out << "\n[TargetDirs]\n";
    for (const auto& dir : cfg.targetDirs) out << wideToUtf8(dir) << "\n";
    out << "\n[WhitelistIPs]\n"
        << "# Ozel muaf IP adreslerini her satira bir tane olacak sekilde ekleyin\n";
    std::vector<std::wstring> ips(cfg.extraWhitelistIPs.begin(), cfg.extraWhitelistIPs.end());
    std::sort(ips.begin(), ips.end());
    for (const auto& ip : ips) out << wideToUtf8(ip) << "\n";
    return out.good();
}

AegisConfig loadOrCreateConfig(const fs::path& cfgPath, GuiLogger& logger) {
    AegisConfig cfg;
    std::error_code ec;
    if (!fs::exists(cfgPath, ec)) {
        writeConfig(cfgPath, cfg);
        logger.log(L"INFO", L"Varsayilan aegis.ini olusturuldu (v9.0 Evrensel Monitor + Ayar Arayuzu).");
        return cfg;
    }

    std::ifstream in(cfgPath);
    if (!in.is_open()) return cfg;

    std::unordered_set<std::wstring> parsedExes;
    std::vector<std::wstring> parsedDirs;
    std::wstring section;
    std::string rawLine;

    while (std::getline(in, rawLine)) {
        std::wstring line = trimW(utf8ToWide(rawLine));
        if (line.empty() || line[0] == L'#' || line[0] == L';') continue;
        if (line.front() == L'[' && line.back() == L']') {
            section = toLowerW(line.substr(1, line.size() - 2));
            continue;
        }
        if (section == L"settings") {
            size_t eq = line.find(L'=');
            if (eq != std::wstring::npos) {
                std::wstring key = toLowerW(trimW(line.substr(0, eq)));
                std::wstring val = trimW(line.substr(eq + 1));
                auto parseBool = [](const std::wstring& v) {
                    return (v == L"1" || toLowerW(v) == L"true");
                };
                try {
                    if (key == L"watchdogintervalms") {
                        cfg.watchdogIntervalMs = std::max(100, std::stoi(val));
                    } else if (key == L"policycheckcycles") {
                        cfg.policyCheckCycles = std::max(1, std::stoi(val));
                    } else if (key == L"neutralizetargetprocesses" || key == L"terminatetargetprocesses") {
                        cfg.neutralizeTargetProcesses = parseBool(val);
                    } else if (key == L"suspendinsteadofkill") {
                        cfg.suspendInsteadOfKill = parseBool(val);
                    } else if (key == L"blocktargetudpports") {
                        cfg.blockTargetUdpPorts = parseBool(val);
                    } else if (key == L"smartlanprotection") {
                        cfg.smartLanProtection = parseBool(val);
                    } else if (key == L"strictblockallinbound") {
                        cfg.strictBlockAllInbound = parseBool(val);
                    } else if (key == L"brightnesstriggerenabled") {
                        cfg.brightnessTriggerEnabled = parseBool(val);
                    } else if (key == L"lockbrightness" || key == L"targetbrightness") {
                        cfg.lockBrightness = std::clamp(std::stoi(val), 0, 100);
                    } else if (key == L"unlockbrightness") {
                        int v = std::stoi(val);
                        cfg.unlockBrightness = (v < 0) ? -1 : std::clamp(v, 0, 100);
                    } else if (key == L"brightnesspollms") {
                        cfg.brightnessPollMs = std::max(250, std::stoi(val));
                    } else if (key == L"preferredmonitor") {
                        cfg.preferredMonitor = val;
                    } else if (key == L"alternatetriggerkey" || key == L"alttriggerkey" ||
                               key == L"alternatehotkey") {
                        cfg.alternateTriggerKey = val;
                    }
                } catch (...) {}
            }
        } else if (section == L"targetexes") {
            parsedExes.insert(toLowerW(line));
        } else if (section == L"targetdirs") {
            parsedDirs.push_back(toLowerW(line));
        } else if (section == L"whitelistips") {
            cfg.extraWhitelistIPs.insert(toLowerW(line));
        }
    }

    if (!parsedExes.empty()) cfg.targetExes = std::move(parsedExes);
    if (!parsedDirs.empty()) cfg.targetDirs = std::move(parsedDirs);
    return cfg;
}

// ============================================================================
// Native Windows Firewall COM Yoneticisi (Sadece Worker Thread Icinde Yasar)
// ============================================================================
struct ProfileBackup {
    NET_FW_PROFILE_TYPE2 profile = NET_FW_PROFILE2_PRIVATE;
    VARIANT_BOOL enabled = VARIANT_TRUE;
    VARIANT_BOOL blockAllInbound = VARIANT_FALSE;
    NET_FW_ACTION defaultIn = NET_FW_ACTION_BLOCK;
    NET_FW_ACTION defaultOut = NET_FW_ACTION_ALLOW;
    bool valid = false;
};

class FirewallManager {
public:
    bool init(GuiLogger& logger) {
        HRESULT hr = CoCreateInstance(CLSID_NetFwPolicy2, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_INetFwPolicy2, reinterpret_cast<void**>(policy_.put()));
        if (FAILED(hr) || !policy_) {
            logger.log(L"HATA", L"INetFwPolicy2 COM arayuzu baslatilamadi.");
            return false;
        }
        hr = policy_->get_Rules(rules_.put());
        if (FAILED(hr) || !rules_) {
            logger.log(L"HATA", L"Guvenlik duvari kural listesi alinamadi.");
            return false;
        }
        return true;
    }

    void backupProfiles() {
        const NET_FW_PROFILE_TYPE2 profiles[3] = {
            NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC
        };
        for (int i = 0; i < 3; ++i) {
            ProfileBackup b;
            b.profile = profiles[i];
            if (SUCCEEDED(policy_->get_FirewallEnabled(profiles[i], &b.enabled)) &&
                SUCCEEDED(policy_->get_BlockAllInboundTraffic(profiles[i], &b.blockAllInbound)) &&
                SUCCEEDED(policy_->get_DefaultInboundAction(profiles[i], &b.defaultIn)) &&
                SUCCEEDED(policy_->get_DefaultOutboundAction(profiles[i], &b.defaultOut))) {
                b.valid = true;
            }
            backups_[i] = b;
        }
    }

    void engageProfileLockdown(bool strictBlockAll) {
        const NET_FW_PROFILE_TYPE2 profiles[3] = {
            NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC
        };
        for (auto prof : profiles) {
            policy_->put_FirewallEnabled(prof, VARIANT_TRUE);
            policy_->put_BlockAllInboundTraffic(prof, strictBlockAll ? VARIANT_TRUE : VARIANT_FALSE);
            policy_->put_DefaultInboundAction(prof, NET_FW_ACTION_BLOCK);
            policy_->put_DefaultOutboundAction(prof, NET_FW_ACTION_ALLOW);
        }
    }

    bool ensurePolicyIntact(bool strictBlockAll, GuiLogger& logger) {
        const NET_FW_PROFILE_TYPE2 profiles[3] = {
            NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC
        };
        bool tampered = false;
        VARIANT_BOOL expectedBlockAll = strictBlockAll ? VARIANT_TRUE : VARIANT_FALSE;

        for (auto prof : profiles) {
            VARIANT_BOOL enabled = VARIANT_FALSE;
            VARIANT_BOOL blockAll = VARIANT_FALSE;
            NET_FW_ACTION defIn = NET_FW_ACTION_ALLOW;

            if (SUCCEEDED(policy_->get_FirewallEnabled(prof, &enabled)) &&
                SUCCEEDED(policy_->get_BlockAllInboundTraffic(prof, &blockAll)) &&
                SUCCEEDED(policy_->get_DefaultInboundAction(prof, &defIn))) {
                if (enabled != VARIANT_TRUE || blockAll != expectedBlockAll || defIn != NET_FW_ACTION_BLOCK) {
                    policy_->put_FirewallEnabled(prof, VARIANT_TRUE);
                    policy_->put_BlockAllInboundTraffic(prof, expectedBlockAll);
                    policy_->put_DefaultInboundAction(prof, NET_FW_ACTION_BLOCK);
                    tampered = true;
                }
            }
        }
        if (tampered) {
            logger.log(L"ALARM", L"Guvenlik duvari politikasina dis mudahale tespit edildi ve geri alindi!");
        }
        return tampered;
    }

    void restoreProfiles() {
        const NET_FW_PROFILE_TYPE2 profiles[3] = {
            NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC
        };
        for (int i = 0; i < 3; ++i) {
            if (backups_[i].valid) {
                policy_->put_FirewallEnabled(backups_[i].profile, backups_[i].enabled);
                policy_->put_BlockAllInboundTraffic(backups_[i].profile, backups_[i].blockAllInbound);
                policy_->put_DefaultInboundAction(backups_[i].profile, backups_[i].defaultIn);
                policy_->put_DefaultOutboundAction(backups_[i].profile, backups_[i].defaultOut);
            } else {
                policy_->put_FirewallEnabled(profiles[i], VARIANT_TRUE);
                policy_->put_BlockAllInboundTraffic(profiles[i], VARIANT_FALSE);
                policy_->put_DefaultInboundAction(profiles[i], NET_FW_ACTION_BLOCK);
                policy_->put_DefaultOutboundAction(profiles[i], NET_FW_ACTION_ALLOW);
            }
        }
    }

    size_t purgeAegisRules() {
        ComPtr<IUnknown> unk;
        if (FAILED(rules_->get__NewEnum(unk.put())) || !unk) return 0;

        ComPtr<IEnumVARIANT> enumerator;
        if (FAILED(unk->QueryInterface(IID_IEnumVARIANT, reinterpret_cast<void**>(enumerator.put()))) || !enumerator) {
            return 0;
        }

        std::vector<std::wstring> toRemove;
        VARIANT var;
        VariantInit(&var);
        ULONG fetched = 0;

        while (enumerator->Next(1, &var, &fetched) == S_OK && fetched == 1) {
            if (var.vt == VT_DISPATCH && var.pdispVal) {
                ComPtr<INetFwRule> rule;
                if (SUCCEEDED(var.pdispVal->QueryInterface(IID_INetFwRule, reinterpret_cast<void**>(rule.put()))) && rule) {
                    BSTR nameBstr = nullptr;
                    BSTR groupBstr = nullptr;
                    bool match = false;

                    if (SUCCEEDED(rule->get_Grouping(&groupBstr)) && groupBstr) {
                        if (std::wstring(groupBstr) == L"AEGIS_LOCK") match = true;
                        SysFreeString(groupBstr);
                    }
                    if (SUCCEEDED(rule->get_Name(&nameBstr)) && nameBstr) {
                        std::wstring name(nameBstr);
                        SysFreeString(nameBstr);
                        if (match || name.rfind(L"AEGIS_", 0) == 0) {
                            toRemove.push_back(std::move(name));
                        }
                    }
                }
            }
            VariantClear(&var);
        }

        for (const auto& name : toRemove) {
            BstrGuard bName(name);
            rules_->Remove(bName.get());
        }
        return toRemove.size();
    }

    bool addAppBlockRule(const std::wstring& name, const std::wstring& appPath, NET_FW_RULE_DIRECTION dir) {
        ComPtr<INetFwRule> rule;
        if (!createBaseRule(rule, name, dir)) return false;
        BstrGuard bPath(appPath);
        rule->put_ApplicationName(bPath.get());
        return SUCCEEDED(rules_->Add(rule.get()));
    }

    bool addPortBlockRule(const std::wstring& name, LONG protocol, const std::wstring& ports, NET_FW_RULE_DIRECTION dir) {
        ComPtr<INetFwRule> rule;
        if (!createBaseRule(rule, name, dir)) return false;
        rule->put_Protocol(protocol);
        BstrGuard bPorts(ports);
        if (dir == NET_FW_RULE_DIR_IN) rule->put_LocalPorts(bPorts.get());
        else rule->put_RemotePorts(bPorts.get());
        return SUCCEEDED(rules_->Add(rule.get()));
    }

    bool addIcmpBlockRule(const std::wstring& name, LONG icmpProtocol, NET_FW_RULE_DIRECTION dir) {
        ComPtr<INetFwRule> rule;
        if (!createBaseRule(rule, name, dir)) return false;
        rule->put_Protocol(icmpProtocol);
        BstrGuard bTypes(L"*:*");
        rule->put_IcmpTypesAndCodes(bTypes.get());
        return SUCCEEDED(rules_->Add(rule.get()));
    }

    bool addIpBlockRule(const std::wstring& name, const std::wstring& remoteIp, NET_FW_RULE_DIRECTION dir) {
        ComPtr<INetFwRule> rule;
        if (!createBaseRule(rule, name, dir)) return false;
        BstrGuard bIp(remoteIp);
        rule->put_RemoteAddresses(bIp.get());
        return SUCCEEDED(rules_->Add(rule.get()));
    }

private:
    bool createBaseRule(ComPtr<INetFwRule>& rule, const std::wstring& name, NET_FW_RULE_DIRECTION dir) {
        HRESULT hr = CoCreateInstance(CLSID_NetFwRule, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_INetFwRule, reinterpret_cast<void**>(rule.put()));
        if (FAILED(hr) || !rule) return false;

        BstrGuard bName(name);
        BstrGuard bGroup(L"AEGIS_LOCK");
        BstrGuard bDesc(L"AEGIS-LOCK v8.0 Otomatik Koruma Kurali");

        rule->put_Name(bName.get());
        rule->put_Grouping(bGroup.get());
        rule->put_Description(bDesc.get());
        rule->put_Direction(dir);
        rule->put_Action(NET_FW_ACTION_BLOCK);
        rule->put_Profiles(NET_FW_PROFILE2_ALL);
        rule->put_Enabled(VARIANT_TRUE);
        return true;
    }

    ComPtr<INetFwPolicy2> policy_;
    ComPtr<INetFwRules> rules_;
    ProfileBackup backups_[3]{};
};

// ============================================================================
// Ag ve Surec Yardimcilari (IPv4 + IPv6, NtSuspendProcess, Gateway/DNS Muafiyeti)
// ============================================================================
std::wstring sockaddrToString(const SOCKADDR* sa) {
    if (!sa) return L"";
    wchar_t buf[INET6_ADDRSTRLEN] = {0};
    if (sa->sa_family == AF_INET) {
        const auto* sin = reinterpret_cast<const SOCKADDR_IN*>(sa);
        if (InetNtopW(AF_INET, const_cast<IN_ADDR*>(&sin->sin_addr), buf, INET_ADDRSTRLEN)) {
            return toLowerW(buf);
        }
    } else if (sa->sa_family == AF_INET6) {
        const auto* sin6 = reinterpret_cast<const SOCKADDR_IN6*>(sa);
        if (InetNtopW(AF_INET6, const_cast<IN6_ADDR*>(&sin6->sin6_addr), buf, INET6_ADDRSTRLEN)) {
            return toLowerW(buf);
        }
    }
    return L"";
}

std::unordered_set<std::wstring> collectWhitelistedIPs(const AegisConfig& cfg, GuiLogger& logger) {
    std::unordered_set<std::wstring> wl = { L"127.0.0.1", L"0.0.0.0", L"::1", L"::" };
    for (const auto& ip : cfg.extraWhitelistIPs) wl.insert(ip);

    ULONG bufLen = 16384;
    std::vector<BYTE> buffer(bufLen);
    ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST;

    ULONG ret = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr,
                                     reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data()), &bufLen);
    if (ret == ERROR_BUFFER_OVERFLOW) {
        buffer.resize(bufLen);
        ret = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr,
                                   reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data()), &bufLen);
    }

    if (ret == NO_ERROR) {
        auto* adapter = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
        for (; adapter != nullptr; adapter = adapter->Next) {
            if (adapter->OperStatus != IfOperStatusUp) continue;
            for (auto* gw = adapter->FirstGatewayAddress; gw != nullptr; gw = gw->Next) {
                std::wstring ip = sockaddrToString(gw->Address.lpSockaddr);
                if (!ip.empty() && wl.insert(ip).second) {
                    logger.log(L"INFO", L"Gateway muaf tutuldu: " + ip);
                }
            }
            for (auto* dns = adapter->FirstDnsServerAddress; dns != nullptr; dns = dns->Next) {
                std::wstring ip = sockaddrToString(dns->Address.lpSockaddr);
                if (!ip.empty() && wl.insert(ip).second) {
                    logger.log(L"INFO", L"DNS sunucusu muaf tutuldu: " + ip);
                }
            }
        }
    }
    return wl;
}

bool isPrivateLanIPv4(DWORD addrNetworkOrder) {
    const auto* b = reinterpret_cast<const uint8_t*>(&addrNetworkOrder);
    if (b[0] == 10) return true;
    if (b[0] == 192 && b[1] == 168) return true;
    if (b[0] == 172 && (b[1] >= 16 && b[1] <= 31)) return true;
    if (b[0] == 169 && b[1] == 254) return true;
    return false;
}

bool isPrivateLanIPv6(const UCHAR addr[16]) {
    if (addr[0] == 0xFE && (addr[1] & 0xC0) == 0x80) return true;
    if ((addr[0] & 0xFE) == 0xFC) return true;
    return false;
}

bool terminateIPv4TcpSession(const MIB_TCPROW_OWNER_PID& srcRow) {
    MIB_TCPROW row{};
    row.dwState = MIB_TCP_STATE_DELETE_TCB;
    row.dwLocalAddr = srcRow.dwLocalAddr;
    row.dwLocalPort = srcRow.dwLocalPort;
    row.dwRemoteAddr = srcRow.dwRemoteAddr;
    row.dwRemotePort = srcRow.dwRemotePort;
    return SetTcpEntry(&row) == NO_ERROR;
}

bool suspendProcessByPid(DWORD pid) {
    if (pid == 0 || pid == 4 || pid == GetCurrentProcessId()) return false;
    NtSuspendProcessFn pSuspend = resolveNtSuspendProcess();
    if (!pSuspend) return false;
    HANDLE hProc = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, pid);
    if (!hProc) return false;
    LONG status = pSuspend(hProc);
    CloseHandle(hProc);
    return status == 0;
}

bool resumeProcessByPid(DWORD pid) {
    if (pid == 0 || pid == 4 || pid == GetCurrentProcessId()) return false;
    NtResumeProcessFn pResume = resolveNtResumeProcess();
    if (!pResume) return false;
    HANDLE hProc = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, pid);
    if (!hProc) return false;
    LONG status = pResume(hProc);
    CloseHandle(hProc);
    return status == 0;
}

bool terminateProcessByPid(DWORD pid) {
    if (pid == 0 || pid == 4 || pid == GetCurrentProcessId()) return false;
    HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (!hProc) return false;
    BOOL ok = TerminateProcess(hProc, 1);
    CloseHandle(hProc);
    return ok == TRUE;
}

// ============================================================================
// Arka Plan Motoru (Dedicated COM Worker Thread)
// ============================================================================
class AegisEngine {
public:
    AegisEngine(fs::path cfgPath, GuiLogger& logger)
        : cfgPath_(std::move(cfgPath)), logger_(logger) {}

    ~AegisEngine() {
        stopAndJoin();
    }

    void start(HWND notifyHwnd) {
        notifyHwnd_.store(notifyHwnd);
        worker_ = std::thread(&AegisEngine::workerLoop, this);
    }

    void postCommand(WorkerCmd cmd) {
        {
            std::lock_guard<std::mutex> lock(mtx_);
            if (shutdownRequested_) return;
            if (cmd == WorkerCmd::Shutdown) shutdownRequested_ = true;
            cmdQueue_.push(cmd);
        }
        cv_.notify_one();
    }

    void stopAndJoin() {
        postCommand(WorkerCmd::Shutdown);
        if (worker_.joinable()) {
            worker_.join();
        }
    }

    ShieldState state() const {
        return state_.load();
    }

private:
    void notifyState(ShieldState s) {
        state_.store(s);
        HWND hwnd = notifyHwnd_.load();
        if (hwnd && IsWindow(hwnd)) {
            PostMessageW(hwnd, WM_AEGIS_STATE, static_cast<WPARAM>(s), 0);
        }
    }

    void notifyStats() {
        HWND hwnd = notifyHwnd_.load();
        if (hwnd && IsWindow(hwnd)) {
            auto* copy = new AegisStats(stats_);
            if (!PostMessageW(hwnd, WM_AEGIS_STATS, 0, reinterpret_cast<LPARAM>(copy))) {
                delete copy;
            }
        }
    }

    std::optional<WorkerCmd> pollBrightnessTrigger() {
        if (!cfg_.brightnessTriggerEnabled) return std::nullopt;

        auto now = std::chrono::steady_clock::now();
        auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastBrightnessCheck_).count();
        if (elapsedMs < cfg_.brightnessPollMs) return std::nullopt;
        lastBrightnessCheck_ = now;

        std::wstring failureReason;
        auto readingOpt = tryGetMonitorBrightness(cfg_.preferredMonitor, &failureReason);
        if (!readingOpt.has_value()) {
            brightnessConnectedLogged_ = false;
            if (failureReason != lastBrightnessFailure_) {
                lastBrightnessFailure_ = failureReason;
                logger_.log(L"MONITOR", failureReason + L" (Alternatif tetikleyici: " +
                                        hotkeyDisplayName(cfg_.alternateTriggerKey) +
                                        L" | Buton: Ctrl+Alt+L | Gizle: Ctrl+Alt+H)");
            }
            return std::nullopt;
        }

        lastBrightnessFailure_.clear();
        const auto& reading = readingOpt.value();

        if (!brightnessConnectedLogged_) {
            brightnessConnectedLogged_ = true;
            logger_.log(L"MONITOR", L"Baglandi: " + reading.monitorName + L" [" + reading.method +
                                    L"] -> Mevcut Parlaklik: %" + std::to_wstring(reading.percent));
        }

        int cur = reading.percent;

        if (locked_ && cfg_.unlockBrightness >= 0 && cur == cfg_.unlockBrightness) {
            if (!unlockArmed_) {
                unlockArmed_ = true;
                logger_.log(L"TETIK", L"Kilit acma parlakligi yakalandi (%" + std::to_wstring(cur) +
                                       L")! Koruma kaldiriliyor...");
                return WorkerCmd::Unlock;
            }
        } else {
            unlockArmed_ = false;
        }

        if (!locked_ && cur == cfg_.lockBrightness) {
            if (!lockArmed_) {
                lockArmed_ = true;
                logger_.log(L"TETIK", L"Hedef parlaklik yakalandi (%" + std::to_wstring(cur) +
                                       L")! Otomatik kilit baslatiliyor...");
                return WorkerCmd::Lock;
            }
        } else if (cur != cfg_.lockBrightness) {
            lockArmed_ = false;
        }

        return std::nullopt;
    }

    void jailExecutablePath(FirewallManager& fw, const std::wstring& fullPath, bool isRealtimeAlarm) {
        std::wstring normPath = toLowerW(fullPath);
        if (!jailedPaths_.insert(normPath).second) return;

        fs::path p(fullPath);
        std::wstring fileName = p.filename().wstring();
        std::wstring ruleBase = L"AEGIS_APP_" + fileName + L"_" + fnv1aHex(normPath);

        fw.addAppBlockRule(ruleBase + L"_IN", fullPath, NET_FW_RULE_DIR_IN);
        fw.addAppBlockRule(ruleBase + L"_OUT", fullPath, NET_FW_RULE_DIR_OUT);

        stats_.jailedApps = jailedPaths_.size();
        notifyStats();

        if (!isRealtimeAlarm) {
            logger_.log(L"IZOLE", fileName + L" agdan koparildi.");
        } else {
            logger_.log(L"ALARM", L"Yeni ajan yakalandi ve agi kesildi: " + fileName);
        }
    }

    void resumeAllSuspendedProcesses() {
        if (suspendedPids_.empty()) return;
        size_t resumedCount = 0;
        for (DWORD pid : suspendedPids_) {
            if (resumeProcessByPid(pid)) {
                ++resumedCount;
            }
        }
        suspendedPids_.clear();
        if (resumedCount > 0) {
            logger_.log(L"KURTAR", L"Askiya alinan " + std::to_wstring(resumedCount) + L" ajan sureci serbest birakildi.");
        }
    }

    void scanAndJailAgents(FirewallManager& fw, bool initialScan) {
        if (initialScan) {
            logger_.log(L"TARAMA", L"Sistem dizinleri hedef ajanlara karsi taraniyor...");
            for (const auto& base : getScanBaseDirectories()) {
                std::error_code ec;
                if (!fs::exists(base, ec)) continue;

                for (const auto& entry : fs::directory_iterator(base, fs::directory_options::skip_permission_denied, ec)) {
                    if (!entry.is_directory(ec)) continue;
                    std::wstring dirName = toLowerW(entry.path().filename().wstring());
                    bool isTarget = false;
                    for (const auto& kw : cfg_.targetDirs) {
                        if (dirName.find(kw) != std::wstring::npos) {
                            isTarget = true;
                            break;
                        }
                    }
                    if (isTarget) {
                        for (const auto& fileEntry : fs::recursive_directory_iterator(
                                 entry.path(), fs::directory_options::skip_permission_denied, ec)) {
                            if (fileEntry.is_regular_file(ec) &&
                                toLowerW(fileEntry.path().extension().wstring()) == L".exe") {
                                jailExecutablePath(fw, fileEntry.path().wstring(), false);
                            }
                        }
                    }
                }
            }
        }

        targetPids_.clear();
        HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (hSnap == INVALID_HANDLE_VALUE) return;

        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(PROCESSENTRY32W);
        if (Process32FirstW(hSnap, &pe)) {
            do {
                std::wstring exeName = toLowerW(pe.szExeFile);
                if (cfg_.targetExes.find(exeName) != cfg_.targetExes.end()) {
                    DWORD pid = pe.th32ProcessID;
                    targetPids_.insert(pid);

                    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
                    if (hProc) {
                        std::wstring pathBuf(4096, L'\0');
                        DWORD pathSize = static_cast<DWORD>(pathBuf.size());
                        if (QueryFullProcessImageNameW(hProc, 0, pathBuf.data(), &pathSize)) {
                            pathBuf.resize(pathSize);
                            jailExecutablePath(fw, pathBuf, !initialScan);
                        }
                        CloseHandle(hProc);
                    }

                    if (cfg_.neutralizeTargetProcesses) {
                        if (cfg_.suspendInsteadOfKill) {
                            // NtSuspendProcess: SCM servisi calisiyor sanir ve yeniden baslatmaz!
                            if (suspendedPids_.find(pid) == suspendedPids_.end()) {
                                if (suspendProcessByPid(pid)) {
                                    suspendedPids_.insert(pid);
                                    ++stats_.neutralizedProcs;
                                    notifyStats();
                                    logger_.log(L"DONDUR", L"Ajan sureci askiya alindi (SCM engellendi): " +
                                                           std::wstring(pe.szExeFile) + L" (PID " + std::to_wstring(pid) + L")");
                                }
                            }
                        } else {
                            if (terminateProcessByPid(pid)) {
                                ++stats_.neutralizedProcs;
                                notifyStats();
                                logger_.log(L"INFAZ", L"Ajan sureci sonlandirildi: " + std::wstring(pe.szExeFile) +
                                                      L" (PID " + std::to_wstring(pid) + L")");
                            }
                        }
                    }
                }
            } while (Process32NextW(hSnap, &pe));
        }
        CloseHandle(hSnap);
    }

    void scanUdpPorts(FirewallManager& fw) {
        if (!cfg_.blockTargetUdpPorts || targetPids_.empty()) return;

        DWORD size = 0;
        if (GetExtendedUdpTable(nullptr, &size, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0) != ERROR_INSUFFICIENT_BUFFER) {
            return;
        }
        std::vector<BYTE> buffer(size);
        auto* pTable = reinterpret_cast<PMIB_UDPTABLE_OWNER_PID>(buffer.data());
        if (GetExtendedUdpTable(pTable, &size, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0) != NO_ERROR) {
            return;
        }

        for (DWORD i = 0; i < pTable->dwNumEntries; ++i) {
            const auto& row = pTable->table[i];
            if (targetPids_.find(row.dwOwningPid) != targetPids_.end()) {
                USHORT port = ntohs(static_cast<u_short>(row.dwLocalPort));
                if (port > 0 && blockedUdpPorts_.insert(port).second) {
                    std::wstring portStr = std::to_wstring(port);
                    fw.addPortBlockRule(L"AEGIS_UDP_DYN_IN_" + portStr, NET_FW_IP_PROTOCOL_UDP, portStr, NET_FW_RULE_DIR_IN);
                    fw.addPortBlockRule(L"AEGIS_UDP_DYN_OUT_" + portStr, NET_FW_IP_PROTOCOL_UDP, portStr, NET_FW_RULE_DIR_OUT);
                    logger_.log(L"ALARM", L"[UDP] Ajan portu tespit edildi ve kilitlendi: Port " + portStr +
                                          L" (PID " + std::to_wstring(row.dwOwningPid) + L")");
                }
            }
        }
    }

    void scanTcpIPv4(FirewallManager& fw) {
        DWORD size = 0;
        if (GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) != ERROR_INSUFFICIENT_BUFFER) {
            return;
        }
        std::vector<BYTE> buffer(size);
        auto* pTable = reinterpret_cast<PMIB_TCPTABLE_OWNER_PID>(buffer.data());
        if (GetExtendedTcpTable(pTable, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) != NO_ERROR) {
            return;
        }

        for (DWORD i = 0; i < pTable->dwNumEntries; ++i) {
            const auto& row = pTable->table[i];
            if (row.dwState != MIB_TCP_STATE_SYN_RCVD && row.dwState != MIB_TCP_STATE_ESTAB) continue;

            in_addr remoteAddr{};
            remoteAddr.S_un.S_addr = row.dwRemoteAddr;
            wchar_t ipBuf[INET_ADDRSTRLEN] = {0};
            if (!InetNtopW(AF_INET, &remoteAddr, ipBuf, INET_ADDRSTRLEN)) continue;

            std::wstring remoteIP = toLowerW(ipBuf);
            if (whitelist_.find(remoteIP) != whitelist_.end()) continue;

            bool isAgentPid = (targetPids_.find(row.dwOwningPid) != targetPids_.end());
            bool isThreat = false;

            if (row.dwState == MIB_TCP_STATE_SYN_RCVD || isAgentPid) {
                // Disaridan gelen yari-acik el sikisma (SYN_RCVD) veya ajan PID'ine ait her baglanti kesilir
                isThreat = true;
            } else if (row.dwState == MIB_TCP_STATE_ESTAB && isPrivateLanIPv4(row.dwRemoteAddr)) {
                // SmartLanProtection aciksa sadece ajan PID'lerinin LAN baglantilari kesilir (Yazici/SMB korunur)
                isThreat = !cfg_.smartLanProtection;
            }

            if (!isThreat) continue;

            bool tornDown = terminateIPv4TcpSession(row);
            if (tornDown) {
                ++stats_.tornSessions;
                notifyStats();
            }

            if (bannedIPs_.insert(remoteIP).second) {
                std::wstring suffix = fnv1aHex(remoteIP);
                fw.addIpBlockRule(L"AEGIS_BAN4_IN_" + suffix, remoteIP, NET_FW_RULE_DIR_IN);
                fw.addIpBlockRule(L"AEGIS_BAN4_OUT_" + suffix, remoteIP, NET_FW_RULE_DIR_OUT);
                stats_.bannedIps = bannedIPs_.size();
                notifyStats();

                std::wstring reason = isAgentPid ? L"AJAN_PID" :
                                      ((row.dwState == MIB_TCP_STATE_SYN_RCVD) ? L"SYN_RCVD" : L"LAN_ESTAB");
                std::wstring action = tornDown ? L"Oturum kesildi + Bloklandi" : L"Bloklandi";
                logger_.log(L"ALARM", L"[IPv4] " + remoteIP + L" (" + reason + L", PID " +
                                      std::to_wstring(row.dwOwningPid) + L") -> " + action);
            }
        }
    }

    void scanTcpIPv6(FirewallManager& fw) {
        DWORD size = 0;
        if (GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET6, TCP_TABLE_OWNER_PID_ALL, 0) != ERROR_INSUFFICIENT_BUFFER) {
            return;
        }
        std::vector<BYTE> buffer(size);
        auto* pTable = reinterpret_cast<PMIB_TCP6TABLE_OWNER_PID>(buffer.data());
        if (GetExtendedTcpTable(pTable, &size, FALSE, AF_INET6, TCP_TABLE_OWNER_PID_ALL, 0) != NO_ERROR) {
            return;
        }

        for (DWORD i = 0; i < pTable->dwNumEntries; ++i) {
            const auto& row = pTable->table[i];
            if (row.dwState != MIB_TCP_STATE_SYN_RCVD && row.dwState != MIB_TCP_STATE_ESTAB) continue;

            IN6_ADDR remoteAddr6{};
            std::memcpy(&remoteAddr6, row.ucRemoteAddr, 16);
            wchar_t ipBuf[INET6_ADDRSTRLEN] = {0};
            if (!InetNtopW(AF_INET6, &remoteAddr6, ipBuf, INET6_ADDRSTRLEN)) continue;

            std::wstring remoteIP = toLowerW(ipBuf);
            if (whitelist_.find(remoteIP) != whitelist_.end()) continue;

            bool isAgentPid = (targetPids_.find(row.dwOwningPid) != targetPids_.end());
            bool isThreat = false;

            if (row.dwState == MIB_TCP_STATE_SYN_RCVD || isAgentPid) {
                isThreat = true;
            } else if (row.dwState == MIB_TCP_STATE_ESTAB && isPrivateLanIPv6(row.ucRemoteAddr)) {
                isThreat = !cfg_.smartLanProtection;
            }

            if (!isThreat) continue;

            // Halihazirdaki IPv6 oturumunu da etkisizlestirmek icin ajan PID'i askiya al/sonlandir
            bool sessionKilled = false;
            if (isAgentPid && row.dwOwningPid > 4 && row.dwOwningPid != GetCurrentProcessId()) {
                if (cfg_.suspendInsteadOfKill) {
                    if (suspendedPids_.insert(row.dwOwningPid).second) {
                        sessionKilled = suspendProcessByPid(row.dwOwningPid);
                    }
                } else {
                    sessionKilled = terminateProcessByPid(row.dwOwningPid);
                }
                if (sessionKilled) {
                    ++stats_.tornSessions;
                    notifyStats();
                }
            }

            if (bannedIPs_.insert(remoteIP).second) {
                std::wstring suffix = fnv1aHex(remoteIP);
                fw.addIpBlockRule(L"AEGIS_BAN6_IN_" + suffix, remoteIP, NET_FW_RULE_DIR_IN);
                fw.addIpBlockRule(L"AEGIS_BAN6_OUT_" + suffix, remoteIP, NET_FW_RULE_DIR_OUT);
                stats_.bannedIps = bannedIPs_.size();
                notifyStats();

                std::wstring reason = isAgentPid ? L"AJAN_PID6" :
                                      ((row.dwState == MIB_TCP_STATE_SYN_RCVD) ? L"SYN_RCVD6" : L"LAN6_ESTAB");
                std::wstring action = sessionKilled ? L"Surec donduruldu + Bloklandi" : L"Bloklandi";
                logger_.log(L"ALARM", L"[IPv6] " + remoteIP + L" (" + reason + L", PID " +
                                      std::to_wstring(row.dwOwningPid) + L") -> " + action);
            }
        }
    }

    void doEngageLockdown(FirewallManager& fw) {
        notifyState(ShieldState::Busy);
        jailedPaths_.clear();
        bannedIPs_.clear();
        blockedUdpPorts_.clear();
        targetPids_.clear();
        suspendedPids_.clear();
        stats_ = AegisStats{};
        notifyStats();

        cfg_ = loadOrCreateConfig(cfgPath_, logger_);
        whitelist_ = collectWhitelistedIPs(cfg_, logger_);

        logger_.log(L"KILIT", L"Tam kilit, surec korumasi ve ag izolasyonu devreye aliniyor...");
        fw.backupProfiles();
        size_t cleaned = fw.purgeAegisRules();
        if (cleaned > 0) {
            logger_.log(L"INFO", L"Eski AEGIS kurali temizlendi: " + std::to_wstring(cleaned));
        }

        fw.engageProfileLockdown(cfg_.strictBlockAllInbound);
        fw.addIcmpBlockRule(L"AEGIS_STEALTH_ICMP4", 1, NET_FW_RULE_DIR_IN);
        fw.addIcmpBlockRule(L"AEGIS_STEALTH_ICMP6", 58, NET_FW_RULE_DIR_IN);

        fw.addPortBlockRule(L"AEGIS_TCP_IN", NET_FW_IP_PROTOCOL_TCP,
                            L"21,22,23,25,80,135,137,138,139,443,445,3088,3389,5405,5421,5900,8080,11100-11400",
                            NET_FW_RULE_DIR_IN);
        fw.addPortBlockRule(L"AEGIS_TCP_OUT", NET_FW_IP_PROTOCOL_TCP,
                            L"3088,5405,5421,5900,11100-11400",
                            NET_FW_RULE_DIR_OUT);
        fw.addPortBlockRule(L"AEGIS_UDP_IN", NET_FW_IP_PROTOCOL_UDP,
                            L"137,138,161,1900,3088,3702,5353,5355,5405,5421,11100-11400",
                            NET_FW_RULE_DIR_IN);
        fw.addPortBlockRule(L"AEGIS_UDP_OUT", NET_FW_IP_PROTOCOL_UDP,
                            L"137,138,1900,3088,3702,5353,5355,5405,5421,11100-11400",
                            NET_FW_RULE_DIR_OUT);

        scanAndJailAgents(fw, true);
        scanUdpPorts(fw);
        cycleCounter_ = 0;
        locked_ = true;

        logger_.log(L"AKTIF", L"Koruma aktif. Mod: " +
                              std::wstring(cfg_.suspendInsteadOfKill ? L"Sessiz Dondurma (Suspend)" : L"Dogrudan Infaz (Kill)") +
                              L" | Akilli LAN: " + std::wstring(cfg_.smartLanProtection ? L"Acik" : L"Kapali"));
        notifyState(ShieldState::Locked);
    }

    void doUnlock(FirewallManager& fw, bool silentIfAlreadyIdle) {
        if (!locked_ && silentIfAlreadyIdle) return;
        notifyState(ShieldState::Busy);
        logger_.log(L"TEMIZLIK", L"Kilit kaldiriliyor, askiya alinan surecler cozuluyor ve kurallar siliniyor...");
        resumeAllSuspendedProcesses();
        fw.restoreProfiles();
        size_t removed = fw.purgeAegisRules();
        locked_ = false;
        logger_.log(L"TAMAM", L"Normal moda donuldu. Silinen kural: " + std::to_wstring(removed));
        notifyState(ShieldState::Idle);
    }

    void workerLoop() {
        ComGuard com;
        if (!com.ok()) {
            logger_.log(L"HATA", L"Arka plan COM ortami baslatilamadi.");
            return;
        }

        FirewallManager fw;
        if (!fw.init(logger_)) {
            return;
        }

        cfg_ = loadOrCreateConfig(cfgPath_, logger_);
        logger_.log(L"HAZIR", L"AEGIS-LOCK v9.0 hazir. Kilit: Ctrl+Alt+L | Gizle: Ctrl+Alt+H | Alternatif: " +
                               hotkeyDisplayName(cfg_.alternateTriggerKey) + L" | Parlaklik: %" +
                               std::to_wstring(cfg_.lockBrightness) + L" | Monitor: " +
                               prettyMonitorLabel(cfg_.preferredMonitor));

        bool running = true;
        while (running) {
            WorkerCmd cmd;
            bool hasCmd = false;

            {
                std::unique_lock<std::mutex> lock(mtx_);
                int waitMs = locked_
                    ? cfg_.watchdogIntervalMs
                    : (cfg_.brightnessTriggerEnabled ? cfg_.brightnessPollMs : 1000);

                if (cmdQueue_.empty()) {
                    cv_.wait_for(lock, std::chrono::milliseconds(waitMs),
                                 [this] { return !cmdQueue_.empty(); });
                }
                if (!cmdQueue_.empty()) {
                    cmd = cmdQueue_.front();
                    cmdQueue_.pop();
                    hasCmd = true;
                }
            }

            if (hasCmd) {
                switch (cmd) {
                    case WorkerCmd::Lock:
                        if (!locked_) doEngageLockdown(fw);
                        break;
                    case WorkerCmd::Unlock:
                    case WorkerCmd::PurgeOnly:
                        doUnlock(fw, false);
                        break;
                    case WorkerCmd::ReloadConfig:
                        cfg_ = loadOrCreateConfig(cfgPath_, logger_);
                        lastBrightnessFailure_.clear();
                        brightnessConnectedLogged_ = false;
                        lockArmed_ = false;
                        unlockArmed_ = false;
                        if (locked_) {
                            whitelist_ = collectWhitelistedIPs(cfg_, logger_);
                        }
                        logger_.log(L"AYAR", L"aegis.ini yeniden yuklendi (Hedef Parlaklik: %" +
                                             std::to_wstring(cfg_.lockBrightness) + L" | Alternatif: " +
                                             hotkeyDisplayName(cfg_.alternateTriggerKey) + L" | Monitor: " +
                                             prettyMonitorLabel(cfg_.preferredMonitor) + L").");
                        break;
                    case WorkerCmd::Shutdown:
                        if (locked_) doUnlock(fw, true);
                        running = false;
                        break;
                }
                continue;
            }

            if (running) {
                auto triggerCmd = pollBrightnessTrigger();
                if (triggerCmd.has_value()) {
                    if (triggerCmd.value() == WorkerCmd::Lock && !locked_) {
                        doEngageLockdown(fw);
                    } else if (triggerCmd.value() == WorkerCmd::Unlock && locked_) {
                        doUnlock(fw, false);
                    }
                    continue;
                }
            }

            if (locked_) {
                scanTcpIPv4(fw);
                scanTcpIPv6(fw);
                if (++cycleCounter_ >= cfg_.policyCheckCycles) {
                    cycleCounter_ = 0;
                    scanAndJailAgents(fw, false);
                    scanUdpPorts(fw);
                    fw.ensurePolicyIntact(cfg_.strictBlockAllInbound, logger_);
                }
            }
        }
    }

    fs::path cfgPath_;
    GuiLogger& logger_;
    AegisConfig cfg_;
    std::unordered_set<std::wstring> whitelist_;
    std::unordered_set<std::wstring> jailedPaths_;
    std::unordered_set<std::wstring> bannedIPs_;
    std::unordered_set<USHORT> blockedUdpPorts_;
    std::unordered_set<DWORD> targetPids_;
    std::unordered_set<DWORD> suspendedPids_;
    AegisStats stats_{};

    std::atomic<HWND> notifyHwnd_{nullptr};
    std::atomic<ShieldState> state_{ShieldState::Idle};
    bool locked_ = false;
    int cycleCounter_ = 0;

    bool lockArmed_ = false;
    bool unlockArmed_ = false;
    bool brightnessConnectedLogged_ = false;
    std::wstring lastBrightnessFailure_;
    std::chrono::steady_clock::time_point lastBrightnessCheck_{};

    std::mutex mtx_;
    std::condition_variable cv_;
    std::queue<WorkerCmd> cmdQueue_;
    bool shutdownRequested_ = false;
    std::thread worker_;
};

// ============================================================================
// Win32 Masaustu Arayuzu (Double-Buffered Dark Mode, Hotkeys, Stealth Tray)
// ============================================================================
struct AppGui {
    HINSTANCE hInst = nullptr;
    HWND hwnd = nullptr;
    HWND btnToggle = nullptr;
    HWND btnPurge = nullptr;
    HWND btnConfig = nullptr;
    HWND btnReload = nullptr;
    HWND btnClear = nullptr;
    HWND btnTray = nullptr;
    HWND btnMonitor = nullptr;
    HWND editLog = nullptr;

    HBRUSH brBg = nullptr;
    HBRUSH brSurface = nullptr;
    HFONT fntTitle = nullptr;
    HFONT fntSubtitle = nullptr;
    HFONT fntButton = nullptr;
    HFONT fntSmall = nullptr;
    HFONT fntStatVal = nullptr;
    HFONT fntLog = nullptr;
    HICON hShieldIcon = nullptr;

    NOTIFYICONDATAW nid{};
    bool trayAdded = false;
    int dpi = 96;

    ShieldState state = ShieldState::Idle;
    AegisStats stats{};
    fs::path cfgPath;
    AegisEngine* engine = nullptr;
    AegisConfig config;
    GuiLogger* logger = nullptr;
    bool altHotkeyRegistered = false;

    int S(int px) const { return MulDiv(px, dpi, 96); }
};

void addTrayIcon(AppGui& ui) {
    if (ui.trayAdded) return;
    ZeroMemory(&ui.nid, sizeof(ui.nid));
    ui.nid.cbSize = sizeof(NOTIFYICONDATAW);
    ui.nid.hWnd = ui.hwnd;
    ui.nid.uID = 1;
    ui.nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    ui.nid.uCallbackMessage = WM_AEGIS_TRAY;
    ui.nid.hIcon = ui.hShieldIcon;
    copyWideStr(ui.nid.szTip, 128, L"AEGIS-LOCK v9.0");
    if (Shell_NotifyIconW(NIM_ADD, &ui.nid)) {
        ui.trayAdded = true;
    }
}

void removeTrayIcon(AppGui& ui) {
    if (!ui.trayAdded) return;
    Shell_NotifyIconW(NIM_DELETE, &ui.nid);
    ui.trayAdded = false;
}

void updateTrayTooltip(AppGui& ui) {
    if (!ui.trayAdded) return;
    const wchar_t* tip = (ui.state == ShieldState::Locked)
                             ? L"AEGIS-LOCK v9.0 - KORUMA AKTIF"
                             : L"AEGIS-LOCK v9.0 - Beklemede";
    copyWideStr(ui.nid.szTip, 128, tip);
    ui.nid.uFlags = NIF_TIP;
    Shell_NotifyIconW(NIM_MODIFY, &ui.nid);
}

void appendLogLine(HWND editLog, const std::wstring& line) {
    int len = GetWindowTextLengthW(editLog);
    if (len > 180000) {
        SendMessageW(editLog, EM_SETSEL, 0, 90000);
        SendMessageW(editLog, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(L""));
        len = GetWindowTextLengthW(editLog);
    }
    std::wstring text = line + L"\r\n";
    SendMessageW(editLog, EM_SETSEL, static_cast<WPARAM>(len), static_cast<LPARAM>(len));
    SendMessageW(editLog, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(text.c_str()));
    SendMessageW(editLog, EM_SCROLLCARET, 0, 0);
}

void drawRoundedPanel(HDC hdc, const RECT& rc, int radius, COLORREF fill, COLORREF border) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldBr = SelectObject(hdc, br);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
    DeleteObject(br);
    DeleteObject(pen);
}

void drawOwnerButton(const AppGui& ui, const DRAWITEMSTRUCT* dis) {
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;

    COLORREF fill = CLR_BTN_SEC;
    COLORREF border = CLR_BORDER;
    COLORREF textClr = disabled ? CLR_MUTED : CLR_TEXT;
    HFONT font = ui.fntSmall;
    int radius = ui.S(8);

    if (dis->CtlID == IDC_BTN_TOGGLE) {
        font = ui.fntButton;
        radius = ui.S(12);
        if (disabled || ui.state == ShieldState::Busy) {
            fill = CLR_WARN;
            border = CLR_WARN;
        } else if (ui.state == ShieldState::Locked) {
            fill = pressed ? CLR_DANGER_DN : CLR_DANGER;
            border = fill;
        } else {
            fill = pressed ? CLR_ACCENT_DN : CLR_ACCENT;
            border = fill;
        }
    } else {
        fill = pressed ? CLR_BTN_SEC_DN : CLR_BTN_SEC;
    }

    FillRect(hdc, &rc, ui.brBg);
    drawRoundedPanel(hdc, rc, radius, fill, border);

    wchar_t text[128] = {0};
    GetWindowTextW(dis->hwndItem, text, 128);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, textClr);
    HGDIOBJ oldFont = SelectObject(hdc, font);
    DrawTextW(hdc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, oldFont);
}

void layoutControls(AppGui& ui, int width, int height) {
    int pad = ui.S(20);
    int innerW = std::max(ui.S(240), width - pad * 2);

    int toggleY = ui.S(88);
    int toggleH = ui.S(52);
    MoveWindow(ui.btnToggle, pad, toggleY, innerW, toggleH, TRUE);

    int toolY = toggleY + toggleH + ui.S(84);
    int toolH = ui.S(32);
    int gap = ui.S(6);
    int btnCount = 6;
    int btnW = (innerW - gap * (btnCount - 1)) / btnCount;

    MoveWindow(ui.btnPurge,   pad,                    toolY, btnW, toolH, TRUE);
    MoveWindow(ui.btnConfig,  pad + (btnW + gap),     toolY, btnW, toolH, TRUE);
    MoveWindow(ui.btnMonitor, pad + (btnW + gap) * 2, toolY, btnW, toolH, TRUE);
    MoveWindow(ui.btnReload,  pad + (btnW + gap) * 3, toolY, btnW, toolH, TRUE);
    MoveWindow(ui.btnClear,   pad + (btnW + gap) * 4, toolY, btnW, toolH, TRUE);
    MoveWindow(ui.btnTray,    pad + (btnW + gap) * 5, toolY, innerW - (btnW + gap) * 5, toolH, TRUE);

    int logTop = toolY + toolH + ui.S(26);
    int logH = std::max(ui.S(100), height - logTop - pad);
    MoveWindow(ui.editLog, pad, logTop, innerW, logH, TRUE);
}

void paintDashboard(AppGui& ui, HDC targetDc, int width, int height) {
    if (width <= 0 || height <= 0) return;

    HDC hdc = CreateCompatibleDC(targetDc);
    HBITMAP hBmp = CreateCompatibleBitmap(targetDc, width, height);
    HGDIOBJ oldBmp = SelectObject(hdc, hBmp);

    RECT full{0, 0, width, height};
    FillRect(hdc, &full, ui.brBg);

    int pad = ui.S(20);
    int innerW = width - pad * 2;
    SetBkMode(hdc, TRANSPARENT);

    HGDIOBJ oldFont = SelectObject(hdc, ui.fntTitle);
    SetTextColor(hdc, CLR_TEXT);
    RECT rcTitle{pad, ui.S(16), pad + ui.S(380), ui.S(46)};
    // UTF-8 encoding bozulmalarina karsi saf Unicode kacis karakteri (\u0131 = 'ı')
    DrawTextW(hdc, L"AEGIS-LOCK v9.0 | yag\u0131z", -1, &rcTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdc, ui.fntSubtitle);
    SetTextColor(hdc, CLR_MUTED);
    std::wstring subLine = L"made by yag\u0131z | Kilit: Ctrl+Alt+L | Gizle: Ctrl+Alt+H | Alternatif: " +
                           hotkeyDisplayName(ui.config.alternateTriggerKey) + L" | Parlaklik: %" +
                           std::to_wstring(ui.config.lockBrightness);
    RECT rcSub{pad, ui.S(46), pad + innerW - ui.S(150), ui.S(68)};
    DrawTextW(hdc, subLine.c_str(), -1, &rcSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    COLORREF badgeClr = CLR_MUTED;
    const wchar_t* badgeText = L"BEKLEMEDE";
    if (ui.state == ShieldState::Locked) {
        badgeClr = CLR_SUCCESS;
        badgeText = L"KORUMA AKTIF";
    } else if (ui.state == ShieldState::Busy) {
        badgeClr = CLR_WARN;
        badgeText = L"ISLENIYOR...";
    }

    RECT rcBadge{width - pad - ui.S(136), ui.S(22), width - pad, ui.S(52)};
    drawRoundedPanel(hdc, rcBadge, ui.S(12), CLR_SURFACE, badgeClr);
    SelectObject(hdc, ui.fntSmall);
    SetTextColor(hdc, badgeClr);
    DrawTextW(hdc, badgeText, -1, &rcBadge, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    int cardY = ui.S(152);
    int cardH = ui.S(58);
    int gap = ui.S(8);
    int cardW = (innerW - gap * 3) / 4;

    struct CardInfo {
        const wchar_t* label;
        std::wstring value;
        COLORREF valClr;
    };
    CardInfo cards[4] = {
        { L"Izole Uygulama",   std::to_wstring(ui.stats.jailedApps),       CLR_TEXT },
        { L"Dondurulan/Infaz", std::to_wstring(ui.stats.neutralizedProcs), ui.stats.neutralizedProcs > 0 ? CLR_ACCENT : CLR_TEXT },
        { L"Engellenen IP",    std::to_wstring(ui.stats.bannedIps),        ui.stats.bannedIps > 0 ? CLR_DANGER : CLR_TEXT },
        { L"Kesilen Oturum",   std::to_wstring(ui.stats.tornSessions),     ui.stats.tornSessions > 0 ? CLR_WARN : CLR_TEXT }
    };

    for (int i = 0; i < 4; ++i) {
        RECT rcCard{pad + i * (cardW + gap), cardY, pad + i * (cardW + gap) + cardW, cardY + cardH};
        if (i == 3) rcCard.right = pad + innerW;
        drawRoundedPanel(hdc, rcCard, ui.S(10), CLR_SURFACE, CLR_BORDER);

        RECT rcVal{rcCard.left + ui.S(10), rcCard.top + ui.S(5), rcCard.right - ui.S(10), rcCard.top + ui.S(34)};
        SelectObject(hdc, ui.fntStatVal);
        SetTextColor(hdc, cards[i].valClr);
        DrawTextW(hdc, cards[i].value.c_str(), -1, &rcVal, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        RECT rcLbl{rcCard.left + ui.S(10), rcCard.top + ui.S(34), rcCard.right - ui.S(10), rcCard.bottom - ui.S(5)};
        SelectObject(hdc, ui.fntSubtitle);
        SetTextColor(hdc, CLR_MUTED);
        DrawTextW(hdc, cards[i].label, -1, &rcLbl, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    SelectObject(hdc, ui.fntSubtitle);
    SetTextColor(hdc, CLR_MUTED);
    RECT rcLogTitle{pad, ui.S(264), pad + ui.S(340), ui.S(284)};
    DrawTextW(hdc, L"CANLI OLAY GUNLUGU (aegis.log)", -1, &rcLogTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    BitBlt(targetDc, 0, 0, width, height, hdc, 0, 0, SRCCOPY);

    SelectObject(hdc, oldFont);
    SelectObject(hdc, oldBmp);
    DeleteObject(hBmp);
    DeleteDC(hdc);
}

void updateToggleVisuals(AppGui& ui) {
    if (ui.state == ShieldState::Busy) {
        SetWindowTextW(ui.btnToggle, L"ISLENIYOR, LUTFEN BEKLEYIN...");
        EnableWindow(ui.btnToggle, FALSE);
        EnableWindow(ui.btnPurge, FALSE);
    } else if (ui.state == ShieldState::Locked) {
        SetWindowTextW(ui.btnToggle, L"KILIDI KALDIR VE NORMALE DON");
        EnableWindow(ui.btnToggle, TRUE);
        EnableWindow(ui.btnPurge, FALSE);
    } else {
        SetWindowTextW(ui.btnToggle, L"TAM KILIDI & BEKCIYI BASLAT");
        EnableWindow(ui.btnToggle, TRUE);
        EnableWindow(ui.btnPurge, TRUE);
    }
    updateTrayTooltip(ui);
    InvalidateRect(ui.hwnd, nullptr, FALSE);
}

// ============================================================================
// Alternatif Tetikleyici Kisayol Kaydi + Modal Win32 Pencereler
// ============================================================================
void applyAlternateHotkey(AppGui& ui, const std::wstring& rawSpec) {
    if (!ui.hwnd) return;
    if (ui.altHotkeyRegistered) {
        UnregisterHotKey(ui.hwnd, HOTKEY_ALT_ID);
        ui.altHotkeyRegistered = false;
    }
    HotkeySpec spec;
    if (!parseHotkeySpec(rawSpec, spec)) {
        if (ui.logger) {
            ui.logger->log(L"UYARI", L"Alternatif tetikleyici kisayolu gecersiz: " + trimW(rawSpec));
        }
        return;
    }
    if (!spec.enabled) return;
    if (!RegisterHotKey(ui.hwnd, HOTKEY_ALT_ID, spec.modifiers | MOD_NOREPEAT, spec.vk)) {
        if (ui.logger) {
            ui.logger->log(L"UYARI", L"Alternatif tetikleyici kisayolu kaydedilemedi: " + spec.canonical +
                                     L" (baska bir uygulama kullaniyor olabilir).");
        }
        return;
    }
    ui.altHotkeyRegistered = true;
    if (ui.logger) {
        ui.logger->log(L"AYAR", L"Alternatif tetikleyici kisayolu aktif: " + spec.canonical);
    }
}

HFONT createDialogFont(int px, int weight, const wchar_t* face, int dpi) {
    return CreateFontW(-MulDiv(px, dpi, 96), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

HWND createModalWindow(HINSTANCE hInst, const wchar_t* cls, const wchar_t* title, HWND owner,
                       int clientW, int clientH, void* ctx) {
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    DWORD exStyle = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;
    RECT rc{0, 0, clientW, clientH};
    AdjustWindowRectEx(&rc, style, FALSE, exStyle);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    int x = 0, y = 0;
    RECT ownerRc{};
    if (owner && IsWindow(owner) && GetWindowRect(owner, &ownerRc)) {
        x = ownerRc.left + ((ownerRc.right - ownerRc.left) - w) / 2;
        y = ownerRc.top + ((ownerRc.bottom - ownerRc.top) - h) / 2;
    } else {
        x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
        y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
    }
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    return CreateWindowExW(exStyle, cls, title, style, x, y, w, h, owner, nullptr, hInst, ctx);
}

void runModalMessageLoop(HWND dlg) {
    MSG msg{};
    while (IsWindow(dlg)) {
        BOOL r = GetMessageW(&msg, nullptr, 0, 0);
        if (r <= 0) {
            if (r == 0 && msg.message == WM_QUIT) PostQuitMessage(static_cast<int>(msg.wParam));
            break;
        }
        if (msg.hwnd && (msg.hwnd == dlg || IsChild(dlg, msg.hwnd))) {
            if (IsDialogMessageW(dlg, &msg)) continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

void drawDialogButton(HDC hdc, HBRUSH bgBrush, const RECT& rc, HFONT font, const wchar_t* text,
                      bool primary, bool pressed, bool disabled) {
    FillRect(hdc, &rc, bgBrush);
    COLORREF fill = CLR_BTN_SEC;
    COLORREF border = CLR_BORDER;
    if (primary) {
        if (disabled) {
            fill = CLR_WARN;
            border = CLR_WARN;
        } else {
            fill = pressed ? CLR_ACCENT_DN : CLR_ACCENT;
            border = fill;
        }
    } else {
        fill = pressed ? CLR_BTN_SEC_DN : CLR_BTN_SEC;
    }
    drawRoundedPanel(hdc, rc, 8, fill, border);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, disabled ? CLR_MUTED : CLR_TEXT);
    HGDIOBJ oldFont = SelectObject(hdc, font);
    DrawTextW(hdc, text, -1, const_cast<RECT*>(&rc), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, oldFont);
}

void drawCheckboxControl(const AppGui& ui, HFONT font, const DRAWITEMSTRUCT* dis, bool checked) {
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    FillRect(hdc, &rc, ui.brSurface);

    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    int box = ui.S(16);
    RECT br{rc.left, rc.top + (rc.bottom - rc.top - box) / 2, rc.left + box,
            rc.top + (rc.bottom - rc.top - box) / 2 + box};

    HBRUSH brFill = CreateSolidBrush(checked ? CLR_ACCENT : CLR_BG);
    HPEN brPen = CreatePen(PS_SOLID, 1, checked ? CLR_ACCENT : CLR_MUTED);
    HGDIOBJ oldBr = SelectObject(hdc, brFill);
    HGDIOBJ oldPen = SelectObject(hdc, brPen);
    RoundRect(hdc, br.left, br.top, br.right, br.bottom, ui.S(4), ui.S(4));
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBr);
    DeleteObject(brPen);
    DeleteObject(brFill);

    if (checked) {
        HPEN checkPen = CreatePen(PS_SOLID, std::max(1, ui.S(2)), CLR_TEXT);
        HGDIOBJ old = SelectObject(hdc, checkPen);
        MoveToEx(hdc, br.left + ui.S(3), br.top + ui.S(8), nullptr);
        LineTo(hdc, br.left + ui.S(6), br.top + ui.S(12));
        LineTo(hdc, br.left + ui.S(13), br.top + ui.S(4));
        SelectObject(hdc, old);
        DeleteObject(checkPen);
    }

    wchar_t text[256] = {0};
    GetWindowTextW(dis->hwndItem, text, 256);
    RECT tr{br.right + ui.S(8), rc.top, rc.right, rc.bottom};
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, disabled ? CLR_MUTED : CLR_TEXT);
    HGDIOBJ oldFont = SelectObject(hdc, font);
    DrawTextW(hdc, text, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(hdc, oldFont);
}

// ----------------------------------------------------------------------------
// Kucuk Monitor Secim Penceresi (Tum DDC/CI monitorlerini otomatik tarar)
// ----------------------------------------------------------------------------
struct MonitorSelectCtx {
    AppGui* ui = nullptr;
    HWND hwnd = nullptr;
    HWND list = nullptr;
    HWND btnRescan = nullptr;
    HWND btnSelect = nullptr;
    HWND btnCancel = nullptr;
    HFONT fontPrimary = nullptr;
    HFONT fontSecondary = nullptr;
    HFONT fontButton = nullptr;
    std::vector<MonitorEntry> monitors;
    std::wstring currentPreferred;
    bool selected = false;
    std::wstring selectedValue;

    int S(int px) const { return ui ? ui->S(px) : px; }
};

void refreshMonitorList(MonitorSelectCtx* ctx, int preferIndex) {
    if (!ctx || !ctx->list) return;
    ctx->monitors = scanDdcMonitors(true);

    SendMessageW(ctx->list, LB_RESETCONTENT, 0, 0);
    SendMessageW(ctx->list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Otomatik"));

    int matchIndex = 0;
    if (!trimW(ctx->currentPreferred).empty()) {
        std::wstring prefLower = toLowerW(trimW(ctx->currentPreferred));
        bool found = false;
        for (size_t i = 0; i < ctx->monitors.size(); ++i) {
            SendMessageW(ctx->list, LB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(ctx->monitors[i].description.c_str()));
            if (!found && monitorMatchesPreference(ctx->monitors[i], prefLower)) {
                matchIndex = static_cast<int>(i) + 1;
                found = true;
            }
        }
        if (!found) matchIndex = 0;
    } else {
        for (const auto& m : ctx->monitors) {
            SendMessageW(ctx->list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(m.description.c_str()));
        }
    }

    int count = static_cast<int>(ctx->monitors.size()) + 1;
    int sel = (preferIndex >= 0 && preferIndex < count) ? preferIndex : matchIndex;
    SendMessageW(ctx->list, LB_SETCURSEL, static_cast<WPARAM>(sel), 0);
    InvalidateRect(ctx->hwnd, nullptr, TRUE);
}

void acceptMonitorSelection(MonitorSelectCtx* ctx) {
    if (!ctx || !ctx->list) return;
    int sel = static_cast<int>(SendMessageW(ctx->list, LB_GETCURSEL, 0, 0));
    if (sel == LB_ERR) sel = 0;
    ctx->selected = true;
    if (sel <= 0 || sel > static_cast<int>(ctx->monitors.size())) {
        ctx->selectedValue.clear();
    } else {
        ctx->selectedValue = ctx->monitors[static_cast<size_t>(sel - 1)].id;
    }
    DestroyWindow(ctx->hwnd);
}

LRESULT CALLBACK MonitorSelectWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<MonitorSelectCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        case WM_CREATE: {
            if (!ctx) return -1;
            ctx->hwnd = hwnd;
            int dpi = ctx->ui ? ctx->ui->dpi : 96;
            ctx->fontPrimary = createDialogFont(13, FW_SEMIBOLD, L"Segoe UI", dpi);
            ctx->fontSecondary = createDialogFont(11, FW_NORMAL, L"Segoe UI", dpi);
            ctx->fontButton = createDialogFont(12, FW_SEMIBOLD, L"Segoe UI", dpi);

            ctx->list = CreateWindowExW(0, L"LISTBOX", L"",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL |
                                            LBS_OWNERDRAWFIXED | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                                        ctx->S(20), ctx->S(72), ctx->S(520), ctx->S(226),
                                        hwnd, reinterpret_cast<HMENU>(IDC_MON_LIST),
                                        ctx->ui->hInst, nullptr);
            applyDarkControlTheme(ctx->list);
            SendMessageW(ctx->list, LB_SETITEMHEIGHT, 0, ctx->S(44));

            ctx->btnRescan = CreateWindowExW(0, L"BUTTON", L"Yeniden Tara",
                                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                             ctx->S(20), ctx->S(352), ctx->S(130), ctx->S(38),
                                             hwnd, reinterpret_cast<HMENU>(IDC_MON_RESCAN),
                                             ctx->ui->hInst, nullptr);
            ctx->btnSelect = CreateWindowExW(0, L"BUTTON", L"Sec ve Kaydet",
                                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                             ctx->S(310), ctx->S(352), ctx->S(110), ctx->S(38),
                                             hwnd, reinterpret_cast<HMENU>(IDC_MON_SELECT),
                                             ctx->ui->hInst, nullptr);
            ctx->btnCancel = CreateWindowExW(0, L"BUTTON", L"Iptal",
                                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                             ctx->S(430), ctx->S(352), ctx->S(110), ctx->S(38),
                                             hwnd, reinterpret_cast<HMENU>(IDC_MON_CANCEL),
                                             ctx->ui->hInst, nullptr);
            for (HWND b : {ctx->btnRescan, ctx->btnSelect, ctx->btnCancel}) {
                SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->fontButton), TRUE);
            }

            refreshMonitorList(ctx, -1);
            return 0;
        }
        case WM_MEASUREITEM: {
            auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
            if (ctx && mis->CtlID == IDC_MON_LIST) {
                mis->itemHeight = ctx->S(44);
                return TRUE;
            }
            break;
        }
        case WM_DRAWITEM: {
            if (!ctx) break;
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
            if (dis->CtlID == IDC_MON_LIST) {
                HDC hdc = dis->hDC;
                RECT rc = dis->rcItem;
                FillRect(hdc, &rc, ctx->ui->brBg);
                if (dis->itemID == static_cast<UINT>(-1)) return TRUE;

                bool selected = (dis->itemState & ODS_SELECTED) != 0;
                RECT panel = rc;
                InflateRect(&panel, -ctx->S(2), -ctx->S(2));
                drawRoundedPanel(hdc, panel, ctx->S(6),
                                 selected ? CLR_ACCENT : CLR_SURFACE,
                                 selected ? CLR_ACCENT : CLR_BORDER);

                std::wstring primary;
                std::wstring secondary;
                if (dis->itemID == 0) {
                    primary = L"Otomatik (ilk okunabilen DDC/CI monitor)";
                    secondary = L"Parlakligi okunabilen ilk monitor kullanilir";
                } else if (dis->itemID <= ctx->monitors.size()) {
                    const auto& m = ctx->monitors[static_cast<size_t>(dis->itemID - 1)];
                    primary = m.description;
                    if (!m.deviceName.empty()) primary += L"   [" + m.deviceName + L"]";
                    if (m.brightnessReadable) {
                        secondary = L"Parlaklik: %" + std::to_wstring(m.brightnessPercent) +
                                    L"  |  " + m.method;
                    } else {
                        secondary = L"Parlaklik okunamiyor  |  DDC/CI destekli  |  Alternatif kisayolu kullanin";
                    }
                }

                SetBkMode(hdc, TRANSPARENT);
                RECT rc1{panel.left + ctx->S(12), panel.top + ctx->S(4),
                         panel.right - ctx->S(12), panel.top + ctx->S(24)};
                SetTextColor(hdc, CLR_TEXT);
                HGDIOBJ oldFont = SelectObject(hdc, ctx->fontPrimary);
                DrawTextW(hdc, primary.c_str(), -1, &rc1,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                RECT rc2{panel.left + ctx->S(12), panel.top + ctx->S(21),
                         panel.right - ctx->S(12), panel.bottom - ctx->S(3)};
                SetTextColor(hdc, selected ? CLR_TEXT : CLR_MUTED);
                SelectObject(hdc, ctx->fontSecondary);
                DrawTextW(hdc, secondary.c_str(), -1, &rc2,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                SelectObject(hdc, oldFont);
                return TRUE;
            }
            if (dis->CtlID == IDC_MON_RESCAN || dis->CtlID == IDC_MON_SELECT ||
                dis->CtlID == IDC_MON_CANCEL) {
                wchar_t text[128] = {0};
                GetWindowTextW(dis->hwndItem, text, 128);
                bool primary = (dis->CtlID == IDC_MON_SELECT);
                bool pressed = (dis->itemState & ODS_SELECTED) != 0;
                bool disabled = (dis->itemState & ODS_DISABLED) != 0;
                drawDialogButton(dis->hDC, ctx->ui->brBg, dis->rcItem, ctx->fontButton, text,
                                 primary, pressed, disabled);
                return TRUE;
            }
            break;
        }
        case WM_CTLCOLORLISTBOX: {
            if (ctx) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, CLR_TEXT);
                SetBkColor(hdc, CLR_SURFACE);
                return reinterpret_cast<LRESULT>(ctx->ui->brSurface);
            }
            break;
        }
        case WM_COMMAND: {
            if (!ctx) break;
            int id = LOWORD(wParam);
            if (id == IDC_MON_RESCAN) {
                int cur = static_cast<int>(SendMessageW(ctx->list, LB_GETCURSEL, 0, 0));
                refreshMonitorList(ctx, cur == LB_ERR ? -1 : cur);
                return 0;
            }
            if (id == IDC_MON_SELECT || id == IDOK) {
                acceptMonitorSelection(ctx);
                return 0;
            }
            if (id == IDC_MON_CANCEL || id == IDCANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == IDC_MON_LIST && HIWORD(wParam) == LBN_DBLCLK) {
                acceptMonitorSelection(ctx);
                return 0;
            }
            return 0;
        }
        case WM_KEYDOWN: {
            if (wParam == VK_ESCAPE) {
                DestroyWindow(hwnd);
                return 0;
            }
            if (wParam == VK_RETURN && ctx) {
                acceptMonitorSelection(ctx);
                return 0;
            }
            break;
        }
        case WM_PAINT: {
            if (!ctx) break;
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRect(hdc, &rc, ctx->ui->brBg);
            SetBkMode(hdc, TRANSPARENT);

            HGDIOBJ oldFont = SelectObject(hdc, ctx->ui->fntTitle);
            SetTextColor(hdc, CLR_TEXT);
            RECT rcTitle{ctx->S(20), ctx->S(12), rc.right - ctx->S(20), ctx->S(38)};
            DrawTextW(hdc, L"Monitor Sec", -1, &rcTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            SelectObject(hdc, ctx->ui->fntSubtitle);
            SetTextColor(hdc, CLR_MUTED);
            RECT rcSub{ctx->S(20), ctx->S(38), rc.right - ctx->S(20), ctx->S(60)};
            DrawTextW(hdc, L"Bagli DDC/CI destekli monitorler otomatik tarandi. Bir monitor secin.",
                      -1, &rcSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

            drawRoundedPanel(hdc, RECT{ctx->S(18), ctx->S(70), rc.right - ctx->S(18), ctx->S(300)},
                             ctx->S(10), CLR_SURFACE, CLR_BORDER);

            RECT rcStatus{ctx->S(20), ctx->S(306), rc.right - ctx->S(20), ctx->S(334)};
            SelectObject(hdc, ctx->fontSecondary);
            if (ctx->monitors.empty()) {
                SetTextColor(hdc, CLR_WARN);
                DrawTextW(hdc, L"DDC/CI destekli monitor bulunamadi. Alternatif tetikleyici kullanilabilir.",
                          -1, &rcStatus, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            } else {
                SetTextColor(hdc, CLR_MUTED);
                std::wstring status = std::to_wstring(ctx->monitors.size()) +
                                      L" DDC/CI monitor bulundu. Parlaklik okunamayan monitorler icin alternatif kisayol: " +
                                      hotkeyDisplayName(ctx->ui->config.alternateTriggerKey);
                DrawTextW(hdc, status.c_str(), -1, &rcStatus,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            }

            SelectObject(hdc, oldFont);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_NCDESTROY: {
            if (ctx) {
                if (ctx->fontPrimary) DeleteObject(ctx->fontPrimary);
                if (ctx->fontSecondary) DeleteObject(ctx->fontSecondary);
                if (ctx->fontButton) DeleteObject(ctx->fontButton);
                ctx->fontPrimary = ctx->fontSecondary = ctx->fontButton = nullptr;
                ctx->hwnd = nullptr;
            }
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool showMonitorSelectModal(AppGui& ui, HWND owner, const std::wstring& currentPreferred,
                            std::wstring& selectedOut) {
    if (!ui.hInst || !owner) return false;
    MonitorSelectCtx ctx;
    ctx.ui = &ui;
    ctx.currentPreferred = currentPreferred;
    HWND dlg = createModalWindow(ui.hInst, AEGIS_MONITOR_CLASS, L"Monitor Sec - AEGIS-LOCK v9.0",
                                 owner, ui.S(560), ui.S(410), &ctx);
    if (!dlg) return false;
    enableDarkTitleBar(dlg);
    EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);
    runModalMessageLoop(dlg);
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    if (ctx.selected) {
        selectedOut = ctx.selectedValue;
        return true;
    }
    return false;
}

// ----------------------------------------------------------------------------
// Temiz Win32 Ayar Penceresi (aegis.ini alanlarinin tamami + monitor secimi)
// ----------------------------------------------------------------------------
struct SettingsCtx {
    AppGui* ui = nullptr;
    HWND hwnd = nullptr;
    HWND cbNeutralize = nullptr;
    HWND cbSuspend = nullptr;
    HWND cbUdp = nullptr;
    HWND cbSmartLan = nullptr;
    HWND cbStrict = nullptr;
    HWND cbBrightness = nullptr;
    HWND edWatchdog = nullptr;
    HWND edPolicy = nullptr;
    HWND edLock = nullptr;
    HWND edUnlock = nullptr;
    HWND edPoll = nullptr;
    HWND edAltKey = nullptr;
    HWND edExes = nullptr;
    HWND edDirs = nullptr;
    HWND edIps = nullptr;
    HWND btnSave = nullptr;
    HWND btnCancel = nullptr;
    HWND btnDefaults = nullptr;
    HWND btnOpenIni = nullptr;
    HWND btnMonitor = nullptr;
    HFONT fontSection = nullptr;
    HFONT fontBody = nullptr;
    HFONT fontButton = nullptr;
    AegisConfig cfg;
    bool neutralize = true;
    bool suspend = true;
    bool blockUdp = true;
    bool smartLan = true;
    bool strictBlock = false;
    bool brightness = true;
    bool saved = false;
    std::wstring status;
    COLORREF statusClr = CLR_MUTED;

    int S(int px) const { return ui ? ui->S(px) : px; }
};

std::wstring getControlText(HWND h) {
    if (!h) return L"";
    int len = GetWindowTextLengthW(h);
    if (len <= 0) return L"";
    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
    int copied = GetWindowTextW(h, buf.data(), len + 1);
    if (copied <= 0) return L"";
    buf.resize(static_cast<size_t>(copied));
    return buf;
}

std::wstring joinLines(const std::vector<std::wstring>& lines) {
    std::wstring out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i) out += L"\r\n";
        out += lines[i];
    }
    return out;
}

std::vector<std::wstring> splitConfigLines(const std::wstring& text) {
    std::vector<std::wstring> lines;
    std::wstring cur;
    auto flush = [&]() {
        std::wstring t = trimW(cur);
        cur.clear();
        if (!t.empty() && t[0] != L'#' && t[0] != L';') lines.push_back(t);
    };
    for (wchar_t c : text) {
        if (c == L'\r') continue;
        if (c == L'\n') {
            flush();
        } else {
            cur.push_back(c);
        }
    }
    flush();
    return lines;
}

bool* checkboxState(SettingsCtx& ctx, int id) {
    switch (id) {
        case IDC_SET_NEUTRALIZE: return &ctx.neutralize;
        case IDC_SET_SUSPEND: return &ctx.suspend;
        case IDC_SET_UDP: return &ctx.blockUdp;
        case IDC_SET_SMARTLAN: return &ctx.smartLan;
        case IDC_SET_STRICT: return &ctx.strictBlock;
        case IDC_SET_BRIGHTNESS: return &ctx.brightness;
        default: return nullptr;
    }
}

HWND createEditControl(HWND parent, HINSTANCE inst, int id, const wchar_t* text, HFONT font) {
    HWND h = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text,
                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                             0, 0, 10, 10, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             inst, nullptr);
    if (h && font) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    applyDarkControlTheme(h);
    return h;
}

HWND createMultilineEdit(HWND parent, HINSTANCE inst, int id, const wchar_t* text, HFONT font) {
    HWND h = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", text,
                             WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE |
                                 ES_AUTOVSCROLL | ES_WANTRETURN,
                             0, 0, 10, 10, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                             inst, nullptr);
    if (h && font) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    applyDarkControlTheme(h);
    return h;
}

void loadSettingsIntoControls(SettingsCtx& ctx, const AegisConfig& cfg) {
    ctx.neutralize = cfg.neutralizeTargetProcesses;
    ctx.suspend = cfg.suspendInsteadOfKill;
    ctx.blockUdp = cfg.blockTargetUdpPorts;
    ctx.smartLan = cfg.smartLanProtection;
    ctx.strictBlock = cfg.strictBlockAllInbound;
    ctx.brightness = cfg.brightnessTriggerEnabled;
    for (HWND cb : {ctx.cbNeutralize, ctx.cbSuspend, ctx.cbUdp, ctx.cbSmartLan,
                    ctx.cbStrict, ctx.cbBrightness}) {
        if (cb) InvalidateRect(cb, nullptr, TRUE);
    }

    SetWindowTextW(ctx.edWatchdog, std::to_wstring(cfg.watchdogIntervalMs).c_str());
    SetWindowTextW(ctx.edPolicy, std::to_wstring(cfg.policyCheckCycles).c_str());
    SetWindowTextW(ctx.edLock, std::to_wstring(cfg.lockBrightness).c_str());
    SetWindowTextW(ctx.edUnlock, std::to_wstring(cfg.unlockBrightness).c_str());
    SetWindowTextW(ctx.edPoll, std::to_wstring(cfg.brightnessPollMs).c_str());
    SetWindowTextW(ctx.edAltKey, cfg.alternateTriggerKey.c_str());

    std::vector<std::wstring> exes(cfg.targetExes.begin(), cfg.targetExes.end());
    std::sort(exes.begin(), exes.end());
    SetWindowTextW(ctx.edExes, joinLines(exes).c_str());

    SetWindowTextW(ctx.edDirs, joinLines(cfg.targetDirs).c_str());

    std::vector<std::wstring> ips(cfg.extraWhitelistIPs.begin(), cfg.extraWhitelistIPs.end());
    std::sort(ips.begin(), ips.end());
    SetWindowTextW(ctx.edIps, joinLines(ips).c_str());
}

bool readIntSetting(HWND edit, const wchar_t* label, int minV, int maxV, int& out, std::wstring& err) {
    std::wstring s = trimW(getControlText(edit));
    wchar_t* end = nullptr;
    errno = 0;
    long v = std::wcstol(s.c_str(), &end, 10);
    if (s.empty() || end == s.c_str() || *end != L'\0' || errno != 0 || v < minV || v > maxV) {
        err = std::wstring(label) + L" gecersiz (" + std::to_wstring(minV) + L" - " +
              std::to_wstring(maxV) + L").";
        return false;
    }
    out = static_cast<int>(v);
    return true;
}

bool readSettingsFromControls(SettingsCtx& ctx, AegisConfig& out, std::wstring& err) {
    out = ctx.cfg;
    out.neutralizeTargetProcesses = ctx.neutralize;
    out.suspendInsteadOfKill = ctx.suspend;
    out.blockTargetUdpPorts = ctx.blockUdp;
    out.smartLanProtection = ctx.smartLan;
    out.strictBlockAllInbound = ctx.strictBlock;
    out.brightnessTriggerEnabled = ctx.brightness;

    if (!readIntSetting(ctx.edWatchdog, L"Bekci araligi", 100, 60000, out.watchdogIntervalMs, err)) return false;
    if (!readIntSetting(ctx.edPolicy, L"Ilke turu", 1, 100, out.policyCheckCycles, err)) return false;
    if (!readIntSetting(ctx.edLock, L"Kilit parlakligi", 0, 100, out.lockBrightness, err)) return false;
    if (!readIntSetting(ctx.edUnlock, L"Kilit acma parlakligi", -1, 100, out.unlockBrightness, err)) return false;
    if (!readIntSetting(ctx.edPoll, L"Yoklama araligi", 250, 60000, out.brightnessPollMs, err)) return false;

    if (out.brightnessTriggerEnabled && out.unlockBrightness >= 0 &&
        out.lockBrightness == out.unlockBrightness) {
        err = L"Kilit ve kilit acma parlakligi ayni olamaz (orn. 67 / 66 gibi farkli degerler girin).";
        return false;
    }

    HotkeySpec spec;
    std::wstring rawKey = trimW(getControlText(ctx.edAltKey));
    if (!parseHotkeySpec(rawKey, spec)) {
        err = L"Alternatif kisayol gecersiz. Ornekler: F8, Fn+F8, Ctrl+Alt+B (kapali birakmak icin: none).";
        return false;
    }
    out.alternateTriggerKey = spec.enabled ? spec.canonical : L"";

    std::vector<std::wstring> exes = splitConfigLines(getControlText(ctx.edExes));
    if (exes.empty()) {
        err = L"Hedef surec listesi bos olamaz (her satira bir .exe).";
        return false;
    }
    std::unordered_set<std::wstring> exeSet;
    for (const auto& e : exes) exeSet.insert(toLowerW(e));
    out.targetExes = std::move(exeSet);

    std::vector<std::wstring> dirs = splitConfigLines(getControlText(ctx.edDirs));
    if (dirs.empty()) {
        err = L"Hedef klasor listesi bos olamaz (her satira bir klasor adi).";
        return false;
    }
    out.targetDirs.clear();
    for (const auto& d : dirs) out.targetDirs.push_back(toLowerW(d));

    std::unordered_set<std::wstring> ipSet;
    for (const auto& ip : splitConfigLines(getControlText(ctx.edIps))) {
        ipSet.insert(toLowerW(ip));
    }
    out.extraWhitelistIPs = std::move(ipSet);
    return true;
}

LRESULT CALLBACK SettingsWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<SettingsCtx*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        case WM_CREATE: {
            if (!ctx || !ctx->ui) return -1;
            ctx->hwnd = hwnd;
            int dpi = ctx->ui->dpi;
            ctx->fontSection = createDialogFont(11, FW_BOLD, L"Segoe UI", dpi);
            ctx->fontBody = createDialogFont(12, FW_NORMAL, L"Segoe UI", dpi);
            ctx->fontButton = createDialogFont(12, FW_SEMIBOLD, L"Segoe UI", dpi);

            auto place = [&](HWND c, int x, int y, int w, int h) {
                if (c) MoveWindow(c, ctx->S(x), ctx->S(y), ctx->S(w), ctx->S(h), TRUE);
            };
            auto makeCheck = [&](int id, const wchar_t* text) {
                return CreateWindowExW(0, L"BUTTON", text,
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                       0, 0, 10, 10, hwnd,
                                       reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                       ctx->ui->hInst, nullptr);
            };

            ctx->cbNeutralize = makeCheck(IDC_SET_NEUTRALIZE, L"Hedef ajan sureclerini etkisizlestir");
            ctx->cbSuspend = makeCheck(IDC_SET_SUSPEND, L"Sonlandirmak yerine askiya al (Suspend)");
            ctx->cbUdp = makeCheck(IDC_SET_UDP, L"Hedef UDP portlarini blokla");
            ctx->cbSmartLan = makeCheck(IDC_SET_SMARTLAN, L"Akilli LAN korumasi (Gateway/DNS muaf)");
            ctx->cbStrict = makeCheck(IDC_SET_STRICT, L"Tum gelen baglantilari kati blokla");
            ctx->cbBrightness = makeCheck(IDC_SET_BRIGHTNESS, L"Parlaklik tetikleyicisini etkinlestir");
            place(ctx->cbNeutralize, 34, 104, 360, 22);
            place(ctx->cbSuspend, 34, 130, 360, 22);
            place(ctx->cbUdp, 34, 156, 360, 22);
            place(ctx->cbSmartLan, 34, 182, 360, 22);
            place(ctx->cbStrict, 34, 208, 360, 22);
            place(ctx->cbBrightness, 34, 376, 360, 22);

            ctx->edWatchdog = createEditControl(hwnd, ctx->ui->hInst, IDC_SET_WATCHDOG, L"", ctx->fontBody);
            ctx->edPolicy = createEditControl(hwnd, ctx->ui->hInst, IDC_SET_POLICY, L"", ctx->fontBody);
            ctx->edLock = createEditControl(hwnd, ctx->ui->hInst, IDC_SET_LOCK, L"", ctx->fontBody);
            ctx->edUnlock = createEditControl(hwnd, ctx->ui->hInst, IDC_SET_UNLOCK, L"", ctx->fontBody);
            ctx->edPoll = createEditControl(hwnd, ctx->ui->hInst, IDC_SET_POLL, L"", ctx->fontBody);
            ctx->edAltKey = createEditControl(hwnd, ctx->ui->hInst, IDC_SET_ALTKEY, L"", ctx->fontBody);
            place(ctx->edWatchdog, 34, 264, 110, 26);
            place(ctx->edPolicy, 160, 264, 80, 26);
            place(ctx->edLock, 34, 426, 70, 26);
            place(ctx->edUnlock, 124, 426, 70, 26);
            place(ctx->edPoll, 214, 426, 100, 26);
            place(ctx->edAltKey, 34, 482, 140, 26);

            ctx->edExes = createMultilineEdit(hwnd, ctx->ui->hInst, IDC_SET_EXES, L"", ctx->fontBody);
            ctx->edDirs = createMultilineEdit(hwnd, ctx->ui->hInst, IDC_SET_DIRS, L"", ctx->fontBody);
            ctx->edIps = createMultilineEdit(hwnd, ctx->ui->hInst, IDC_SET_IPS, L"", ctx->fontBody);
            place(ctx->edExes, 434, 104, 352, 118);
            place(ctx->edDirs, 434, 276, 352, 118);
            place(ctx->edIps, 434, 448, 352, 118);
            SendMessageW(ctx->edExes, EM_SETLIMITTEXT, 16384, 0);
            SendMessageW(ctx->edDirs, EM_SETLIMITTEXT, 8192, 0);
            SendMessageW(ctx->edIps, EM_SETLIMITTEXT, 8192, 0);

            auto makeBtn = [&](int id, const wchar_t* text, int x, int y, int w, int h) {
                HWND b = CreateWindowExW(0, L"BUTTON", text,
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                         ctx->S(x), ctx->S(y), ctx->S(w), ctx->S(h), hwnd,
                                         reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                         ctx->ui->hInst, nullptr);
                SendMessageW(b, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->fontButton), TRUE);
                return b;
            };
            ctx->btnMonitor = makeBtn(IDC_SET_MONITOR, L"Monitor Sec...", 285, 606, 105, 32);
            ctx->btnOpenIni = makeBtn(IDC_SET_OPENINI, L"INI Dosyasini Ac", 250, 688, 130, 38);
            ctx->btnDefaults = makeBtn(IDC_SET_DEFAULTS, L"Varsayilanlar", 390, 688, 130, 38);
            ctx->btnCancel = makeBtn(IDC_SET_CANCEL, L"Iptal", 530, 688, 80, 38);
            ctx->btnSave = makeBtn(IDC_SET_SAVE, L"Kaydet ve Uygula", 620, 688, 180, 38);

            loadSettingsIntoControls(*ctx, ctx->cfg);
            ctx->status = L"Degisiklikleri kaydetmek icin 'Kaydet ve Uygula'ya basin.";
            ctx->statusClr = CLR_MUTED;
            return 0;
        }
        case WM_DRAWITEM: {
            if (!ctx) break;
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
            int id = static_cast<int>(dis->CtlID);
            if (id >= IDC_SET_NEUTRALIZE && id <= IDC_SET_BRIGHTNESS) {
                bool* state = checkboxState(*ctx, id);
                drawCheckboxControl(*ctx->ui, ctx->fontBody, dis, state && *state);
                return TRUE;
            }
            wchar_t text[128] = {0};
            GetWindowTextW(dis->hwndItem, text, 128);
            bool primary = (id == IDC_SET_SAVE);
            bool pressed = (dis->itemState & ODS_SELECTED) != 0;
            bool disabled = (dis->itemState & ODS_DISABLED) != 0;
            HBRUSH bgBrush = (id == IDC_SET_MONITOR) ? ctx->ui->brSurface : ctx->ui->brBg;
            drawDialogButton(dis->hDC, bgBrush, dis->rcItem, ctx->fontButton, text,
                             primary, pressed, disabled);
            return TRUE;
        }
        case WM_CTLCOLOREDIT: {
            if (ctx && ctx->ui) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, CLR_TEXT);
                SetBkColor(hdc, CLR_SURFACE);
                return reinterpret_cast<LRESULT>(ctx->ui->brSurface);
            }
            break;
        }
        case WM_COMMAND: {
            if (!ctx) break;
            int id = LOWORD(wParam);
            if (id >= IDC_SET_NEUTRALIZE && id <= IDC_SET_BRIGHTNESS && HIWORD(wParam) == BN_CLICKED) {
                HWND ctl = reinterpret_cast<HWND>(lParam);
                bool* state = checkboxState(*ctx, id);
                if (state) *state = !*state;
                if (ctl) InvalidateRect(ctl, nullptr, TRUE);
                return 0;
            }
            if (id == IDC_SET_DEFAULTS) {
                AegisConfig defaults;
                ctx->cfg.preferredMonitor.clear();
                loadSettingsIntoControls(*ctx, defaults);
                ctx->status = L"Varsayilanlar yuklendi (henuz kaydedilmedi).";
                ctx->statusClr = CLR_WARN;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (id == IDC_SET_OPENINI) {
                if (!launchUnelevatedNotepad(ctx->ui->cfgPath)) {
                    ctx->status = L"INI dosyasi yukseltilmemis oturumda acilamadi.";
                    ctx->statusClr = CLR_DANGER;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            if (id == IDC_SET_MONITOR) {
                std::wstring selected;
                if (showMonitorSelectModal(*ctx->ui, hwnd, ctx->cfg.preferredMonitor, selected)) {
                    ctx->cfg.preferredMonitor = selected;
                    ctx->status = L"Monitor secimi guncellendi (kaydetmek icin 'Kaydet ve Uygula').";
                    ctx->statusClr = CLR_WARN;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            if (id == IDC_SET_CANCEL || id == IDCANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == IDC_SET_SAVE || id == IDOK) {
                AegisConfig out;
                std::wstring err;
                if (!readSettingsFromControls(*ctx, out, err)) {
                    ctx->status = err;
                    ctx->statusClr = CLR_DANGER;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    MessageBeep(MB_ICONWARNING);
                    return 0;
                }
                if (!writeConfig(ctx->ui->cfgPath, out)) {
                    ctx->status = L"aegis.ini yazilamadi. Klasor izinlerini kontrol edin.";
                    ctx->statusClr = CLR_DANGER;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                AppGui& ui = *ctx->ui;
                ui.config = out;
                if (ui.logger) ui.logger->log(L"AYAR", L"Ayarlar kaydedildi ve uygulandi.");
                applyAlternateHotkey(ui, out.alternateTriggerKey);
                if (ui.engine) ui.engine->postCommand(WorkerCmd::ReloadConfig);
                InvalidateRect(ui.hwnd, nullptr, FALSE);
                ctx->saved = true;
                DestroyWindow(hwnd);
                return 0;
            }
            return 0;
        }
        case WM_KEYDOWN: {
            if (wParam == VK_ESCAPE) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        }
        case WM_PAINT: {
            if (!ctx) break;
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            FillRect(hdc, &rc, ctx->ui->brBg);
            SetBkMode(hdc, TRANSPARENT);

            HGDIOBJ oldFont = SelectObject(hdc, ctx->ui->fntTitle);
            SetTextColor(hdc, CLR_TEXT);
            RECT rcTitle{ctx->S(20), ctx->S(12), ctx->S(500), ctx->S(38)};
            DrawTextW(hdc, L"Ayarlar", -1, &rcTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

            SelectObject(hdc, ctx->ui->fntSubtitle);
            SetTextColor(hdc, CLR_MUTED);
            RECT rcSub{ctx->S(20), ctx->S(38), rc.right - ctx->S(20), ctx->S(60)};
            DrawTextW(hdc, L"AEGIS-LOCK v9.0 - tum ayarlar aegis.ini dosyasina kaydedilir ve aninda uygulanir.",
                      -1, &rcSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

            struct CardRect { RECT r; const wchar_t* title; };
            const RECT card1{ctx->S(20), ctx->S(72), ctx->S(405), ctx->S(330)};
            const RECT card2{ctx->S(20), ctx->S(344), ctx->S(405), ctx->S(552)};
            const RECT card3{ctx->S(20), ctx->S(566), ctx->S(405), ctx->S(650)};
            const RECT card4{ctx->S(420), ctx->S(72), ctx->S(800), ctx->S(236)};
            const RECT card5{ctx->S(420), ctx->S(244), ctx->S(800), ctx->S(408)};
            const RECT card6{ctx->S(420), ctx->S(416), ctx->S(800), ctx->S(580)};
            const RECT card7{ctx->S(420), ctx->S(588), ctx->S(800), ctx->S(650)};
            const CardRect cards[] = {
                {card1, L"KORUMA MOTORU"},
                {card2, L"PARLAKLIK TETIKLEYICISI & ALTERNATIF KISAYOL"},
                {card3, L"MONITOR SECIMI"},
                {card4, L"HEDEF SURECLER (her satira bir .exe)"},
                {card5, L"HEDEF KLASORLER (her satira bir klasor adi)"},
                {card6, L"MUAF IP ADRESLERI (her satira bir IP)"}
            };
            for (const auto& c : cards) {
                drawRoundedPanel(hdc, c.r, ctx->S(10), CLR_SURFACE, CLR_BORDER);
                SelectObject(hdc, ctx->fontSection);
                SetTextColor(hdc, CLR_MUTED);
                RECT rcH{c.r.left + ctx->S(14), c.r.top + ctx->S(8), c.r.right - ctx->S(14), c.r.top + ctx->S(26)};
                DrawTextW(hdc, c.title, -1, &rcH, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
            drawRoundedPanel(hdc, card7, ctx->S(10), CLR_SURFACE, CLR_BORDER);

            SelectObject(hdc, ctx->fontBody);
            SetTextColor(hdc, CLR_MUTED);
            auto drawLabel = [&](const wchar_t* text, int x, int y, int w, int h) {
                RECT r{ctx->S(x), ctx->S(y), ctx->S(x + w), ctx->S(y + h)};
                DrawTextW(hdc, text, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            };
            drawLabel(L"Bekci araligi (ms)", 34, 244, 120, 18);
            drawLabel(L"Ilke turu", 160, 244, 90, 18);
            drawLabel(L"Kilit %", 34, 406, 80, 18);
            drawLabel(L"Ac % (-1=kapali)", 124, 406, 100, 18);
            drawLabel(L"Yoklama (ms)", 228, 406, 120, 18);
            drawLabel(L"Alternatif tetikleyici (F8, Fn+F8, Ctrl+Alt+B)", 34, 462, 350, 18);
            drawLabel(L"Fn+F8 -> F8", 184, 482, 160, 26);

            SetTextColor(hdc, CLR_TEXT);
            std::wstring monLabel = prettyMonitorLabel(ctx->cfg.preferredMonitor);
            RECT rcMon{ctx->S(34), ctx->S(600), ctx->S(278), ctx->S(644)};
            DrawTextW(hdc, monLabel.c_str(), -1, &rcMon,
                      DT_LEFT | DT_VCENTER | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);

            RECT rcInfo{ctx->S(434), ctx->S(596), ctx->S(786), ctx->S(644)};
            SelectObject(hdc, ctx->fontSection);
            SetTextColor(hdc, CLR_MUTED);
            DrawTextW(hdc, L"Not: Fn+F8 donanim tarafindan F8'e cevriliyorsa 'F8' yeterlidir. "
                          L"Parlakligi okunamayan monitorlerde bu kisayol korumayi acar/kapatir.",
                      -1, &rcInfo, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);

            SelectObject(hdc, ctx->fontBody);
            SetTextColor(hdc, ctx->statusClr);
            RECT rcStatus{ctx->S(20), ctx->S(658), ctx->S(800), ctx->S(682)};
            DrawTextW(hdc, ctx->status.c_str(), -1, &rcStatus,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            SelectObject(hdc, oldFont);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_NCDESTROY: {
            if (ctx) {
                if (ctx->fontSection) DeleteObject(ctx->fontSection);
                if (ctx->fontBody) DeleteObject(ctx->fontBody);
                if (ctx->fontButton) DeleteObject(ctx->fontButton);
                ctx->fontSection = ctx->fontBody = ctx->fontButton = nullptr;
                ctx->hwnd = nullptr;
            }
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool showSettingsModal(AppGui& ui) {
    if (!ui.hInst || !ui.hwnd) return false;
    SettingsCtx ctx;
    ctx.ui = &ui;
    ctx.cfg = loadOrCreateConfig(ui.cfgPath, *ui.logger);
    HWND dlg = createModalWindow(ui.hInst, AEGIS_SETTINGS_CLASS, L"Ayarlar - AEGIS-LOCK v9.0",
                                 ui.hwnd, ui.S(820), ui.S(740), &ctx);
    if (!dlg) return false;
    enableDarkTitleBar(dlg);
    EnableWindow(ui.hwnd, FALSE);
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);
    runModalMessageLoop(dlg);
    EnableWindow(ui.hwnd, TRUE);
    SetForegroundWindow(ui.hwnd);
    return ctx.saved;
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ui = reinterpret_cast<AppGui*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        case WM_CREATE: {
            if (!ui) return -1;
            ui->hwnd = hwnd;
            HDC hdc = GetDC(hwnd);
            ui->dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
            if (hdc) ReleaseDC(hwnd, hdc);

            enableDarkTitleBar(hwnd);
            if (!RegisterHotKey(hwnd, HOTKEY_PANIC_ID, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'L')) {
                if (ui->logger) ui->logger->log(L"UYARI", L"Ctrl+Alt+L kisayolu kaydedilemedi.");
            }
            if (!RegisterHotKey(hwnd, HOTKEY_STEALTH_ID, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'H')) {
                if (ui->logger) ui->logger->log(L"UYARI", L"Ctrl+Alt+H kisayolu kaydedilemedi.");
            }
            applyAlternateHotkey(*ui, ui->config.alternateTriggerKey);

            ui->brBg = CreateSolidBrush(CLR_BG);
            ui->brSurface = CreateSolidBrush(CLR_SURFACE);
            ui->hShieldIcon = loadShieldIcon();

            ui->fntTitle    = CreateFontW(-ui->S(22), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ui->fntSubtitle = CreateFontW(-ui->S(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ui->fntButton   = CreateFontW(-ui->S(15), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ui->fntSmall    = CreateFontW(-ui->S(11), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ui->fntStatVal  = CreateFontW(-ui->S(20), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ui->fntLog      = CreateFontW(-ui->S(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");

            ui->btnToggle = CreateWindowExW(0, L"BUTTON", L"TAM KILIDI & BEKCIYI BASLAT",
                                            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                            0, 0, 100, 40, hwnd, reinterpret_cast<HMENU>(IDC_BTN_TOGGLE), ui->hInst, nullptr);
            ui->btnPurge  = CreateWindowExW(0, L"BUTTON", L"Acil Temizlik",
                                            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                            0, 0, 100, 30, hwnd, reinterpret_cast<HMENU>(IDC_BTN_PURGE), ui->hInst, nullptr);
            ui->btnConfig = CreateWindowExW(0, L"BUTTON", L"Ayarlar",
                                            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                            0, 0, 100, 30, hwnd, reinterpret_cast<HMENU>(IDC_BTN_CONFIG), ui->hInst, nullptr);
            ui->btnMonitor = CreateWindowExW(0, L"BUTTON", L"Monitor Sec",
                                             WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                             0, 0, 100, 30, hwnd, reinterpret_cast<HMENU>(IDC_BTN_MONITOR), ui->hInst, nullptr);
            ui->btnReload = CreateWindowExW(0, L"BUTTON", L"Ayarlari Yenile",
                                            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                            0, 0, 100, 30, hwnd, reinterpret_cast<HMENU>(IDC_BTN_RELOAD), ui->hInst, nullptr);
            ui->btnClear  = CreateWindowExW(0, L"BUTTON", L"Logu Temizle",
                                            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                            0, 0, 100, 30, hwnd, reinterpret_cast<HMENU>(IDC_BTN_CLEAR), ui->hInst, nullptr);
            ui->btnTray   = CreateWindowExW(0, L"BUTTON", L"Tepsiye Al",
                                            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                            0, 0, 100, 30, hwnd, reinterpret_cast<HMENU>(IDC_BTN_TRAY), ui->hInst, nullptr);

            ui->editLog = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                          WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
                                          0, 0, 100, 100, hwnd, reinterpret_cast<HMENU>(IDC_EDIT_LOG), ui->hInst, nullptr);
            SendMessageW(ui->editLog, WM_SETFONT, reinterpret_cast<WPARAM>(ui->fntLog), TRUE);
            applyDarkControlTheme(ui->editLog);
            SendMessageW(ui->editLog, EM_SETLIMITTEXT, 262144, 0);

            addTrayIcon(*ui);

            RECT rc{};
            GetClientRect(hwnd, &rc);
            layoutControls(*ui, rc.right - rc.left, rc.bottom - rc.top);
            return 0;
        }
        case WM_HOTKEY: {
            if (!ui) return 0;
            if (ui->engine && wParam == HOTKEY_PANIC_ID) {
                if (ui->state == ShieldState::Idle) {
                    ui->engine->postCommand(WorkerCmd::Lock);
                } else if (ui->state == ShieldState::Locked) {
                    ui->engine->postCommand(WorkerCmd::Unlock);
                }
            } else if (ui->engine && wParam == HOTKEY_ALT_ID) {
                std::wstring keyName = hotkeyDisplayName(ui->config.alternateTriggerKey);
                if (ui->state == ShieldState::Idle) {
                    if (ui->logger) ui->logger->log(L"TETIK", L"Alternatif kisayol (" + keyName +
                                                                 L") -> kilit baslatiliyor...");
                    ui->engine->postCommand(WorkerCmd::Lock);
                } else if (ui->state == ShieldState::Locked) {
                    if (ui->logger) ui->logger->log(L"TETIK", L"Alternatif kisayol (" + keyName +
                                                                 L") -> kilit kaldiriliyor...");
                    ui->engine->postCommand(WorkerCmd::Unlock);
                }
            } else if (wParam == HOTKEY_STEALTH_ID) {
                // Hayalet Mod: Pencere aciksa aninda gizle, gizliyse geri getir
                if (IsWindowVisible(hwnd)) {
                    ShowWindow(hwnd, SW_HIDE);
                } else {
                    ShowWindow(hwnd, SW_SHOW);
                    ShowWindow(hwnd, SW_RESTORE);
                    SetForegroundWindow(hwnd);
                }
            }
            return 0;
        }
        case WM_GETMINMAXINFO: {
            if (!ui) break;
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = ui->S(680);
            mmi->ptMinTrackSize.y = ui->S(520);
            return 0;
        }
        case WM_SIZE: {
            if (ui && wParam != SIZE_MINIMIZED) {
                layoutControls(*ui, LOWORD(lParam), HIWORD(lParam));
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_ERASEBKGND: {
            return 1;
        }
        case WM_PAINT: {
            if (!ui) break;
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            paintDashboard(*ui, hdc, rc.right - rc.left, rc.bottom - rc.top);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DRAWITEM: {
            if (ui) {
                drawOwnerButton(*ui, reinterpret_cast<const DRAWITEMSTRUCT*>(lParam));
                return TRUE;
            }
            break;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            if (ui && reinterpret_cast<HWND>(lParam) == ui->editLog) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, CLR_TEXT);
                SetBkColor(hdc, CLR_SURFACE);
                return reinterpret_cast<LRESULT>(ui->brSurface);
            }
            break;
        }
        case WM_COMMAND: {
            if (!ui || !ui->engine) break;
            int id = LOWORD(wParam);
            if (id == IDC_BTN_TOGGLE || id == IDM_TRAY_TOGGLE) {
                if (ui->state == ShieldState::Idle) {
                    ui->engine->postCommand(WorkerCmd::Lock);
                } else if (ui->state == ShieldState::Locked) {
                    ui->engine->postCommand(WorkerCmd::Unlock);
                }
            } else if (id == IDC_BTN_PURGE) {
                ui->engine->postCommand(WorkerCmd::PurgeOnly);
            } else if (id == IDC_BTN_CONFIG) {
                showSettingsModal(*ui);
            } else if (id == IDC_BTN_MONITOR) {
                std::wstring selected;
                if (showMonitorSelectModal(*ui, hwnd, ui->config.preferredMonitor, selected)) {
                    AegisConfig fresh = loadOrCreateConfig(ui->cfgPath, *ui->logger);
                    fresh.preferredMonitor = selected;
                    if (writeConfig(ui->cfgPath, fresh)) {
                        ui->config = fresh;
                        applyAlternateHotkey(*ui, fresh.alternateTriggerKey);
                        ui->engine->postCommand(WorkerCmd::ReloadConfig);
                        if (ui->logger) {
                            ui->logger->log(L"MONITOR", L"Monitor secimi guncellendi: " +
                                                            prettyMonitorLabel(selected));
                        }
                        InvalidateRect(hwnd, nullptr, FALSE);
                    } else {
                        MessageBoxW(hwnd, L"Monitor secimi aegis.ini dosyasina yazilamadi.",
                                    L"AEGIS-LOCK", MB_OK | MB_ICONERROR);
                    }
                }
            } else if (id == IDC_BTN_RELOAD || id == IDM_TRAY_RELOAD) {
                AegisConfig fresh = loadOrCreateConfig(ui->cfgPath, *ui->logger);
                ui->config = fresh;
                applyAlternateHotkey(*ui, fresh.alternateTriggerKey);
                ui->engine->postCommand(WorkerCmd::ReloadConfig);
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (id == IDC_BTN_CLEAR) {
                SetWindowTextW(ui->editLog, L"");
            } else if (id == IDC_BTN_TRAY) {
                ShowWindow(hwnd, SW_HIDE);
            } else if (id == IDM_TRAY_SHOW) {
                ShowWindow(hwnd, SW_SHOW);
                ShowWindow(hwnd, SW_RESTORE);
                SetForegroundWindow(hwnd);
            } else if (id == IDM_TRAY_EXIT) {
                SendMessageW(hwnd, WM_CLOSE, 0, 0);
            }
            return 0;
        }
        case WM_AEGIS_TRAY: {
            if (!ui) break;
            if (lParam == WM_LBUTTONDBLCLK) {
                ShowWindow(hwnd, SW_SHOW);
                ShowWindow(hwnd, SW_RESTORE);
                SetForegroundWindow(hwnd);
            } else if (lParam == WM_RBUTTONUP) {
                POINT pt{};
                GetCursorPos(&pt);
                HMENU menu = CreatePopupMenu();
                AppendMenuW(menu, MF_STRING, IDM_TRAY_SHOW, L"Pencereyi Goster (Ctrl+Alt+H)");
                AppendMenuW(menu, MF_STRING, IDM_TRAY_TOGGLE,
                            ui->state == ShieldState::Locked ? L"Kilidi Kaldir (Ctrl+Alt+L)" : L"Kilidi Baslat (Ctrl+Alt+L)");
                AppendMenuW(menu, MF_STRING, IDM_TRAY_RELOAD, L"Ayarlari Yenile");
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, IDM_TRAY_EXIT, L"Cikis ve Temizle");
                SetForegroundWindow(hwnd);
                TrackPopupMenu(menu, TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd, nullptr);
                DestroyMenu(menu);
            }
            return 0;
        }
        case WM_AEGIS_LOG: {
            auto* line = reinterpret_cast<std::wstring*>(lParam);
            if (ui && line) {
                appendLogLine(ui->editLog, *line);
            }
            delete line;
            return 0;
        }
        case WM_AEGIS_STATE: {
            if (ui) {
                ui->state = static_cast<ShieldState>(wParam);
                updateToggleVisuals(*ui);
            }
            return 0;
        }
        case WM_AEGIS_STATS: {
            auto* st = reinterpret_cast<AegisStats*>(lParam);
            if (ui && st) {
                ui->stats = *st;
                RECT rcCards{0, ui->S(148), ui->S(2000), ui->S(215)};
                InvalidateRect(hwnd, &rcCards, FALSE);
            }
            delete st;
            return 0;
        }
        case WM_ENDSESSION: {
            if (wParam == TRUE && ui && ui->engine) {
                ui->engine->stopAndJoin();
            }
            return 0;
        }
        case WM_CLOSE: {
            if (ui && ui->engine) {
                EnableWindow(ui->btnToggle, FALSE);
                SetWindowTextW(ui->btnToggle, L"KILIT TEMIZLENIYOR, KAPATILIYOR...");
                UpdateWindow(hwnd);
                ui->engine->stopAndJoin();
            }
            DestroyWindow(hwnd);
            return 0;
        }
        case WM_DESTROY: {
            UnregisterHotKey(hwnd, HOTKEY_PANIC_ID);
            UnregisterHotKey(hwnd, HOTKEY_STEALTH_ID);
            if (ui) {
                if (ui->altHotkeyRegistered) {
                    UnregisterHotKey(hwnd, HOTKEY_ALT_ID);
                    ui->altHotkeyRegistered = false;
                }
                removeTrayIcon(*ui);
                if (ui->brBg) DeleteObject(ui->brBg);
                if (ui->brSurface) DeleteObject(ui->brSurface);
                if (ui->fntTitle) DeleteObject(ui->fntTitle);
                if (ui->fntSubtitle) DeleteObject(ui->fntSubtitle);
                if (ui->fntButton) DeleteObject(ui->fntButton);
                if (ui->fntSmall) DeleteObject(ui->fntSmall);
                if (ui->fntStatVal) DeleteObject(ui->fntStatVal);
                if (ui->fntLog) DeleteObject(ui->fntLog);
                if (ui->hShieldIcon) DestroyIcon(ui->hShieldIcon);
            }
            PostQuitMessage(0);
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ============================================================================
// Ana Giris Noktasi (wWinMain - Konsolsuz Saf Windows Masaustu Uygulamasi)
// ============================================================================
int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    enableDpiAwareness();

#ifdef AEGIS_UI_TEST
    // Yalnizca arayuz testi derlemelerinde yonetici yukseltmesi atlanir.
    if (false) {
#else
    if (!isAdmin()) {
#endif
        int res = MessageBoxW(nullptr,
                              L"AEGIS-LOCK v9.0 cekirdek ag tablosu, surec yonetimi ve guvenlik duvarini "
                              L"kontrol etmek icin Yonetici yetkisi gerektirir.\n\nYonetici olarak yeniden baslatilsin mi?",
                              L"AEGIS-LOCK v9.0 - Yonetici Yetkisi Gerekli",
                              MB_YESNO | MB_ICONWARNING);
        if (res == IDYES) {
            fs::path exePath = getExecutablePath();
            ShellExecuteW(nullptr, L"runas", exePath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        return 0;
    }

    // Korumali sistem/servis sureclerini dondurabilmek icin SeDebugPrivilege al
    enableDebugPrivilege();

    HANDLE hSingleMutex = CreateMutexW(nullptr, TRUE, L"Global\\AEGIS_LOCK_V9_SINGLE_INSTANCE");
    if (hSingleMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"AEGIS_LOCK_V9_WND", nullptr);
        if (existing) {
            ShowWindow(existing, SW_SHOW);
            ShowWindow(existing, SW_RESTORE);
            SetForegroundWindow(existing);
        } else {
            MessageBoxW(nullptr, L"AEGIS-LOCK v9.0 zaten calisiyor.", L"AEGIS-LOCK v9.0", MB_OK | MB_ICONINFORMATION);
        }
        CloseHandle(hSingleMutex);
        return 0;
    }

    WsaGuard wsa;
    if (!wsa.ok()) {
        MessageBoxW(nullptr, L"Winsock (WSAStartup) baslatilamadi.", L"AEGIS-LOCK Hata", MB_OK | MB_ICONERROR);
        if (hSingleMutex) CloseHandle(hSingleMutex);
        return 1;
    }

    fs::path exeDir = getExecutablePath().parent_path();
    GuiLogger logger(exeDir / L"aegis.log");
    AegisEngine engine(exeDir / L"aegis.ini", logger);

    AppGui ui{};
    ui.hInst = hInstance;
    ui.cfgPath = exeDir / L"aegis.ini";
    ui.engine = &engine;
    ui.logger = &logger;
    ui.config = loadOrCreateConfig(ui.cfgPath, logger);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = loadShieldIcon();
    wc.hIconSm = wc.hIcon;
    wc.lpszClassName = L"AEGIS_LOCK_V9_WND";

    if (!RegisterClassExW(&wc)) {
        if (hSingleMutex) CloseHandle(hSingleMutex);
        return 1;
    }

    WNDCLASSEXW wcSettings{};
    wcSettings.cbSize = sizeof(WNDCLASSEXW);
    wcSettings.lpfnWndProc = SettingsWndProc;
    wcSettings.hInstance = hInstance;
    wcSettings.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wcSettings.lpszClassName = AEGIS_SETTINGS_CLASS;
    RegisterClassExW(&wcSettings);

    WNDCLASSEXW wcMonitor{};
    wcMonitor.cbSize = sizeof(WNDCLASSEXW);
    wcMonitor.lpfnWndProc = MonitorSelectWndProc;
    wcMonitor.hInstance = hInstance;
    wcMonitor.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wcMonitor.lpszClassName = AEGIS_MONITOR_CLASS;
    RegisterClassExW(&wcMonitor);

    HDC screenDc = GetDC(nullptr);
    int initDpi = screenDc ? GetDeviceCaps(screenDc, LOGPIXELSY) : 96;
    if (screenDc) ReleaseDC(nullptr, screenDc);
    int winW = MulDiv(740, initDpi, 96);
    int winH = MulDiv(640, initDpi, 96);

    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"AEGIS-LOCK v9.0 | yag\u0131z",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT, winW, winH,
                                nullptr, nullptr, hInstance, &ui);
    if (!hwnd) {
        if (hSingleMutex) CloseHandle(hSingleMutex);
        return 1;
    }

    logger.attachWindow(hwnd);
    engine.start(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    engine.stopAndJoin();
    logger.attachWindow(nullptr);

    if (hSingleMutex) CloseHandle(hSingleMutex);
    return static_cast<int>(msg.wParam);
}
