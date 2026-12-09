// AEGIS-LOCK v4.0 - Native COM Firewall, Active TCP Teardown, IPv6 & Watchdog
//
// Derleme (MSVC - Developer Command Prompt):
//   cl /EHsc /std:c++17 /O2 /DUNICODE /D_UNICODE aegis.cpp
//
// Derleme (MinGW-w64):
//   g++ -O2 -std=c++17 -DUNICODE -D_UNICODE aegis.cpp -o aegis.exe ^
//       -lws2_32 -liphlpapi -lole32 -loleaut32 -lshell32 -ladvapi32 -luuid

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601 // Windows 7+ (GetAdaptersAddresses gateways, KnownFolders)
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
#include <netfw.h>
#include <oleauto.h>
#include <shlobj.h>
#include <knownfolders.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#ifdef _MSC_VER
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "advapi32.lib")
#endif

namespace fs = std::filesystem;

// ============================================================================
// Global Durum (Güvenli Çıkış ve Pencere Kapatma Senkronizasyonu)
// ============================================================================
static std::atomic<bool> g_running{true};
static std::atomic<bool> g_watchdogActive{false};
static std::atomic<bool> g_cleanupDone{false};

BOOL WINAPI consoleCtrlHandler(DWORD ctrlType) {
    switch (ctrlType) {
        case CTRL_C_EVENT:
        case CTRL_BREAK_EVENT:
            g_running.store(false);
            return TRUE;
        case CTRL_CLOSE_EVENT:
        case CTRL_LOGOFF_EVENT:
        case CTRL_SHUTDOWN_EVENT:
            g_running.store(false);
            if (g_watchdogActive.load()) {
                // Kilit temizliğinin tamamlanması için en fazla 4 saniye bekle
                for (int i = 0; i < 40 && !g_cleanupDone.load(); ++i) {
                    Sleep(100);
                }
            }
            return TRUE;
        default:
            return FALSE;
    }
}

// ============================================================================
// Yardımcı RAII Sınıfları (WSA, COM ve BSTR Sızıntılarını Önler)
// ============================================================================
class WsaGuard {
public:
    WsaGuard() {
        WSADATA wsaData{};
        ok_ = (WSAStartup(MAKEWORD(2, 2), &wsaData) == 0);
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
// String, UTF-8 ve Hash Yardımcıları
// ============================================================================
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

// Deterministik 64-bit FNV-1a hash (kural adı çakışmasını önler)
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

// ============================================================================
// Zaman Damgalı Konsol & Dosya Logger
// ============================================================================
class Logger {
public:
    explicit Logger(const fs::path& logPath) {
        file_.open(logPath, std::ios::out | std::ios::app);
    }

    void log(int color, const std::wstring& level, const std::wstring& msg) {
        std::lock_guard<std::mutex> lock(mtx_);
        std::wstring ts = currentTimestamp();

        SetConsoleTextAttribute(GetStdHandle(STD_OUTPUT_HANDLE), static_cast<WORD>(color));
        std::wcout << L"[" << ts << L"] [" << level << L"] " << msg << L"\n";
        SetConsoleTextAttribute(GetStdHandle(STD_OUTPUT_HANDLE), 7);

        if (file_.is_open()) {
            file_ << wideToUtf8(L"[" + ts + L"] [" + level + L"] " + msg) << "\n";
            file_.flush();
        }
    }

private:
    static std::wstring currentTimestamp() {
        auto now = std::chrono::system_clock::now();
        std::time_t t = std::chrono::system_clock::to_time_t(now);
        std::tm localTm{};
        localtime_s(&localTm, &t);
        std::wstringstream ss;
        ss << std::put_time(&localTm, L"%Y-%m-%d %H:%M:%S");
        return ss.str();
    }

    std::mutex mtx_;
    std::ofstream file_;
};

// ============================================================================
// Harici Konfigürasyon (aegis.ini)
// ============================================================================
struct AegisConfig {
    std::unordered_set<std::wstring> targetExes = {
        L"client32.exe",           // NetSupport Ana Istemci
        L"runplugin.exe",          // NetSupport Eklenti Motoru
        L"remcmdstub.exe",         // NetSupport Uzak Komut Modulu
        L"pcicfgui.exe",           // NetSupport Yapilandirma Araci
        L"insthlp.exe",            // NetSupport Yardimci Servis
        L"veyon-service.exe",      // Veyon Servisi
        L"veyon-worker.exe",       // Veyon Ekran Yakalama / Yansitma
        L"veyon-server.exe",       // Veyon Sunucu
        L"lskhlp.exe",             // LanSchool Yardimci
        L"student.exe",            // LanSchool Ogrenci
        L"tvnserver.exe",          // TightVNC
        L"winvnc.exe",             // UltraVNC
        L"anydesk.exe",            // AnyDesk
        L"teamviewer.exe",         // TeamViewer
        L"teamviewer_service.exe", // TeamViewer Servisi
        L"rustdesk.exe"            // RustDesk
    };

    std::vector<std::wstring> targetDirs = {
        L"netsupport", L"veyon", L"lanschool", L"tightvnc",
        L"ultravnc", L"anydesk", L"teamviewer", L"rustdesk"
    };

    std::unordered_set<std::wstring> extraWhitelistIPs;
    int watchdogIntervalMs = 500;
    int policyCheckCycles = 4;
    bool autoUnlockOnExit = true;
};

void writeDefaultConfig(const fs::path& cfgPath, const AegisConfig& cfg) {
    std::ofstream out(cfgPath, std::ios::out | std::ios::trunc);
    if (!out.is_open()) return;

    out << "# AEGIS-LOCK v4.0 Yapilandirma Dosyasi\n"
        << "# Degisiklikler program yeniden baslatildiginda gecerli olur.\n\n"
        << "[Settings]\n"
        << "WatchdogIntervalMs=" << cfg.watchdogIntervalMs << "\n"
        << "PolicyCheckCycles=" << cfg.policyCheckCycles << "\n"
        << "AutoUnlockOnExit=" << (cfg.autoUnlockOnExit ? 1 : 0) << "\n\n"
        << "[TargetExes]\n";
    for (const auto& exe : cfg.targetExes) {
        out << wideToUtf8(exe) << "\n";
    }
    out << "\n[TargetDirs]\n";
    for (const auto& dir : cfg.targetDirs) {
        out << wideToUtf8(dir) << "\n";
    }
    out << "\n[WhitelistIPs]\n"
        << "# Ozel muaf IP adreslerini her satira bir tane olacak sekilde ekleyin\n";
}

AegisConfig loadOrCreateConfig(const fs::path& cfgPath, Logger& logger) {
    AegisConfig cfg;
    std::error_code ec;
    if (!fs::exists(cfgPath, ec)) {
        writeDefaultConfig(cfgPath, cfg);
        logger.log(11, L"INFO", L"Varsayilan yapilandirma olusturuldu: " + cfgPath.wstring());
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
                try {
                    if (key == L"watchdogintervalms") cfg.watchdogIntervalMs = std::max(100, std::stoi(val));
                    else if (key == L"policycheckcycles") cfg.policyCheckCycles = std::max(1, std::stoi(val));
                    else if (key == L"autounlockonexit") cfg.autoUnlockOnExit = (std::stoi(val) != 0);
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

    logger.log(11, L"INFO", L"Yapilandirma yuklendi: " + cfgPath.wstring());
    return cfg;
}

// ============================================================================
// Yönetici Yetkisi ve Sistem Klasörleri
// ============================================================================
bool isAdmin() {
    BOOL fIsRunAsAdmin = FALSE;
    PSID pAdministratorsGroup = nullptr;
    SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
    if (AllocateAndInitializeSid(&ntAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                 DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &pAdministratorsGroup)) {
        CheckTokenMembership(nullptr, pAdministratorsGroup, &fIsRunAsAdmin);
        FreeSid(pAdministratorsGroup);
    }
    return fIsRunAsAdmin == TRUE;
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
            std::wstring norm = toLowerW(p.wstring());
            if (seen.insert(norm).second) {
                result.push_back(std::move(p));
            }
        }
    }
    return result;
}

// ============================================================================
// Native Windows Firewall COM Yöneticisi (INetFwPolicy2)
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
    bool init(Logger& logger) {
        HRESULT hr = CoCreateInstance(CLSID_NetFwPolicy2, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_INetFwPolicy2, reinterpret_cast<void**>(policy_.put()));
        if (FAILED(hr) || !policy_) {
            logger.log(12, L"HATA", L"INetFwPolicy2 COM arayuzu baslatilamadi.");
            return false;
        }
        hr = policy_->get_Rules(rules_.put());
        if (FAILED(hr) || !rules_) {
            logger.log(12, L"HATA", L"Guvenlik duvari kural listesi alinamadi.");
            return false;
        }
        return true;
    }

    // Kilit öncesi kullanıcının mevcut profil ayarlarını yedekle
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

    // Tüm profillerde tam gelen kilidini aktif et
    void engageProfileLockdown() {
        const NET_FW_PROFILE_TYPE2 profiles[3] = {
            NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC
        };
        for (auto prof : profiles) {
            policy_->put_FirewallEnabled(prof, VARIANT_TRUE);
            policy_->put_BlockAllInboundTraffic(prof, VARIANT_TRUE);
            policy_->put_DefaultInboundAction(prof, NET_FW_ACTION_BLOCK);
            policy_->put_DefaultOutboundAction(prof, NET_FW_ACTION_ALLOW);
        }
    }

    // Yalnızca dışarıdan değiştirildiyse politikayı yeniden uygula
    bool ensurePolicyIntact(Logger& logger) {
        const NET_FW_PROFILE_TYPE2 profiles[3] = {
            NET_FW_PROFILE2_DOMAIN, NET_FW_PROFILE2_PRIVATE, NET_FW_PROFILE2_PUBLIC
        };
        bool tampered = false;
        for (auto prof : profiles) {
            VARIANT_BOOL enabled = VARIANT_FALSE;
            VARIANT_BOOL blockAll = VARIANT_FALSE;
            if (SUCCEEDED(policy_->get_FirewallEnabled(prof, &enabled)) &&
                SUCCEEDED(policy_->get_BlockAllInboundTraffic(prof, &blockAll))) {
                if (enabled != VARIANT_TRUE || blockAll != VARIANT_TRUE) {
                    policy_->put_FirewallEnabled(prof, VARIANT_TRUE);
                    policy_->put_BlockAllInboundTraffic(prof, VARIANT_TRUE);
                    policy_->put_DefaultInboundAction(prof, NET_FW_ACTION_BLOCK);
                    tampered = true;
                }
            }
        }
        if (tampered) {
            logger.log(12, L"ALARM", L"Guvenlik duvari politikasina dis mudahale tespit edildi ve geri alindi!");
        }
        return tampered;
    }

    // Yedeklenen ayarlara (veya yedek yoksa standart güvenli moda) dön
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

    // PowerShell olmadan tüm AEGIS_* kurallarını doğrudan COM ile temizle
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
        if (dir == NET_FW_RULE_DIR_IN) {
            rule->put_LocalPorts(bPorts.get());
        } else {
            rule->put_RemotePorts(bPorts.get());
        }
        return SUCCEEDED(rules_->Add(rule.get()));
    }

    bool addIcmpBlockRule(const std::wstring& name, LONG icmpProtocol, NET_FW_RULE_DIRECTION dir) {
        ComPtr<INetFwRule> rule;
        if (!createBaseRule(rule, name, dir)) return false;
        rule->put_Protocol(icmpProtocol); // 1 = ICMPv4, 58 = ICMPv6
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
        BstrGuard bDesc(L"AEGIS-LOCK v4.0 Otomatik Koruma Kurali");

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
// Ağ Yardımcıları: IPv4 + IPv6, Otomatik Gateway & DNS Whitelist, SetTcpEntry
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

// Loopback + Tüm Ağ Adaptörlerinin Gateway ve DNS Sunucularını (IPv4 & IPv6) Otomatik Muaf Tut
std::unordered_set<std::wstring> collectWhitelistedIPs(const AegisConfig& cfg, Logger& logger) {
    std::unordered_set<std::wstring> wl = {
        L"127.0.0.1", L"0.0.0.0", L"::1", L"::"
    };

    for (const auto& ip : cfg.extraWhitelistIPs) {
        wl.insert(ip);
    }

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
                    logger.log(11, L"INFO", L"Gateway muaf tutuldu: " + ip);
                }
            }
            for (auto* dns = adapter->FirstDnsServerAddress; dns != nullptr; dns = dns->Next) {
                std::wstring ip = sockaddrToString(dns->Address.lpSockaddr);
                if (!ip.empty() && wl.insert(ip).second) {
                    logger.log(11, L"INFO", L"DNS sunucusu muaf tutuldu: " + ip);
                }
            }
        }
    }

    return wl;
}

bool isPrivateLanIPv4(DWORD addrNetworkOrder) {
    const auto* b = reinterpret_cast<const uint8_t*>(&addrNetworkOrder);
    if (b[0] == 10) return true;                                  // 10.0.0.0/8
    if (b[0] == 192 && b[1] == 168) return true;                  // 192.168.0.0/16
    if (b[0] == 172 && (b[1] >= 16 && b[1] <= 31)) return true;   // 172.16.0.0/12
    if (b[0] == 169 && b[1] == 254) return true;                  // 169.254.0.0/16 (Link-local)
    return false;
}

bool isPrivateLanIPv6(const UCHAR addr[16]) {
    // fe80::/10 (Link-local)
    if (addr[0] == 0xFE && (addr[1] & 0xC0) == 0x80) return true;
    // fc00::/7 (Unique Local Address - fc00:: / fd00::)
    if ((addr[0] & 0xFE) == 0xFC) return true;
    return false;
}

// Kurulu IPv4 TCP oturumunu çekirdek tablosundan anında kopar (DELETE_TCB)
bool terminateIPv4TcpSession(const MIB_TCPROW_OWNER_PID& srcRow) {
    MIB_TCPROW row{};
    row.dwState = MIB_TCP_STATE_DELETE_TCB;
    row.dwLocalAddr = srcRow.dwLocalAddr;
    row.dwLocalPort = srcRow.dwLocalPort;
    row.dwRemoteAddr = srcRow.dwRemoteAddr;
    row.dwRemotePort = srcRow.dwRemotePort;
    return SetTcpEntry(&row) == NO_ERROR;
}

// ============================================================================
// Uygulama İzolasyonu (Unicode + Dinamik Klasörler + O(1) Süreç Eşleştirme)
// ============================================================================
void jailExecutablePath(FirewallManager& fw, const std::wstring& fullPath,
                        std::unordered_set<std::wstring>& jailedPaths,
                        Logger& logger, bool isRealtimeAlarm) {
    std::wstring normPath = toLowerW(fullPath);
    if (!jailedPaths.insert(normPath).second) {
        return;
    }

    fs::path p(fullPath);
    std::wstring fileName = p.filename().wstring();
    std::wstring ruleBase = L"AEGIS_APP_" + fileName + L"_" + fnv1aHex(normPath);

    fw.addAppBlockRule(ruleBase + L"_IN", fullPath, NET_FW_RULE_DIR_IN);
    fw.addAppBlockRule(ruleBase + L"_OUT", fullPath, NET_FW_RULE_DIR_OUT);

    if (!isRealtimeAlarm) {
        logger.log(10, L"IZOLE", L"Uygulama agdan koparildi: " + fileName + L" (" + fullPath + L")");
    } else {
        logger.log(12, L"ALARM", L"Yeni ajan sureci yakalandi ve boguldu: " + fileName + L" (" + fullPath + L")");
    }
}

void scanAndJailAgents(FirewallManager& fw, const AegisConfig& cfg,
                       std::unordered_set<std::wstring>& jailedPaths,
                       Logger& logger, bool initialScan) {
    if (initialScan) {
        logger.log(14, L"TARAMA", L"Sistem dizinleri (ProgramFiles, ProgramData, AppData) ve surecler taraniyor...");

        for (const auto& base : getScanBaseDirectories()) {
            std::error_code ec;
            if (!fs::exists(base, ec)) continue;

            for (const auto& entry : fs::directory_iterator(base, fs::directory_options::skip_permission_denied, ec)) {
                if (!entry.is_directory(ec)) continue;
                std::wstring dirName = toLowerW(entry.path().filename().wstring());

                bool isTargetDir = false;
                for (const auto& kw : cfg.targetDirs) {
                    if (dirName.find(kw) != std::wstring::npos) {
                        isTargetDir = true;
                        break;
                    }
                }

                if (isTargetDir) {
                    for (const auto& fileEntry : fs::recursive_directory_iterator(
                             entry.path(), fs::directory_options::skip_permission_denied, ec)) {
                        if (fileEntry.is_regular_file(ec) &&
                            toLowerW(fileEntry.path().extension().wstring()) == L".exe") {
                            jailExecutablePath(fw, fileEntry.path().wstring(), jailedPaths, logger, false);
                        }
                    }
                }
            }
        }
    }

    // Çalışan tüm süreçleri Unicode API ile tara (O(1) unordered_set eşleştirmesi)
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) return;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(PROCESSENTRY32W);

    if (Process32FirstW(hSnap, &pe)) {
        do {
            std::wstring exeName = toLowerW(pe.szExeFile);
            if (cfg.targetExes.find(exeName) != cfg.targetExes.end()) {
                HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
                if (hProc) {
                    std::wstring pathBuf(4096, L'\0');
                    DWORD pathSize = static_cast<DWORD>(pathBuf.size());
                    if (QueryFullProcessImageNameW(hProc, 0, pathBuf.data(), &pathSize)) {
                        pathBuf.resize(pathSize);
                        jailExecutablePath(fw, pathBuf, jailedPaths, logger, !initialScan);
                    }
                    CloseHandle(hProc);
                }
            }
        } while (Process32NextW(hSnap, &pe));
    }
    CloseHandle(hSnap);
}

// ============================================================================
// 1. Aşama: Tam Kilit Modu
// ============================================================================
void engageLockdown(FirewallManager& fw, const AegisConfig& cfg,
                    std::unordered_set<std::wstring>& jailedPaths, Logger& logger) {
    logger.log(12, L"KILIT", L"Tam kilit ve uygulama izolasyonu devreye aliniyor...");

    fw.backupProfiles();
    size_t cleaned = fw.purgeAegisRules();
    if (cleaned > 0) {
        logger.log(11, L"INFO", L"Eski AEGIS kurali temizlendi: " + std::to_wstring(cleaned));
    }

    fw.engageProfileLockdown();

    // Ping ve ağ keşfini kapat (ICMPv4 = 1, ICMPv6 = 58)
    fw.addIcmpBlockRule(L"AEGIS_STEALTH_ICMP4", 1, NET_FW_RULE_DIR_IN);
    fw.addIcmpBlockRule(L"AEGIS_STEALTH_ICMP6", 58, NET_FW_RULE_DIR_IN);

    // Kritik sistem, uzak masaüstü ve sınıf yönetim portları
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

    scanAndJailAgents(fw, cfg, jailedPaths, logger, true);
    logger.log(10, L"AKTIF", L"Koruma aktif. Tum kural islemleri native COM API ile uygulandi.");
}

// ============================================================================
// 2. Aşama: Çekirdek Seviyesi IPv4 + IPv6 Canlı Watchdog
// ============================================================================
void scanTcpIPv4(FirewallManager& fw, const std::unordered_set<std::wstring>& whitelist,
                 std::unordered_set<std::wstring>& bannedIPs, Logger& logger) {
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
        DWORD state = row.dwState;
        if (state != MIB_TCP_STATE_SYN_RCVD && state != MIB_TCP_STATE_ESTAB) continue;

        in_addr remoteAddr{};
        remoteAddr.S_un.S_addr = row.dwRemoteAddr;
        wchar_t ipBuf[INET_ADDRSTRLEN] = {0};
        if (!InetNtopW(AF_INET, &remoteAddr, ipBuf, INET_ADDRSTRLEN)) continue;

        std::wstring remoteIP = toLowerW(ipBuf);
        if (whitelist.find(remoteIP) != whitelist.end()) continue;

        bool isThreat = (state == MIB_TCP_STATE_SYN_RCVD) ||
                        (state == MIB_TCP_STATE_ESTAB && isPrivateLanIPv4(row.dwRemoteAddr));
        if (!isThreat) continue;

        // Mevcut oturumu anında kopar
        bool tornDown = terminateIPv4TcpSession(row);

        if (bannedIPs.insert(remoteIP).second) {
            fw.addIpBlockRule(L"AEGIS_BAN_IN_" + remoteIP, remoteIP, NET_FW_RULE_DIR_IN);
            fw.addIpBlockRule(L"AEGIS_BAN_OUT_" + remoteIP, remoteIP, NET_FW_RULE_DIR_OUT);

            std::wstring reason = (state == MIB_TCP_STATE_SYN_RCVD) ? L"SYN_RCVD" : L"LAN_ESTAB";
            std::wstring status = tornDown ? L"Oturum koparildi + IP bloklandi" : L"IP bloklandi";
            logger.log(12, L"ALARM", L"[IPv4] Mudahaleci IP: " + remoteIP +
                                         L" | Durum: " + reason +
                                         L" | PID: " + std::to_wstring(row.dwOwningPid) +
                                         L" -> " + status);
        }
    }
}

void scanTcpIPv6(FirewallManager& fw, const std::unordered_set<std::wstring>& whitelist,
                 std::unordered_set<std::wstring>& bannedIPs, Logger& logger) {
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
        DWORD state = row.dwState;
        if (state != MIB_TCP_STATE_SYN_RCVD && state != MIB_TCP_STATE_ESTAB) continue;

        IN6_ADDR remoteAddr6{};
        std::memcpy(&remoteAddr6, row.ucRemoteAddr, 16);
        wchar_t ipBuf[INET6_ADDRSTRLEN] = {0};
        if (!InetNtopW(AF_INET6, &remoteAddr6, ipBuf, INET6_ADDRSTRLEN)) continue;

        std::wstring remoteIP = toLowerW(ipBuf);
        if (whitelist.find(remoteIP) != whitelist.end()) continue;

        bool isThreat = (state == MIB_TCP_STATE_SYN_RCVD) ||
                        (state == MIB_TCP_STATE_ESTAB && isPrivateLanIPv6(row.ucRemoteAddr));
        if (!isThreat) continue;

        if (bannedIPs.insert(remoteIP).second) {
            std::wstring safeRuleSuffix = fnv1aHex(remoteIP);
            fw.addIpBlockRule(L"AEGIS_BAN6_IN_" + safeRuleSuffix, remoteIP, NET_FW_RULE_DIR_IN);
            fw.addIpBlockRule(L"AEGIS_BAN6_OUT_" + safeRuleSuffix, remoteIP, NET_FW_RULE_DIR_OUT);

            std::wstring reason = (state == MIB_TCP_STATE_SYN_RCVD) ? L"SYN_RCVD" : L"LAN6_ESTAB";
            logger.log(12, L"ALARM", L"[IPv6] Mudahaleci IP: " + remoteIP +
                                         L" | Durum: " + reason +
                                         L" | PID: " + std::to_wstring(row.dwOwningPid) +
                                         L" -> IP bloklandi");
        }
    }
}

void activeWatchdog(FirewallManager& fw, const AegisConfig& cfg,
                    const std::unordered_set<std::wstring>& whitelist,
                    std::unordered_set<std::wstring>& jailedPaths, Logger& logger) {
    std::unordered_set<std::wstring> bannedIPs;
    g_watchdogActive.store(true);
    logger.log(14, L"BEKCI", L"IPv4 + IPv6 TCP tablosu ve surec bekcisi baslatildi (Cikis icin Ctrl+C)...");

    int cycleCounter = 0;
    while (g_running.load()) {
        scanTcpIPv4(fw, whitelist, bannedIPs, logger);
        scanTcpIPv6(fw, whitelist, bannedIPs, logger);

        if (++cycleCounter >= cfg.policyCheckCycles) {
            cycleCounter = 0;
            scanAndJailAgents(fw, cfg, jailedPaths, logger, false);
            fw.ensurePolicyIntact(logger);
        }

        // Ctrl+C tepkisini hızlı yakalamak için küçük adımlarla bekle
        int slept = 0;
        while (g_running.load() && slept < cfg.watchdogIntervalMs) {
            int step = std::min(100, cfg.watchdogIntervalMs - slept);
            std::this_thread::sleep_for(std::chrono::milliseconds(step));
            slept += step;
        }
    }
}

void emergencyUnlock(FirewallManager& fw, Logger& logger) {
    logger.log(11, L"TEMIZLIK", L"Kilit kaldiriliyor, tum AEGIS kurallari siliniyor...");
    fw.restoreProfiles();
    size_t removed = fw.purgeAegisRules();
    logger.log(10, L"TAMAM", L"Sistem eski haline donduruldu. Silinen kural sayisi: " + std::to_wstring(removed));
}

// ============================================================================
// Ana Giriş Noktası
// ============================================================================
fs::path getExecutableDir() {
    std::wstring buf(4096, L'\0');
    DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    if (len == 0) return fs::current_path();
    buf.resize(len);
    return fs::path(buf).parent_path();
}

int main() {
    SetConsoleTitleW(L"AEGIS-LOCK v4.0 // Native COM Firewall & Active Watchdog");
    SetConsoleCtrlHandler(consoleCtrlHandler, TRUE);

    fs::path exeDir = getExecutableDir();
    Logger logger(exeDir / L"aegis.log");

    // RAII sırası: WsaGuard -> ComGuard -> FirewallManager
    // Çıkışta önce FirewallManager COM nesnelerini serbest bırakır, sonra CoUninitialize ve WSACleanup çalışır.
    WsaGuard wsa;
    if (!wsa.ok()) {
        logger.log(12, L"HATA", L"Winsock (WSAStartup) baslatilamadi.");
        return 1;
    }

    ComGuard com;
    if (!com.ok()) {
        logger.log(12, L"HATA", L"COM kutuphanesi baslatilamadi.");
        return 1;
    }

    if (!isAdmin()) {
        logger.log(12, L"HATA", L"Bu program cekirdek ag tablosu ve guvenlik duvarini yonetir. YONETICI OLARAK calistirin!");
        std::wcout << L"Cikmak icin Enter'a basin...";
        std::wstring dummy;
        std::getline(std::wcin, dummy);
        return 1;
    }

    FirewallManager fw;
    if (!fw.init(logger)) {
        return 1;
    }

    AegisConfig cfg = loadOrCreateConfig(exeDir / L"aegis.ini", logger);

    SetConsoleTextAttribute(GetStdHandle(STD_OUTPUT_HANDLE), 11);
    std::wcout << L"=================================================================\n"
               << L"   AEGIS-LOCK v4.0 - NATIVE COM FIREWALL & ACTIVE WATCHDOG\n"
               << L"=================================================================\n"
               << L"1. Tam Kilitleme & Uygulama Izolasyonu Baslat\n"
               << L"2. Kilidi Kaldir ve Tum Kurallari Temizle (Normal Mod)\n"
               << L"Secim: ";
    SetConsoleTextAttribute(GetStdHandle(STD_OUTPUT_HANDLE), 7);

    std::wstring input;
    std::getline(std::wcin, input);
    input = trimW(input);

    if (input == L"1") {
        auto whitelist = collectWhitelistedIPs(cfg, logger);
        std::unordered_set<std::wstring> jailedPaths;

        engageLockdown(fw, cfg, jailedPaths, logger);
        activeWatchdog(fw, cfg, whitelist, jailedPaths, logger);

        if (cfg.autoUnlockOnExit) {
            logger.log(14, L"CIKIS", L"Guvenli cikis tetiklendi, kilit otomatik kaldiriliyor...");
            emergencyUnlock(fw, logger);
        }
        g_cleanupDone.store(true);
    } else if (input == L"2") {
        emergencyUnlock(fw, logger);
    } else {
        logger.log(12, L"UYARI", L"Gecersiz secim. Sadece 1 veya 2 girin.");
    }

    return 0;
}