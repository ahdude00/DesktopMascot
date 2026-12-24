#include "Dreams.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

namespace Dreams {
namespace {

constexpr double kPi = 3.14159265358979323846;
const QColor kOutline(23, 34, 42);
const QColor kWood(0xC9, 0x8B, 0x5B);
const QColor kGreen(0x6A, 0xAA, 0x64);

enum Id { Sheep, Cursor, Wordle, Battery, Tests, Pizza, Moon, Bugs, Disco, Count };

QPainterPath roundRect(double x, double y, double w, double h, double r)
{
    QPainterPath p;
    p.addRoundedRect(QRectF(x, y, w, h), r, r);
    return p;
}

QPainterPath circle(QPointF c, double r)
{
    QPainterPath p;
    p.addEllipse(c, r, r);
    return p;
}

void fillStroke(QPainter& p, const QPainterPath& path, const QBrush& fill, double w = 2.5)
{
    p.fillPath(path, fill);
    QPen pen(kOutline, w);
    pen.setJoinStyle(Qt::RoundJoin);
    pen.setCapStyle(Qt::RoundCap);
    p.strokePath(path, pen);
}

void line(QPainter& p, QPointF a, QPointF b, const QColor& c, double w)
{
    QPen pen(c, w);
    pen.setCapStyle(Qt::RoundCap);
    p.setPen(pen);
    p.drawLine(a, b);
    p.setPen(Qt::NoPen);
}

void text(QPainter& p, QPointF c, const QString& s, int px, const QColor& col, bool bold = true,
          Qt::Alignment align = Qt::AlignCenter, const QString& family = {})
{
    QFont f = p.font();
    if (!family.isEmpty())
        f.setFamily(family);
    f.setPixelSize(px);
    f.setBold(bold);
    p.setFont(f);
    p.setPen(col);
    const QRectF r = align & Qt::AlignLeft ? QRectF(c.x(), c.y() - px, 400, 2 * px) : QRectF(c.x() - 200, c.y() - px, 400, 2 * px);
    p.drawText(r, align | Qt::AlignVCenter, s);
    p.setPen(Qt::NoPen);
}

// Sahneler her karede baştan çizildiği için "rastgele"lik sabit, tohumlu.
double hash01(int j, int salt)
{
    const double v = std::sin(j * 127.1 + salt * 311.7) * 43758.5453;
    return v - std::floor(v);
}

void drawBot(QPainter& p, Robot& bot, QPointF feet, double s, double walking = 0, double ph = 0, double lean = 0,
             double air = 0)
{
    bot.walking = walking;
    bot.walkPh = ph;
    bot.lean = lean;
    bot.air = air;
    bot.stretch = 0;
    if (std::abs(lean) > 5.5)
        bot.beast.turnTo = lean > 0 ? 1 : -1; // dört ayaklı, eğildiği yöne koşar
    bot.paint(p, feet, s);
}

void confetti(QPainter& p, double t)
{
    if (t < 0)
        return;
    static const QColor cols[] = {{0xFF, 0x5C, 0x8A}, {0xFF, 0xC8, 0x3D}, {0x4C, 0xC9, 0xF0},
                                  {0x7B, 0xE0, 0x7B}, {0xB3, 0x88, 0xFF}, {0xFF, 0x8C, 0x42}};
    for (int j = 0; j < 36; ++j) {
        const double x = -150 + hash01(j, 1) * 300 + std::sin(t * 3 + j) * 8;
        const double y = -105 - hash01(j, 4) * 40 + t * (55 + hash01(j, 2) * 70);
        if (y > 40)
            continue;
        p.save();
        p.translate(x, y);
        p.rotate(j * 40 + t * 260 * (hash01(j, 3) - .5));
        p.fillRect(QRectF(-3, -5, 6, 10), cols[j % 6]);
        p.restore();
    }
}

void ground(QPainter& p, const QColor& c)
{
    p.fillPath(roundRect(-220, 36, 440, 90, 10), c);
    line(p, {-220, 36}, {220, 36}, QColor(23, 34, 42, 90), 2);
}

// ------------------------------------------------------------------ 1. koyun sayma

void sheep(QPainter& p, QPointF feet, bool pink, double legPh)
{
    const QPointF c = feet + QPointF(0, -20);
    for (double dx : {-8.0, 8.0}) {
        const double swing = std::sin(legPh + (dx > 0 ? kPi : 0)) * 3;
        line(p, c + QPointF(dx, 8), c + QPointF(dx + swing, 19), QColor(0x3A, 0x3F, 0x47), 4);
    }
    QPainterPath body;
    const double puffs[][3] = {{-12, -3, 12}, {0, -8, 13}, {12, -3, 12}, {-6, 5, 11}, {8, 5, 11}};
    for (const auto& q : puffs)
        body = body.united(circle(c + QPointF(q[0], q[1]), q[2]));
    fillStroke(p, body, pink ? QColor(0xFF, 0xC4, 0xDD) : Qt::white);
    QPainterPath head;
    head.addEllipse(c + QPointF(21, -3), 8.5, 7.5);
    fillStroke(p, head, QColor(0x3A, 0x3F, 0x47), 2);
    p.setBrush(Qt::white);
    p.drawEllipse(c + QPointF(24, -5), 2, 2);
    p.setBrush(Qt::NoBrush);
}

void paintSheep(QPainter& p, double t)
{
    ground(p, QColor(0x9B, 0xD8, 0x86));
    for (double x : {-20.0, 20.0})
        fillStroke(p, roundRect(x - 5, -12, 10, 48, 3), kWood, 2);
    for (double y : {-4.0, 14.0})
        fillStroke(p, roundRect(-34, y, 68, 8, 3), kWood, 2);

    const double period = 1.15, travel = 2.6;
    for (int k = -3; k < 10; ++k) {
        const double u = (t - k * period) / travel;
        if (u < 0 || u > 1)
            continue;
        const double x = -190 + 380 * u;
        double y = 36 - std::abs(std::sin(u * 40)) * 2;
        if (std::abs(x) < 70)
            y = 36 - std::cos(x / 70 * kPi / 2) * 64; // çitin üstünden atlar
        sheep(p, {x, y}, k % 4 == 3, u * 40);
    }
    const int crossed = t < travel / 2 ? 0 : int((t - travel / 2) / period) + 1;
    text(p, {100, -66}, QStringLiteral("#%1").arg(41 + crossed), 26, kOutline);
}

// ------------------------------------------------------------------ 2. dev imleç

void paintCursor(QPainter& p, double t, Robot& bot)
{
    ground(p, QColor(0xE6, 0xEC, 0xF2));
    for (int i = 0; i < 7; ++i) { // akan zemin çizgileri
        const double x = std::fmod(i * 60 - t * 240, 420.0);
        const double xx = x < -210 ? x + 420 : x > 210 ? x - 420 : x;
        line(p, {xx, 46}, {xx + 22, 46}, QColor(23, 34, 42, 70), 3);
    }
    const QPointF g(60 + std::sin(t * 1.7) * 12, 36);
    for (int i = 0; i < 3; ++i) // hız çizgileri
        line(p, g + QPointF(-58 - i * 6, -70 + i * 22), g + QPointF(-34 - i * 6, -70 + i * 22), QColor(23, 34, 42, 80), 3);
    drawBot(p, bot, g, .42, 1, t * 19, 10);
    // Ter damlası
    const double d = std::fmod(t, .8) / .8;
    p.setOpacity(1 - d);
    fillStroke(p, circle(g + QPointF(-30 - d * 10, -88 + d * 14), 4), QColor(0x7F, 0xC8, 0xFF), 1.5);
    p.setOpacity(1);

    // Gardi'yi kovalayan, kızgın gözlü dev imleç
    p.save();
    p.translate(-62 + std::sin(t * 1.9 + 1) * 16, -46 + std::sin(t * 9) * 4);
    p.rotate(72);
    p.scale(1.45, 1.45);
    QPainterPath arrow;
    arrow.moveTo(0, 0);
    arrow.lineTo(0, 64);
    arrow.lineTo(15, 50);
    arrow.lineTo(26, 74);
    arrow.lineTo(38, 69);
    arrow.lineTo(27, 46);
    arrow.lineTo(46, 46);
    arrow.closeSubpath();
    fillStroke(p, arrow, Qt::white, 2.5);
    for (double ex : {10.0, 21.0}) {
        p.setBrush(kOutline);
        p.drawEllipse(QPointF(ex, 33), 3.2, 3.2);
    }
    line(p, {6, 26}, {14, 29}, kOutline, 2);
    line(p, {25, 29}, {32, 25}, kOutline, 2);
    p.restore();
}

// ------------------------------------------------------------------ 3. Wordle'ı ilk tahminde bilmek

void paintWordle(QPainter& p, double t)
{
    const QString word = QStringLiteral("GARDİ");
    const double size = 46, gap = 8, x0 = -(5 * size + 4 * gap) / 2;
    for (int i = 0; i < 5; ++i) {
        const double start = .9 + i * .45, dur = .4;
        const double f = std::clamp((t - start) / dur, 0.0, 1.0);
        const bool green = f >= .5;
        const double bounce = t > 3.6 ? std::max(0.0, std::sin((t - 3.6 - i * .08) * 9)) * 8 * std::exp(-(t - 3.6) * 1.5) : 0;
        p.save();
        p.translate(x0 + i * (size + gap) + size / 2, -34 - bounce);
        p.scale(1, std::max(.04, std::abs(std::cos(kPi * f))));
        const QPainterPath tile = roundRect(-size / 2, -size / 2, size, size, 5);
        if (green)
            fillStroke(p, tile, kGreen, 2.5);
        else
            fillStroke(p, tile, Qt::white, 2.5);
        if (t > .15 + i * .12)
            text(p, {0, 0}, word.at(i), 28, green ? Qt::white : kOutline);
        p.restore();
    }
    // Altında boş kalan tahmin satırları
    for (int r = 0; r < 2; ++r)
        for (int i = 0; i < 5; ++i)
            p.fillPath(roundRect(x0 + i * (size + gap) + 9, 4 + r * 18, size - 18, 12, 3), QColor(0xD3, 0xD6, 0xDA));
    text(p, {128, -76}, QStringLiteral("1/6"), 18, t > 3.4 ? kGreen : QColor(120, 130, 140));
    confetti(p, t - 3.6);
}

// ------------------------------------------------------------------ 4. sonsuz pil

void paintBattery(QPainter& p, double t, Robot& bot)
{
    ground(p, QColor(0xE9, 0xF7, 0xE4));
    const QPainterPath body = roundRect(-20, -52, 150, 72, 14);
    fillStroke(p, body, Qt::white, 3);
    fillStroke(p, roundRect(130, -30, 12, 28, 4), QColor(0xB8, 0xC2, 0xCC), 2.5);
    const double level = std::min(1.0, std::fmod(t, 2.4) / 1.6);
    QLinearGradient g(0, -44, 0, 12);
    g.setColorAt(0, QColor(0x8B, 0xF0, 0x7E));
    g.setColorAt(1, QColor(0x3F, 0xB9, 0x50));
    p.fillPath(roundRect(-12, -44, 134 * level, 56, 9), g);
    QPainterPath bolt;
    bolt.moveTo(62, -46);
    bolt.lineTo(40, -12);
    bolt.lineTo(56, -12);
    bolt.lineTo(46, 16);
    bolt.lineTo(72, -22);
    bolt.lineTo(56, -22);
    bolt.closeSubpath();
    fillStroke(p, bolt, QColor(0xFF, 0xD8, 0x3C), 2.5);
    const double pulse = 1 + std::sin(t * 6) * .08;
    p.save();
    p.translate(55, -76);
    p.scale(pulse, pulse);
    text(p, {0, 0}, QStringLiteral("%∞"), 26, QColor(0x2E, 0x9E, 0x44));
    p.restore();
    bot.beast.turnTo = 1;
    drawBot(p, bot, {-92, 36}, .42, 0, 0, std::sin(t * 3) * 5);
}

// ------------------------------------------------------------------ 5. bütün testler geçti

void paintTests(QPainter& p, double t)
{
    const QPainterPath win = roundRect(-142, -90, 284, 126, 10);
    fillStroke(p, win, QColor(0x1E, 0x26, 0x30), 3);
    p.save();
    p.setClipPath(win);
    p.fillRect(QRectF(-142, -90, 284, 18), QColor(0x2E, 0x3A, 0x47));
    p.restore();
    const QColor dots[] = {{0xFF, 0x5F, 0x57}, {0xFE, 0xBC, 0x2E}, {0x28, 0xC8, 0x40}};
    for (int i = 0; i < 3; ++i) {
        p.setBrush(dots[i]);
        p.drawEllipse(QPointF(-128 + i * 13, -81), 4, 4);
    }
    p.setBrush(Qt::NoBrush);

    struct Line {
        QString s;
        QColor c;
        double at;
    };
    const Line lines[] = {
        {QStringLiteral("$ derle && test"), QColor(0xC9, 0xD1, 0xD9), .4},
        {QStringLiteral("✔ 0 hata, 0 uyarı"), QColor(0x3F, 0xB9, 0x50), 1.9},
        {QStringLiteral("✔ 128/128 test geçti"), QColor(0x3F, 0xB9, 0x50), 2.6},
        {QStringLiteral("✔ Merge conflict yok"), QColor(0x3F, 0xB9, 0x50), 3.3},
        {QStringLiteral("🚀 Cuma 17:00, yayında!"), QColor(0xF0, 0xC5, 0x5E), 4.1},
    };
    double cursorX = -130, cursorY = -54;
    for (int i = 0; i < 5; ++i) {
        const Line& l = lines[i];
        if (t < l.at)
            break;
        // İlk satır harf harf yazılır, sonuçlar bir anda düşer.
        const int n = i == 0 ? std::min<int>(l.s.size(), int((t - l.at) * 14)) : int(l.s.size());
        const double y = -54 + i * 19;
        text(p, {-130, y}, l.s.left(n), 15, l.c, i > 0, Qt::AlignLeft, QStringLiteral("Consolas"));
        QFont f = p.font();
        cursorX = -130 + QFontMetricsF(f).horizontalAdvance(l.s.left(n)) + 3;
        cursorY = y;
    }
    if (std::fmod(t, .8) < .45)
        p.fillRect(QRectF(cursorX, cursorY - 7, 8, 14), QColor(0xC9, 0xD1, 0xD9));
    confetti(p, t - 4.5);
}

// ------------------------------------------------------------------ 6. pizza yağmuru

void slice(QPainter& p, QPointF c, double rot)
{
    p.save();
    p.translate(c);
    p.rotate(rot);
    QPainterPath s;
    s.moveTo(-14, -12);
    s.lineTo(14, -12);
    s.lineTo(0, 18);
    s.closeSubpath();
    fillStroke(p, s, QColor(0xFF, 0xC9, 0x4A), 2);
    fillStroke(p, roundRect(-16, -17, 32, 8, 4), QColor(0xD9, 0x89, 0x3B), 2);
    p.setBrush(QColor(0xD6, 0x3C, 0x2F));
    p.drawEllipse(QPointF(-4, -3), 3.6, 3.6);
    p.drawEllipse(QPointF(5, 1), 3, 3);
    p.drawEllipse(QPointF(0, 9), 2.4, 2.4);
    p.setBrush(Qt::NoBrush);
    p.restore();
}

void paintPizza(QPainter& p, double t, Robot& bot)
{
    p.fillRect(QRectF(-220, -120, 440, 160), QColor(0xFF, 0xF1, 0xD6));
    ground(p, QColor(0xF3, 0xD9, 0xA4));
    for (int j = 0; j < 10; ++j) {
        const double period = 1.6 + hash01(j, 7) * 1.1;
        const double u = std::fmod(t / period + hash01(j, 8), 1.0);
        slice(p, {-140 + j * 31 + hash01(j, 9) * 14, -115 + u * 165}, t * 120 * (hash01(j, 5) - .5) + j * 50);
    }
    drawBot(p, bot, {std::sin(t * 1.3) * 75, 36}, .42, .7, t * 12, std::cos(t * 1.3) * 7);
}

// ------------------------------------------------------------------ 7. Ay'da zıplamak

void paintMoon(QPainter& p, double t, Robot& bot)
{
    QLinearGradient sky(0, -110, 0, 40);
    sky.setColorAt(0, QColor(0x0E, 0x16, 0x36));
    sky.setColorAt(1, QColor(0x24, 0x33, 0x6B));
    p.fillRect(QRectF(-220, -120, 440, 170), sky);
    for (int j = 0; j < 16; ++j) {
        p.setOpacity(.45 + .55 * std::abs(std::sin(t * 2.4 + j * 1.7)));
        p.setBrush(Qt::white);
        p.drawEllipse(QPointF(-160 + hash01(j, 11) * 320, -100 + hash01(j, 12) * 110), 1.5 + hash01(j, 13) * 1.8,
                      1.5 + hash01(j, 13) * 1.8);
    }
    p.setOpacity(1);
    // Uzaktaki Dünya
    fillStroke(p, circle({-118, -62}, 15), QColor(0x3E, 0x8E, 0xDE), 2);
    p.fillPath(circle({-122, -66}, 6), QColor(0x5C, 0xC0, 0x6A));

    QPainterPath moon;
    moon.addEllipse(QPointF(0, 128), 240, 94);
    fillStroke(p, moon, QColor(0xC9, 0xCE, 0xD6), 3);
    const double craters[][4] = {{-70, 50, 16, 5}, {30, 58, 20, 6}, {110, 44, 11, 4}, {-140, 64, 12, 4}};
    for (const auto& c : craters) {
        p.setBrush(QColor(0xA9, 0xAF, 0xB9));
        p.drawEllipse(QPointF(c[0], c[1]), c[2], c[3]);
    }
    p.setBrush(Qt::NoBrush);

    // Ay'a dikilmiş bayrak
    line(p, {96, 38}, {96, -46}, QColor(0x8A, 0x93, 0x9E), 3);
    QPainterPath flag;
    const double w = 46, h = 30;
    flag.moveTo(96, -46);
    for (int i = 0; i <= 8; ++i)
        flag.lineTo(96 + w * i / 8, -46 + std::sin(t * 5 + i * .7) * 2.2);
    for (int i = 8; i >= 0; --i)
        flag.lineTo(96 + w * i / 8, -46 + h + std::sin(t * 5 + i * .7) * 2.2);
    flag.closeSubpath();
    fillStroke(p, flag, QColor(0xE3, 0x0A, 0x17), 2);
    const QPointF fc(112, -31 + std::sin(t * 5 + 2.2) * 2.2);
    p.fillPath(circle(fc, 8.5).subtracted(circle(fc + QPointF(2.6, 0), 7)), Qt::white);
    QPainterPath star;
    for (int i = 0; i < 10; ++i) {
        const double a = i * kPi / 5, r = i % 2 ? 1.6 : 4;
        const QPointF q = fc + QPointF(11, 0) + QPointF(std::cos(a) * r, std::sin(a) * r);
        i ? star.lineTo(q) : star.moveTo(q);
    }
    p.fillPath(star, Qt::white);

    const double hop = std::abs(std::sin(t * 1.5));
    drawBot(p, bot, {-30 + std::sin(t * .7) * 25, 38 - hop * 62}, .42, 0, 0, std::sin(t * 1.5) * 6, hop > .15 ? 1 : 0);
}

// ------------------------------------------------------------------ 8. böcek avı

void ladybug(QPainter& p, QPointF c, double legPh, bool squashed)
{
    if (squashed) {
        QPainterPath flat;
        flat.addEllipse(c + QPointF(0, -3), 17, 4);
        fillStroke(p, flat, QColor(0xE5, 0x39, 0x35), 2);
        return;
    }
    for (int i = -1; i <= 1; ++i)
        line(p, c + QPointF(i * 7, 0), c + QPointF(i * 7 + std::sin(legPh + i) * 3, 8), kOutline, 2);
    fillStroke(p, circle(c + QPointF(14, -6), 6), kOutline, 1);
    QPainterPath body;
    body.addEllipse(c + QPointF(0, -9), 15, 11);
    fillStroke(p, body, QColor(0xE5, 0x39, 0x35), 2.5);
    line(p, c + QPointF(0, -20), c + QPointF(0, 2), kOutline, 2);
    p.setBrush(kOutline);
    for (const QPointF d : {QPointF(-6, -13), QPointF(6, -5), QPointF(-6, -4), QPointF(6, -14)})
        p.drawEllipse(c + d, 2.6, 2.6);
    p.setBrush(Qt::NoBrush);
}

void paintBugs(QPainter& p, double t, Robot& bot)
{
    ground(p, QColor(0xDD, 0xEF, 0xD0));
    const double period = 1.5;
    const double f = std::fmod(t, period) / period;
    const int caught = int(t / period);
    // Böcek koşarak gelir, Gardi üstüne zıplayıp ezer: "fixed!"
    const bool squashed = f > .9;
    const double bx = squashed ? 52 : -170 + 222 * std::min(1.0, f / .9);
    ladybug(p, {bx, 36}, t * 30, squashed);
    for (int i = 0; i < std::min(caught, 4); ++i)
        ladybug(p, {-130 + i * 26.0, 36}, 0, true);
    const double j = f > .55 && f < .9 ? std::sin(kPi * (f - .55) / .35) : 0;
    drawBot(p, bot, {60, 36 - j * 48}, .42, 0, 0, 0, j > .1 ? 1 : 0);
    if (squashed) {
        text(p, {60, -82}, QStringLiteral("fixed! ✔"), 20, QColor(0x2E, 0x9E, 0x44));
        bot.squashImpulse(.3);
    }
    text(p, {-118, -76}, QStringLiteral("Bug: %1").arg(caught), 18, kOutline, true, Qt::AlignLeft);
}

// ------------------------------------------------------------------ 9. disko

void paintDisco(QPainter& p, double t, Robot& bot)
{
    p.fillRect(QRectF(-220, -120, 440, 170), QColor(0x2A, 0x16, 0x40));
    static const QColor spots[] = {{0xFF, 0x4F, 0xA3}, {0x4C, 0xC9, 0xF0}, {0xFF, 0xD2, 0x3F},
                                   {0x7B, 0xE0, 0x7B}, {0xB3, 0x88, 0xFF}, {0xFF, 0x8C, 0x42}};
    for (int j = 0; j < 6; ++j) {
        QColor c = spots[j];
        c.setAlphaF(.32f);
        p.setBrush(c);
        p.drawEllipse(QPointF(std::sin(t * 1.3 + j * 1.1) * 125, -28 + std::cos(t * 1.7 + j * 2) * 48), 30, 30);
    }
    p.setBrush(Qt::NoBrush);
    // Damalı, yanıp sönen pist
    for (int i = -6; i < 6; ++i) {
        QColor c = spots[(i + 6 + int(t * 4)) % 6];
        c.setAlphaF(.75f);
        p.fillRect(QRectF(i * 36, 36, 36, 30), c);
    }
    // Disko topu
    line(p, {-80, -120}, {-80, -80}, QColor(0xC9, 0xD1, 0xD9), 2);
    const QPointF bc(-80, -62);
    const QPainterPath ball = circle(bc, 19);
    QRadialGradient g(bc + QPointF(-6, -6), 24);
    g.setColorAt(0, Qt::white);
    g.setColorAt(1, QColor(0x8A, 0x93, 0x9E));
    fillStroke(p, ball, g, 2.5);
    p.save();
    p.setClipPath(ball);
    for (int i = -3; i <= 3; ++i) {
        line(p, bc + QPointF(-20, i * 6), bc + QPointF(20, i * 6), QColor(23, 34, 42, 70), 1);
        const double x = std::fmod(i * 7 + t * 14, 42.0) - 21;
        line(p, bc + QPointF(x, -20), bc + QPointF(x, 20), QColor(23, 34, 42, 70), 1);
    }
    p.restore();
    for (int j = 0; j < 3; ++j) { // nota
        const double u = std::fmod(t * .5 + j / 3.0, 1.0);
        p.setOpacity(1 - u);
        text(p, {-110 + j * 105 + std::sin(u * 9) * 10, 10 - u * 100}, j % 2 ? QStringLiteral("♫") : QStringLiteral("♪"), 24,
             spots[(j * 2) % 6]);
        p.setOpacity(1);
    }
    if (std::fmod(t, 2.4) < 1.2)
        bot.wave(.3);
    drawBot(p, bot, {35, 36 - std::abs(std::sin(t * 6)) * 6}, .42, .5, t * 12, std::sin(t * 6) * 14);
}

} // namespace

int count() { return Count; }

Mood mood(int id)
{
    switch (id) {
    case Cursor: return Mood::Surprised;
    case Battery: return Mood::Love;
    case Pizza:
    case Bugs:
    case Disco: return Mood::Laugh;
    default: return Mood::Happy;
    }
}

QString caption(int id)
{
    switch (id) {
    case Sheep: return QStringLiteral("Koyun sayıyorum… 🐑");
    case Cursor: return QStringLiteral("Dev imleç peşimde! 😱");
    case Wordle: return QStringLiteral("Wordle'ı ilk tahminde bildim!");
    case Battery: return QStringLiteral("Sonsuz pil… %∞ 🔋");
    case Tests: return QStringLiteral("Testler ilk seferde geçti! ✅");
    case Pizza: return QStringLiteral("Gökten pizza yağıyor! 🍕");
    case Moon: return QStringLiteral("Ay'da zıplıyorum! 🌙");
    case Bugs: return QStringLiteral("Bütün bug'ları yakaladım! 🐞");
    case Disco: return QStringLiteral("Disko gecesi! 🪩");
    default: return {};
    }
}

void paint(QPainter& p, int id, double t, Robot& bot)
{
    p.setPen(Qt::NoPen);
    switch (id) {
    case Sheep: paintSheep(p, t); break;
    case Cursor: paintCursor(p, t, bot); break;
    case Wordle: paintWordle(p, t); break;
    case Battery: paintBattery(p, t, bot); break;
    case Tests: paintTests(p, t); break;
    case Pizza: paintPizza(p, t, bot); break;
    case Moon: paintMoon(p, t, bot); break;
    case Bugs: paintBugs(p, t, bot); break;
    case Disco: paintDisco(p, t, bot); break;
    default: break;
    }
}

} // namespace Dreams
