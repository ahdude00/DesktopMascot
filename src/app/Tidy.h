#pragma once

#include "FileSys.h"

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>

// Bir klasörün en üstündeki dosyaları türüne göre alt klasörlere koyar ve yaptığını geri alır. Kimseye bir şey sormaz,
// pencere bilmez; ayrı bir iş parçacığında çalışır.
// Hiçbir dosya silinmez, kopyalanmaz, üzerine yazılmaz. Şüpheli olan yerinde kalır. Ne nereye gidecek, ilk taşımadan önce
// günlüğe yazılıp diske işlenir: program ya da elektrik ortasında kesilse de günlük geri almaya yeter, çünkü geri alma
// günlüğe değil, dosyaların o an nerede durduğuna bakar.
namespace Tidy {

inline constexpr qint64 kRest = 3 * 24 * 3600 * 1000LL; // ms; bundan yeni dosyaya dokunulmaz

struct Task {
    QString dir;                                         // toplanacak klasör
    QString log;                                         // günlüklerin klasörü
    qint64 rest = kRest;
    bool again = false;                                  // geri alınmışları da topla (kullanıcı kendisi istedi)
    qint64 now = QDateTime::currentMSecsSinceEpoch();
};

struct Move {
    QString name, to;     // to: "Resimler/a (2).jpg"
    FileSys::Stamp was;
};

struct Plan {
    bool ok = false;      // klasöre bakılabildi
    QVector<Move> moves;
    QStringList made;     // olmayan, açılacak klasörler
    int files = 0, young = 0; // en üstteki dosyalar; türü tanınıp yeni olduğu için bekleyenler
};

struct Done {
    bool ok = false;      // tidy: günlük yazılabildi; undo: geri alınacak bir şey bulundu
    int moved = 0;        // yerine konan ya da geri konan
    int busy = 0;         // biri açık tutuyordu
    int left = 0;         // başka nedenle yerinde bırakılan (değişmiş, eski yerinde başka dosya var, izin yok)
};

bool allowed(const QString& dir);         // masaüstü, ev, belgeler, sürücü kökü, sistem klasörü… değil
bool partial(const QString& name);        // daha inmekte olan dosya
QString folderOf(const QString& name);    // türünün klasörü; tanınmıyorsa boş
Plan plan(const Task& t);
Done tidy(const Task& t);
bool undoable(const QString& log);        // geri alınacak bir toplama var mı; yalnızca günlüklerin adına bakar
Done undo(const QString& log);            // en sonuncusunu


// Başkasının hazırladığı planı (Sorting) aynı denetlenmiş yoldan yapmak ve geri almak için
struct Batch {
    QString dir;
    QStringList made;     // olmayan, açılacak klasörler
    QVector<Move> moves;
    int stuck = 0;        // geri almak üst üste kaç kez hiçbir şey koyamadı
};
struct Book {
    QString log;                       // günlüklerin klasörü
    bool (*place)(const QString& dir); // geri alırken: burası dokunulabilir bir yer mi
    bool (*folder)(const QString& name); // günlükteki alt klasör adı kabul edilir mi
    bool remember = false;             // geri alınanlar bir daha kendiliğinden toplanmasın
    bool synced = false;               // OneDrive'da olup içeriği burada duran dosya ve klasörler de olur
};
Done carry(Batch b, const Book& book, const std::atomic<bool>* stop = nullptr); // önce günlük, sonra taşıma
Done undo(const Book& book);
QString lastDir(const Book& book);        // undo'nun geri alacağı klasör
void setAside(const Book& book);          // en son günlük durur ama artık sunulmaz
bool oddName(const QString& name);        // adı şüpheli: gizli, geçici, bozuk
bool tooLong(const QString& path);
QString numbered(const QString& name, int n); // "a.jpg" -> "a (2).jpg"; n < 2: kendisi

} // namespace Tidy
