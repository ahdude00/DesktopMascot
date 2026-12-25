# Gardi

Masaüstünde yaşayan küçük bir arkadaş. Kendi kendine takılır, karla oynar, seni molaya çağırır.
Windows 10 (1809 ve sonrası) ya da Windows 11, 64 bit gerekir. Yönetici izni gerekmez.

## Kurulum

**Kurulum dosyası (`Gardi-…-kurulum.exe`):** Çift tıkla. Yalnızca senin kullanıcına, `%LOCALAPPDATA%\Programs\Gardi`
klasörüne kurulur. Yeni sürüm çıkınca aynısını yeniden çalıştırman yeter. Kaldırmak için: Ayarlar → Uygulamalar.

**Zip (`Gardi-…-windows-x64.zip`):** Kurulum yapmaz. Bir klasöre çıkar, içindeki `Gardi.exe`'yi çalıştır.

Dosyalar imzalı olmadığı için Windows ilk açılışta "Windows bilgisayarınızı korudu" diyebilir: **Ek bilgi → Yine de
çalıştır**. İş bilgisayarında bunu BT ilkesi engelleyebilir.

## Kullanım

- **Açılışta** karakter yumurtasından çıkar. 15 saniye bekle ya da üç kez tıklayıp kabuğu sen kır.
- **Tıkla:** düğmeleri açılır (Oyna, Uyu, Sessiz…). 
- **Sağ tıkla:** ayarlar. **Karakter** menüsünden Gardi ya da Porsuk'u seç.
- **Hava** kendiliğinden döner: açık, doğal kar, masalsı kar ve kısa süren tipi. Birinde kalmasını istersen
  **Yılbaşı teması > Hava** menüsünden seç.
- **Yılbaşı teması** (sağ tık menüsünde): kar, ağaç, ışıklar, kurabiye ev, geri sayım ve ara ara geçen Noel Baba. Her
  birini ayrı ayrı kapatabilirsin. **Süslerin yerini ayarla…** ile ağacı, evi ve tabelayı fareyle kaydırırsın.
- **Sürükle bırak:** fırlat, pencerelerin üstüne koy ya da ekranın kenarına bırak, saklansın.

## Claude Code'a bağlama (isteğe bağlı)

Claude Code kullanmıyorsan bu bölümü atla; Gardi ondan hiç söz etmez. Kullanıyorsan sağ tık menüsünde **Claude Code >
Claude beklerken haber ver** seçeneğini aç. Bağlayınca Gardi'ye çift tıklamak seni Claude'un penceresine götürür.

Claude Code'un ayar dosyasını aç: `%USERPROFILE%\.claude\settings.json`. Aşağıdaki `hooks` bölümünü ekle ve her yerde
`KULLANICI` yerine Windows kullanıcı adını yaz. Zip kullandıysan yolu kendi klasörüne göre değiştir. Dosyada zaten bir
`hooks` bölümü varsa silme, içine ekle.

```json
{
  "hooks": {
    "Stop": [{ "hooks": [{ "type": "command", "command": "C:/Users/KULLANICI/AppData/Local/Programs/Gardi/gardi-notify.exe", "args": ["stop"] }] }],
    "Notification": [{ "hooks": [{ "type": "command", "command": "C:/Users/KULLANICI/AppData/Local/Programs/Gardi/gardi-notify.exe", "args": ["notify"] }] }],
    "UserPromptSubmit": [{ "hooks": [{ "type": "command", "command": "C:/Users/KULLANICI/AppData/Local/Programs/Gardi/gardi-notify.exe", "args": ["prompt"] }] }],
    "PreToolUse": [{ "matcher": "AskUserQuestion", "hooks": [{ "type": "command", "command": "C:/Users/KULLANICI/AppData/Local/Programs/Gardi/gardi-notify.exe", "args": ["question"] }] }],
    "PostToolUse": [{ "hooks": [{ "type": "command", "command": "C:/Users/KULLANICI/AppData/Local/Programs/Gardi/gardi-notify.exe", "args": ["resume"] }] }],
    "PostToolUseFailure": [{ "hooks": [{ "type": "command", "command": "C:/Users/KULLANICI/AppData/Local/Programs/Gardi/gardi-notify.exe", "args": ["fail"] }] }],
    "StopFailure": [{ "hooks": [{ "type": "command", "command": "C:/Users/KULLANICI/AppData/Local/Programs/Gardi/gardi-notify.exe", "args": ["error"] }] }],
    "SessionEnd": [{ "hooks": [{ "type": "command", "command": "C:/Users/KULLANICI/AppData/Local/Programs/Gardi/gardi-notify.exe", "args": ["end"] }] }],
    "PermissionRequest": [{ "hooks": [{ "type": "command", "command": "C:/Users/KULLANICI/AppData/Local/Programs/Gardi/gardi-notify.exe", "args": ["ask"], "timeout": 600 }] }]
  }
}
```

Son satır (`PermissionRequest`) izin isteklerini Gardi'nin kartında cevaplamanı sağlar. İstemezsen o satırı ekleme;
izinler terminalde sorulmaya devam eder.

## Üçüncü taraf yazılımlar

Gardi, Qt 6'yı (LGPL 3.0) ve Qt Multimedia ile gelen FFmpeg kütüphanelerini (LGPL 2.1) ayrı DLL dosyaları olarak
kullanır; onları kendi derlediğin uyumlu sürümlerle değiştirebilirsin. Lisans metinleri `lisanslar` klasöründedir.
Kaynak kodları: https://download.qt.io/archive/qt/ ve https://ffmpeg.org. Microsoft Visual C++ çalışma zamanı
dosyaları Microsoft'un yeniden dağıtım koşullarıyla birlikte gelir.
