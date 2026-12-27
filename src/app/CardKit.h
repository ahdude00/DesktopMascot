#pragma once

#include <QColor>
#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QString>

// Gardi'nin yanında açılan kartların ortak görünümü.
namespace CardKit {

inline const QColor kInk(0x17, 0x22, 0x2A), kDim(0x5C, 0x6B, 0x78), kOutline(0x25, 0x30, 0x3A);

inline QFont fontOf(int px, QFont::Weight w)
{
    QFont f(QStringLiteral("Segoe UI"));
    f.setPixelSize(px);
    f.setWeight(w);
    return f;
}

// Klasör ya da kâğıt
inline void paintIcon(QPainter& p, QPointF c, bool dir)
{
    QPainterPath a;
    if (dir) {
        a.moveTo(-11, 8);
        a.lineTo(-11, -8);
        a.lineTo(-3, -8);
        a.lineTo(0, -5);
        a.lineTo(11, -5);
        a.lineTo(11, 8);
    } else {
        a.moveTo(-8, 11);
        a.lineTo(-8, -11);
        a.lineTo(3, -11);
        a.lineTo(8, -6);
        a.lineTo(8, 11);
    }
    a.closeSubpath();
    a.translate(c);
    p.fillPath(a, dir ? QColor(0xFF, 0xD0, 0x5E) : QColor(0xF4, 0xF8, 0xFB));
    p.strokePath(a, QPen(kOutline, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (!dir)
        for (int i = 0; i < 3; ++i)
            p.fillRect(QRectF(c.x() - 4.5, c.y() - 3 + i * 4, i == 2 ? 5 : 9, 1.6), QColor(0x9A, 0xA7, 0xB3));
}

inline void paintBox(QPainter& p, const QRect& r)
{
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(r, Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath box;
    box.addRoundedRect(QRectF(r).adjusted(2, 2, -2, -2), 14, 14);
    p.fillPath(box, Qt::white);
    p.strokePath(box, QPen(kOutline, 2.5));
}

inline void paintClose(QPainter& p, const QRectF& r, bool hot)
{
    if (hot) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xE6, 0xEB, 0xF0));
        p.drawEllipse(r);
    }
    p.setPen(QPen(kDim, 2, Qt::SolidLine, Qt::RoundCap));
    const QPointF c = r.center();
    p.drawLine(c - QPointF(5, 5), c + QPointF(5, 5));
    p.drawLine(c - QPointF(5, -5), c + QPointF(5, -5));
}

} // namespace CardKit
