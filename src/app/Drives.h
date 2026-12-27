#pragma once

#include <QSet>
#include <QString>
#include <QVector>
#include <functional>
#include <optional>

// Çöp ve USB huylarının sürücülere sorduğu her şey. watch ve changes dışındakiler sürücüye dokunabilir: ayrı bir iş
// parçacığından çağrılır. Hiçbiri "sürücüde disk yok" penceresi çıkarmaz.
namespace Drives {

// ---- çöp kutusu: bu kullanıcının, bir sürücüdeki çöpü
struct Bin {
    QString drive;      // "C:"
    qint64 bytes = 0, items = 0;
    QSet<QString> names; // içindekilerin kimlikleri; aynı miktarda ama başka şeyler mi, buradan anlaşılır
};
// Yalnızca bilgisayarın kendi disklerinin boş olmayan çöpleri. Takılıp çıkarılan ve ağdaki sürücülere bakılmaz.
QVector<Bin> bins();
// Boşsa items 0; okunamadıysa ya da içindekiler sayılamadıysa boş döner
std::optional<Bin> bin(const QString& drive);
bool emptyBin(const QString& drive); // SORMADAN boşaltır; yalnızca Trash::empty çağırır

// ---- takılı bellekler
struct Stick {
    QString drive; // "E:"
    QString label;
    quint32 serial = 0; // biçimlendirilince verilen numara; kilitli ya da okunamayan bellekte 0
    int device = -1;    // aynı belleğin bölümleri aynı sayıyı taşır; bilinmiyorsa -1
};
QVector<Stick> sticks(); // USB ile ya da kart yuvasıyla takılı, içinde ortam olan sürücüler

// Takma/çıkarma habercisi (ana iş parçacığı). Sürücülere dokunmaz: Windows haber verince sayaç artar.
bool watch(bool on);
int changes();

} // namespace Drives

// Çöpü boşaltmanın kuralı
namespace Trash {

struct Sum {
    qint64 bytes = 0, items = 0;
};
Sum sum(const QVector<Drives::Bin>& all);
// now'da, sorulduğunda olmayan hiçbir şey yok
bool covers(const Drives::Bin& asked, const Drives::Bin& now);

struct Emptied {
    enum class How { No, Changed, Already, Yes }; // No: okunamadı ya da olmadı; Changed: yeni bir şey atılmış, dokunulmadı; Already: zaten boş
    How how = How::No;
    Sum freed;
    bool left = false; // bir kısmı kaldı
};
// Sorulan çöpü boşaltır: her sürücünün çöpü boşaltılmadan hemen önce yeniden okunur, içinde sorulmamış tek bir şey
// varsa dokunulmaz. started: ilk boşaltma başlarken bir kez çağrılır.
Emptied empty(const QVector<Drives::Bin>& asked, const std::function<void()>& started = {});

} // namespace Trash
