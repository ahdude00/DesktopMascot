#pragma once

#include <QString>
#include <QVector>
#include <optional>

// Dosya huylarının Windows'a sorduğu her şey. Yollar mutlak ve '/' iledir. Diske dokunduğu için hepsi ayrı bir iş
// parçacığından çağrılır; hiçbiri bir dosyanın içini okumaz, silmez, buluttan indirmez.
namespace FileSys {

struct Entry {
    QString name;
    qint64 size = 0, onDisk = 0;              // bayt; buluttaki dosya diskte yer tutmaz
    qint64 born = 0, changed = 0, touched = 0; // 1970'ten beri ms. touched: adı, yeri ya da özelliği değişti
    qint64 id = 0;                            // aynı diskte dosyanın kimliği: adı ve yeri değişse de aynı kalır
    bool dir = false;
    bool hidden = false;   // gizli ya da sistem
    bool link = false;     // kısayol değil: junction, sembolik bağ, bağlanmış disk
    bool cloud = false;    // içeriği bilgisayarda değil
    bool readOnly = false;

    bool plain() const { return !hidden && !link && !cloud; }
};

QString downloads();                                        // İndirilenler klasörü
bool usable(const QString& dir);                            // bu bilgisayarın kendi diskinde, NTFS/ReFS, gerçek bir klasör
std::optional<Entry> look(const QString& path);
std::optional<QVector<Entry>> list(const QString& dir);     // tamamı okunamadıysa boş
bool fromWeb(const QString& file);                          // tarayıcının "internetten indi" işareti var

enum class Moved { Yes, Busy, Changed, Taken, Gone, No };   // Busy: biri açık tutuyor. Taken: orada aynı adda bir şey var
// Yalnızca aynı diskte adını değiştirir: kopyalamaz, üzerine yazmaz. Dosya hâlâ `same` ise ve onu kimse açık tutmuyorsa;
// denetim ile taşıma aynı tutamaçta yapılır, arasına kimse giremez.
Moved move(const QString& from, const QString& to, const Entry& same);

bool reveal(const QString& path); // Explorer'da seçili gösterir
struct Space {
    qint64 free = 0, total = 0; // bayt; total 0: okunamadı
};
Space systemDisk();
void background();                // bu iş parçacığı diski ve işlemciyi ancak boştayken kullansın

} // namespace FileSys
