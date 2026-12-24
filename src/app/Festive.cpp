#include "Festive.h"
#include "PaintKit.h"
#include "Sculpt.h"
#include "Util.h"

#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QTime>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

using namespace Kit;
using Sculpt::Part;
using Sculpt::sculptLater;

namespace {

constexpr double kLightH = 46;                    // ışık telinin penceresi, piksel
constexpr double kCornerW = 330, kCornerH = 178;  // birim
constexpr double kDeerGap = 84, kFly = .80;       // geyikler arası, uçan kızağın ölçeği
constexpr double kSkyW = 520, kSkyH = 225;
constexpr double kGiftW = 130, kGiftH = 200;

const QColor kBulbs[] = {QColor(0xFF, 0x4F, 0x55), QColor(0xFF, 0xC9, 0x3C), QColor(0x46, 0xD9, 0x7A), QColor(0x55, 0x9C, 0xFF), QColor(0xFF, 0x7A, 0xCB)};

struct Inside {
    const char* icon;
    const char* line;
};
const Inside kInside[] = {{"🧦", "Çorap çıktı! Tam bana göre 🧦"},        {"🍪", "Kurabiye! Yarısı senin 🍪"},
                          {"🧣", "Atkı! Artık üşümem 🧣"},                {"🔋", "Pil! Ağacın ışıklarına lazımdı 🔋"},
                          {"☕", "Sıcak çikolata! ☕"},                    {"🎮", "Oyun kolu! Bir el atalım mı? 🎮"},
                          {"🧸", "Oyuncak ayı! Adı Bug olsun 🧸"},        {"🍬", "Şekerlemeler! 🍬"},
                          {"✅", "Bütün testler yeşil! En güzel hediye ✅"}};

QFont plain(double px, bool bold = true)
{
    QFont f(QStringLiteral("Segoe UI"));
    f.setPixelSize(std::max(1, int(std::lround(px))));
    f.setBold(bold);
    return f;
}

void glow(QPainter& p, QPointF c, double r, QColor col, double alpha)
{
    QRadialGradient g(c, r);
    col.setAlphaF(float(clampd(alpha, 0, 1)));
    g.setColorAt(0, col);
    col.setAlphaF(0);
    g.setColorAt(1, col);
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawEllipse(c, r, r);
}

} // namespace

// Süslerin saydam, her zaman üstte duran penceresi; içi ekran koordinatlarında çizilir.
class Festive::Pane : public QWidget {
public:
    std::function<void(QPainter&)> paintFn;
    std::function<void()> clickFn;

    explicit Pane(bool clickable = false)
    {
        Qt::WindowFlags f = Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool | Qt::NoDropShadowWindowHint | Qt::WindowDoesNotAcceptFocus;
        if (!clickable) {
            f |= Qt::WindowTransparentForInput;
            setAttribute(Qt::WA_TransparentForMouseEvents);
        }
        setWindowFlags(f);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_NoSystemBackground);
        setWindowTitle(QStringLiteral("Gardi yılbaşı süsü"));
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(), Qt::transparent);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(-pos());
        if (paintFn)
            paintFn(p);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton && clickFn)
            clickFn();
    }
};

Festive::Festive()
    : m_next(rnd(70, 150))
{
}
Festive::~Festive() = default;

void Festive::setOn(bool decor, bool santa)
{
    m_decor = decor;
    m_santa = santa;
    if (!decor) {
        m_lights.clear();
        m_corner.reset();
    }
    if (!santa) {
        m_flying = false;
        m_gift = Gift::None;
        m_sky.reset();
        m_box.reset();
    }
    m_checkT = 0;
}

void Festive::setShown(bool on)
{
    m_shown = on;
    for (Lights& l : m_lights)
        l.pane->setVisible(on && !l.open.isEmpty());
    if (m_corner)
        m_corner->setVisible(on);
    if (m_sky)
        m_sky->setVisible(on && m_flying);
    if (m_box)
        m_box->setVisible(on && m_gift != Gift::None);
}

void Festive::raise()
{
    for (Lights& l : m_lights)
        if (l.pane->isVisible())
            l.pane->raise();
    for (Pane* w : {m_corner.get(), m_box.get(), m_sky.get()})
        if (w && w->isVisible())
            w->raise();
}

void Festive::tick(double dt, double S, const QRect& area, double treeX, int side, const QVector<Snow::Window>& windows, bool calm)
{
    if (!m_shown || (!m_decor && !m_santa))
        return;
    m_t += dt;
    m_S = S;
    if (m_decor) {
        const bool moved = area != m_area || side != m_side || std::abs(treeX - m_treeX) > 1;
        m_area = area;
        m_side = side;
        m_treeX = treeX;
        if (!m_corner) {
            m_corner = std::make_unique<Pane>();
            m_corner->paintFn = [this](QPainter& p) { paintCorner(p); };
        }
        if (moved || !m_corner->isVisible()) {
            const double w = kCornerW * S, x = m_side < 0 ? m_treeX + 84 * S : m_treeX - 84 * S - w;
            m_corner->setGeometry(int(std::floor(x)), int(std::floor(m_area.bottom() + 1 - (kCornerH - 6) * S)), int(std::ceil(w)), int(std::ceil(kCornerH * S)));
            m_corner->show();
        }
        m_cornerT -= dt;
        if (m_cornerT <= 0) {
            m_cornerT = .1;
            m_corner->update();
        }
        m_checkT -= dt;
        if (m_checkT <= 0) {
            m_checkT = .1;
            syncLights(windows);
        }
        m_lightT -= dt;
        if (m_lightT <= 0) {
            m_lightT = .12;
            for (Lights& l : m_lights)
                if (l.pane->isVisible())
                    l.pane->update();
        }
    } else {
        m_area = area;
        m_side = side;
        m_treeX = treeX;
    }
    if (m_santa) {
        tickSanta(dt, calm);
        tickGift(dt);
    }
}

// ---------------------------------------------------------------- ışık teli

// Tel masaüstünün süsüdür: ekranın tepesine değen pencerelerin başlık çubuğunu kapatmaz.
void Festive::syncLights(const QVector<Snow::Window>& windows)
{
    const QList<QScreen*> screens = QGuiApplication::screens();
    bool same = size_t(screens.size()) == m_lights.size();
    for (qsizetype i = 0; same && i < screens.size(); ++i)
        same = screens[i]->availableGeometry() == m_lights[size_t(i)].area;
    if (!same) {
        m_lights.clear();
        for (QScreen* s : screens) {
            Lights l;
            l.area = s->availableGeometry();
            l.pane = std::make_unique<Pane>();
            l.pane->setGeometry(l.area.left(), l.area.top(), l.area.width(), int(kLightH));
            m_lights.push_back(std::move(l));
        }
        for (size_t i = 0; i < m_lights.size(); ++i)
            m_lights[i].pane->paintFn = [this, i](QPainter& p) {
                if (i < m_lights.size())
                    paintLights(p, m_lights[i]);
            };
    }
    for (Lights& l : m_lights) {
        QVector<QPair<double, double>> open{{double(l.area.left()), l.area.right() + 1.0}};
        for (const Snow::Window& w : windows) {
            if (w.rect.top() > l.area.top() + kLightH || w.rect.bottom() < l.area.top())
                continue;
            QVector<QPair<double, double>> next;
            for (const auto& s : std::as_const(open)) {
                if (w.rect.right() <= s.first || w.rect.left() >= s.second) {
                    next.append(s);
                    continue;
                }
                if (w.rect.left() > s.first)
                    next.append({s.first, w.rect.left()});
                if (w.rect.right() < s.second)
                    next.append({w.rect.right(), s.second});
            }
            open = next;
        }
        if (open != l.open) {
            l.open = open;
            l.pane->update();
        }
        const bool show = m_shown && !l.open.isEmpty();
        if (show != l.pane->isVisible())
            l.pane->setVisible(show);
    }
}

namespace {
constexpr int kPer = 5; // iki askı arasındaki ampul
const QRectF kBulbBox(-20, -10, 40, 40);

double sagOf(int span) { return 15 + 4 * std::sin(span * 2.3); }

// Askı noktası (0,0) olan bir ampul; k: telin neresinde, eğimi ona göre
QImage bulbImage(const QColor& col, int k, bool lit, double dpr)
{
    QImage img((kBulbBox.size() * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio(dpr);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(-kBulbBox.topLeft());
    p.rotate(std::atan(4 * 15 * (1 - 2 * (k + .5) / kPer) / 190) * 180 / kPi);
    if (lit)
        glow(p, {0, 9}, 18, col, .55);
    QPainterPath glass;
    glass.moveTo(-2.4, 4);
    glass.cubicTo(-6.4, 8, -4.6, 14.5, 0, 17);
    glass.cubicTo(4.6, 14.5, 6.4, 8, 2.4, 4);
    glass.closeSubpath();
    QRadialGradient g(QPointF(-1.4, 8), 9);
    g.setColorAt(0, lit ? col.lighter(178) : col.lighter(115));
    g.setColorAt(1, lit ? col : col.darker(175));
    p.fillPath(glass, g);
    p.strokePath(glass, roundPen(QColor(20, 26, 40, 110), .8));
    p.fillPath(roundRect(-2.6, -.6, 5.2, 5.4, 1.4), QColor(0x1E, 0x4D, 0x33));
    return img;
}
} // namespace

// Tel ve sönük ampuller bir kez çizilip saklanır; her karede yalnızca yanan ampuller üstüne basılır.
void Festive::paintLights(QPainter& p, Lights& l) const
{
    const double dpr = p.device()->devicePixelRatioF();
    const int spans = std::max(2, int(std::lround(l.area.width() / 190.0)));
    const double w = double(l.area.width()) / spans;
    const auto spot = [&](int i, int k) { // ampulün teldeki yeri, tam piksele oturur
        const double u = (k + .5) / kPer;
        return QPointF(std::round((i + u) * w * dpr) / dpr, std::round((1 + sagOf(i) * 4 * u * (1 - u)) * dpr) / dpr);
    };
    if (l.still.isNull() || l.still.devicePixelRatio() != dpr) {
        l.lit.clear();
        for (int n = 0; n < 5 * kPer; ++n)
            l.lit.append(bulbImage(kBulbs[n / kPer], n % kPer, true, dpr));
        l.still = QImage((QSizeF(l.area.width(), kLightH) * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
        l.still.setDevicePixelRatio(dpr);
        l.still.fill(Qt::transparent);
        QPainter s(&l.still);
        s.setRenderHint(QPainter::Antialiasing);
        for (int i = 0; i < spans; ++i) {
            QPainterPath path;
            path.moveTo(i * w, 1);
            path.quadTo((i + .5) * w, 1 + 2 * sagOf(i), (i + 1) * w, 1);
            s.strokePath(path, roundPen(QColor(0x12, 0x38, 0x24, 230), 2.4));
            s.strokePath(path, roundPen(QColor(0x2E, 0x7A, 0x4C), 1.1));
        }
        for (int i = 0; i < spans; ++i)
            for (int k = 0; k < kPer; ++k)
                s.drawImage(spot(i, k) + kBulbBox.topLeft(), bulbImage(kBulbs[(i * kPer + k) % 5], k, false, dpr));
    }
    QRegion clip;
    for (const auto& s : std::as_const(l.open))
        clip += QRectF(s.first, l.area.top(), s.second - s.first, kLightH).toAlignedRect();
    p.setClipRegion(clip);
    p.translate(l.area.topLeft());
    p.drawImage(QPointF(0, 0), l.still);
    for (int i = 0; i < spans; ++i)
        for (int k = 0; k < kPer; ++k) {
            const int n = i * kPer + k;
            p.setOpacity(.1 + .9 * std::pow(.5 + .5 * std::sin(m_t * 1.7 - n * .9), 1.4));
            p.drawImage(spot(i, k) + kBulbBox.topLeft(), l.lit[(n % 5) * kPer + k]);
        }
    p.setOpacity(1);
}

// ---------------------------------------------------------------- kurabiye ev ve tabela

QString Festive::countdown(const QDate& today, int hour, QString* small)
{
    if (today.month() == 1 && today.day() <= 15) {
        *small = QStringLiteral("hoş geldin!");
        return QString::number(today.year());
    }
    const qint64 days = today.daysTo(QDate(today.year() + 1, 1, 1));
    *small = QStringLiteral("yeni yıla");
    return days <= 1 ? QStringLiteral("%1 saat").arg(24 - hour) : QStringLiteral("%1 gün").arg(days);
}

void Festive::paintCorner(QPainter& p) const
{
    p.translate(m_corner->x() + (m_side < 0 ? 0 : m_corner->width()), m_area.bottom() + 1);
    p.scale(m_S, m_S);
    const double houseX = m_side < 0 ? 104 : -104, signX = m_side < 0 ? 244 : -244;

    p.save();
    p.translate(signX, -2);
    p.scale(1.4, 1.4);
    if (sculptLater(p, Part::Sign)) {
        QString small;
        const QString big = countdown(QDate::currentDate(), QTime::currentTime().hour(), &small);
        const auto carve = [&](const QString& s, const QRectF& r, double px) {
            p.setFont(plain(px));
            p.setPen(QColor(255, 236, 205, 150));
            p.drawText(r.translated(.5, .7), Qt::AlignCenter, s);
            p.setPen(QColor(0x45, 0x22, 0x0C));
            p.drawText(r, Qt::AlignCenter, s);
        };
        carve(small, QRectF(-36, -86, 78, 16), 10.5);
        carve(big, QRectF(-41, -72, 82, 26), big.size() > 6 ? 18 : 21);
    }
    p.restore();

    p.save();
    p.translate(houseX, -2);
    p.scale(1.12, 1.12);
    if (sculptLater(p, Part::House)) {
        // Pencerelerde titreyen mum ışığı
        const double f = .75 + .15 * std::sin(m_t * 5.1) + .1 * std::sin(m_t * 13.7);
        for (const QPointF& c : {QPointF(-26.5, -34), QPointF(26.5, -34), QPointF(0, -69)})
            glow(p, c, 17, QColor(255, 196, 84), .55 * f);
        // Bacanın dumanı
        for (int i = 0; i < 4; ++i) {
            const double u = std::fmod(m_t * .22 + i * .25, 1.0);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(244, 248, 253, int(150 * std::min(1.0, u * 5) * (1 - u))));
            p.drawEllipse(QPointF(28 + 9 * std::sin(u * 5 + i) + 10 * u, -118 - 34 * u), 3 + 7 * u, 3 + 6 * u);
        }
    }
    p.restore();
}

// ---------------------------------------------------------------- Noel Baba

bool Festive::sleighReady(double k) const
{
    QImage probe(4, 4, QImage::Format_ARGB32_Premultiplied);
    probe.setDevicePixelRatio(QGuiApplication::primaryScreen()->devicePixelRatio());
    QPainter p(&probe);
    p.scale(k, k);
    bool ready = true;
    for (const Part part : {Part::Sleigh, Part::Deer, Part::DeerLeg, Part::Present})
        ready = sculptLater(p, part) && ready;
    return ready;
}

void Festive::flyNow()
{
    if (m_santa && !m_flying)
        m_next = 0;
}

void Festive::tickSanta(double dt, bool calm)
{
    const double k = m_S * kFly;
    if (!m_flying) {
        m_next -= dt;
        if (m_next > 15 || calm || m_area.isEmpty())
            return;
        // Parçalar arka planda yontulur; hepsi hazır olmadan yola çıkmaz
        if (!sleighReady(k) || m_next > 0)
            return;
        m_flying = true;
        m_next = rnd(600, 1080);
        m_dir = rnd01() < .5 ? 1 : -1;
        const double reach = kSkyW * k;
        m_x = m_dir > 0 ? m_area.left() - reach : m_area.right() + reach;
        m_dropAt = m_area.left() + m_area.width() * rnd(.38, .72);
        if (!m_sky) {
            m_sky = std::make_unique<Pane>();
            m_sky->paintFn = [this](QPainter& p) { paintSanta(p); };
        }
        m_sky->setFixedSize(int(std::ceil(kSkyW * k)), int(std::ceil(kSkyH * k)));
        m_sky->show();
    }
    const double before = m_x;
    m_x += m_dir * 235 * dt;
    m_y = m_area.top() + 180 * k + 56 + 16 * std::sin(m_x * .006);
    if ((before - m_dropAt) * (m_x - m_dropAt) <= 0 && m_gift == Gift::None) { // çuvaldan bir hediye düşer
        m_gift = Gift::Falling;
        m_gx = m_x;
        m_gy = m_y;
        m_gT = 0;
        m_inside = int(rnd01() * std::size(kInside)) % int(std::size(kInside));
        if (!m_box) {
            m_box = std::make_unique<Pane>(true);
            m_box->paintFn = [this](QPainter& p) { paintGift(p); };
            m_box->clickFn = [this] {
                if (m_gift != Gift::Landed)
                    return;
                const QString line = openGift();
                if (onOpenedByUser)
                    onOpenedByUser(line);
            };
        }
        m_box->setFixedSize(int(std::ceil(kGiftW * m_S)), int(std::ceil(kGiftH * m_S)));
        m_box->move(int(m_gx - kGiftW / 2 * m_S), int(m_gy - (kGiftH - 4) * m_S));
        m_box->show();
        m_sky->raise();
    }
    // Pencerede kızak arkada, geyikler önde; hızla kaydığı için pencere onunla birlikte taşınır
    const double tail = 110 * k, w = m_sky->width();
    m_sky->move(int(std::lround(m_dir > 0 ? m_x - tail : m_x + tail - w)), int(std::lround(m_y - 180 * k)));
    m_sky->update();
    if (m_dir > 0 ? m_x > m_area.right() + tail : m_x < m_area.left() - tail) {
        m_flying = false;
        m_sky->hide();
    }
}

void Festive::paintSanta(QPainter& p) const
{
    const double k = m_S * kFly;
    p.translate(m_x, m_y);
    p.scale(m_dir * k, k);
    // Peşinde bıraktığı yıldız tozu
    for (int i = 0; i < 22; ++i) {
        const double u = std::fmod(m_t * .9 + i * .618, 1.0), x = -48 - 60 * u, y = -18 + 13 * std::sin(i * 2.4 + u * 4) + 12 * u;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 222, 120, int(230 * (1 - u))));
        const double r = 1.2 + 1.7 * std::abs(std::sin(i * 1.7));
        p.drawEllipse(QPointF(x, y), r, r);
    }
    const auto bob = [&](double phase) { return 4 * std::sin(m_t * 4 + phase); };
    // Dizginler
    for (int i = 0; i < 3; ++i) {
        const double x = 88 + i * kDeerGap;
        QPainterPath rein;
        rein.moveTo(i == 0 ? QPointF(38, -57 + bob(0)) : QPointF(x - kDeerGap + 33, -46 + bob(i)));
        rein.quadTo(x - 20, -40 + bob(i + .5), x + 6, -54 + bob(i + 1));
        p.strokePath(rein, roundPen(QColor(0x5A, 0x20, 0x20), 1.8));
    }
    bool ready = true;
    for (int i = 0; i < 3 && ready; ++i) {
        p.save();
        p.translate(88 + i * kDeerGap + 28, bob(i + 1) + 2);
        const double g = m_t * 9 + i * 1.3;
        const auto leg = [&](double x, double phase) {
            p.save();
            p.translate(x, -42);
            p.rotate(34 * std::sin(g + phase));
            ready = sculptLater(p, Part::DeerLeg) && ready;
            p.restore();
        };
        leg(-20, .5);
        leg(16, 2.6);
        ready = sculptLater(p, Part::Deer) && ready;
        leg(-24, 0);
        leg(12, 2.1);
        if (i == 2) { // öndeki Rudolf: burnu yanar
            glow(p, {54, -78}, 15, QColor(255, 60, 50), .55 + .3 * std::sin(m_t * 6));
            p.setBrush(QColor(0xFF, 0x3B, 0x30));
            p.drawEllipse(QPointF(54, -78), 4, 4);
        }
        p.restore();
    }
    p.save();
    p.translate(0, bob(0));
    p.rotate(-2 + 2 * std::sin(m_t * 2));
    sculptLater(p, Part::Sleigh);
    p.restore();
    // Ekranın ortalarında seslenir
    const double mid = std::abs(m_x - m_area.center().x()) / m_area.width();
    if (const double a = clampd((.16 - mid) * 14, 0, 1); a > 0) {
        p.save();
        p.translate(26, -136);
        p.scale(m_dir * 1.3, 1.3); // yazı ters dönmesin
        p.setOpacity(a);
        const QRectF r(-46, -15, 92, 28);
        p.fillPath(roundRect(r.x(), r.y(), r.width(), r.height(), 12), Qt::white);
        p.strokePath(roundRect(r.x(), r.y(), r.width(), r.height(), 12), roundPen(kOutline, 2.4));
        p.setFont(plain(17));
        p.setPen(QColor(0xB4, 0x1E, 0x2A));
        p.drawText(r, Qt::AlignCenter, QStringLiteral("Ho ho ho!"));
        p.restore();
    }
}

// ---------------------------------------------------------------- hediye

std::optional<double> Festive::giftX() const
{
    if (m_gift != Gift::Landed || !m_shown)
        return std::nullopt;
    return m_gx;
}

QString Festive::openGift()
{
    if (m_gift != Gift::Landed)
        return {};
    m_gift = Gift::Opening;
    m_gT = 0;
    return QString::fromUtf8(kInside[m_inside].line);
}

void Festive::tickGift(double dt)
{
    if (m_gift == Gift::None)
        return;
    m_gT += dt;
    const double floor = m_area.bottom() + 1;
    switch (m_gift) {
    case Gift::Falling:
        m_gy += (m_gT < .35 ? 220 : 120) * dt;
        if (m_gy >= floor) {
            m_gy = floor;
            m_gift = Gift::Landed;
            m_gT = 0;
        }
        break;
    case Gift::Landed:
        if (m_gT > 1.2 && std::fmod(m_gT, .1) > dt) // dururken seyrek tazelenir
            return;
        break;
    case Gift::Opening:
        if (m_gT > 2.6) {
            m_gift = Gift::None;
            m_box->hide();
            return;
        }
        break;
    case Gift::None:
        return;
    }
    m_box->move(int(std::lround(m_gx - kGiftW / 2 * m_S)), int(std::lround(m_gy - (kGiftH - 4) * m_S)));
    m_box->update();
}

void Festive::paintGift(QPainter& p) const
{
    p.translate(m_gx, m_gy);
    p.scale(m_S, m_S);
    if (m_gift == Gift::Falling) {
        p.translate(0, -30);
        p.rotate(7 * std::sin(m_gT * 2.2));
        p.translate(0, 30);
    }
    // Paraşüt: açılır, yere inince söner
    const double chute = m_gift == Gift::Falling ? clampd(m_gT * 3, 0, 1) : m_gift == Gift::Landed ? clampd(1 - m_gT * 1.6, 0, 1) : 0;
    if (chute > .01) {
        p.save();
        p.setOpacity(m_gift == Gift::Falling ? 1 : chute);
        const double y = -112 * chute - 26, w = 46 * chute, h = 34 * chute;
        for (double s : {-1.0, -.35, .35, 1.0}) {
            p.setPen(roundPen(QColor(0x6A, 0x74, 0x82), 1.2));
            p.drawLine(QPointF(s * w, y), QPointF(0, -48));
        }
        for (int i = 0; i < 6; ++i) {
            const double a = -w + 2 * w * i / 6, b = -w + 2 * w * (i + 1) / 6;
            const auto top = [&](double x) { return y - h * std::sqrt(std::max(0.0, 1 - (x / w) * (x / w))); };
            QPainterPath s;
            s.moveTo(a, y);
            for (int j = 0; j <= 6; ++j)
                s.lineTo(a + (b - a) * j / 6, top(a + (b - a) * j / 6));
            s.lineTo(b, y);
            s.quadTo((a + b) / 2, y + 5, a, y);
            p.fillPath(s, i % 2 ? QColor(0xF6, 0xF8, 0xFC) : QColor(0xE0, 0x38, 0x45));
            p.strokePath(s, roundPen(kOutline, 1.6));
        }
        p.restore();
    }
    const double open = m_gift == Gift::Opening ? m_gT : 0;
    p.save();
    if (m_gift == Gift::Landed) { // arada bir hoplar: açılmak istiyor
        const double u = std::fmod(m_gT, 4.0);
        if (u < .5)
            p.translate(0, -std::abs(std::sin(u * 4 * kPi)) * 5 * (1 - u * 2));
    } else if (open > 0) {
        p.setOpacity(clampd(1 - (open - .25) * 5, 0, 1));
        p.scale(1 + open * .8, 1 + open * .4);
    }
    Sculpt::sculpt(p, Part::Present);
    p.restore();
    if (open <= 0)
        return;
    // Kâğıtlar saçılır, içindeki yükselir
    for (int i = 0; i < 26; ++i) {
        const double a = -kPi * (.08 + .84 * (i + .5) / 26), v = 74 + 46 * std::abs(std::sin(i * 3.7)), t = open;
        const QPointF c(std::cos(a) * v * t * .62, -22 + std::sin(a) * v * t + 62 * t * t);
        p.save();
        p.translate(c);
        p.rotate(i * 47 + t * 400);
        p.setOpacity(clampd(2.0 - t, 0, 1));
        p.fillRect(QRectF(-2.6, -1.6, 5.2, 3.2), kBulbs[i % 5]);
        p.restore();
    }
    const double up = 1 - std::exp(-open * 3);
    p.setOpacity(clampd((2.5 - open) * 2, 0, 1));
    glow(p, {0, -36 - 52 * up}, 42, QColor(255, 224, 130), .5);
    p.setFont(plain(50 * std::min(1.0, open * 4) + 1, false));
    p.setPen(kOutline);
    p.drawText(QRectF(-45, -72 - 52 * up, 90, 72), Qt::AlignCenter, QString::fromUtf8(kInside[m_inside].icon));
}
