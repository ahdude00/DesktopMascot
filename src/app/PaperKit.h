#pragma once

#include "PlayStage.h"

#include <array>
#include <functional>

// Dosya oyunlarının ortak parçaları: kâğıtlar, yığın, dolap.
namespace PlayKit {

enum Paper { Picture, Text, Film, Music, Archive, Setup, Unknown };

inline const QColor kPaperInk(0x9A, 0xA7, 0xB3);
inline const QColor kTint[] = {QColor(0x6F, 0xB7, 0xE8), QColor(0x4B, 0x8B, 0xE0), QColor(0x8E, 0x6B, 0xD8), QColor(0xEF, 0x6F, 0x9B),
                        QColor(0xF2, 0xB1, 0x3C), QColor(0x4F, 0xB0, 0x7A), QColor(0x9A, 0xA7, 0xB3)};

// Köşesi kıvrık bir kâğıt, ortası (0,0), 30x38 birim; üstünde türünün resmi
inline void paintPaper(QPainter& p, Paper kind, double line = 2)
{
    QPainterPath page;
    page.moveTo(-15, -17);
    page.quadTo(-15, -19, -13, -19);
    page.lineTo(6, -19);
    page.lineTo(15, -10);
    page.lineTo(15, 17);
    page.quadTo(15, 19, 13, 19);
    page.lineTo(-13, 19);
    page.quadTo(-15, 19, -15, 17);
    page.closeSubpath();
    fillStroke(p, page, vgrad(-19, 19, Qt::white, QColor(0xE9, 0xEF, 0xF5)), line);
    QPainterPath fold;
    fold.moveTo(6, -19);
    fold.lineTo(6, -10);
    fold.lineTo(15, -10);
    fold.closeSubpath();
    fillStroke(p, fold, QColor(0xCF, 0xDB, 0xE6), line * .7);

    const QColor c = kTint[kind];
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    switch (kind) {
    case Picture: {
        p.fillPath(roundRect(-10, -6, 20, 18, 2), QColor(0xBF, 0xE4, 0xF8));
        p.setBrush(QColor(0xFF, 0xD2, 0x4A));
        p.drawEllipse(QPointF(-5, -1.5), 2.6, 2.6);
        QPainterPath hill;
        hill.moveTo(-10, 11);
        hill.lineTo(-2, 3);
        hill.lineTo(2, 7);
        hill.lineTo(6, 2);
        hill.lineTo(10, 8);
        hill.lineTo(10, 12);
        hill.lineTo(-10, 12);
        hill.closeSubpath();
        p.fillPath(hill, QColor(0x5D, 0xB0, 0x6B));
        break;
    }
    case Text:
        p.fillPath(roundRect(-10, -12, 11, 4, 1.5), c);
        for (int i = 0; i < 4; ++i)
            p.fillPath(roundRect(-10, -4 + i * 5, i == 3 ? 12 : 20, 2.2, 1), kPaperInk);
        break;
    case Film: {
        p.fillPath(roundRect(-10, -6, 20, 17, 3), c);
        QPainterPath play;
        play.moveTo(-3, -2);
        play.lineTo(5, 2.5);
        play.lineTo(-3, 7);
        play.closeSubpath();
        p.fillPath(play, Qt::white);
        break;
    }
    case Music:
        p.drawEllipse(QPointF(-5, 9), 3.6, 2.8);
        p.drawEllipse(QPointF(6, 7), 3.6, 2.8);
        p.strokePath([] {
            QPainterPath n;
            n.moveTo(-2, 9);
            n.lineTo(-2, -5);
            n.lineTo(9, -7);
            n.lineTo(9, 7);
            return n;
        }(), roundPen(c, 2.4));
        break;
    case Archive:
        p.fillPath(roundRect(-10, -5, 20, 17, 2.5), c);
        for (int i = 0; i < 4; ++i)
            p.fillRect(QRectF(i % 2 ? 0 : -3, -5 + i * 3, 3, 3), Qt::white);
        fillStroke(p, roundRect(-3, 7, 6, 4, 1), Qt::white, 1);
        break;
    case Setup:
        p.fillPath(roundRect(-2.6, -8, 5.2, 11, 1), c);
        {
            QPainterPath arrow;
            arrow.moveTo(-7.5, 1);
            arrow.lineTo(7.5, 1);
            arrow.lineTo(0, 8.5);
            arrow.closeSubpath();
            p.fillPath(arrow, c);
        }
        p.fillPath(roundRect(-9, 10.5, 18, 2.6, 1), c);
        break;
    case Unknown:
        for (int i = 0; i < 3; ++i)
            p.fillPath(roundRect(-10, -4 + i * 5, i == 2 ? 12 : 20, 2.2, 1), kPaperInk);
        break;
    }
}

// Havadan süzülen, yerde duran, kucağa ya da çukura uçan kâğıt. Birimler robotunkidir: yer 0, yukarısı eksi.
struct Sheet {
    enum class St { Fall, Lie, Fly, Held, Gone };
    QPointF p, from, to;
    Paper kind = Text;
    double rot = 0, rotFrom = 0, rotTo = 0, wait = 0, u = 0, sec = .4, arc = 60, sway = 0, shrink = 0;
    St st = St::Fall, then = St::Held;

    void fly(QPointF where, double turn, double seconds, double height, St after, double smaller = 0)
    {
        from = p;
        to = where;
        rotFrom = rot;
        rotTo = turn;
        u = 0;
        sec = seconds;
        arc = height;
        then = after;
        shrink = smaller;
        st = St::Fly;
    }
    // Yere ya da hedefe vardığı karede true
    bool step(double dt, double floor)
    {
        if (st == St::Fall) {
            if ((wait -= dt) > 0)
                return false;
            u += dt;
            p.ry() += 300 * dt;
            p.rx() += std::cos(u * 6 + sway) * 80 * dt;
            rot = std::sin(u * 6 + sway) * 34;
            if (p.y() < floor)
                return false;
            p.setY(floor);
            rot = rotTo;
            st = St::Lie;
            return true;
        }
        if (st != St::Fly)
            return false;
        u = std::min(1.0, u + dt / sec);
        const double k = smooth(u);
        p = from + (to - from) * k - QPointF(0, arc * std::sin(kPi * u));
        rot = lerp(rotFrom, rotTo, k);
        if (u < 1)
            return false;
        st = then;
        return true;
    }
    void paint(QPainter& painter) const
    {
        if (st == St::Gone || (st == St::Fall && wait > 0))
            return;
        painter.save();
        painter.translate(p);
        if (st == St::Lie) { // yerde yatık durur
            painter.scale(1, .42);
            painter.rotate(rot);
        } else {
            painter.rotate(rot);
        }
        const double s = st == St::Fly ? 1 - shrink * smooth(u) : 1;
        painter.scale(s, s);
        paintPaper(painter, kind);
        painter.restore();
    }
};

// Üst üste duran kâğıtların yandan görünüşü; en üsttekinin yeri (0, -4n)
inline void paintPile(QPainter& p, int n, double lean, double width = 44)
{
    for (int i = 0; i < n; ++i) {
        const double off = std::sin(i * 2.4) * 4 + lean * i;
        fillStroke(p, roundRect(-width / 2 + off, -4.6 * (i + 1), width, 5.6, 1.6), i % 2 ? QColor(0xF3, 0xF7, 0xFA) : QColor(Qt::white), 1.7);
        p.fillRect(QRectF(-width / 2 + off + 3, -4.6 * (i + 1) + 1.6, 5, 2.4), kTint[(i * 5 + 1) % 6]);
    }
}

// Üç çekmeceli dolap, dibinin ortası (0,0). open: çekmecelerin açıklığı 0..1; tag çekmecenin önüne, ortası (0,0),
// etiketini çizer.
inline constexpr double kDrawer = 37, kHigh = 134; // çekmecenin ve dolabın boyu
inline double slot(int k) { return -kHigh + 12 + k * (kDrawer + 2); }
inline void paintCabinet(QPainter& p, const std::array<double, 3>& open, const std::function<void(QPainter&, int)>& tag)
{
    const double w = 100;
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(15, 25, 35, 50));
    p.drawEllipse(QPointF(0, 0), w * .6, 5);
    for (int s : {-1, 1})
        fillStroke(p, roundRect(s * (w / 2 - 14) - 6, -8, 12, 9, 2), QColor(0x3B, 0x47, 0x52), 2.4);
    fillStroke(p, roundRect(-w / 2, -kHigh, w, kHigh - 5, 7), vgrad(-kHigh, 0, QColor(0x8F, 0xB9, 0xC9), QColor(0x5C, 0x8A, 0x9E)), 3);
    p.fillPath(roundRect(-w / 2 + 4, -kHigh + 3, w - 8, 4, 2), QColor(255, 255, 255, 110));
    for (int k = 0; k < 3; ++k) {
        const double y = slot(k), o = smooth(open[size_t(k)]);
        p.fillPath(roundRect(-w / 2 + 7, y, w - 14, kDrawer, 3), QColor(0x2E, 0x46, 0x52)); // çekmecenin içi
        if (o > .02) { // içindeki kâğıtların ucu
            p.save();
            p.setClipRect(QRectF(-w / 2 + 8, y - 14, w - 16, kDrawer));
            for (int i = 0; i < 5; ++i)
                fillStroke(p, roundRect(-36 + i * 15, y + 6 - 13 * o + (i * 7 % 5), 13, 24, 1.5), i % 2 ? QColor(0xF3, 0xF7, 0xFA) : QColor(Qt::white), 1.4);
            p.restore();
        }
        // Çekmece bize doğru açılır: önü büyür ve aşağı iner
        p.save();
        p.translate(0, y + kDrawer / 2 + 11 * o);
        p.scale(1 + .13 * o, 1 + .1 * o);
        fillStroke(p, roundRect(-w / 2 + 7, -kDrawer / 2, w - 14, kDrawer, 4), vgrad(-kDrawer / 2, kDrawer / 2, QColor(0xDF, 0xEE, 0xF3), QColor(0xA9, 0xC8, 0xD4)), 2.4);
        tag(p, k);
        fillStroke(p, roundRect(-13, 5, 26, 6, 3), QColor(0xFF, 0xB0, 0x2E), 1.8);
        p.restore();
    }
}

} // namespace PlayKit
