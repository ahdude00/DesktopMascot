#pragma once

#include "Robot.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <algorithm>

// Robot'un ve karakterlerin ortak renkleri ve çizim araçları.
namespace Kit {

inline constexpr double kPi = 3.14159265358979323846;

inline const QColor kOutline(0x25, 0x30, 0x3A);
inline const QColor kJoint(0x3B, 0x47, 0x52);
inline const QColor kAccent(0xFF, 0xB0, 0x2E);
inline const QColor kAccentLo(0xE5, 0x8A, 0x00);
inline const RGB kBlush{255, 134, 174};
inline const RGB kLedOff{62, 98, 110};

inline QPainterPath roundRect(double x, double y, double w, double h, double r)
{
    r = std::max(0.0, std::min({r, w / 2, h / 2}));
    QPainterPath p;
    p.addRoundedRect(QRectF(x, y, w, h), r, r);
    return p;
}

inline QPainterPath heartPath(double cx, double cy, double s)
{
    QPainterPath p;
    p.moveTo(cx, cy + s * .9);
    p.cubicTo(cx - s * 1.6, cy - s * .1, cx - s * .9, cy - s * 1.3, cx, cy - s * .45);
    p.cubicTo(cx + s * .9, cy - s * 1.3, cx + s * 1.6, cy - s * .1, cx, cy + s * .9);
    p.closeSubpath();
    return p;
}

inline QPen roundPen(const QColor& c, double w)
{
    return QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
}

inline void fillStroke(QPainter& p, const QPainterPath& path, const QBrush& fill, double w = 3)
{
    p.fillPath(path, fill);
    p.strokePath(path, roundPen(kOutline, w));
}

inline QLinearGradient vgrad(double y0, double y1, const QColor& a, const QColor& b)
{
    QLinearGradient g(0, y0, 0, y1);
    g.setColorAt(0, a);
    g.setColorAt(1, b);
    return g;
}

// Ekran ışığı: Canvas'taki shadowBlur yerine şeklin etrafına geniş, saydam kalemlerle hale çizilir.
inline const double kHaloW[3] = {13, 8, 3.5};
inline const double kHaloA[3] = {.06, .11, .20};

inline void glowFill(QPainter& p, const QPainterPath& path, const RGB& col, double alpha)
{
    for (int i = 0; i < 3; ++i)
        p.strokePath(path, roundPen(col.toColor(kHaloA[i] * alpha), kHaloW[i]));
    const QRectF r = path.boundingRect();
    QLinearGradient g(0, r.top(), 0, r.bottom());
    g.setColorAt(0, mix(col, {255, 255, 255}, .42).toColor(alpha));
    g.setColorAt(.55, col.toColor(alpha));
    g.setColorAt(1, mix(col, {20, 60, 120}, .22).toColor(alpha));
    p.fillPath(path, g);
}

inline void glowStroke(QPainter& p, const QPainterPath& path, const RGB& col, double w, double alpha)
{
    for (int i = 0; i < 3; ++i)
        p.strokePath(path, roundPen(col.toColor(kHaloA[i] * alpha), w + kHaloW[i] - 1));
    p.strokePath(path, roundPen(col.toColor(alpha), w));
}

inline void radialGlow(QPainter& p, QPointF c, double r, const RGB& col, double alpha)
{
    if (alpha <= .01)
        return;
    QRadialGradient g(c, r);
    g.setColorAt(0, col.toColor(alpha));
    g.setColorAt(1, col.toColor(0));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawEllipse(c, r, r);
}

} // namespace Kit
