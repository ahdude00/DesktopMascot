#pragma once

#include "Music.h"
#include "Play.h"

#include <QString>
#include <memory>

// Çalan müziğe uyarak dans. Vuruşu huy besler, oyun okur; huy önce yıkılsa da sahnede kalan kopya geçerlidir.
struct Rhythm {
    Beat beat;
    bool over = false; // müzik bitti ya da üstüne başka ses bindi: toplansın
};
struct DanceCue {
    std::shared_ptr<Rhythm> rhythm;
    double sec = 30;
    bool calm = false; // vuruşu belirsiz: zıplamadan, yumuşak
    QString line;      // başlarken söyleyeceği; boş olabilir
};

std::unique_ptr<Playground::Activity> makeMusicDance(Playground* pg, const DanceCue& cue); // karakterine göre
std::unique_ptr<Playground::Activity> makeWeaselDance(Playground* pg, const DanceCue& cue); // AnimalPlay.cpp
