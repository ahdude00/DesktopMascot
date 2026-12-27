#pragma once

#include "Play.h"

#include <QString>
#include <atomic>
#include <memory>

// Çöp ve USB huylarının oyunları; yalnızca gösterirler, diske dokunmazlar.

// Çöpü boşaltan işin gidişi: iş parçacığı yazar, oyun okur. Çöpe dokunulmadıysa Gardi de yemez.
struct Meal {
    enum Step { Look, Eat, Done, No }; // daha bakıyor, boşaltıyor, boşaldı, olmadı
    std::atomic<int> step{Look};
    bool burped = false;               // oyun yazar; ana döngüde okunur
};

// Gardi kovayı kucaklar, çöpleri mideye indirir, son kalanı kafasına diker. Porsuk kafasını kovaya sokar, çıkaramaz. İkisi de
// şişer, geğirince iner (9-10 saniye)
std::unique_ptr<Playground::Activity> makeMeal(Playground* pg, std::shared_ptr<Meal> meal);
// Beliren belleğe koşar, koklar, hapşırır; o sırada text'i söyler (5 saniye)
std::unique_ptr<Playground::Activity> makeSniff(Playground* pg, int sticks, const QString& text);
