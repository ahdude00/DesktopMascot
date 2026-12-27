#include "PlanCard.h"
#include "CardKit.h"
#include "DiskScan.h"
#include "Util.h"

#include <QFontMetricsF>
#include <QGuiApplication>
#include <QLocale>
#include <QMouseEvent>
#include <QScreen>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

using namespace CardKit;
using Sorting::Way;

namespace {

constexpr double kW = 440, kPad = 14, kTabs = 64, kTab = 34, kHint = 104, kList = 128, kFoot = 58;
constexpr double kRow = 44, kFile = 20, kGap = 5; // klasör satırı, açılınca dosya satırı, son dosyanın altı
constexpr double kLeast = 88;                     // liste en az bu kadar görünür
constexpr double kMost = 6.4;                     // en çok bu kadar klasör; yarım satır devamı olduğunu gösterir
constexpr double kArm = .5;                       // saniye; yeni belirmişken basılamaz

const QColor kPanel(0xF1, 0xF4, 0xF7), kLine(0xDD, 0xE4, 0xEA), kFaint(0x9A, 0xA7, 0xB3), kAmber(0xFF, 0xB0, 0x2E), kGreen(0x2E, 0x9E, 0x5B);

QString number(int n)
{
    static const QLocale tr(QLocale::Turkish, QLocale::Turkey);
    return tr.toString(n);
}

QString nameOf(const QString& dir)
{
    QString d = dir;
    while (d.size() > 1 && d.endsWith(QLatin1Char('/')))
        d.chop(1);
    const QString name = d.mid(d.lastIndexOf(QLatin1Char('/')) + 1);
    return name.isEmpty() ? d : name;
}

void line(QPainter& p, const QRectF& r, const QString& text, Qt::Alignment a = Qt::AlignLeft, Qt::TextElideMode cut = Qt::ElideRight)
{
    p.drawText(r, int(a | Qt::AlignVCenter) | Qt::TextSingleLine, QFontMetricsF(p.font()).elidedText(text, cut, r.width()));
}

void button(QPainter& p, const QRectF& r, const QString& text, const QColor& fill, const QColor& ink, bool hot)
{
    p.setPen(Qt::NoPen);
    p.setBrush(hot ? fill.darker(110) : fill);
    p.drawRoundedRect(r, 9, 9);
    p.setPen(ink);
    p.drawText(r, Qt::AlignCenter, text);
}

} // namespace

PlanCard::PlanCard()
    : QWidget(nullptr)
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool | Qt::NoDropShadowWindowHint
                   | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_NoSystemBackground);
    setMouseTracking(true);
    setWindowTitle(QStringLiteral("Gardi düzenleme planı"));
}

QString PlanCard::tabText(Way w)
{
    switch (w) {
    case Way::Kind: return QStringLiteral("Türüne göre");
    case Way::Date: return QStringLiteral("Tarihine göre");
    case Way::Kin: return QStringLiteral("Birbirine ait");
    case Way::Copies: break;
    }
    return QStringLiteral("Kopyalar");
}

void PlanCard::present(const Sorting::Survey& s, QPointF feet, double S, const QRect& screen)
{
    if (s.ways.size() < Sorting::kWays)
        return;
    m_survey = s;
    m_open = true;
    m_held = false;
    m_hover = Nothing;
    m_drag = Drag::None;
    m_age = m_leftT = 0;

    // Boyu en kalabalık yola göre bir kez belirlenir: yol değiştirince kart oynamaz, düğmeler kaçmaz
    qsizetype most = 1;
    for (const Sorting::Proposal& w : s.ways)
        most = std::max(most, w.targets.size());
    const double room = screen.height() - 12 - kList - kFoot, want = std::max(3.0, std::min(double(most), kMost)) * kRow + 8;
    setFixedSize(int(std::min(kW, screen.width() - 12.0)), int(kList + std::max(kLeast, std::min(want, room)) + kFoot));
    choose(s.best);

    const double right = feet.x() + 90 * S, x = right + width() > screen.right() - 6 ? feet.x() - 90 * S - width() : right;
    move(int(clampd(x, screen.left() + 6, screen.right() - 6 - width())),
         int(clampd(feet.y() - 60 * S - height(), screen.top() + 6, screen.bottom() - 6 - height())));
    show();
    raise();
}

void PlanCard::close()
{
    m_open = false;
    m_drag = Drag::None;
    hide();
}

void PlanCard::setHeld(bool on)
{
    if (on == m_held)
        return;
    m_held = on;
    m_drag = Drag::None;
    if (!m_open)
        return;
    if (on) {
        hide();
        return;
    }
    m_age = 0;
    m_hover = Nothing;
    const QScreen* s = QGuiApplication::screenAt(geometry().center()); // bu arada ekran değişmiş olabilir
    const QRect a = (s ? s : QGuiApplication::primaryScreen())->availableGeometry();
    move(int(clampd(x(), a.left() + 6, std::max(a.left() + 6, a.right() - 6 - width()))),
         int(clampd(y(), a.top() + 6, std::max(a.top() + 6, a.bottom() - 6 - height()))));
    show();
    raise();
}

void PlanCard::tick(double dt)
{
    if (!isVisible())
        return;
    const bool armed = m_age >= kArm;
    m_age += dt;
    m_leftT = underMouse() ? 0 : m_leftT + dt;
    if (!armed && m_age >= kArm)
        update();
}

void PlanCard::choose(Way w)
{
    m_way = w;
    m_scroll = 0;
    m_unfolded.fill(false, now().targets.size());
    if (m_unfolded.size() == 1)
        m_unfolded[0] = true; // tek klasörse içi hemen görünsün
    layOut();
    update();
}

void PlanCard::layOut()
{
    m_top.clear();
    double y = 4;
    const QVector<Sorting::Target>& all = now().targets;
    for (qsizetype i = 0; i < all.size(); ++i) {
        m_top.append(y);
        y += kRow + (m_unfolded[i] ? kFile * double(all[i].files.size()) + kGap : 0);
    }
    m_top.append(y + 4);
    m_scroll = clampd(m_scroll, 0, maxScroll());
}

// ---------------------------------------------------------------- yerler

QRectF PlanCard::tabRect(int i) const
{
    const double gap = 6, w = (width() - 2 * kPad - 3 * gap) / 4;
    return {kPad + i * (w + gap), kTabs, w, kTab};
}
QRectF PlanCard::listRect() const { return {kPad, kList, width() - 2 * kPad, height() - kList - kFoot}; }
QRectF PlanCard::goRect() const { return {width() - kPad - 108, height() - 46.0, 108, 32}; }
QRectF PlanCard::cancelRect() const { return {width() - kPad - 108 - 8 - 92, height() - 46.0, 92, 32}; }
QRectF PlanCard::closeRect() const { return {width() - 38.0, 8, 28, 28}; }

QRectF PlanCard::rowRect(int i) const
{
    const QRectF l = listRect();
    return {l.left() + 4, l.top() + m_top[i] - m_scroll, l.width() - 8 - (maxScroll() > 0 ? 9 : 0), kRow - 2};
}

double PlanCard::maxScroll() const { return std::max(0.0, (m_top.isEmpty() ? 0 : m_top.last()) - listRect().height()); }

QRectF PlanCard::gripRect() const
{
    const double most = maxScroll();
    if (most <= 0)
        return {};
    const QRectF l = listRect();
    const double room = l.height() - 8, h = std::max(28.0, room * l.height() / (l.height() + most));
    return {l.right() - 9, l.top() + 4 + (room - h) * m_scroll / most, 5, h};
}

void PlanCard::scrollTo(double y)
{
    m_scroll = clampd(y, 0, maxScroll());
    update();
}

int PlanCard::spotAt(QPointF p) const
{
    if (closeRect().contains(p))
        return Close;
    if (goRect().contains(p))
        return Go;
    if (cancelRect().contains(p))
        return Cancel;
    for (int i = 0; i < Sorting::kWays; ++i)
        if (tabRect(i).contains(p))
            return m_survey.ways[i].moving > 0 ? Tab + i : int(Nothing);
    if (listRect().contains(p))
        for (int i = 0; i < int(now().targets.size()); ++i)
            if (rowRect(i).contains(p))
                return i;
    return Nothing;
}

// ---------------------------------------------------------------- fare

void PlanCard::mouseMoveEvent(QMouseEvent* e)
{
    if (m_drag == Drag::Card) {
        move((e->globalPosition() - m_dragOff).toPoint());
        return;
    }
    if (m_drag == Drag::Grip) {
        const double free = listRect().height() - 8 - gripRect().height();
        scrollTo((e->position().y() - m_dragOff.y() - listRect().top() - 4) / std::max(1.0, free) * maxScroll());
        return;
    }
    const int h = spotAt(e->position());
    if (h == m_hover)
        return;
    m_hover = h;
    setCursor(h != Nothing ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
}

void PlanCard::mouseReleaseEvent(QMouseEvent*) { m_drag = Drag::None; }

void PlanCard::leaveEvent(QEvent*)
{
    m_hover = Nothing;
    update();
}

void PlanCard::wheelEvent(QWheelEvent* e)
{
    scrollTo(m_scroll - e->angleDelta().y() / 120.0 * kRow);
    e->accept();
}

void PlanCard::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton || m_age < kArm)
        return;
    const QPointF p = e->position();
    const int i = spotAt(p);
    if (i == Close || i == Cancel) {
        close();
        if (onCancel)
            onCancel();
    } else if (i == Go) {
        close();
        if (onGo)
            onGo(m_way);
    } else if (i >= Tab) {
        if (Way(i - Tab) != m_way)
            choose(Way(i - Tab));
    } else if (i >= 0) {
        m_unfolded[i] = !m_unfolded[i];
        layOut();
        // Açılan klasörün ilk dosyaları görünsün
        const double seen = m_top[i] + kRow + std::min(4.0, double(now().targets[i].files.size())) * kFile;
        if (m_unfolded[i] && seen > m_scroll + listRect().height())
            scrollTo(std::min(m_top[i] - 4, seen - listRect().height()));
        update();
    } else if (const QRectF g = gripRect(); !g.isEmpty() && listRect().contains(p) && p.x() > g.left() - 6) {
        m_drag = Drag::Grip;
        m_dragOff = QPointF(0, g.contains(QPointF(g.center().x(), p.y())) ? p.y() - g.top() : g.height() / 2);
        mouseMoveEvent(e);
    } else if (p.y() < kTabs - 4) {
        m_drag = Drag::Card;
        m_dragOff = e->globalPosition() - QPointF(pos());
    }
}

// ---------------------------------------------------------------- yazılar ve çizim

QString PlanCard::headline() const
{
    const Sorting::Proposal& w = now();
    if (w.moving <= 0)
        return QStringLiteral("%1 dosya, hepsi yerinde").arg(number(m_survey.files));
    const QString how = w.moving >= m_survey.files ? QStringLiteral("%1 dosyanın hepsi").arg(number(m_survey.files))
                                                   : QStringLiteral("%1 dosyanın %2").arg(number(m_survey.files), withSuffix(w.moving, number(w.moving)));
    return how + (w.targets.size() == 1 ? QStringLiteral(", tek klasöre gitsin mi?") : QStringLiteral(", %1 klasöre gitsin mi?").arg(number(int(w.targets.size()))));
}

QString PlanCard::hint() const
{
    switch (m_way) {
    case Way::Kind: return QStringLiteral("Resimler, belgeler, videolar… her tür kendi klasörüne.");
    case Way::Date: return QStringLiteral("Fotoğraflar çekildiği güne, ötekiler dosyanın tarihine göre.");
    case Way::Kin: return QStringLiteral("Aynı işin parçaları bir arada: teklif_v1, teklif_v2, teklif_son…");
    case Way::Copies: break;
    }
    const QString size = DiskScan::sizeText(now().bytes);
    return m_survey.whole ? QStringLiteral("Asılları yerinde kalır. %1 bir araya toplanır, silinmez.").arg(size)
                          : QStringLiteral("Hepsine bakamadım, bulduklarım bunlar. %1 toplanır, silinmez.").arg(size);
}

void PlanCard::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    paintBox(p, rect());
    if (m_survey.ways.size() < Sorting::kWays)
        return;

    paintIcon(p, {kPad + 14, 30}, true);
    p.setFont(fontOf(15, QFont::DemiBold));
    p.setPen(kInk);
    line(p, {kPad + 36, 10, width() - kPad - 36 - 46, 20}, nameOf(m_survey.dir), Qt::AlignLeft, Qt::ElideMiddle);
    p.setFont(fontOf(13, QFont::Normal));
    p.setPen(kDim);
    line(p, {kPad + 36, 31, width() - 2 * kPad - 36, 18}, headline());
    paintClose(p, closeRect(), m_hover == Close);

    for (int i = 0; i < Sorting::kWays; ++i) {
        const QRectF r = tabRect(i);
        const bool on = Way(i) == m_way, can = m_survey.ways[i].moving > 0;
        p.setPen(on ? QPen(kAmber, 2) : QPen(Qt::NoPen));
        p.setBrush(on ? QColor(0xFF, 0xF1, 0xD6) : i + Tab == m_hover ? QColor(0xE3, 0xE9, 0xEE) : can ? kPanel : QColor(0xF8, 0xFA, 0xFB));
        p.drawRoundedRect(on ? r.adjusted(1, 1, -1, -1) : r, 9, 9);
        p.setFont(fontOf(12, on ? QFont::Bold : QFont::DemiBold));
        p.setPen(on ? kInk : can ? kDim : QColor(0xB3, 0xBD, 0xC6));
        line(p, r.adjusted(3, 0, -3, 0), tabText(Way(i)), Qt::AlignHCenter);
        if (Way(i) != m_survey.best || !can)
            continue;
        p.setFont(fontOf(10, QFont::Bold)); // Gardi'nin önerdiği
        const QString text = QStringLiteral("önerim");
        const double w = QFontMetricsF(p.font()).horizontalAdvance(text) + 12;
        const QRectF tag(r.right() - w - 5, r.top() - 8, w, 15);
        p.setPen(QPen(Qt::white, 1.5));
        p.setBrush(kAmber);
        p.drawRoundedRect(tag, 7.5, 7.5);
        p.setPen(kInk);
        p.drawText(tag, Qt::AlignCenter, text);
    }

    p.setFont(fontOf(12, QFont::Normal));
    p.setPen(kDim);
    line(p, {kPad + 2, kHint, width() - 2 * kPad - 4, 18}, hint());
    paintList(p);

    p.setFont(fontOf(12, QFont::Normal));
    p.setPen(kDim);
    const double left = cancelRect().left() - kPad - 8;
    line(p, {kPad + 2, height() - 47.0, left, 17}, QStringLiteral("Hiçbir şey silinmez."));
    line(p, {kPad + 2, height() - 31.0, left, 17}, QStringLiteral("Sonra geri alabilirsin."));
    p.setFont(fontOf(13, QFont::DemiBold));
    p.setOpacity(m_age < kArm ? .45 : 1);
    button(p, cancelRect(), QStringLiteral("Vazgeç"), QColor(0xE6, 0xEB, 0xF0), kInk, m_hover == Cancel);
    button(p, goRect(), QStringLiteral("Düzenle"), kGreen, Qt::white, m_hover == Go);
}

void PlanCard::paintList(QPainter& p) const
{
    const QRectF l = listRect();
    QPainterPath panel;
    panel.addRoundedRect(l, 9, 9);
    p.fillPath(panel, kPanel);
    p.save();
    p.setClipPath(panel);
    const QVector<Sorting::Target>& all = now().targets;
    for (int i = 0; i < int(all.size()); ++i) {
        const QRectF r = rowRect(i);
        const double end = l.top() + m_top[i + 1] - m_scroll;
        if (end < l.top() || r.top() > l.bottom())
            continue;
        const Sorting::Target& t = all[i];
        if (i == m_hover) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0xFF, 0xF1, 0xD6));
            p.drawRoundedRect(r, 8, 8);
        }
        const QPointF c(r.left() + 13, r.center().y()); // açılır oku
        p.setPen(QPen(kFaint, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(m_unfolded[i] ? QPolygonF{{c.x() - 4, c.y() - 2}, {c.x(), c.y() + 2.5}, {c.x() + 4, c.y() - 2}}
                                     : QPolygonF{{c.x() - 2, c.y() - 4}, {c.x() + 2.5, c.y()}, {c.x() - 2, c.y() + 4}});
        paintIcon(p, {r.left() + 37, r.center().y()}, true);

        const double left = r.left() + 57;
        p.setFont(fontOf(12, QFont::Normal));
        p.setPen(kDim);
        const QString unit = QStringLiteral(" dosya");
        const double uw = QFontMetricsF(p.font()).horizontalAdvance(unit);
        line(p, {r.right() - 8 - uw - 1, r.top() + 4, uw + 1, 18}, unit, Qt::AlignRight, Qt::ElideNone);
        p.setFont(fontOf(13, QFont::DemiBold));
        const QString count = number(int(t.files.size()));
        const double cw = QFontMetricsF(p.font()).horizontalAdvance(count);
        p.setPen(kInk);
        line(p, {r.right() - 8 - uw - cw - 1, r.top() + 4, cw + 1, 18}, count, Qt::AlignRight, Qt::ElideNone);
        double room = r.right() - 8 - uw - cw - 12 - left;
        const QString old = QStringLiteral("zaten var"); // yeni açılmayacak
        const double ow = t.exists ? QFontMetricsF(fontOf(11, QFont::Normal)).horizontalAdvance(old) + 14 : 0;
        const QString name = QFontMetricsF(p.font()).elidedText(t.folder, Qt::ElideMiddle, room - ow);
        const double nw = QFontMetricsF(p.font()).horizontalAdvance(name);
        p.drawText(QRectF(left, r.top() + 4, room, 18), int(Qt::AlignLeft | Qt::AlignVCenter) | Qt::TextSingleLine, name);
        p.setFont(fontOf(11, QFont::Normal));
        p.setPen(kDim);
        if (t.exists) {
            const QRectF tag(left + nw + 7, r.top() + 5.5, ow - 5, 15);
            p.setPen(QPen(kLine, 1));
            p.setBrush(Qt::white);
            p.drawRoundedRect(tag, 7.5, 7.5);
            p.setPen(kDim);
            p.drawText(tag, Qt::AlignCenter, old);
        }
        if (!m_unfolded[i]) {
            line(p, {left, r.top() + 22, r.right() - 8 - left, 16}, QStringList(t.files.mid(0, 8)).join(QStringLiteral(", ")));
            continue;
        }
        line(p, {left, r.top() + 22, r.right() - 8 - left, 16}, QStringLiteral("Buraya gidecekler:"));
        p.setFont(fontOf(12, QFont::Normal));
        const double y0 = l.top() + m_top[i] - m_scroll + kRow - 1;
        const int a = std::max(0, int((l.top() - y0) / kFile)), b = std::min(int(t.files.size()), int((l.bottom() - y0) / kFile) + 1);
        for (int f = a; f < b; ++f) { // binlerce dosyada da yalnızca görünenler
            const double y = y0 + f * kFile;
            p.setPen(Qt::NoPen);
            p.setBrush(kFaint);
            p.drawEllipse(QPointF(r.left() + 48, y + kFile / 2), 1.8, 1.8);
            p.setPen(kInk);
            line(p, {left, y, r.right() - 8 - left, kFile}, t.files[f], Qt::AlignLeft, Qt::ElideMiddle);
        }
    }
    p.restore();
    if (const QRectF g = gripRect(); !g.isEmpty()) {
        p.setPen(Qt::NoPen);
        p.setBrush(m_drag == Drag::Grip ? kDim : QColor(0xC3, 0xCC, 0xD4));
        p.drawRoundedRect(g, 2.5, 2.5);
    }
}
