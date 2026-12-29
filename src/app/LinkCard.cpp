#include "LinkCard.h"
#include "CardKit.h"
#include "Reach.h"
#include "Util.h"

#include <QClipboard>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <algorithm>
#include <cmath>

using namespace CardKit;

namespace {

constexpr int kW = 400, kPad = 16, kHead = 64, kFoot = 58, kRow = 48, kMost = 5;
constexpr int kDigits = 6;
constexpr int kMap = 232; // ekran yeri sayfasındaki harita
constexpr double kArm = .35; // saniye; yeni belirmişken basılamaz
constexpr double kBye = 3.5; // "Eşleştik" yazısının süresi

const QColor kPanel(0xF1, 0xF4, 0xF7), kLine(0xDD, 0xE4, 0xEA), kAmber(0xFF, 0xB0, 0x2E), kGreen(0x2E, 0x9E, 0x5B), kRed(0xC9, 0x3A, 0x3A);

void line(QPainter& p, const QRectF& r, const QString& text, Qt::Alignment a = Qt::AlignLeft)
{
    p.drawText(r, int(a | Qt::AlignVCenter) | Qt::TextSingleLine, QFontMetricsF(p.font()).elidedText(text, Qt::ElideMiddle, r.width()));
}

void paintComputer(QPainter& p, QPointF c, const QColor& screen)
{
    p.setPen(QPen(kOutline, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(screen);
    p.drawRoundedRect(QRectF(c.x() - 11, c.y() - 10, 22, 15), 2.5, 2.5);
    p.setBrush(QColor(0xC3, 0xCF, 0xD9));
    p.drawRoundedRect(QRectF(c.x() - 14, c.y() + 6, 28, 4), 2, 2);
}

} // namespace

LinkCard::LinkCard()
    : QWidget(nullptr)
{
    // Kod yazılacağı için odak alabilir; ama açılırken kimsenin elinden almaz
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setWindowTitle(QStringLiteral("Gardi öbür bilgisayar"));
}

void LinkCard::place(QPointF feet, double S, const QRect& screen)
{
    m_feet = feet;
    m_S = S;
    m_screen = screen;
}

void LinkCard::open(Page page, int height)
{
    const bool fresh = !m_open;
    const int bottom = y() + this->height();
    m_page = page;
    m_age = 0;
    m_hover = Nothing;
    m_open = true;
    setFixedSize(std::min(kW, m_screen.width() - 12), height);
    if (fresh) {
        const double right = m_feet.x() + 90 * m_S, x = right + width() > m_screen.right() - 6 ? m_feet.x() - 90 * m_S - width() : right;
        move(int(clampd(x, m_screen.left() + 6, m_screen.right() - 6 - width())),
             int(clampd(m_feet.y() - 60 * m_S - height, m_screen.top() + 6, m_screen.bottom() - 6 - height)));
    } else { // sayfa değişince altı yerinde kalır
        move(x(), int(clampd(bottom - height, m_screen.top() + 6, m_screen.bottom() - 6 - height)));
    }
    if (!m_held) {
        show();
        raise();
    }
    update();
}

void LinkCard::showHome(const QString& name, const QString& state, const QList<Row>& rows, bool more)
{
    if (m_open && m_page == Page::Home && m_title == name && m_text == state && m_rows == rows && m_more == more)
        return;
    const bool same = m_open && m_page == Page::Home && m_title == name && m_rows.size() == rows.size();
    const int hover = m_hover;
    const double age = m_age;
    m_title = name;
    m_text = state;
    m_rows = rows;
    m_more = more;
    open(Page::Home, kHead + int(m_rows.size()) * kRow + 14 + kFoot);
    if (same) { // yalnızca tazelendi: imlecin altındaki satır basılabilir kalsın
        m_hover = hover;
        m_age = age;
    }
}

void LinkCard::showSearch()
{
    m_rows.clear();
    m_wide = false;
    m_title = QStringLiteral("Öbür bilgisayarı arıyorum");
    open(Page::Search, kHead + 3 * kRow + 20 + kFoot);
}

void LinkCard::setFound(const QList<Row>& rows)
{
    if (m_page != Page::Search || !m_open)
        return;
    const QList<Row> now = rows.mid(0, kMost);
    if (now == m_rows)
        return;
    m_rows = now;
    const int hover = m_hover;
    const double age = m_age;
    open(Page::Search, kHead + std::max<int>(3, int(m_rows.size())) * kRow + 20 + kFoot);
    m_age = age;
    m_hover = hover;
}

void LinkCard::setWide(bool on)
{
    m_wide = on;
    update();
}

void LinkCard::showCode(const QString& name, const QString& trouble)
{
    m_title = name;
    m_trouble = trouble;
    m_code.clear();
    open(Page::Code, 212);
    activateWindow(); // az önce bu karta tıkladın: yazdıkların buraya gelsin
    setFocus();
}

void LinkCard::showBusy(const QString& text)
{
    m_text = text;
    open(Page::Busy, 212);
}

void LinkCard::showDone(const QString& text)
{
    m_text = text;
    open(Page::Done, 212);
}

void LinkCard::showWhere(const QString& what, const QList<Row>& rows, bool canSort)
{
    m_title = what;
    m_rows = rows.mid(0, kMost);
    m_canSort = canSort;
    open(Page::Where, kHead + int(m_rows.size()) * kRow + 14 + kFoot);
}

void LinkCard::showPlace(const QString& name, const QList<QRect>& mine, const QRect& other)
{
    m_title = name;
    m_mine = mine;
    m_other = other;
    m_carried.reset();
    open(Page::Place, kHead + kMap + 30 + kFoot);
}

void LinkCard::close()
{
    m_open = m_drag = false;
    m_carried.reset();
    m_code.clear();
    hide();
}

void LinkCard::dismiss()
{
    close();
    if (m_page == Page::Place && onPlaceDone)
        return onPlaceDone();
    if (onClose)
        onClose();
}

void LinkCard::setHeld(bool on)
{
    if (on == m_held)
        return;
    m_held = on;
    m_drag = false;
    m_carried.reset();
    if (!m_open)
        return;
    m_age = 0;
    setVisible(!on);
}

void LinkCard::tick(double dt)
{
    if (!isVisible())
        return;
    m_age += dt;
    if (m_page == Page::Done && m_age > kBye && !underMouse())
        close();
    else if (m_page != Page::Where && m_page != Page::Place && m_page != Page::Home)
        update(); // arama noktaları, imleç
}

// ---------------------------------------------------------------- yerler

QRectF LinkCard::rowRect(int i) const { return {double(kPad), kHead + 6.0 + i * kRow, width() - 2.0 * kPad, kRow - 6.0}; }
QRectF LinkCard::closeRect() const { return {width() - 38.0, 10, 28, 28}; }
QRectF LinkCard::leftRect() const { return {double(kPad), height() - 46.0, 168, 32}; }
QRectF LinkCard::rightRect() const { return {width() - kPad - 168.0, height() - 46.0, 168, 32}; }
QRectF LinkCard::boxRect(int i) const
{
    constexpr double w = 40, gap = 8, middle = 14; // üçer üçer: öbür ekranda da öyle yazıyor
    const double all = kDigits * w + (kDigits - 1) * gap + middle;
    return {(width() - all) / 2 + i * (w + gap) + (i >= kDigits / 2 ? middle : 0), 92, w, 50};
}

QString LinkCard::leftText() const
{
    switch (m_page) {
    case Page::Home: return QStringLiteral("Bilgisayar ekle");
    case Page::Search: return QStringLiteral("Karşılayıcı'yı göster");
    case Page::Where: return m_canSort ? QStringLiteral("Klasörü düzenle") : QString();
    default: return {};
    }
}
QString LinkCard::rightText() const
{
    if (m_page == Page::Home)
        return m_more ? QStringLiteral("Öbür bilgisayar  ›") : QString();
    if (m_page == Page::Search)
        return m_wide ? QString() : QStringLiteral("Bütün ağlarda ara");
    return m_page == Page::Where ? QStringLiteral("Vazgeç") : m_page == Page::Place ? QStringLiteral("Tamam") : QString();
}

// Kendi ekranlarının çevresinde dört yana da birer ekranlık yer: sürüklerken ölçek değişmez
QRectF LinkCard::onMap(const QRectF& r) const
{
    QRect all;
    for (const QRect& m : m_mine)
        all |= m;
    const QRectF world = QRectF(all).adjusted(-m_other.width(), -m_other.height(), m_other.width(), m_other.height());
    const QRectF map(kPad, kHead, width() - 2.0 * kPad, kMap);
    const double k = std::min((map.width() - 12) / std::max(1.0, world.width()), (map.height() - 12) / std::max(1.0, world.height()));
    return {map.center() + (r.topLeft() - world.center()) * k, r.size() * k};
}

QRect LinkCard::snapped(const QRectF& r) const
{
    std::vector<gardi::Box> mine;
    for (const QRect& m : m_mine)
        mine.push_back({m.left(), m.top(), m.left() + m.width(), m.top() + m.height()});
    const QRect at(r.topLeft().toPoint(), m_other.size());
    const gardi::Box b = gardi::Desk(std::move(mine)).snap({at.left(), at.top(), at.left() + at.width(), at.top() + at.height()});
    return {b.l, b.t, b.r - b.l, b.b - b.t};
}

int LinkCard::spotAt(QPointF p) const
{
    if (closeRect().contains(p))
        return Close;
    if (!leftText().isEmpty() && leftRect().contains(p))
        return Left;
    if (!rightText().isEmpty() && rightRect().contains(p))
        return Right;
    if (m_page == Page::Search || m_page == Page::Where || m_page == Page::Home)
        for (int i = 0; i < int(m_rows.size()); ++i)
            if (m_rows[i].enabled && rowRect(i).contains(p))
                return i;
    return Nothing;
}

// ---------------------------------------------------------------- fare ve klavye

void LinkCard::mouseReleaseEvent(QMouseEvent*)
{
    m_drag = false;
    if (!m_carried)
        return;
    m_other = snapped(*m_carried);
    m_carried.reset();
    update();
    if (onPlaced)
        onPlaced(m_other);
}

void LinkCard::mouseMoveEvent(QMouseEvent* e)
{
    if (m_carried) {
        const double k = onMap(m_other).width() / std::max(1, m_other.width());
        m_carried->moveTopLeft(QPointF(m_other.topLeft()) + (e->position() - m_grab) / k);
        update();
        return;
    }
    if (m_drag) {
        move((e->globalPosition() - m_dragOff).toPoint());
        return;
    }
    const int h = spotAt(e->position());
    if (m_page == Page::Place && h == Nothing)
        setCursor(onMap(m_other).contains(e->position()) ? Qt::OpenHandCursor : Qt::ArrowCursor);
    if (h == m_hover)
        return;
    m_hover = h;
    setCursor(h != Nothing ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
}

void LinkCard::leaveEvent(QEvent*)
{
    m_hover = Nothing;
    update();
}

void LinkCard::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton || m_age < kArm)
        return;
    const int i = spotAt(e->position());
    const auto call = [](const auto& f, auto... a) {
        if (f)
            f(a...);
    };
    if (i == Close || (i == Right && (m_page == Page::Where || m_page == Page::Place))) {
        dismiss();
    } else if (m_page == Page::Home && i != Nothing) {
        if (i == Left)
            call(onAdd);
        else if (i == Right)
            call(onNext);
        else
            call(onChoice, i);
    } else if (i == Left && m_page == Page::Search) {
        call(onGreeter);
    } else if (i == Right) {
        call(onWide);
    } else if (i == Left) {
        close();
        call(onWhere, -1);
    } else if (i >= 0 && m_page == Page::Search) {
        call(onPick, i);
    } else if (i >= 0) {
        close();
        call(onWhere, i);
    } else if (m_page == Page::Place && onMap(m_other).contains(e->position())) {
        m_carried = QRectF(m_other);
        m_grab = e->position();
        setCursor(Qt::ClosedHandCursor);
        update();
    } else if (e->position().y() < kHead) {
        m_drag = true;
        m_dragOff = e->globalPosition() - QPointF(pos());
    } else if (m_page == Page::Code) {
        activateWindow();
        setFocus();
    }
}

void LinkCard::type(const QString& text)
{
    if (m_page != Page::Code)
        return;
    for (const QChar c : text)
        if (c >= QLatin1Char('0') && c <= QLatin1Char('9') && m_code.size() < kDigits)
            m_code += c;
    m_trouble.clear();
    update();
    if (m_code.size() == kDigits && onCode)
        onCode(QString(m_code));
}

void LinkCard::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Escape)
        dismiss();
    else if (e->matches(QKeySequence::Paste))
        type(QGuiApplication::clipboard()->text().left(64));
    else if (e->key() == Qt::Key_Backspace && m_page == Page::Code) {
        m_code.chop(1);
        update();
    } else
        type(e->text());
}

// ---------------------------------------------------------------- çizim

void LinkCard::paintPlace(QPainter& p) const
{
    const QRectF map(kPad, kHead, width() - 2.0 * kPad, kMap);
    p.setPen(Qt::NoPen);
    p.setBrush(kPanel);
    p.drawRoundedRect(map, 10, 10);
    const auto screen = [&](const QRectF& r, const QColor& c, const QString& text) {
        p.setPen(QPen(kOutline, 1.8));
        p.setBrush(c);
        p.drawRoundedRect(r.adjusted(1.5, 1.5, -1.5, -1.5), 4, 4);
        p.setFont(fontOf(12, QFont::DemiBold));
        p.setPen(kInk);
        const QRectF in = r.adjusted(5, 2, -5, -2);
        const QFontMetricsF fm(p.font());
        if (fm.boundingRect(in, Qt::TextWordWrap, text).height() <= in.height() && fm.horizontalAdvance(text) <= in.width() * 1.9 && text.contains(QLatin1Char(' ')))
            p.drawText(in, Qt::AlignCenter | Qt::TextWordWrap, text);
        else
            line(p, in, text, Qt::AlignHCenter);
    };
    for (int i = 0; i < int(m_mine.size()); ++i)
        screen(onMap(m_mine[i]), QColor(0x9F, 0xD8, 0xF5), m_mine.size() > 1 ? QStringLiteral("Bu %1").arg(i + 1) : QStringLiteral("Bu bilgisayar"));
    const QRect to = m_carried ? snapped(*m_carried) : m_other;
    if (m_carried) { // bırakınca duracağı yer
        p.setPen(QPen(kAmber, 2, Qt::DashLine));
        p.setBrush(QColor(0xFF, 0xF1, 0xD6));
        p.drawRoundedRect(onMap(to).adjusted(1.5, 1.5, -1.5, -1.5), 4, 4);
        p.setOpacity(.8);
        screen(onMap(*m_carried), kAmber, m_title);
        p.setOpacity(1);
    } else {
        screen(onMap(to), kAmber, m_title);
    }
    // Farenin geçeceği yer: iki ekranın değdiği kenar
    p.setPen(QPen(kGreen, 5, Qt::SolidLine, Qt::RoundCap));
    for (const QRect& m : m_mine) {
        const int l = std::max(m.left(), to.left()), r = std::min(m.left() + m.width(), to.left() + to.width());
        const int t = std::max(m.top(), to.top()), b = std::min(m.top() + m.height(), to.top() + to.height());
        if ((l == r && b > t) || (t == b && r > l)) {
            const QRectF e = onMap(QRectF(l, t, r - l, b - t));
            const QPointF in = l == r ? QPointF(0, 4) : QPointF(4, 0);
            p.drawLine(e.topLeft() + in, e.bottomRight() - in);
        }
    }
}

void LinkCard::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    paintBox(p, rect());
    const bool list = m_page == Page::Search || m_page == Page::Where || m_page == Page::Home;
    paintComputer(p, {kPad + 14.0, 30}, m_page == Page::Done ? QColor(0xA9, 0xE3, 0xBF) : QColor(0x9F, 0xD8, 0xF5));
    p.setFont(fontOf(15, QFont::DemiBold));
    p.setPen(kInk);
    const QRectF head(kPad + 38, 12, width() - kPad - 38 - 46, 20), sub(kPad + 38, 33, width() - 2 * kPad - 38, 18);
    const auto small = [&] {
        p.setFont(fontOf(13, QFont::Normal));
        p.setPen(kDim);
    };
    const QString dots = QString(1 + int(m_age * 2.5) % 3, QLatin1Char('.'));

    switch (m_page) {
    case Page::Search:
        line(p, head, m_rows.isEmpty() ? m_title : QStringLiteral("Hangisi?"));
        small();
        line(p, sub, (m_wide ? QStringLiteral("Bütün ağlara soruyorum") : QStringLiteral("Kabloya bakıyorum")) + dots);
        if (m_rows.isEmpty()) {
            p.setPen(kInk);
            p.drawText(QRectF(kPad, kHead + 8, width() - 2 * kPad, 3 * kRow - 4), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap,
                       QStringLiteral("Öbür bilgisayarda Karşılayıcı'yı aç ve kabloyu tak. Bende bir kopyası var: aşağıdan göster de, bir belleğe "
                                      "kopyalayıp orada çift tıkla.\n\nOrada bir kod çıkınca bilgisayarın burada görünecek."));
        }
        break;
    case Page::Home:
        line(p, head, m_title);
        small();
        line(p, sub, m_text);
        break;
    case Page::Where:
        line(p, head, m_title);
        small();
        line(p, sub, m_canSort ? QStringLiteral("Götüreyim mi, düzenleyeyim mi?") : QStringLiteral("Hangi bilgisayara götüreyim?"));
        break;
    case Page::Place:
        line(p, head, QStringLiteral("%1 nerede duruyor?").arg(m_title));
        small();
        line(p, sub, QStringLiteral("Sarı ekranı masandaki yerine sürükle"));
        paintPlace(p);
        small();
        p.drawText(QRectF(kPad, kHead + kMap + 6, width() - 2 * kPad, 18), Qt::AlignCenter, QStringLiteral("Fare yeşil çizgiden geçer"));
        break;
    case Page::Code: {
        line(p, head, m_title);
        small();
        line(p, sub, QStringLiteral("Öbür ekrandaki kodu yaz"));
        for (int i = 0; i < kDigits; ++i) {
            const bool here = i == int(m_code.size()) && isActiveWindow();
            p.setPen(QPen(here ? kAmber : kLine, here ? 2.4 : 1.6));
            p.setBrush(kPanel);
            p.drawRoundedRect(boxRect(i), 9, 9);
            if (i < m_code.size()) {
                p.setFont(fontOf(26, QFont::DemiBold));
                p.setPen(kInk);
                p.drawText(boxRect(i), Qt::AlignCenter, m_code.mid(i, 1));
            } else if (here && std::fmod(m_age, 1.0) < .55) {
                p.setPen(QPen(kInk, 2));
                p.drawLine(boxRect(i).center() - QPointF(0, 11), boxRect(i).center() + QPointF(0, 11));
            }
        }
        const bool idle = !isActiveWindow();
        p.setFont(fontOf(13, QFont::Normal));
        p.setPen(m_trouble.isEmpty() ? kDim : kRed);
        p.drawText(QRectF(kPad, 152, width() - 2 * kPad, 44), Qt::AlignCenter | Qt::TextWordWrap,
                   !m_trouble.isEmpty() ? m_trouble : idle ? QStringLiteral("Yazmak için buraya tıkla") : QStringLiteral("Kod beş dakika geçerli"));
        break;
    }
    case Page::Busy:
    case Page::Done:
        line(p, head, m_page == Page::Done ? QStringLiteral("Eşleştik!") : m_title);
        p.setFont(fontOf(16, QFont::DemiBold));
        p.setPen(m_page == Page::Done ? kGreen : kInk);
        p.drawText(QRectF(kPad, kHead, width() - 2 * kPad, height() - kHead - 20), Qt::AlignCenter | Qt::TextWordWrap, m_page == Page::Busy ? m_text + dots : m_text);
        break;
    }

    for (int i = 0; list && i < int(m_rows.size()); ++i) {
        const QRectF r = rowRect(i);
        p.setPen(Qt::NoPen);
        p.setBrush(i == m_hover ? QColor(0xFF, 0xF1, 0xD6) : kPanel);
        p.drawRoundedRect(r, 9, 9);
        p.setOpacity(m_rows[i].enabled ? 1 : .45);
        if (m_rows[i].icon.isEmpty()) {
            paintComputer(p, {r.left() + 24, r.center().y()}, QColor(0x9F, 0xD8, 0xF5));
        } else {
            QFont f(QStringLiteral("Segoe UI Emoji"));
            f.setPixelSize(19);
            p.setFont(f);
            p.setPen(kInk);
            p.drawText(QRectF(r.left() + 6, r.top(), 36, r.height()), Qt::AlignCenter, m_rows[i].icon);
        }
        if (m_rows[i].tick) { // anahtar
            const bool on = *m_rows[i].tick;
            const QRectF k(r.right() - 48, r.center().y() - 10, 36, 20);
            p.setPen(Qt::NoPen);
            p.setBrush(on ? kGreen : QColor(0xB8, 0xC4, 0xCE));
            p.drawRoundedRect(k, 10, 10);
            p.setBrush(Qt::white);
            p.drawEllipse(QPointF(on ? k.right() - 10 : k.left() + 10, k.center().y()), 7.5, 7.5);
        }
        p.setFont(fontOf(14, QFont::DemiBold));
        p.setPen(kInk);
        const QRectF text = r.adjusted(48, 0, m_rows[i].tick ? -56 : -12, 0);
        line(p, m_rows[i].hint.isEmpty() ? text : QRectF(text.left(), r.top() + 4, text.width(), 19), m_rows[i].title);
        p.setFont(fontOf(12, QFont::Normal));
        p.setPen(kDim);
        if (!m_rows[i].hint.isEmpty())
            line(p, {text.left(), r.top() + 22, text.width(), 16}, m_rows[i].hint);
        p.setOpacity(1);
    }
    const auto button = [&](const QRectF& r, const QString& text, bool hot) {
        if (text.isEmpty())
            return;
        p.setPen(Qt::NoPen);
        p.setBrush(hot ? QColor(0xDD, 0xE4, 0xEA) : QColor(0xE9, 0xEE, 0xF2));
        p.drawRoundedRect(r, 9, 9);
        p.setFont(fontOf(13, QFont::DemiBold));
        p.setPen(kInk);
        p.drawText(r, Qt::AlignCenter, text);
    };
    button(leftRect(), leftText(), m_hover == Left);
    button(rightRect(), rightText(), m_hover == Right);
    paintClose(p, closeRect(), m_hover == Close);
}
