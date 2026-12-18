<div align="center">

# 🛡️ AEGIS-LOCK

**Windows'ta istenmeyen uzaktan erişim, izleme ve sınıf/ofis yönetim ajanlarına karşı donanım tetikleyicili koruma.**

![Platform](https://img.shields.io/badge/platform-Windows%2010%2F11-0078D6?style=flat-square&logo=windows&logoColor=white)
![C++](https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square&logo=cplusplus&logoColor=white)
![Sürüm](https://img.shields.io/badge/s%C3%BCr%C3%BCm-v9.0-blue?style=flat-square)
![Bağımlılık](https://img.shields.io/badge/bağımlılık-yok-brightgreen?style=flat-square)
![Lisans](https://img.shields.io/badge/lisans-MIT-green?style=flat-square)

🇹🇷 **Türkçe** · 🇬🇧 [English](README.en.md)

</div>

> ## ⚠️ Yasal uyarı
> Bu yazılım yalnızca **eğitim**, **sistem güvenliği testleri** ve **yetkili kişisel/kurumsal gizlilik yönetimi** amacıyla geliştirilmiştir. Kullanım sorumluluğu tamamen son kullanıcıya aittir. Yalnızca **sahibi olduğunuz** veya **yazılı izin verilmiş** sistemlerde kullanın. Başkasına ait bir sisteme izinsiz müdahale etmek suçtur.

---

## 🎯 Nedir?

AEGIS-LOCK, Windows üzerinde çalışan ve istenmeyen uzaktan erişim / izleme ajanlarını tespit edip etkisizleştiren bir koruma aracıdır. Klasik "süreci öldür" yaklaşımı yerine **askıya alma (Suspend)**, **akıllı LAN izolasyonu** ve **donanım tabanlı tetikleme** kullanır.

Saf **Win32 / C++17** ile yazılmıştır; Qt, ImGui gibi harici arayüz kütüphaneleri veya çalışma zamanı bağımlılığı kullanmaz.

## ✨ Özellikler

- **🖥️ Evrensel DDC/CI monitör desteği** — Sabit monitör modeli zorunluluğu kaldırıldı. Bağlı tüm DDC/CI destekli monitörler High-Level API, Low-Level VCP `0x10` ve MCCS yetenek sorgusuyla otomatik taranır.
- **🖱️ Monitör Seç penceresi** — Ana penceredeki **Monitör Seç** butonu bağlı monitörleri model adı, bağlantı aygıtı (`\\.\DISPLAY1` gibi), anlık parlaklık yüzdesi ve kullanılan okuma yöntemiyle listeler. "Otomatik" seçeneği parlaklığı okunabilen ilk monitörü kullanır; seçim kalıcı kimlik olarak `aegis.ini` dosyasına yazılır.
- **🔔 Alternatif tetikleyici (`AlternateTriggerKey`)** — Parlaklık değeri anlık okunamayan monitörlerde koruma global kısayolla açılıp kapatılabilir. Varsayılan `F8`'dir; `Fn+F8` donanım tarafından Windows'a `F8` olarak ulaşıyorsa doğrudan çalışır. Ayarlar penceresinden `Ctrl+Alt+B` gibi başka bir kombinasyon seçilebilir (`none` / `off` / `kapali` = devre dışı).
- **⚙️ Koyu temalı Win32 Ayarlar arayüzü** — Tüm `aegis.ini` ayarları (koruma modları, zaman aralıkları, parlaklık eşikleri, alternatif kısayol, monitör seçimi, hedef süreç/klasörler ve muaf IP'ler) tek pencereden düzenlenir. **Kaydet ve Uygula** girdileri doğrular, `aegis.ini` dosyasına yazar ve motoru anında yeniler.
- **🖥️ Donanım tabanlı parlaklık tetikleyicisi (DDC/CI & VCP 0x10)** — Seçilen/otomatik monitörün parlaklığını milisaniyelik aralıklarla izler. Hedef değere (ör. `%67`) getirildiğinde korumayı devreye alır, kilit açma değerinde (`%66`) sistemi normal moda döndürür.
- **❄️ Sessiz süreç dondurma (Suspend)** — Hedef ajanı sonlandırmak yerine askıya alır. Böylece Service Control Manager (SCM) veya watchdog servisleri süreci yeniden başlatamaz ve karşı tarafa kesinti hatası düşmeden bağlantı donar.
- **🌐 Akıllı LAN izolasyonu ve port kilitleme** — Hedef ajanların ağ erişimini keser, kullandıkları UDP portlarını kilitler.
- **🧠 Akıllı muafiyet** — Ağ geçidini, yerel/harici DNS sunucularını ve `[WhitelistIPs]` listesindeki adresleri otomatik muaf tutar; internet bağlantınız kopmaz.
- **⌨️ Anlık kısayollar** — `Ctrl + Alt + L` korumayı aç/kapa, `Ctrl + Alt + H` arayüzü sistem tepsisine gizle.

## 🚀 Hızlı başlangıç

1. `Aegisrelease` klasörünü bilgisayarınıza kopyalayın.
2. `aegisv9.exe` dosyasını çalıştırın ve **yönetici izni** verin.
3. **Monitör Seç** butonuyla hedef monitörü seçin (veya "Otomatik" bırakın).
4. Monitör parlaklığını **%67** yapın → koruma otomatik devreye girer; **%66** yapın → koruma kapanır.
5. Parlaklığı okunamayan bir monitör kullanıyorsanız `F8` (veya Ayarlar'daki alternatif kısayol) ile korumayı açıp kapatabilirsiniz.

| Kısayol | İşlev |
| :--- | :--- |
| `Ctrl + Alt + L` | Korumayı manuel aç / kapa |
| `Ctrl + Alt + H` | Arayüzü sistem tepsisine gizle / geri getir |
| `F8` (yapılandırılabilir) | Alternatif tetikleyici — korumayı aç / kapa |

> ℹ️ **Fn+F8 notu:** `Fn` donanım katmanında işlenir. Laptop firmware'i `Fn+F8` için Windows'a `F8` gönderiyorsa `AlternateTriggerKey=F8` yeterlidir. Farklı bir tuş kombinasyonu gerekiyorsa Ayarlar penceresinden `Ctrl+Alt+B` gibi bir değer girin.

## ⚙️ Yapılandırma (`aegis.ini`)

Tüm ayarlar `aegis.ini` dosyasından okunur. Önerilen yöntem arayüzdeki **Ayarlar** penceresidir; dosyayı elle düzenlerseniz ardından **Ayarları Yenile** butonuna basın.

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
| `UnlockBrightness` | `66` | Korumayı kapatan parlaklık yüzdesi (`-1` = kapalı) |
| `BrightnessPollMs` | `1000` | Parlaklık sorgulama aralığı (ms) |
| `PreferredMonitor` | *(boş)* | Boş = otomatik. Monitör Seç penceresi `\\.\DISPLAY1\|Model\|0` biçiminde kalıcı kimlik yazar. Eski usul model alt dizgisi (`E24-28`) da desteklenir. |
| `AlternateTriggerKey` | `F8` | Parlaklığı okunamayan monitörler için global alternatif tetikleyici. Örnek: `F8`, `Fn+F8`, `Ctrl+Alt+B`. Boş / `none` / `off` = kapalı. |

### 🎯 Hedef kapsamı

`[TargetExes]` ve `[TargetDirs]` bölümleriyle izlenecek `.exe` dosyaları ve taranacak dizinler özelleştirilebilir. Varsayılan olarak **Veyon**, **NetSupport**, **LanSchool**, **TightVNC**, **UltraVNC**, **AnyDesk**, **TeamViewer** ve **RustDesk** bileşenlerini kapsar.

### 🌐 Muafiyet listesi

`[WhitelistIPs]` bölümüne, izolasyon sırasında dokunulmaması gereken özel IP adreslerini her satıra bir tane olacak şekilde ekleyin.

## 🔧 Derleme

Harici kütüphane gerekmez; yalnızca Windows SDK yeterlidir. Kaynak dosya: `cpp/aegisv9.cpp`.

**MSVC (Developer Command Prompt)**

```bat
cl /EHsc /std:c++17 /O2 /utf-8 /DUNICODE /D_UNICODE cpp\aegisv9.cpp ^
   /link /SUBSYSTEM:WINDOWS dxva2.lib
```

**TDM-GCC / MinGW-w64**

```bat
g++.exe cpp\aegisv9.cpp -o aegisv9.exe -std=c++17 -DUNICODE -D_UNICODE ^
    -static -municode -mwindows -ldxva2 -liphlpapi -lole32 -loleaut32 ^
    -luuid -lws2_32 -lshell32 -lgdi32 -luser32 -ladvapi32 -static-libgcc
```

## 📂 Proje yapısı

```text
aegis/
├── cpp/                  # Sürüm sürüm kaynak kodlar (v3 → v9)
│   └── aegisv9.cpp       # Güncel sürüm
├── exe/                  # Eski derlenmiş sürümler (v2 → v7.1)
├── Aegisrelease/         # v9.0 taşınabilir paket
│   ├── aegisv9.exe
│   ├── aegisv8.exe       # Önceki sürüm (korunur)
│   ├── aegis.ini
│   ├── okubeni.txt
│   └── README.md
├── aegis.ini             # Örnek yapılandırma
├── README.en.md
└── README.md
```

## 📝 Notlar

- `aegis.log` yerel ağ bilgileri (gateway, DNS) içerebildiği için sürüm kontrolüne dahil edilmez.
- Yönetici izni olmadan firewall kuralları ve süreç askıya alma çalışmaz.
- Seçili monitör bağlı değilse veya parlaklığı okunamıyorsa AEGIS-LOCK sessizce başka monitöre geçmez; günlüğe açık uyarı yazar ve alternatif kısayolu önerir.
- Korumayı kapatmak için `Ctrl + Alt + L`, alternatif kısayol veya parlaklığı `UnlockBrightness` değerine getirin.

## 📜 Lisans

MIT — bkz. [LICENSE](LICENSE).
