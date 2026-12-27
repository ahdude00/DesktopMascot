#pragma once

#include <QLineF>
#include <QPointF>
#include <QRandomGenerator>
#include <QString>
#include <algorithm>
#include <cmath>
#include <optional>

inline double rnd01() { return QRandomGenerator::global()->generateDouble(); }
inline double rnd(double a, double b) { return a + rnd01() * (b - a); }
inline double clampd(double v, double lo, double hi) { return std::max(lo, std::min(hi, v)); }

// Sayının iyelik ekli hâli: 3'ü, 20'si, 148'i, 1000'i
inline QString withSuffix(int n, const QString& written)
{
    static const char16_t* const ones[] = {u"ı", u"i", u"si", u"ü", u"ü", u"i", u"sı", u"si", u"i", u"u"};
    static const char16_t* const tens[] = {u"", u"u", u"si", u"u", u"ı", u"si", u"ı", u"i", u"i", u"ı"};
    const char16_t* const s = n == 0 || n % 10 ? ones[n % 10] : n % 100 ? tens[n % 100 / 10] : n % 1000 ? u"ü" : n % 1000000 ? u"i" : u"u";
    return written + QLatin1Char('\'') + QString::fromUtf16(s);
}
inline QString withSuffix(int n) { return withSuffix(n, QString::number(n)); }

// Okşama algısı: imleç tuşsuz olarak kafanın üstünde gezindikçe yol biriktirir. Hareket sürdükçe
// petting() doğrudur (gözlerini kısar); yeterince okşanınca move() bir kez true döner (tepki), sonra
// bir süre daha okşanmadan tekrar tepki vermez.
struct PetSense {
    static constexpr double kReact = 380;    // ilk tepki için gereken yol, robot birimi (~3 kafa boyu)
    static constexpr double kCooldown = 650; // sonraki tepki için ek yol

    double acc = 0, active = 0;
    std::optional<QPointF> last;

    bool petting() const { return active > 0; }
    bool move(QPointF global, double S)
    {
        const double d = last ? QLineF(global, *last).length() / S : 0;
        last = global;
        if (d < .5)
            return false;
        active = .45;
        acc += d;
        if (acc < kReact)
            return false;
        acc = -kCooldown;
        return true;
    }
    void leave() { last.reset(); }
    void tick(double dt)
    {
        active = std::max(0.0, active - dt);
        if (!petting())
            acc *= std::exp(-dt * .7);
    }
};
