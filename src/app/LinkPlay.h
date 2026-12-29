#pragma once

#include "Play.h"

#include <QString>
#include <memory>

// Gardi'nin iki bilgisayar arasında gidip gelişi; yalnızca gösterir, dosyayı ve haberi LinkReflex ile GuestReflex taşır.
struct Trip {
    QString name;         // götürdüğü: "Tatil"; boşsa eli boş gider
    QString where;        // "LAPTOP": kenardaki etikette yazar
    int side = 1;         // öbür bilgisayar hangi yanda: -1 sol, 1 sağ
    double progress = 0;  // 0..1
    bool done = false;    // paket vardı
    bool far = false;     // öbür ekranda görünüyor: home olana kadar dönmez
    bool home = false;    // oradan ayrıldı, dönebilir
    bool out = false;     // oyun yazar: ekrandan çıktı
    bool bring = false;   // oradan paketle dönüyor: gelince bırakır, paket açılır
    bool called = false;  // oyun yazar: etikete tıklandı, geri çağırılıyor
};

// Paketi kucağına (porsuk ağzına) alır, ekranın kenarından çıkar. far değilse iş bitince ya da çok uzarsa döner.
std::unique_ptr<Playground::Activity> makeTrip(Playground* pg, std::shared_ptr<Trip> trip);

// Misafirken: side'daki kenardan girer; elinde paket varsa yere bırakır, paket açılıp kaybolur
std::unique_ptr<Playground::Activity> makeArrival(Playground* pg, int side, bool parcel);
// side'daki kenardan çıkıp gider (parcel: üstüne bırakılanı alıp götürür); sonunda ekranda değildir, sahibi onu gizlemelidir
std::unique_ptr<Playground::Activity> makeLeaving(Playground* pg, int side, bool parcel);
