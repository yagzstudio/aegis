#⚠️ Yasal Uyarı
**Bu yazılım yalnızca eğitim, sistem güvenliği testleri ve yetkili kişisel/kurumsal gizlilik yönetimi amacıyla geliştirilmiştir. Kullanım sorumluluğu tamamen son kullanıcıya aittir.**


# 🛡️ AEGIS-LOCK v9.0

**AEGIS-LOCK**, Windows sistemlerde istenmeyen uzaktan erişim, izleme ve sınıf/ofis yönetim ajanlarına karşı geliştirilmiş; **donanım tabanlı tetikleyiciler**, **sessiz süreç askıya alma (Suspend)** ve **akıllı yerel ağ (LAN) izolasyonu** sunan gelişmiş bir koruma ve gizlilik aracıdır.

---

## 🚀 Öne Çıkan Özellikler

* **🖥️ Evrensel DDC/CI Monitör Desteği:** Sabit `E24-28` modeli kaldırıldı. **"Monitör Seç"** penceresi bağlı tüm DDC/CI destekli monitörleri (High-Level API + Low-Level VCP 0x10 + MCCS yetenek sorgusu) otomatik tarar; her monitörün modelini, bağlantı aygıtını (`\\.\DISPLAY1` gibi), anlık parlaklığını ve okunup okunamadığını listeler. "Otomatik" seçeneği ilk parlaklığı okunabilen monitörü kullanır.
* **🔔 Alternatif Tetikleyici (Örn. Fn+F8):** Parlaklık değeri anlık okunamayan monitörlerde koruma global bir kısayolla açılıp kapatılabilir. Varsayılan `F8`'dir; `Fn+F8` donanım tarafından Windows'a `F8` olarak ulaşıyorsa doğrudan çalışır. Ayarlar penceresinden `Ctrl+Alt+B`, `Ctrl+Shift+F9` gibi başka bir kombinasyon girilebilir (`none` / `kapali` = devre dışı).
* **⚙️ Win32 Ayar Arayüzü:** Ana penceredeki **"Ayarlar"** butonu tüm `aegis.ini` ayarlarını (koruma modları, zaman aralıkları, parlaklık eşikleri, alternatif kısayol, monitör seçimi, hedef süreçler/klasörler, muaf IP'ler) tek bir temiz pencereden düzenler; **"Kaydet ve Uygula"** ayarları doğrular, `aegis.ini` dosyasına yazar ve arka plan motoruna anında uygular.
* **🖥️ Donanım Tabanlı Parlaklık Tetikleyicisi (DDC/CI & VCP 0x10):** Seçilen/otomatik monitörün parlaklığını milisaniyelik aralıklarla izler. Belirlenen hedef parlaklık değerine (örneğin `%67`) getirildiğinde korumayı otomatik devreye alır, kilit açma değerine (`%66`) çekildiğinde sistemi anında normal moda döndürür. Seçili monitörün parlaklığı okunamıyorsa günlüğe alternatif kısayol bilgisiyle uyarı yazar.
* **❄️ Sessiz Süreç Dondurma (Suspend Modu):** Hedef ajan süreçlerini doğrudan sonlandırmak (Kill) yerine `SuspendInsteadOfKill` mekanizmasıyla askıya alır. Böylece Service Control Manager (SCM) veya watchdog servislerinin süreci yeniden başlatmasını engeller ve karşı tarafa kesinti hatası düşürmeden bağlantıyı dondurur.
* **🌐 Akıllı LAN İzolasyonu ve Port Kilitleme:**
  * Sistem dizinlerini tarayarak hedef ajanların ağ erişimini anında keser.
  * Ajanların kullandığı aktif UDP portlarını tespit edip kilitler.
  * **Akıllı Muafiyet (Smart LAN Protection):** Ağ geçidini (Gateway), yerel/harici DNS sunucularını ve `[WhitelistIPs]` listesindeki özel adresleri otomatik muaf tutarak internet bağlantınızın kopmasını önler.
* **⌨️ Anlık Kısayol Kontrolü ve Gizlilik:**
  * `Ctrl + Alt + L`: Korumayı manuel olarak kilitle / aç.
  * `Ctrl + Alt + H`: Arayüzü sistem tepsisine / arka plana gizle.
  * `F8` (yapılandırılabilir): Alternatif tetikleyici — korumayı kilitle / aç.

---

## ⚙️ Yapılandırma (`aegis.ini`)

Uygulama tüm ayarlarını `aegis.ini` dosyasından okur. Önerilen yol arayüzdeki **"Ayarlar"** penceresidir; dosyayı elle düzenlerseniz ardından **"Ayarları Yenile"** butonuna basın.

| Parametre | Varsayılan | Açıklama |
| :--- | :---: | :--- |
| `WatchdogIntervalMs` | `400` | Süreç ve kural denetim döngüsü (ms) |
| `PolicyCheckCycles` | `4` | İlke doğrulama periyot çarpanı |
| `NeutralizeTargetProcesses` | `1` | Hedef süreçleri etkisizleştirme aktif/pasif (`1`/`0`) |
| `SuspendInsteadOfKill` | `1` | Süreçleri kapatmak yerine askıya alma (SCM engelleme) |
| `BlockTargetUdpPorts` | `1` | Hedef ajan UDP portlarını otomatik bloklama |
| `SmartLanProtection` | `1` | Gateway ve DNS sunucularını koruyan akıllı izolasyon |
| `StrictBlockAllInbound` | `0` | Tüm gelen bağlantıları katı şekilde engelleme modu |
| `BrightnessTriggerEnabled` | `1` | DDC/CI monitör parlaklık tetikleyicisi |
| `LockBrightness` | `67` | Korumayı otomatik başlatan parlaklık yüzdesi |
| `UnlockBrightness` | `66` | Korumayı devre dışı bırakan parlaklık yüzdesi (`-1` = kapalı) |
| `BrightnessPollMs` | `1000` | Monitör parlaklık sorgulama aralığı (ms) |
| `PreferredMonitor` | *(boş)* | Boş = otomatik. "Monitör Seç" penceresi `\\.\DISPLAY1\|Model\|0` biçiminde kalıcı kimlik yazar. Eski usul model alt dizgisi (`E24-28`) da desteklenir. |
| `AlternateTriggerKey` | `F8` | Parlaklığı okunamayan monitörler için global alternatif tetikleyici. Örnek: `F8`, `Fn+F8`, `Ctrl+Alt+B`. Boş / `none` / `off` = kapalı. |

### 🎯 Hedef Kapsamı (`[TargetExes]` & `[TargetDirs]`)
Yapılandırma dosyası veya Ayarlar penceresi üzerinden izlenecek çalıştırılabilir dosyalar (`.exe`) ve taranacak sistem dizinleri özelleştirilebilir. Varsayılan olarak Veyon, NetSupport, LanSchool, TightVNC, UltraVNC, AnyDesk, TeamViewer ve RustDesk bileşenlerini kapsar.

---

## 📂 Proje Yapısı

```text
├── aegisv9.exe
├── aegis.ini
├── aegis.log
├── okubeni.txt
└── README.md
```

## 🔨 Kaynaktan Derleme

Kaynak: `cpp/aegisv9.cpp` (harici kütüphane gerektirmez; saf Win32 + Windows SDK).

```bat
:: MSVC (Developer Command Prompt)
cl /EHsc /std:c++17 /O2 /utf-8 /DUNICODE /D_UNICODE aegisv9.cpp /link /SUBSYSTEM:WINDOWS dxva2.lib

:: TDM-GCC / MinGW-w64
g++.exe aegisv9.cpp -o aegisv9.exe -std=c++17 -DUNICODE -D_UNICODE -static -municode -mwindows ^
    -ldxva2 -liphlpapi -lole32 -loleaut32 -luuid -lws2_32 -lshell32 -lgdi32 -luser32 -ladvapi32 -static-libgcc
```
