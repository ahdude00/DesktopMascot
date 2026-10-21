#pragma once

#include <QLineF>
#include <QPointF>
#include <QRandomGenerator>
#include <algorithm>
#include <cmath>
#include <optional>

inline double rnd01() { return QRandomGenerator::global()->generateDouble(); }
inline double rnd(double a, double b) { return a + rnd01() * (b - a); }
inline double clampd(double v, double lo, double hi) { return std::max(lo, std::min(hi, v)); }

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
