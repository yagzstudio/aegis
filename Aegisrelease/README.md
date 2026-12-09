#⚠️ Yasal Uyarı
**Bu yazılım yalnızca eğitim, sistem güvenliği testleri ve yetkili kişisel/kurumsal gizlilik yönetimi amacıyla geliştirilmiştir. Kullanım sorumluluğu tamamen son kullanıcıya aittir.**


# 🛡️ AEGIS-LOCK v8.0

**AEGIS-LOCK**, Windows sistemlerde istenmeyen uzaktan erişim, izleme ve sınıf/ofis yönetim ajanlarına karşı geliştirilmiş; **donanım tabanlı tetikleyiciler**, **sessiz süreç askıya alma (Suspend)** ve **akıllı yerel ağ (LAN) izolasyonu** sunan gelişmiş bir koruma ve gizlilik aracıdır.

---

## 🚀 Öne Çıkan Özellikler

* **🖥️ Donanım Tabanlı Parlaklık Tetikleyicisi (DDC/CI & VCP 0x10):** Monitör parlaklığını milisaniyelik aralıklarla izler[cite: 1, 2]. Belirlenen hedef parlaklık değerine (örneğin `%67`) getirildiğinde korumayı otomatik devreye alır, kilit açma değerine (`%66`) çekildiğinde sistemi anında normal moda döndürür[cite: 1, 2].
* **❄️ Sessiz Süreç Dondurma (Suspend Modu):** Hedef ajan süreçlerini doğrudan sonlandırmak (Kill) yerine `SuspendInsteadOfKill` mekanizmasıyla askıya alır[cite: 1, 2]. Böylece Service Control Manager (SCM) veya watchdog servislerinin süreci yeniden başlatmasını engeller ve karşı tarafa kesinti hatası düşürmeden bağlantıyı dondurur[cite: 1, 2].
* **🌐 Akıllı LAN İzolasyonu ve Port Kilitleme:** 
  * Sistem dizinlerini tarayarak hedef ajanların ağ erişimini anında keser.
  * Ajanların kullandığı aktif UDP portlarını tespit edip kilitler[cite: 2].
  * **Akıllı Muafiyet (Smart LAN Protection):** Ağ geçidini (Gateway), yerel/harici DNS sunucularını ve `[WhitelistIPs]` listesindeki özel adresleri otomatik muaf tutarak internet bağlantınızın kopmasını önler[cite: 1, 2].
* **⌨️ Anlık Kısayol Kontrolü ve Gizlilik:**
  * `Ctrl + Alt + L`: Korumayı manuel olarak kilitle / aç[cite: 2].
  * `Ctrl + Alt + H`: Arayüzü sistem tepsisine / arka plana gizle[cite: 2].

---

## ⚙️ Yapılandırma (`aegis.ini`)

Uygulama tüm ayarlarını `aegis.ini` dosyasından okur[cite: 1]. Dosya üzerinde değişiklik yaptıktan sonra arayüzdeki **"Ayarları Yenile"** butonuna basmanız yeterlidir[cite: 1].

| Parametre | Varsayılan | Açıklama |
| :--- | :---: | :--- |
| `WatchdogIntervalMs` | `400` | Süreç ve kural denetim döngüsü (ms)[cite: 1] |
| `PolicyCheckCycles` | `4` | İlke doğrulama periyot çarpanı[cite: 1] |
| `NeutralizeTargetProcesses` | `1` | Hedef süreçleri etkisizleştirme aktif/pasif (`1`/`0`)[cite: 1] |
| `SuspendInsteadOfKill` | `1` | Süreçleri kapatmak yerine askıya alma (SCM engelleme)[cite: 1, 2] |
| `BlockTargetUdpPorts` | `1` | Hedef ajan UDP portlarını otomatik bloklama[cite: 1, 2] |
| `SmartLanProtection` | `1` | Gateway ve DNS sunucularını koruyan akıllı izolasyon[cite: 1, 2] |
| `StrictBlockAllInbound` | `0` | Tüm gelen bağlantıları katı şekilde engelleme modu[cite: 1] |
| `BrightnessTriggerEnabled` | `1` | DDC/CI monitör parlaklık tetikleyicisi[cite: 1, 2] |
| `LockBrightness` | `67` | Korumayı otomatik başlatan parlaklık yüzdesi[cite: 1, 2] |
| `UnlockBrightness` | `66` | Korumayı devre dışı bırakan parlaklık yüzdesi[cite: 1, 2] |
| `BrightnessPollMs` | `1000` | Monitör parlaklık sorgulama aralığı (ms)[cite: 1] |
| `PreferredMonitor` | `E24-28` | Hedef monitör model tanımlayıcısı[cite: 1] |

### 🎯 Hedef Kapsamı (`[TargetExes]` & `[TargetDirs]`)
Yapılandırma dosyası üzerinden izlenecek çalıştırılabilir dosyalar (`.exe`) ve taranacak sistem dizinleri özelleştirilebilir[cite: 1]. Varsayılan olarak Veyon, NetSupport, LanSchool, TightVNC, UltraVNC, AnyDesk, TeamViewer ve RustDesk bileşenlerini kapsar[cite: 1].

---

## 📂 Proje Yapısı

```text
├── aegis.exe        
├── aegis.ini       
├── aegis.log        
└── README.md       