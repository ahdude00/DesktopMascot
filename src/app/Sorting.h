#pragma once

#include "FileSys.h"

#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <memory>

// Kullanıcının verdiği bir klasörü düzenler. Yalnızca en üstteki dosyalara bakar; alt klasörlere, projelere, programlara
// dokunmaz. Plan önce gösterilir, onaylanınca aynen o yapılır. Hiçbir dosya silinmez, üzerine yazılmaz; hepsi geri alınır
// (Tidy'nin günlüğü ve FileSys::move). Pencere bilmez; hepsi ayrı bir iş parçacığında çalışır.
namespace Sorting {

enum class Way { Kind, Date, Kin, Copies }; // türüne, tarihine, birbirine ait olanlar, kopyalar
inline constexpr int kWays = 4;

using Stop = std::shared_ptr<std::atomic<bool>>; // true olunca en kısa sürede bırakır

// Neden düzenlenemiyor
enum class Refusal { None, Missing, Place, Project, Program, Drive, Empty };
// Missing: klasör değil ya da okunamadı. Place: ev, sürücü kökü, Windows, Program Files, AppData… Project: yazılım/oyun projesi
// ya da onun içinde. Program: bir programın kendi klasörü. Drive: ağda, USB'de ya da NTFS olmayan diskte. Empty: üstte dosya yok.

struct Target {
    QString folder;     // açılacak ya da var olan alt klasörün adı
    bool exists = false;
    QStringList files;  // oraya gidecekler, şimdiki adlarıyla
};
struct Proposal {
    Way way = Way::Kind;
    QVector<Target> targets; // en kalabalıktan aza
    int moving = 0;          // taşınacak dosya
    qint64 bytes = 0;        // Copies'te: ayrılınca toplanacak yer
};
struct Survey {
    Refusal refusal = Refusal::None;
    QString dir;
    int files = 0;                // en üstteki dosyalar
    QVector<Proposal> ways;       // her yol için bir tane, Way sırasıyla; yapılacak bir şey yoksa moving = 0
    Way best = Way::Kind;         // önerilen
    bool whole = true;            // süre sınırına takılmadı (kopya araması büyük dosyalarda yarım kalabilir)
    quint64 token = 0;            // bu bakışın planı; run bunu ister. 0: düzenlenemez ya da stop ile kesildi
};

Survey survey(const QString& dir, const Stop& stop = {});

struct Result {
    bool ok = false;
    int moved = 0, busy = 0, left = 0; // Tidy::Done gibi
};
// Gösterilen planı yapar. Aradan geçen sürede değişen dosyaya dokunmaz, yeni gelen dosyayı katmaz.
Result run(quint64 token, Way way, const Stop& stop = {});
bool undoable();   // bir klasör düzenlemesi geri alınabilir mi (hemen; menü açılırken çağrılır)
QString lastDir(); // en son düzenlenen klasör (hemen)
Result undo();
void useLog(const QString& dir); // sınama: günlük kullanıcınınkine karışmasın

} // namespace Sorting
