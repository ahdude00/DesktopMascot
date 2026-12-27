#pragma once

#include "FileSys.h"

#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <memory>

// Diskte en çok yer kaplayanları bulur. Yalnızca adlara ve boylara bakar; bağların içine girmez, buluttaki dosyaları
// saymaz. Yavaştır: ayrı bir iş parçacığında çağrılır.
namespace DiskScan {

bool low(const FileSys::Space& s, double slack = 1); // %8'den ve 15 GB'tan az; slack: sınırı bu kadar genişletir
double tightness(const FileSys::Space& s);           // 0 sınırda .. 1 hiç yer yok

struct Item {
    QString path, name;
    QString place; // hangi klasörde: "İndirilenler"
    qint64 bytes = 0;
    bool dir = false;
};
struct Found {
    QVector<Item> top; // büyükten küçüğe
    bool whole = true; // süre ya da sayı sınırına takılmadan hepsine bakıldı
};
struct Limits {
    int count = 5;
    qint64 least = 100LL * 1024 * 1024;
    double seconds = 45;
    int entries = 600000;
};
struct Root {
    QString path, name;
};

QVector<Root> roots(); // kullanıcının sistem diskindeki kendi klasörleri; en sonda ev klasörü
Found biggest(const QVector<Root>& roots, const Limits& limits, const std::shared_ptr<std::atomic<bool>>& stop = {});

QString sizeText(qint64 bytes); // "48 GB", "6,2 GB", "850 MB"

} // namespace DiskScan
