#pragma once

#include "Play.h"

#include <QString>
#include <memory>

// Gardi'nin öbür bilgisayara gidişi; yalnızca gösterir, dosyayı LinkReflex taşır.
struct Trip {
    QString name;        // götürdüğü: "Tatil"
    int side = 1;        // öbür bilgisayar hangi yanda: -1 sol, 1 sağ
    double progress = 0; // 0..1
    bool done = false;   // gösteri bunu bekler, ama uzun sürerse dönüp gelir
};

// Paketi kucağına (porsuk ağzına) alır, ekranın kenarından çıkar, iş bitince ya da çok uzarsa eli boş döner
std::unique_ptr<Playground::Activity> makeTrip(Playground* pg, std::shared_ptr<Trip> trip);
