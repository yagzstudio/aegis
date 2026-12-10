# 🛡️ AEGIS-LOCK v8.0

> ## ⚠️ Yasal Uyarı
> Bu yazılım yalnızca **eğitim**, **sistem güvenliği testleri** ve **yetkili kişisel/kurumsal gizlilik yönetimi** amacıyla geliştirilmiştir. Kullanım sorumluluğu tamamen son kullanıcıya aittir.
>
> Yalnızca **sahibi olduğunuz** veya **yazılı izin verilmiş** sistemlerde kullanın. Başkasına ait bir sisteme izinsiz müdahale etmek suçtur.

**AEGIS-LOCK**, Windows sistemlerde istenmeyen uzaktan erişim, izleme ve sınıf/ofis yönetim ajanlarına karşı geliştirilmiş; **donanım tabanlı tetikleyiciler**, **sessiz süreç askıya alma (Suspend)** ve **akıllı yerel ağ (LAN) izolasyonu** sunan gelişmiş bir koruma ve gizlilik aracıdır.

Saf **Win32 / C++17** ile yazılmıştır. Qt, ImGui gibi harici arayüz kütüphanesi kullanmaz.

---

## 🚀 Hızlı Başlangıç

1. `Aegisrelease` klasörünü bilgisayarınıza kopyalayın.
2. `aegisv8.exe` dosyasına çift tıklayın ve **yönetici izni** verin.
3. Monitör parlaklığını **%67** yapın → koruma otomatik devreye girer.
4. Parlaklığı **%66** yapın → koruma kapanır, sistem normal moda döner.

| Kısayol | İşlev |
| :--- | :--- |
| `F11` (`Fn + F11`) | Korumayı kilitle |
| `F12` (`Fn + F12`) | Kilidi aç |
| `Ctrl + Alt + L` | Korumayı manuel olarak aç / kapa |
| `Ctrl + Alt + H` | Arayüzü sistem tepsisine / arka plana gizle |

> ℹ️ Parlaklık tetikleyicisi şu an yalnızca **Lenovo E24-28** üzerinde test edilmiştir. Farklı bir monitör kullanıyorsanız `aegis.ini` içindeki `PreferredMonitor` değerini kendi model tanımlayıcınızla değiştirmeniz gerekir.

---

## 🚀 Öne Çıkan Özellikler

* **🖥️ Donanım Tabanlı Parlaklık Tetikleyicisi (DDC/CI & VCP 0x10):** Monitör parlaklığını milisaniyelik aralıklarla izler. Belirlenen hedef parlaklık değerine (örneğin `%67`) getirildiğinde korumayı otomatik devreye alır, kilit açma değerine (`%66`) çekildiğinde sistemi anında normal moda döndürür.
* **❄️ Sessiz Süreç Dondurma (Suspend Modu):** Hedef ajan süreçlerini doğrudan sonlandırmak (Kill) yerine `SuspendInsteadOfKill` mekanizmasıyla askıya alır. Böylece Service Control Manager (SCM) veya watchdog servislerinin süreci yeniden başlatmasını engeller ve karşı tarafa kesinti hatası düşürmeden bağlantıyı dondurur.
* **🌐 Akıllı LAN İzolasyonu ve Port Kilitleme:**
  * Sistem dizinlerini tarayarak hedef ajanların ağ erişimini anında keser.
  * Ajanların kullandığı aktif UDP portlarını tespit edip kilitler.
  * **Akıllı Muafiyet (Smart LAN Protection):** Ağ geçidini (Gateway), yerel/harici DNS sunucularını ve `[WhitelistIPs]` listesindeki özel adresleri otomatik muaf tutarak internet bağlantınızın kopmasını önler.
* **⌨️ Anlık Kısayol Kontrolü ve Gizlilik:**
  * `F11` (`Fn + F11`): Korumayı kilitle.
  * `F12` (`Fn + F12`): Kilidi aç.
  * `Ctrl + Alt + L`: Korumayı manuel olarak kilitle / aç.
  * `Ctrl + Alt + H`: Arayüzü sistem tepsisine / arka plana gizle.

---

## ⚙️ Yapılandırma (`aegis.ini`)

Uygulama tüm ayarlarını `aegis.ini` dosyasından okur. Dosya üzerinde değişiklik yaptıktan sonra arayüzdeki **"Ayarları Yenile"** butonuna basmanız yeterlidir.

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
| `UnlockBrightness` | `66` | Korumayı devre dışı bırakan parlaklık yüzdesi |
| `BrightnessPollMs` | `1000` | Monitör parlaklık sorgulama aralığı (ms) |
| `PreferredMonitor` | `E24-28` | Hedef monitör model tanımlayıcısı |
| `F11F12HotkeysEnabled` | `1` | `F11` (`Fn + F11`) kilitleme / `F12` (`Fn + F12`) açma kısayolları (`1`/`0`) |

### 🎯 Hedef Kapsamı (`[TargetExes]` & `[TargetDirs]`)

Yapılandırma dosyası üzerinden izlenecek çalıştırılabilir dosyalar (`.exe`) ve taranacak sistem dizinleri özelleştirilebilir. Varsayılan olarak **Veyon**, **NetSupport**, **LanSchool**, **TightVNC**, **UltraVNC**, **AnyDesk**, **TeamViewer** ve **RustDesk** bileşenlerini kapsar.

### 🌐 Muafiyet Listesi (`[WhitelistIPs]`)

İzolasyon sırasında dokunulmaması gereken özel IP adreslerini her satıra bir tane olacak şekilde ekleyin.

---

## 📂 Proje Yapısı

```text
aegis/
├── cpp/                  # Sürüm sürüm kaynak kodlar (v3 → v8)
│   ├── aegisv3.cpp
│   ├── aegisv4.cpp
│   ├── aegisv5.cpp
│   ├── aegisv6.cpp
│   ├── aegisv7.0.cpp
│   ├── aegisv7.1.cpp
│   └── aegisv8.cpp       # Güncel sürüm
├── exe/                  # Eski derlenmiş sürümler (v2 → v7.1)
├── Aegisrelease/         # v8.0 taşınabilir paket
│   ├── aegisv8.exe
│   ├── aegis.ini
│   └── README.md
├── aegis.ini             # Örnek yapılandırma
└── README.md
```

---

## 🔧 Derleme

Harici kütüphane gerektirmez; yalnızca Windows SDK yeterlidir.

### MSVC (Developer Command Prompt)

```bat
cl /EHsc /std:c++17 /O2 /utf-8 /DUNICODE /D_UNICODE aegisv8.cpp ^
   /link /SUBSYSTEM:WINDOWS dxva2.lib
```

### TDM-GCC / MinGW-w64

```bat
g++.exe aegisv8.cpp -o aegisv8.exe -std=c++17 -DUNICODE -D_UNICODE ^
    -static -municode -mwindows -ldxva2 -liphlpapi -lole32 -loleaut32 ^
    -luuid -lws2_32 -lshell32 -lgdi32 -luser32 -ladvapi32 -static-libgcc
```

---

## 📝 Notlar

* `aegis.log` dosyası yerel ağ bilgileri (gateway, DNS) içerebildiği için sürüm kontrolüne dahil edilmez.
* Yönetici izni olmadan firewall kuralları ve süreç askıya alma çalışmaz.
* Korumayı kapatmak için `Ctrl + Alt + L` veya parlaklığı `UnlockBrightness` değerine getirin.
