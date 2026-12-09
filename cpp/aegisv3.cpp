#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <tlhelp32.h>
#include <windows.h>

#include <iostream>
#include <string>
#include <vector>
#include <set>
#include <thread>
#include <chrono>
#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

// Hedef ajan yürütülebilir dosyaları
const std::vector<std::string> TARGET_EXES = {
    "client32.exe",           // NetSupport Ana Istemci
    "runplugin.exe",          // NetSupport Eklenti Motoru
    "remcmdstub.exe",         // NetSupport Uzak Komut Modulu
    "pcicfgui.exe",           // NetSupport Yapilandirma Araci
    "insthlp.exe",            // NetSupport Yardimci Servis
    "veyon-service.exe",      // Veyon Servisi
    "veyon-worker.exe",       // Veyon Ekran Yakalama / Yansitma
    "veyon-server.exe",       // Veyon Sunucu
    "lskhlp.exe",             // LanSchool Yardimci
    "student.exe",            // LanSchool Ogrenci
    "tvnserver.exe",          // TightVNC
    "winvnc.exe",             // UltraVNC
    "anydesk.exe",            // AnyDesk
    "teamviewer.exe",         // TeamViewer
    "teamviewer_service.exe", // TeamViewer Servisi
    "rustdesk.exe"            // RustDesk
};

// Disk taramasında aranacak klasör anahtar kelimeleri
const std::vector<std::string> TARGET_DIRS = {
    "netsupport", "veyon", "lanschool", "tightvnc",
    "ultravnc", "anydesk", "teamviewer", "rustdesk"
};

void setColor(int color) {
    SetConsoleTextAttribute(GetStdHandle(STD_OUTPUT_HANDLE), color);
}

std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// Pencere açmadan sessiz sistem komutu çalıştırıcı
void runSilent(const std::string& command) {
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    ZeroMemory(&pi, sizeof(pi));

    std::string cmdLine = "cmd.exe /c " + command;
    std::vector<char> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back('\0');

    if (CreateProcessA(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE,
                       CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 5000);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
}

// Yönetici yetkisi kontrolü
bool isAdmin() {
    BOOL fIsRunAsAdmin = FALSE;
    PSID pAdministratorsGroup = nullptr;
    SID_IDENTIFIER_AUTHORITY NtAuthority = SECURITY_NT_AUTHORITY;
    if (AllocateAndInitializeSid(&NtAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                 DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &pAdministratorsGroup)) {
        CheckTokenMembership(nullptr, pAdministratorsGroup, &fIsRunAsAdmin);
        FreeSid(pAdministratorsGroup);
    }
    return fIsRunAsAdmin == TRUE;
}

// Dil bağımsız çekirdek yönlendirme tablosundan Modem (Gateway) IP'sini al
std::string getGatewayIP() {
    ULONG size = 0;
    if (GetIpForwardTable(nullptr, &size, FALSE) != ERROR_INSUFFICIENT_BUFFER) {
        return "";
    }

    std::vector<BYTE> buffer(size);
    PMIB_IPFORWARDTABLE pTable = reinterpret_cast<PMIB_IPFORWARDTABLE>(buffer.data());

    if (GetIpForwardTable(pTable, &size, FALSE) == NO_ERROR) {
        for (DWORD i = 0; i < pTable->dwNumEntries; ++i) {
            if (pTable->table[i].dwForwardDest == 0 && pTable->table[i].dwForwardNextHop != 0) {
                in_addr addr;
                addr.S_un.S_addr = pTable->table[i].dwForwardNextHop;
                char ipStr[INET_ADDRSTRLEN] = {0};
                if (inet_ntop(AF_INET, &addr, ipStr, INET_ADDRSTRLEN)) {
                    std::string gw(ipStr);
                    if (gw != "0.0.0.0" && gw != "127.0.0.1") {
                        return gw;
                    }
                }
            }
        }
    }
    return "";
}

// IP özel yerel ağ (LAN) bloğunda mı?
bool isPrivateLanIP(const std::string& ip) {
    if (ip.find("192.168.") == 0 || ip.find("10.") == 0) {
        return true;
    }
    if (ip.find("172.") == 0) {
        size_t secondDot = ip.find('.', 4);
        if (secondDot != std::string::npos) {
            try {
                int secondOctet = std::stoi(ip.substr(4, secondDot - 4));
                if (secondOctet >= 16 && secondOctet <= 31) return true;
            } catch (...) {
                return false;
            }
        }
    }
    return false;
}

// Sadece bilgisayarın kendisi ve modem muaf
bool isWhitelistedIP(const std::string& ip, const std::string& gatewayIP) {
    if (ip == "127.0.0.1" || ip == "0.0.0.0" || ip == "::1" || ip == "::") {
        return true;
    }
    if (!gatewayIP.empty() && ip == gatewayIP) {
        return true;
    }
    return false;
}

// Belirli bir .exe tam yolunu güvenlik duvarında çift yönlü sessizce engelle
void jailExecutablePath(const std::string& fullPath, std::set<std::string>& jailedPaths, bool silentLog = false) {
    std::string normPath = toLower(fullPath);
    if (jailedPaths.find(normPath) != jailedPaths.end()) {
        return;
    }
    jailedPaths.insert(normPath);

    fs::path p(fullPath);
    std::string fileName = p.filename().string();
    std::string ruleBase = "AEGIS_APP_" + fileName + "_" + std::to_string(std::hash<std::string>{}(normPath) % 100000);

    runSilent("netsh advfirewall firewall add rule name=\"" + ruleBase + "_IN\" dir=in program=\"" + fullPath + "\" action=block");
    runSilent("netsh advfirewall firewall add rule name=\"" + ruleBase + "_OUT\" dir=out program=\"" + fullPath + "\" action=block");

    if (!silentLog) {
        setColor(10);
        std::cout << "[+] Uygulama Agdan Koparildi: " << fileName << " (" << fullPath << ")\n";
    } else {
        setColor(12);
        std::cout << "[ALARM] Yeni Ajan Sureci Yakalandi ve Boguldu: " << fileName << "\n";
    }
}

// Hem diskteki kurulumları hem de aktif süreçleri tarayıp izole et
void scanAndJailAgents(std::set<std::string>& jailedPaths, bool initialScan) {
    if (initialScan) {
        setColor(14);
        std::cout << "[*] Disk kurulumlari ve aktif surecler taraniyor (client32.exe vb.)...\n";

        // 1. Disk üzerindeki hedef klasörleri tara (henüz çalışmamış ajanları önceden mühürle)
        std::vector<std::string> baseDirs = {
            "C:\\Program Files",
            "C:\\Program Files (x86)",
            "C:\\ProgramData"
        };

        for (const auto& base : baseDirs) {
            std::error_code ec;
            if (!fs::exists(base, ec)) continue;

            for (const auto& entry : fs::directory_iterator(base, fs::directory_options::skip_permission_denied, ec)) {
                if (!entry.is_directory(ec)) continue;
                std::string dirName = toLower(entry.path().filename().string());

                bool isTargetDir = false;
                for (const auto& kw : TARGET_DIRS) {
                    if (dirName.find(kw) != std::string::npos) {
                        isTargetDir = true;
                        break;
                    }
                }

                if (isTargetDir) {
                    for (const auto& fileEntry : fs::recursive_directory_iterator(entry.path(), fs::directory_options::skip_permission_denied, ec)) {
                        if (fileEntry.is_regular_file(ec) && toLower(fileEntry.path().extension().string()) == ".exe") {
                            jailExecutablePath(fileEntry.path().string(), jailedPaths, false);
                        }
                    }
                }
            }
        }
    }

    // 2. Çalışan tüm Windows süreçlerini çekirdek anlık görüntüsünden kontrol et
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32 pe;
        pe.dwSize = sizeof(PROCESSENTRY32);

        if (Process32First(hSnap, &pe)) {
            do {
                std::string exeName = toLower(pe.szExeFile);
                bool matched = false;
                for (const auto& target : TARGET_EXES) {
                    if (exeName == target) {
                        matched = true;
                        break;
                    }
                }

                if (matched) {
                    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
                    if (hProc) {
                        char pathBuf[MAX_PATH] = {0};
                        DWORD pathSize = MAX_PATH;
                        if (QueryFullProcessImageNameA(hProc, 0, pathBuf, &pathSize)) {
                            jailExecutablePath(std::string(pathBuf), jailedPaths, !initialScan);
                        }
                        CloseHandle(hProc);
                    }
                }
            } while (Process32Next(hSnap, &pe));
        }
        CloseHandle(hSnap);
    }
}

// Tüm eski AEGIS kurallarını temizle
void purgeAegisRules() {
    runSilent("powershell -NoProfile -Command \"Get-NetFirewallRule | Where-Object {$_.DisplayName -like 'AEGIS_*'} | Remove-NetFirewallRule\"");
}

// 1. Aşama: Tam Kilit Modu
void engageLockdown(const std::string& gatewayIP, std::set<std::string>& jailedPaths) {
    setColor(12);
    std::cout << "[!] TAM KILIT VE UYGULAMA IZOLASYONU DEVREYE ALINIYOR...\n";

    // Çakışma olmaması için önce eski AEGIS kurallarını temizle
    purgeAegisRules();

    if (!gatewayIP.empty()) {
        setColor(11);
        std::cout << "[i] Modem (Gateway) Muaf Tutuldu: " << gatewayIP << "\n";
    }

    // Güvenlik duvarını tüm profillerde aktif et ve gelen her şeyi (izin kuralları dahil) kes
    runSilent("netsh advfirewall set allprofiles state on");
    runSilent("netsh advfirewall set allprofiles firewallpolicy blockinboundalways,allowoutbound");

    // Ping ve ağ keşfini kapat (Hayalet Modu)
    runSilent("netsh advfirewall firewall add rule name=\"AEGIS_STEALTH_ICMP4\" protocol=icmpv4:any,any dir=in action=block");
    runSilent("netsh advfirewall firewall add rule name=\"AEGIS_STEALTH_ICMP6\" protocol=icmpv6:any,any dir=in action=block");

    // Kritik sistem portları + NetSupport (5405, 5421, 3088) + Veyon (11100-11400) + VNC/RDP + Keşif (3702, 5355)
    runSilent("netsh advfirewall firewall add rule name=\"AEGIS_TCP_IN\" protocol=TCP dir=in localport=21,22,23,25,80,135,137,138,139,443,445,3088,3389,5405,5421,5900,8080,11100,11200,11300,11400 action=block");
    runSilent("netsh advfirewall firewall add rule name=\"AEGIS_TCP_OUT\" protocol=TCP dir=out remoteport=3088,5405,5421,5900,11100,11200,11300,11400 action=block");
    runSilent("netsh advfirewall firewall add rule name=\"AEGIS_UDP_IN\" protocol=UDP dir=in localport=137,138,161,1900,3088,3702,5353,5355,5405,5421,11100,11200,11300,11400 action=block");
    runSilent("netsh advfirewall firewall add rule name=\"AEGIS_UDP_OUT\" protocol=UDP dir=out remoteport=137,138,1900,3088,3702,5353,5355,5405,5421,11100,11200,11300,11400 action=block");

    // Ajanları diskten ve bellekten bulup izole et
    scanAndJailAgents(jailedPaths, true);

    setColor(10);
    std::cout << "[+] Koruma aktif. Surecler acik gorunuyor ancak tum ag paketleri sessizce dusuruluyor.\n";
}

// 2. Aşama: Çekirdek Seviyesi Canlı Watchdog
void activeWatchdog(const std::string& gatewayIP, std::set<std::string>& jailedPaths) {
    std::set<std::string> bannedIPs;
    setColor(14);
    std::cout << "[*] Cekirdek TCP Tablosu ve Surec Bekcisi baslatildi (500ms dongu)...\n\n";

    int cycleCounter = 0;

    while (true) {
        DWORD size = 0;
        if (GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) == ERROR_INSUFFICIENT_BUFFER) {
            std::vector<BYTE> buffer(size);
            PMIB_TCPTABLE_OWNER_PID pTcpTable = reinterpret_cast<PMIB_TCPTABLE_OWNER_PID>(buffer.data());

            if (GetExtendedTcpTable(pTcpTable, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) == NO_ERROR) {
                for (DWORD i = 0; i < pTcpTable->dwNumEntries; ++i) {
                    DWORD state = pTcpTable->table[i].dwState;
                    in_addr remoteAddr;
                    remoteAddr.S_un.S_addr = pTcpTable->table[i].dwRemoteAddr;

                    char ipBuf[INET_ADDRSTRLEN] = {0};
                    if (!inet_ntop(AF_INET, &remoteAddr, ipBuf, INET_ADDRSTRLEN)) continue;
                    std::string remoteIP(ipBuf);

                    if (isWhitelistedIP(remoteIP, gatewayIP)) continue;

                    // 1) Dışarıdan gelen el sıkışma (SYN_RCVD) -> Herkes yasak
                    // 2) Yerel ağdaki (LAN) başka bir cihazla kurulu oturum (ESTAB) -> Konsol bağlantısı yasak
                    bool isThreat = (state == MIB_TCP_STATE_SYN_RCVD) ||
                                    (state == MIB_TCP_STATE_ESTAB && isPrivateLanIP(remoteIP));

                    if (isThreat && bannedIPs.find(remoteIP) == bannedIPs.end()) {
                        bannedIPs.insert(remoteIP);
                        DWORD pid = pTcpTable->table[i].dwOwningPid;

                        setColor(12);
                        std::cout << "[ALARM] Mudahaleci IP Yakalandi: " << remoteIP
                                  << " | Durum: " << (state == MIB_TCP_STATE_SYN_RCVD ? "SYN_RCVD" : "LAN_ESTAB")
                                  << " | PID: " << pid << " -> KARA DELIGE ATILIYOR...\n";

                        runSilent("netsh advfirewall firewall add rule name=\"AEGIS_BAN_IN_" + remoteIP + "\" dir=in action=block remoteip=" + remoteIP);
                        runSilent("netsh advfirewall firewall add rule name=\"AEGIS_BAN_OUT_" + remoteIP + "\" dir=out action=block remoteip=" + remoteIP);

                        setColor(10);
                        std::cout << "[+] " << remoteIP << " sessizce bloklandi.\n";
                    }
                }
            }
        }

        // Her 2 saniyede (4 döngüde) bir yeni açılan ajan süreçlerini ve güvenlik duvarı politikasını denetle
        if (++cycleCounter >= 4) {
            cycleCounter = 0;
            scanAndJailAgents(jailedPaths, false);
            runSilent("netsh advfirewall set allprofiles firewallpolicy blockinboundalways,allowoutbound");
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
}

// Kapatırken sistemi tamamen eski haline döndür
void emergencyUnlock() {
    setColor(11);
    std::cout << "\n[i] Kilit kaldiriliyor, tum AEGIS kurallari siliniyor...\n";
    runSilent("netsh advfirewall set allprofiles firewallpolicy blockinbound,allowoutbound");
    purgeAegisRules();
    setColor(10);
    std::cout << "[+] Standart Windows guvenlik duvari geri yuklendi.\n";
}

int main() {
    SetConsoleTitleA("AEGIS-LOCK v3.0 // Cekirdek & Uygulama Bazli Sessiz Kalkan");

    WSADATA wsaData;
    WSAStartup(MAKEWORD(2, 2), &wsaData);

    if (!isAdmin()) {
        setColor(12);
        std::cout << "[HATA] Bu program cekirdek ag tablosuna hukmeder. YONETICI OLARAK calistir!\n";
        WSACleanup();
        system("pause");
        return 1;
    }

    std::string gatewayIP = getGatewayIP();
    std::set<std::string> jailedPaths;

    setColor(11);
    std::cout << "=================================================================\n";
    std::cout << "   AEGIS-LOCK v3.0 - KERNEL & UYGULAMA BAZLI SESSIZ KALKAN\n";
    std::cout << "=================================================================\n";
    std::cout << "1. Tam Kilitleme & Uygulama Izolasyonu Baslat (client32 dahil)\n";
    std::cout << "2. Kilidi Kaldir ve Tum Kurallari Temizle (Normal Mod)\n";
    std::cout << "Secim: ";

    std::string input;
    std::getline(std::cin, input);

    if (input == "1") {
        engageLockdown(gatewayIP, jailedPaths);
        activeWatchdog(gatewayIP, jailedPaths);
    } else if (input == "2") {
        emergencyUnlock();
    } else {
        setColor(12);
        std::cout << "[!] Gecersiz secim. Sadece 1 veya 2 girin.\n";
    }

    WSACleanup();
    return 0;
}