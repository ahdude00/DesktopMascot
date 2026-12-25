#include "Arrange.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

namespace {
constexpr int kHeight = 330;
const QColor kInk(23, 34, 42);
}

Arrange::Arrange()
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setWindowTitle(QStringLiteral("Gardi süs yerleşimi"));
    setMouseTracking(true);
}

void Arrange::open(const QRect& area)
{
    m_area = area;
    m_held = m_hover = -1;
    const int h = std::min(kHeight, area.height());
    setGeometry(area.left(), area.bottom() + 1 - h, area.width(), h);
    show();
    raise();
    activateWindow(); // Esc çalışsın
}

void Arrange::finish()
{
    if (!isVisible())
        return;
    hide();
    if (done)
        done();
}

QRectF Arrange::frame(const Thing& t) const
{
    return {t.x - t.half - x(), height() - t.height - 4, 2 * t.half, t.height};
}

QRectF Arrange::okButton() const { return {width() / 2.0 + 58, 62, 96, 34}; }
QRectF Arrange::resetButton() const { return {width() / 2.0 - 154, 62, 200, 34}; }

int Arrange::at(QPointF p) const
{
    const QVector<Thing> all = things();
    int best = -1; // üst üste binenlerden küçüğü öndedir
    for (int i = 0; i < all.size(); ++i)
        if (frame(all[i]).contains(p) && (best < 0 || all[i].half < all[best].half))
            best = i;
    return best;
}

void Arrange::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    // Tamamen saydam piksel tıklamayı alttaki pencereye geçirir: belli belirsiz bir perde fareyi tutar
    QLinearGradient veil(0, 0, 0, height());
    veil.setColorAt(0, QColor(12, 22, 38, 3));
    veil.setColorAt(1, QColor(12, 22, 38, 90));
    p.fillRect(rect(), veil);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setRenderHint(QPainter::Antialiasing);

    const QVector<Thing> all = things();
    QFont f = font();
    f.setBold(true);
    f.setPixelSize(13);
    p.setFont(f);
    for (int i = 0; i < all.size(); ++i) {
        const QRectF r = frame(all[i]).adjusted(1, 1, -1, -1);
        const bool on = i == m_held || (m_held < 0 && i == m_hover);
        QPen pen(on ? QColor(0xFF, 0xC9, 0x3C) : QColor(255, 255, 255, 190), on ? 2.4 : 1.6, Qt::DashLine);
        p.setPen(pen);
        p.setBrush(QColor(255, 255, 255, on ? 34 : 12));
        p.drawRoundedRect(r, 10, 10);
        const QString label = QStringLiteral("↔ ") + all[i].name;
        const QRectF tag(r.center().x() - 44, r.top() - 24, 88, 20);
        p.setPen(Qt::NoPen);
        p.setBrush(on ? QColor(0xFF, 0xC9, 0x3C) : QColor(255, 255, 255, 230));
        p.drawRoundedRect(tag, 10, 10);
        p.setPen(kInk);
        p.drawText(tag, Qt::AlignCenter, label);
    }

    const QRectF card(width() / 2.0 - 250, 8, 500, 100);
    p.setPen(QPen(kInk, 2));
    p.setBrush(Qt::white);
    p.drawRoundedRect(card, 16, 16);
    f.setPixelSize(15);
    p.setFont(f);
    p.setPen(kInk);
    p.drawText(QRectF(card.left(), 16, card.width(), 22), Qt::AlignCenter, QStringLiteral("Süsleri tutup sağa sola sürükle"));
    f.setBold(false);
    f.setPixelSize(12);
    p.setFont(f);
    p.drawText(QRectF(card.left(), 38, card.width(), 18), Qt::AlignCenter, QStringLiteral("Ağacı çekince ev ve tabela da gelir"));
    f.setBold(true);
    f.setPixelSize(13);
    p.setFont(f);
    p.setBrush(QColor(0xE9, 0xEE, 0xF4));
    p.setPen(QPen(kInk, 1.6));
    p.drawRoundedRect(resetButton(), 12, 12);
    p.drawText(resetButton(), Qt::AlignCenter, QStringLiteral("Varsayılana dön"));
    p.setBrush(QColor(0x3F, 0xB9, 0x50));
    p.drawRoundedRect(okButton(), 12, 12);
    p.setPen(Qt::white);
    p.drawText(okButton(), Qt::AlignCenter, QStringLiteral("Tamam"));
}

void Arrange::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton)
        return;
    const QPointF p = e->position();
    if (okButton().contains(p)) {
        finish();
        return;
    }
    if (resetButton().contains(p)) {
        reset();
        update();
        return;
    }
    m_held = at(p);
    if (m_held >= 0)
        m_grab = things()[m_held].x - e->globalPosition().x();
    update();
}

void Arrange::mouseMoveEvent(QMouseEvent* e)
{
    if (m_held >= 0 && (e->buttons() & Qt::LeftButton)) {
        move(m_held, e->globalPosition().x() + m_grab);
        setCursor(Qt::ClosedHandCursor);
        update();
        return;
    }
    const int over = at(e->position());
    setCursor(over >= 0 ? Qt::OpenHandCursor
                        : okButton().contains(e->position()) || resetButton().contains(e->position()) ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (over != m_hover) {
        m_hover = over;
        update();
    }
}

void Arrange::mouseReleaseEvent(QMouseEvent*)
{
    m_held = -1;
    update();
}

void Arrange::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Escape || e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)
        finish();
}
