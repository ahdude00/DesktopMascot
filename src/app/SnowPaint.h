#pragma once

#include <QImage>
#include <QPointF>
#include <QRectF>
#include <functional>

class QPainter;

// Karın görünüşü: hacimli kar örtüsü, taneler, kristaller, pencere kenarındaki ayaz, savrulan toz.
// Renk ve ışık ekrandaki yere bağlıdır; aynı parça yeniden boyanınca hep aynı çıkar.
namespace SnowPaint {

struct Drift {
    double x0, x1;                      // yatay sınırları
    std::function<double(double)> base; // karın oturduğu yüzeyin y'si
    std::function<double(double)> rise; // o noktadaki kalınlığı
    double lip = 3;                     // kenardan aşağı en çok bu kadar sarkar
    int seed = 1;
    double glitter = .003;              // ışıldayan tanelerin oranı
};
// clip: boyanacak yer (birikim koordinatlarında)
void drift(QPainter& p, const QRectF& clip, const Drift& d);

enum class Dot { Soft, Near }; // odaktaki tane, çok yakındaki bulanık tane
void dot(QPainter& p, QPointF at, double r, double alpha, Dot kind);
void streak(QPainter& p, QPointF at, QPointF along, double r, double alpha); // hızla savrulan tane
void crystal(QPainter& p, QPointF at, double r, double alpha, double turn, double squash, int design);
void glint(QPainter& p, QPointF at, double size, double alpha);
void puff(QPainter& p, QPointF at, double rx, double ry, double alpha);
void icicle(QPainter& p, QPointF top, double w, double len);
void frost(QPainter& p, const QRectF& window, const QRectF& clip, double k, int seed); // k: 0..1
inline constexpr double kFrostDepth = 34;

} // namespace SnowPaint
