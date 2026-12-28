#pragma once

#include <QByteArray>
#include <QString>

// Gardi'yi Claude Code'un ayar dosyasına (~/.claude/settings.json) bağlar ve çıkarır. Dosyayı baştan yazmaz: yalnızca
// kendi satırlarını ekler ya da siler, geri kalanı bayt bayt aynı kalır. Gardi'nin satırları olmayan hâlinin
// yedeğini alır ve o yedeğin üstüne hiç yazmaz; dosyayı anlayamazsa hiç dokunmaz.
namespace ClaudeSetup {

enum class Result {
    Done,
    Nothing,    // değişecek bir şey yoktu
    Unreadable, // dosya geçerli bir JSON değil ya da okunamıyor
    Failed      // yazılamadı
};

QString folder();       // Claude Code'un ayar klasörü
QString settingsPath();
QString backupPath();   // ilk yedek; sonrakiler adının ardına tarih alır
bool installed();       // bu bilgisayarda Claude Code var mı
bool connected();       // ayar dosyasında Gardi var mı

Result connect(const QString& notifyExe);
// onlyExe doluysa yalnızca o programı gösteren satırlar silinir (kaldırırken başka bir kopyaya dokunulmasın)
Result disconnect(const QString& onlyExe = QString());
bool stale(); // bağlı ama gösterdiği program yerinde yok (klasör taşınmış)

// Dosyaya dokunmayan hâlleri; anlaşılmayan metinde boş değer döner
bool add(QByteArray& json, const QString& notifyExe);
bool remove(QByteArray& json, const QString& onlyExe);

} // namespace ClaudeSetup
