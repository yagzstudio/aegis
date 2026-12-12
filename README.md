<div align="center">

# 🛡️ AEGIS-LOCK

**Windows'ta istenmeyen uzaktan erişim, izleme ve sınıf/ofis yönetim ajanlarına karşı donanım tetikleyicili koruma.**

![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11-0078D6?style=flat-square&logo=windows&logoColor=white)
![C++](https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square&logo=cplusplus&logoColor=white)
![Bağımlılık](https://img.shields.io/badge/bağımlılık-yok-brightgreen?style=flat-square)
![Lisans](https://img.shields.io/badge/lisans-MIT-green?style=flat-square)

🇹🇷 **Türkçe** · 🇬🇧 [English](README.en.md)

</div>

> ## ⚠️ Yasal uyarı
> Bu yazılım yalnızca **eğitim**, **sistem güvenliği testleri** ve **yetkili kişisel/kurumsal gizlilik yönetimi** amacıyla geliştirilmiştir. Kullanım sorumluluğu tamamen son kullanıcıya aittir. Yalnızca **sahibi olduğunuz** veya **yazılı izin verilmiş** sistemlerde kullanın. Başkasına ait bir sisteme izinsiz müdahale etmek suçtur.

---

## 🎯 Nedir?

AEGIS-LOCK, Windows üzerinde çalışan ve istenmeyen uzaktan erişim / izleme ajanlarını tespit edip etkisizleştiren bir koruma aracıdır. Klasik "süreci öldür" yaklaşımı yerine **askıya alma (Suspend)**, **akıllı LAN izolasyonu** ve **donanım tabanlı tetikleme** kullanır.

Saf **Win32 / C++17** ile yazılmıştır; Qt, ImGui gibi harici arayüz kütüphaneleri kullanmaz.

## ✨ Özellikler

- **🖥️ Donanım tabanlı parlaklık tetikleyicisi (DDC/CI & VCP 0x10)** — Monitör parlaklığını milisaniyelik aralıklarla izler. Hedef değere (ör. `%67`) getirildiğinde korumayı devreye alır, kilit açma değerinde (`%66`) sistemi normal moda döndürür.
- **❄️ Sessiz süreç dondurma (Suspend)** — Hedef ajanı sonlandırmak yerine askıya alır. Böylece Service Control Manager (SCM) veya watchdog servisleri süreci yeniden başlatamaz ve karşı tarafa kesinti hatası düşmeden bağlantı donar.
- **🌐 Akıllı LAN izolasyonu ve port kilitleme** — Hedef ajanların ağ erişimini keser, kullandıkları UDP portlarını kilitler.
- **🧠 Akıllı muafiyet** — Ağ geçidini, yerel/harici DNS sunucularını ve `[WhitelistIPs]` listesindeki adresleri otomatik muaf tutar; internet bağlantınız kopmaz.
- **⌨️ Anlık kısayollar** — `Ctrl + Alt + L` korumayı aç/kapa, `Ctrl + Alt + H` arayüzü sistem tepsisine gizle.

## 🚀 Hızlı başlangıç

1. `Aegisrelease` klasörünü bilgisayarınıza kopyalayın.
2. `aegisv8.exe` dosyasını çalıştırın ve **yönetici izni** verin.
3. Monitör parlaklığını **%67** yapın → koruma otomatik devreye girer.
4. Parlaklığı **%66** yapın → koruma kapanır, sistem normal moda döner.

| Kısayol | İşlev |
| :--- | :--- |
| `Ctrl + Alt + L` | Korumayı manuel aç / kapa |
| `Ctrl + Alt + H` | Arayüzü sistem tepsisine gizle |

> ℹ️ Parlaklık tetikleyicisi şu an yalnızca **Lenovo E24-28** üzerinde test edilmiştir. Farklı bir monitörde `aegis.ini` içindeki `PreferredMonitor` değerini kendi model tanımlayıcınızla değiştirin.

## ⚙️ Yapılandırma (`aegis.ini`)

Tüm ayarlar `aegis.ini` dosyasından okunur. Değişiklikten sonra arayüzdeki **"Ayarları Yenile"** butonuna basın.

| Parametre | Varsayılan | Açıklama |
| :--- | :---: | :--- |
| `WatchdogIntervalMs` | `400` | Süreç ve kural denetim döngüsü (ms) |
| `PolicyCheckCycles` | `4` | İlke doğrulama periyot çarpanı |
| `NeutralizeTargetProcesses` | `1` | Hedef süreçleri etkisizleştirme (`1`/`0`) |
| `SuspendInsteadOfKill` | `1` | Kapatmak yerine askıya al (SCM engelleme) |
| `BlockTargetUdpPorts` | `1` | Hedef ajan UDP portlarını otomatik blokla |
| `SmartLanProtection` | `1` | Gateway ve DNS sunucularını koruyan akıllı izolasyon |
| `StrictBlockAllInbound` | `0` | Tüm gelen bağlantıları katı şekilde engelle |
| `BrightnessTriggerEnabled` | `1` | DDC/CI parlaklık tetikleyicisi |
| `LockBrightness` | `67` | Korumayı başlatan parlaklık yüzdesi |
| `UnlockBrightness` | `66` | Korumayı kapatan parlaklık yüzdesi |
| `BrightnessPollMs` | `1000` | Parlaklık sorgulama aralığı (ms) |
| `PreferredMonitor` | `E24-28` | Hedef monitör model tanımlayıcısı |

### 🎯 Hedef kapsamı

`[TargetExes]` ve `[TargetDirs]` bölümleriyle izlenecek `.exe` dosyaları ve taranacak dizinler özelleştirilebilir. Varsayılan olarak **Veyon**, **NetSupport**, **LanSchool**, **TightVNC**, **UltraVNC**, **AnyDesk**, **TeamViewer** ve **RustDesk** bileşenlerini kapsar.

### 🌐 Muafiyet listesi

`[WhitelistIPs]` bölümüne, izolasyon sırasında dokunulmaması gereken özel IP adreslerini her satıra bir tane olacak şekilde ekleyin.

## 🔧 Derleme

Harici kütüphane gerekmez; yalnızca Windows SDK yeterlidir.

**MSVC (Developer Command Prompt)**

```bat
cl /EHsc /std:c++17 /O2 /utf-8 /DUNICODE /D_UNICODE aegisv8.cpp ^
   /link /SUBSYSTEM:WINDOWS dxva2.lib
```

**TDM-GCC / MinGW-w64**

```bat
g++.exe aegisv8.cpp -o aegisv8.exe -std=c++17 -DUNICODE -D_UNICODE ^
    -static -municode -mwindows -ldxva2 -liphlpapi -lole32 -loleaut32 ^
    -luuid -lws2_32 -lshell32 -lgdi32 -luser32 -ladvapi32 -static-libgcc
```

## 📂 Proje yapısı

```text
aegis/
├── cpp/                  # Sürüm sürüm kaynak kodlar (v3 → v8)
│   └── aegisv8.cpp       # Güncel sürüm
├── exe/                  # Eski derlenmiş sürümler (v2 → v7.1)
├── Aegisrelease/         # v8.0 taşınabilir paket
│   ├── aegisv8.exe
│   ├── aegis.ini
│   └── README.md
├── aegis.ini             # Örnek yapılandırma
└── README.md
```

## 📝 Notlar

- `aegis.log` yerel ağ bilgileri (gateway, DNS) içerebildiği için sürüm kontrolüne dahil edilmez.
- Yönetici izni olmadan firewall kuralları ve süreç askıya alma çalışmaz.
- Korumayı kapatmak için `Ctrl + Alt + L` veya parlaklığı `UnlockBrightness` değerine getirin.

## 📜 Lisans

MIT — bkz. [LICENSE](LICENSE).
