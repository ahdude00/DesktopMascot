#pragma once

#include <QString>
#include <QVector>
#include <optional>

// Dosya huylarının Windows'a sorduğu her şey. Yollar mutlak ve '/' iledir. Diske dokunduğu için hepsi ayrı bir iş
// parçacığından çağrılır; hiçbiri bir dosyanın içini okumaz, silmez, buluttan indirmez.
namespace FileSys {

// Bir dosyanın "hâlâ o dosya" olduğunu anlatmaya yeten her şey. Günlüğe yazılan da move'un karşılaştırdığı da yalnızca
// budur; salt okunurluk gibi arada değişebilen özelliklere move o an kendisi bakar.
struct Stamp {
    qint64 id = 0;      // aynı diskte dosyanın kimliği: adı ve yeri değişse de aynı kalır
    qint64 size = 0;    // bayt
    qint64 changed = 0; // 1970'ten beri ms

    bool operator==(const Stamp& o) const { return id == o.id && size == o.size && changed == o.changed; }
};

struct Entry : Stamp {
    QString name;
    qint64 onDisk = 0;            // buluttaki dosya diskte yer tutmaz
    qint64 born = 0, touched = 0; // touched: adı, yeri ya da özelliği değişti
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

// Busy: biri açık tutuyor. Taken: orada aynı adda bir şey var. No: izin yok ya da çalışıp çalışmadığı anlaşılamayan program
enum class Moved { Yes, Busy, Changed, Taken, Gone, No };
// Yalnızca aynı diskte adını değiştirir: kopyalamaz, üzerine yazmaz. Dosya hâlâ `same` ise ve onu kimse açık tutmuyorsa;
// denetim ile taşıma aynı tutamaçta yapılır, arasına kimse giremez.
Moved move(const QString& from, const QString& to, const Stamp& same);

bool reveal(const QString& path); // Explorer'da seçili gösterir
struct Space {
    qint64 free = 0, total = 0; // bayt; total 0: okunamadı
};
Space systemDisk();
void background();                // bu iş parçacığı diski ve işlemciyi ancak boştayken kullansın

} // namespace FileSys
