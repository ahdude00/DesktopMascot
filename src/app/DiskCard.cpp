#include "DiskCard.h"
#include "Util.h"
#include "WinSys.h"

#include <QFontMetricsF>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>

namespace {

constexpr double kW = 360, kPad = 14, kHead = 56, kRow = 46, kFoot = 10;
constexpr double kArm = .5;    // saniye; yeni açılmışken basılamaz
constexpr double kStay = 45;   // imleç üstünde değilken bu kadar durur
constexpr int kClose = 100;

const QColor kInk(0x17, 0x22, 0x2A), kDim(0x5C, 0x6B, 0x78), kOutline(0x25, 0x30, 0x3A);

QFont fontOf(int px, QFont::Weight w)
{
    QFont f(QStringLiteral("Segoe UI"));
    f.setPixelSize(px);
    f.setWeight(w);
    return f;
}

// Klasör ya da kâğıt
void paintIcon(QPainter& p, QPointF c, bool dir)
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

} // namespace

DiskCard::DiskCard()
    : QWidget(nullptr)
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool | Qt::NoDropShadowWindowHint
                   | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_NoSystemBackground);
    setMouseTracking(true);
    setWindowTitle(QStringLiteral("Gardi disk listesi"));
}

void DiskCard::present(const DiskScan::Found& found, qint64 free, QPointF feet, double S, const QRect& screen)
{
    m_found = found;
    m_free = free;
    m_seen.fill(false, found.top.size());
    m_hover = -1;
    m_age = m_leftT = 0;
    setFixedSize(int(kW), int(kHead + kRow * double(found.top.size()) + kFoot));
    const double right = feet.x() + 90 * S, x = right + width() > screen.right() - 6 ? feet.x() - 90 * S - width() : right;
    move(int(clampd(x, screen.left() + 6, screen.right() - 6 - width())),
         int(clampd(feet.y() - 60 * S - height(), screen.top() + 6, screen.bottom() - 6 - height())));
    show();
    raise();
    update();
}

void DiskCard::tick(double dt)
{
    if (!isVisible())
        return;
    m_age += dt;
    m_leftT = underMouse() ? 0 : m_leftT + dt;
    if (m_leftT > kStay || (m_age > kArm && WinSys::escapeDown()))
        hide();
}

QRectF DiskCard::rowRect(int i) const { return {7, kHead + i * kRow, kW - 14, kRow - 2}; }
QRectF DiskCard::closeRect() const { return {kW - 38, 8, 28, 28}; }

int DiskCard::spotAt(QPointF p) const
{
    if (closeRect().contains(p))
        return kClose;
    for (int i = 0; i < int(m_found.top.size()); ++i)
        if (rowRect(i).contains(p))
            return i;
    return -1;
}

void DiskCard::mouseMoveEvent(QMouseEvent* e)
{
    const int h = spotAt(e->position());
    if (h == m_hover)
        return;
    m_hover = h;
    setCursor(h >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
}

void DiskCard::leaveEvent(QEvent*)
{
    m_hover = -1;
    update();
}

void DiskCard::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton || m_age < kArm)
        return;
    const int i = spotAt(e->position());
    if (i == kClose) {
        hide();
    } else if (i >= 0) {
        m_seen[i] = true;
        update();
        if (onPick)
            onPick(m_found.top[i].path);
    }
}

void DiskCard::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(), Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath box;
    box.addRoundedRect(QRectF(rect()).adjusted(2, 2, -2, -2), 14, 14);
    p.fillPath(box, Qt::white);
    p.strokePath(box, QPen(kOutline, 2.5));

    p.setFont(fontOf(15, QFont::DemiBold));
    p.setPen(kInk);
    p.drawText(QRectF(kPad, 9, kW - 60, 20), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("En çok yer kaplayanlar"));
    p.setFont(fontOf(12, QFont::Normal));
    p.setPen(kDim);
    p.drawText(QRectF(kPad, 29, kW - 60, 17), Qt::AlignLeft | Qt::AlignVCenter,
               (m_free > 0 ? QStringLiteral("%1 boş yer kaldı. ").arg(DiskScan::sizeText(m_free)) : QString())
                   + (m_found.whole ? QStringLiteral("Tıkla, klasöründe göstereyim") : QStringLiteral("Hepsine bakamadım, bulduklarım:")));
    const QRectF x = closeRect();
    if (m_hover == kClose) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xE6, 0xEB, 0xF0));
        p.drawEllipse(x);
    }
    p.setPen(QPen(kDim, 2, Qt::SolidLine, Qt::RoundCap));
    const QPointF c = x.center();
    p.drawLine(c - QPointF(5, 5), c + QPointF(5, 5));
    p.drawLine(c - QPointF(5, -5), c + QPointF(5, -5));

    const qint64 most = m_found.top.isEmpty() ? 1 : std::max<qint64>(1, m_found.top.first().bytes);
    for (int i = 0; i < int(m_found.top.size()); ++i) {
        const DiskScan::Item& it = m_found.top[i];
        const QRectF r = rowRect(i);
        if (i == m_hover) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0xFF, 0xF1, 0xD6));
            p.drawRoundedRect(r, 9, 9);
        }
        paintIcon(p, {r.left() + 21, r.center().y() - 1}, it.dir);
        const double left = r.left() + 42, right = r.right() - 8;
        p.setFont(fontOf(13, QFont::DemiBold));
        const QString size = DiskScan::sizeText(it.bytes);
        const double sw = QFontMetricsF(p.font()).horizontalAdvance(size) + 10;
        p.setPen(kInk);
        p.drawText(QRectF(left, r.top() + 3, right - left, 18), Qt::AlignRight | Qt::AlignVCenter, size);
        p.setPen(m_seen[i] ? kDim : kInk);
        p.drawText(QRectF(left, r.top() + 3, right - left - sw, 18), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                   QFontMetricsF(p.font()).elidedText(it.name, Qt::ElideMiddle, right - left - sw));
        p.setFont(fontOf(11, QFont::Normal));
        p.setPen(kDim);
        p.drawText(QRectF(left, r.top() + 21, 120, 15), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetricsF(p.font()).elidedText(it.place, Qt::ElideRight, 118));
        const QRectF bar(left + 126, r.top() + 26, right - left - 126, 6);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xE6, 0xEB, 0xF0));
        p.drawRoundedRect(bar, 3, 3);
        p.setBrush(QColor(0xFF, 0xB0, 0x2E));
        p.drawRoundedRect(QRectF(bar.left(), bar.top(), std::max(6.0, bar.width() * double(it.bytes) / double(most)), 6), 3, 3);
    }
}
