#include "Ring.h"
#include "Util.h"

#include <QCursor>
#include <QFontMetricsF>
#include <QLineF>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kRadius = 106, kButton = 22; // piksel
constexpr double kStep = 34, kSpan = 204;     // iki düğme arası ve bütün yay en çok, derece
constexpr double kReach = kRadius + kButton + 22;
constexpr double kMaxAge = 12;  // saniye; hiç seçilmezse
constexpr double kFarFor = 1.2; // imleç bu kadar süre uzakta kalırsa
constexpr double kNew = .8, kAim = .25; // soruda: açıldıktan ve imleç düğmeye geldikten bu kadar sonra basılabilir

const QColor kOutline(0x25, 0x30, 0x3A);

double easeOutBack(double t)
{
    const double c1 = 1.70158, c3 = c1 + 1, u = t - 1;
    return 1 + c3 * u * u * u + c1 * u * u;
}

QPointF offset(int i, int n, double tilt)
{
    const double a = (tilt + (i - (n - 1) / 2.0) * std::min(kStep, kSpan / std::max(1, n - 1))) * kPi / 180;
    return {std::sin(a) * kRadius, -std::cos(a) * kRadius};
}

} // namespace

Ring::Ring()
    : QWidget(nullptr)
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool | Qt::NoDropShadowWindowHint
                   | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_NoSystemBackground);
    setMouseTracking(true);
    setWindowTitle(QStringLiteral("Gardi düğmeleri"));
    setFixedSize(int(2 * kReach), int(2 * kReach));
}

void Ring::open(const QList<Item>& items, double stay)
{
    m_items = items;
    m_stay = stay;
    ++m_serial;
    m_expired = false;
    m_open = !items.isEmpty();
    m_hover = -1;
    m_k = m_age = m_farT = m_shownT = m_hoverT = 0;
    if (m_open) {
        show();
        raise();
    }
    update();
}

void Ring::dismiss()
{
    m_open = false;
    m_hover = -1;
}

void Ring::follow(QPointF c, const QRect& screen, const QRectF& avoid)
{
    if (!isVisible())
        return;
    // Bütün düğmelerin ekrana sığdığı, yukarıya en yakın açı
    const QRectF in = QRectF(screen).adjusted(kButton + 4, kButton + 4, -kButton - 4, -kButton - 18);
    double best = 0, bestOut = 1e9;
    for (double t : {0., 12., -12., 25., -25., 50., -50., 75., -75., 100., -100., 130., -130., 180.}) {
        double out = 0;
        for (int i = 0; i < count(); ++i) {
            const QPointF p = c + offset(i, count(), t);
            out += std::max({0.0, in.left() - p.x(), p.x() - in.right()}) + std::max({0.0, in.top() - p.y(), p.y() - in.bottom()});
            const QRectF over = avoid.intersected(QRectF(p.x() - kButton - 4, p.y() - kButton - 4, 2 * kButton + 8, 2 * kButton + 20));
            if (!over.isEmpty())
                out += std::min(over.width(), over.height());
        }
        if (out < bestOut - .5) {
            bestOut = out;
            best = t;
        }
    }
    if (best != m_tilt) {
        m_tilt = best;
        update();
    }
    move(int(std::lround(c.x() - kReach)), int(std::lround(c.y() - kReach)));
}

void Ring::tick(double dt)
{
    if (!isVisible())
        return;
    const double k = m_open ? std::min(1.0, m_k + dt / .28) : std::max(0.0, m_k - dt / .12);
    if (k != m_k) {
        m_k = k;
        update();
    }
    if (!m_open) {
        if (m_k <= 0)
            hide();
        return;
    }
    m_age += dt;
    const QPointF center = QPointF(pos()) + QPointF(kReach, kReach);
    m_shownT += dt;
    m_hoverT += dt;
    m_farT = m_stay <= 0 && QLineF(QCursor::pos(), center).length() > kReach + 30 ? m_farT + dt : 0;
    if (m_farT > kFarFor || m_age > (m_stay > 0 ? m_stay : kMaxAge)) {
        m_expired = true;
        dismiss();
    }
}

QPointF Ring::buttonCenter(int i) const
{
    return QPointF(kReach, kReach) + offset(i, count(), m_tilt);
}

int Ring::buttonAt(QPointF p) const
{
    for (int i = 0; m_open && i < count(); ++i)
        if (QLineF(p, buttonCenter(i)).length() <= kButton + 3)
            return i;
    return -1;
}

void Ring::mouseMoveEvent(QMouseEvent* e)
{
    const int h = buttonAt(e->position());
    if (h >= 0)
        m_age = 0;
    if (h == m_hover)
        return;
    m_hover = h;
    m_hoverT = 0;
    setCursor(h >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
}

void Ring::leaveEvent(QEvent*)
{
    m_hover = -1;
    update();
}

void Ring::mousePressEvent(QMouseEvent* e)
{
    const int i = e->button() == Qt::LeftButton ? buttonAt(e->position()) : -1;
    if (m_stay > 0 && (m_shownT < kNew || (i >= 0 && (i != m_hover || m_hoverT < kAim))))
        return; // buna basmak istememiştir
    if (i < 0) {
        dismiss();
        return;
    }
    const Item item = m_items.at(i); // run() halkayı değiştirebilir
    if (!item.more)
        dismiss();
    if (item.run)
        item.run();
}

void Ring::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(), Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setRenderHint(QPainter::Antialiasing);

    const int n = count();
    for (int i = 0; i < n; ++i) {
        // Düğmeler Gardi'nin başından sırayla fırlar
        const double t = m_open ? clampd(m_k * 1.6 - i * .6 / std::max(1, n), 0, 1) : m_k;
        if (t <= 0)
            continue;
        const double e = easeOutBack(t);
        const QPointF c = QPointF(kReach, kReach) + (buttonCenter(i) - QPointF(kReach, kReach)) * e;
        const bool hot = i == m_hover;
        const double r = kButton * (hot ? 1.12 : 1);
        p.setOpacity(std::min(1.0, t * 1.5));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(15, 25, 35, 45));
        p.drawEllipse(c + QPointF(0, 2), r + 1, r + 1);
        p.setPen(QPen(kOutline, 2.4));
        p.setBrush(hot ? QColor(0xFF, 0xE2, 0xA8) : QColor(0xFF, 0xFF, 0xFF));
        p.drawEllipse(c, r, r);

        QFont icon(QStringLiteral("Segoe UI Emoji"));
        icon.setPixelSize(hot ? 22 : 20);
        icon.setBold(true);
        p.setFont(icon);
        p.setPen(kOutline);
        p.drawText(QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r), Qt::AlignCenter, m_items[i].icon);

        QFont text(QStringLiteral("Segoe UI"));
        text.setPixelSize(11);
        text.setWeight(QFont::DemiBold);
        const double w = QFontMetricsF(text).horizontalAdvance(m_items[i].label) + 12;
        const QRectF pill(c.x() - w / 2, c.y() + r - 5, w, 16);
        p.setPen(Qt::NoPen);
        p.setBrush(kOutline);
        p.drawRoundedRect(pill, 8, 8);
        p.setFont(text);
        p.setPen(Qt::white);
        p.drawText(pill, Qt::AlignCenter, m_items[i].label);
    }
}
