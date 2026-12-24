#include "Bubble.h"
#include "Util.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <cmath>

namespace {
constexpr double kPadX = 12, kPadY = 7, kTail = 10, kMargin = 4, kMaxTextW = 240;

double easeOutBack(double t)
{
    const double c1 = 1.70158, c3 = c1 + 1;
    return 1 + c3 * std::pow(t - 1, 3) + c1 * std::pow(t - 1, 2);
}
} // namespace

Bubble::Bubble()
    : QWidget(nullptr)
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool | Qt::NoDropShadowWindowHint
                   | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    m_font = QFont(QStringLiteral("Segoe UI"));
    m_font.setPixelSize(15);
    m_font.setWeight(QFont::DemiBold);
}

void Bubble::say(const QString& text)
{
    const bool changed = text != m_text || !isVisible();
    m_text = text;
    const QFontMetricsF fm(m_font);
    m_textRect = fm.boundingRect(QRectF(0, 0, kMaxTextW, 1000), Qt::TextWordWrap, text);
    resize(int(std::ceil(m_textRect.width() + 2 * kPadX + 2 * kMargin)),
           int(std::ceil(m_textRect.height() + 2 * kPadY + 2 * kMargin + kTail)));
    if (changed)
        m_pop = 0;
    if (!isVisible()) {
        show();
        raise();
    }
    update();
}

void Bubble::hideBubble()
{
    m_text.clear();
    hide();
}

void Bubble::follow(QPointF feet, double S, const QRect& screen, bool left)
{
    if (!isVisible())
        return;
    // Balonun kuyruğu kafanın sağ üstünü gösterir; ekrana sığmazsa sola geçer.
    const double right = feet.x() + 64 * S, leftX = feet.x() - 64 * S - width();
    double y = feet.y() - 188 * S - height();
    const bool flip = left ? leftX >= screen.left() + 6 : right + width() > screen.right() - 6;
    double x = flip ? leftX : right;
    x = clampd(x, screen.left() + 6, screen.right() - 6 - width());
    y = clampd(y, screen.top() + 6, screen.bottom() - 6 - height());
    if (flip != m_flip) {
        m_flip = flip;
        update();
    }
    move(int(std::lround(x)), int(std::lround(y)));
}

void Bubble::tick(double dt)
{
    if (m_pop < 1 && isVisible()) {
        m_pop = std::min(1.0, m_pop + dt / .32);
        update();
    }
}

void Bubble::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(), Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setRenderHint(QPainter::Antialiasing);

    const QRectF box(kMargin, kMargin, width() - 2 * kMargin, height() - 2 * kMargin - kTail);
    const double s = easeOutBack(m_pop);
    const QPointF pivot = m_flip ? QPointF(box.right(), box.bottom() + kTail) : QPointF(box.left(), box.bottom() + kTail);
    p.translate(pivot);
    p.scale(s, s);
    p.translate(-pivot);
    p.setOpacity(clampd(m_pop * 3, 0, 1));

    QPainterPath path;
    path.addRoundedRect(box, 14, 14);
    QPainterPath tail;
    if (m_flip) {
        tail.moveTo(box.right() - 28, box.bottom() - 1);
        tail.lineTo(box.right() - 4, box.bottom() + kTail - 1);
        tail.lineTo(box.right() - 12, box.bottom() - 1);
    } else {
        tail.moveTo(box.left() + 12, box.bottom() - 1);
        tail.lineTo(box.left() + 4, box.bottom() + kTail - 1);
        tail.lineTo(box.left() + 28, box.bottom() - 1);
    }
    tail.closeSubpath();
    path = path.united(tail);

    p.fillPath(path, Qt::white);
    p.strokePath(path, QPen(QColor(0x25, 0x30, 0x3A), 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setFont(m_font);
    p.setPen(QColor(0x17, 0x22, 0x2A));
    p.drawText(box.adjusted(kPadX, kPadY, -kPadX, -kPadY), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignVCenter, m_text);
}
