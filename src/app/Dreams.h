#pragma once

#include "Robot.h"

#include <QString>

class QPainter;

// Gardi'nin uykuda gördüğü komik rüyalar: rüya bulutunun içindeki küçük, döngülü sahneler.
// Sahne koordinatları bulutun ortasına göredir; sahne alanı yaklaşık x -150..150, y -92..36,
// zemin çizgisi y = 36.
namespace Dreams {

constexpr double kLength = 7.5; // bir rüyanın süresi, saniye

int count();
Mood mood(int id);      // rüyadaki minik Gardi'nin duygusu
QString caption(int id);
void paint(QPainter& p, int id, double t, Robot& bot);

} // namespace Dreams
