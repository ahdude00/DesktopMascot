#include "PetWindow.h"
#include "BedWindow.h"
#include "Character.h"
#include "Util.h"
#include "WinSys.h"

#include <QCursor>
#include <QDropEvent>
#include <QGuiApplication>
#include <QLineF>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QUrl>
#include <cmath>
#include <limits>
#include <utility>

namespace {
constexpr double kGravity = 2600;
constexpr double kInf = std::numeric_limits<double>::infinity();

} // namespace

// Win32 fiziksel pikselleri Qt'nin mantıksal koordinatlarına çevirir (ekran ölçeği %100 değilse).
QRectF PetWindow::nativeToLogical(const QRect& r)
{
    const QPoint c = r.center();
    for (QScreen* s : QGuiApplication::screens()) {
        const double dpr = s->devicePixelRatio();
        const QRect g = s->geometry();
        if (!QRect(g.topLeft(), g.size() * dpr).contains(c))
            continue;
        const QPointF o = g.topLeft();
        auto map = [&](QPointF p) { return o + (p - o) / dpr; };
        return QRectF(map(r.topLeft()), map(QPointF(r.right() + 1, r.bottom() + 1)));
    }
    return QRectF(r.left(), r.top(), r.width(), r.height());
}

PetWindow::PetWindow(QWidget* parent)
    : QWidget(parent)
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool | Qt::NoDropShadowWindowHint
                   | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_NoSystemBackground);
    setMouseTracking(true);
    setWindowTitle(QStringLiteral("Gardi"));
    setCharacter(m_robot.character());

    m_clock.start();
    const QRect a = QGuiApplication::primaryScreen()->availableGeometry();
    m_fx = a.right() - 220;
    m_fy = a.bottom() + 1;
    m_lastFx = m_fx;
    m_lastCursor = QCursor::pos();
    refreshWorld();
    m_support = platformAt(m_fx, m_fy).value_or(Platform{});
    syncWindow();

    m_bedWin = std::make_unique<BedWindow>(&m_robot);
    connect(m_bedWin.get(), &BedWindow::poked, this, &PetWindow::bedPoked);
    connect(m_bedWin.get(), &BedWindow::petted, this, &PetWindow::petted);
    connect(m_bedWin.get(), &BedWindow::menuRequested, this, &PetWindow::menuRequested);
    m_bedWin->installEventFilter(this);
}

PetWindow::~PetWindow() = default;

void PetWindow::setCharacter(const Character& c)
{
    m_robot.setCharacter(c);
    const QRectF b = c.box();
    setFixedSize(int(std::ceil(b.width() * m_S)), int(std::ceil(b.height() * m_S)));
    syncWindow();
    update();
}

QPointF PetWindow::feetLocal() const
{
    const QRectF b = m_robot.character().box();
    return {width() * (-b.left() / b.width()), height() - b.bottom() * m_S};
}

QPointF PetWindow::speaker() const
{
    return QPointF(m_fx, m_fy) + (m_robot.character().headPoint(m_robot) - QPointF(0, -143)) * m_S;
}

QPointF PetWindow::toRobot(QPointF w) const
{
    const QPointF f = feetLocal();
    return {(w.x() - f.x()) / m_S, (w.y() - f.y()) / m_S};
}

bool PetWindow::hit(QPointF w) const
{
    if (locked())
        return false; // yataktayken Gardi'yi yatak penceresi çiziyor
    return m_robot.character().hitBox(m_robot).contains(toRobot(w));
}

bool PetWindow::headHit(QPointF w) const
{
    return m_robot.character().headBox(m_robot).contains(toRobot(w)); // kafa ve anten
}

bool PetWindow::petting() const
{
    return m_petSense.petting() || m_bedWin->petting();
}

QRectF PetWindow::desktopBounds() const
{
    QRect u;
    for (QScreen* s : QGuiApplication::screens())
        u = u.united(s->availableGeometry());
    return QRectF(u.left(), u.top(), u.width(), u.height());
}

// ---------------------------------------------------------------- dünya: platformlar

// Görev çubuklarının ve görünür pencerelerin üst kenarlarından platform listesi kurar.
// Bir pencerenin kenarının, üstündeki pencerelerin örttüğü kısımları çıkarılır.
void PetWindow::refreshWorld()
{
    m_platforms.clear();
    for (QScreen* s : QGuiApplication::screens()) {
        const QRect a = s->availableGeometry();
        m_platforms.append({double(a.left()), double(a.right() + 1), double(a.bottom() + 1), 0});
    }

    QVector<QRectF> above;
    m_windows.clear();
    for (const WinSys::NativeWindow& w : WinSys::visibleWindows()) {
        const QRectF r = nativeToLogical(w.rect);
        m_windows.append({w.hwnd, r});
        QScreen* s = QGuiApplication::screenAt(QPoint(int(r.center().x()), int(r.top()) + 2));
        bool usable = s != nullptr;
        QRect a;
        if (s) {
            // Üstünde Gardi'nin sığacağı kadar yer olmalı (ekranı kaplayan pencereler olmaz).
            a = s->availableGeometry();
            usable = r.top() - 235 * m_S >= a.top() && r.top() < a.bottom() - 40;
        }
        if (usable) {
            // Kenar, ekranın dışına taşan kısmı olmadan
            QVector<QPair<double, double>> segs{{std::max(r.left(), double(a.left())) + 6,
                                                 std::min(r.right(), double(a.right() + 1)) - 6}};
            for (const QRectF& o : above) {
                if (o.top() > r.top() + 1 || o.bottom() <= r.top())
                    continue;
                const double ol = o.left() - 4, orr = o.right() + 4;
                QVector<QPair<double, double>> next;
                for (const auto& sg : segs) {
                    if (orr <= sg.first || ol >= sg.second) {
                        next.append(sg);
                        continue;
                    }
                    if (ol > sg.first)
                        next.append({sg.first, ol});
                    if (orr < sg.second)
                        next.append({orr, sg.second});
                }
                segs = next;
            }
            for (const auto& sg : segs) {
                if (sg.second - sg.first >= 70 * m_S)
                    m_platforms.append({sg.first, sg.second, r.top(), w.hwnd});
            }
        }
        above.append(r);
    }

    // Bir pencerenin üstündeysek, ayağımızın altındaki kesit hâlâ açıkta mı?
    if (m_support.hwnd && (m_mode == Mode::Ground || m_mode == Mode::Hide)) {
        std::optional<Platform> still;
        for (const Platform& p : m_platforms) {
            if (p.hwnd == m_support.hwnd && std::abs(p.y - m_support.y) < 3 && m_fx >= p.x1 - 2 && m_fx <= p.x2 + 2) {
                still = p;
                break;
            }
        }
        if (still)
            m_support = *still;
        else if (m_mode == Mode::Ground)
            fall(0); // başka bir pencere kenarı örttü ya da pencere ekranı kapladı
    }
}

QString PetWindow::describeWorld() const
{
    QString s;
    for (const WinSys::NativeWindow& w : WinSys::visibleWindows()) {
        const QRectF r = nativeToLogical(w.rect);
        s += QStringLiteral("pencere %1: (%2,%3) %4x%5\n").arg(w.hwnd, 0, 16).arg(r.left()).arg(r.top()).arg(r.width()).arg(r.height());
    }
    for (const Platform& p : m_platforms)
        s += QStringLiteral("platform %1..%2 y=%3 %4\n").arg(p.x1).arg(p.x2).arg(p.y).arg(p.hwnd ? QStringLiteral("pencere") : QStringLiteral("gorev cubugu"));
    return s;
}

// Üstünde durduğu pencere hareket ettiyse onunla birlikte gider; kapandıysa düşer.
void PetWindow::followSupport(double dt)
{
    const std::optional<QRect> nr = WinSys::windowRect(m_support.hwnd);
    if (!nr) {
        if (m_mode == Mode::Hide)
            popOut(false);
        else
            fall(0);
        return;
    }
    const QRectF r = nativeToLogical(*nr);
    if (!m_supportRect.isNull()) {
        const double dx = r.left() - m_supportRect.left(), dy = r.top() - m_supportRect.top();
        if (dx != 0 || dy != 0) {
            m_fx += dx;
            m_fy += dy;
            m_hideX += dx;
            m_support.x1 += dx;
            m_support.x2 += dx;
            m_support.y += dy;
            if (m_walkTo)
                *m_walkTo += dx;
            const qint64 now = m_clock.elapsed();
            if (m_mode == Mode::Ground && std::hypot(dx, dy) / std::max(dt, .001) > 600 && now - m_lastRideSignal > 5000) {
                m_lastRideSignal = now;
                emit riding();
            }
        }
    }
    m_supportRect = r;
}

double PetWindow::groundAt(double x, double y) const
{
    double best = kInf;
    for (const Platform& p : m_platforms) {
        if (x >= p.x1 && x <= p.x2 && p.y >= y - 2 && p.y < best)
            best = p.y;
    }
    if (best < kInf)
        return best;
    if (const std::optional<double> c = columnBottom(x))
        return *c;
    return desktopBounds().bottom();
}

std::optional<PetWindow::Platform> PetWindow::platformAt(double x, double y) const
{
    std::optional<Platform> found;
    for (const Platform& p : m_platforms) {
        if (x >= p.x1 && x <= p.x2 && std::abs(p.y - y) < 1.5 && (!found || p.hwnd != 0))
            found = p; // aynı yükseklikte pencere kenarı görev çubuğuna tercih edilir
    }
    return found;
}

// x sütunundaki en alt zemin. Monitörlerin tabanları farklı yükseklikteyse, robotun altında
// kalan bir taban o sütunu duvar yapar. Sütunda hiç ekran yoksa (monitör arası boşluk) değer yok.
std::optional<double> PetWindow::columnBottom(double x) const
{
    std::optional<double> bottom;
    for (QScreen* s : QGuiApplication::screens()) {
        const QRect a = s->availableGeometry();
        if (x < a.left() || x > a.right() + 1)
            continue;
        const double g = a.bottom() + 1;
        if (!bottom || g > *bottom)
            bottom = g;
    }
    return bottom;
}

QRect PetWindow::screenArea() const
{
    // Kenardayken ayakları ekranın dışında olabilir
    const double x = m_mode == Mode::Edge ? m_edgeX - m_edgeSide * 10 : m_fx;
    QScreen* s = QGuiApplication::screenAt(QPoint(int(x), int(m_fy) - 10));
    if (!s)
        s = QGuiApplication::primaryScreen();
    return s->availableGeometry();
}

// ---------------------------------------------------------------- hareketler

void PetWindow::jump(double power, double vx)
{
    if (m_mode != Mode::Ground || locked())
        return;
    m_walkTo.reset();
    m_mode = Mode::Charge;
    m_chargeT = .12;
    m_jumpV = std::sqrt(2 * kGravity * 120 * m_S * power);
    m_jumpVx = vx;
    m_robot.squashImpulse(4.5);
}

// Hedef noktaya, ikisinden de biraz yüksek bir tepe noktasından geçen bir yay çizerek zıplar.
bool PetWindow::jumpTo(QPointF t)
{
    if (m_mode != Mode::Ground || locked())
        return false;
    const double apex = std::min(m_fy, t.y()) - 70 * m_S;
    const double up = m_fy - apex, down = t.y() - apex;
    const double vy = std::sqrt(2 * kGravity * up);
    const double flight = vy / kGravity + std::sqrt(2 * down / kGravity);
    m_walkTo.reset();
    m_mode = Mode::Charge;
    m_chargeT = .16;
    m_jumpV = vy;
    m_jumpVx = (t.x() - m_fx) / flight;
    m_robot.squashImpulse(5.5);
    return true;
}

std::optional<QPointF> PetWindow::pickJumpTarget(bool windowsOnly) const
{
    QVector<QPointF> candidates;
    const double m = 35 * m_S;
    for (const Platform& p : m_platforms) {
        if (windowsOnly && !p.hwnd)
            continue;
        if (!p.hwnd && !m_support.hwnd)
            continue; // görev çubuğundan görev çubuğuna zıplamak sıkıcı
        if (p.hwnd && p.hwnd == m_support.hwnd && std::abs(p.y - m_support.y) < 3)
            continue;
        if (p.x2 - p.x1 < 2 * m + 10)
            continue;
        const double x = rnd(p.x1 + m, p.x2 - m);
        const double rise = m_fy - p.y;
        if (std::abs(x - m_fx) > 1100 || rise > 850 || rise < -1200 || !columnBottom(x))
            continue;
        candidates.append({x, p.y});
    }
    if (candidates.isEmpty())
        return std::nullopt;
    return candidates.at(int(rnd01() * candidates.size()) % candidates.size());
}

void PetWindow::walkTo(double x)
{
    if (locked() || m_mode == Mode::Edge || gripping())
        return;
    const QRectF b = desktopBounds();
    m_walkTo = clampd(x, b.left() + 40 * m_S, b.right() - 40 * m_S);
}

void PetWindow::walkRandom()
{
    const double m = 30 * m_S;
    if (m_support.hwnd) {
        // Pencere üstünde: bazen bilerek kenardan yürüyüp düşer.
        if (rnd01() < .25)
            walkTo(rnd01() < .5 ? m_support.x1 - 40 : m_support.x2 + 40);
        else
            walkTo(rnd(m_support.x1 + m, m_support.x2 - m));
        return;
    }
    const QRect a = screenArea();
    walkTo(clampd(m_fx + rnd(-420, 420), a.left() + 2 * m, a.right() - 2 * m));
}

bool PetWindow::walkOnGround(double x)
{
    if (m_mode != Mode::Ground || locked())
        return false;
    const QRectF b = desktopBounds();
    x = clampd(x, b.left() + 40 * m_S, b.right() - 40 * m_S);
    if (m_support.hwnd) {
        if (!m_walkTo)
            walkTo(x > m_fx ? m_support.x2 + 40 : m_support.x1 - 40);
        return false;
    }
    if (std::abs(x - m_fx) > 4) {
        if (!m_walkTo || std::abs(*m_walkTo - x) > 2)
            walkTo(x);
        return false;
    }
    m_walkTo.reset();
    return true;
}

void PetWindow::setPuppet(bool on)
{
    m_puppet = on;
    m_walkTo.reset();
    m_petSense.leave();
    update();
}

void PetWindow::setPuppetFeet(QPointF feet)
{
    if (!m_puppet)
        return;
    m_fx = feet.x();
    m_fy = feet.y();
    syncWindow();
}

void PetWindow::walkToEdge()
{
    if (!m_support.hwnd)
        return;
    const double m = 18 * m_S;
    walkTo(rnd01() < .5 ? m_support.x1 + m : m_support.x2 - m);
}

void PetWindow::walkToScreenCenter()
{
    walkTo(screenArea().center().x());
}

void PetWindow::glance(QPointF dir, double sec)
{
    m_glanceDir = dir;
    m_glanceT = sec;
}

// Üstünde durduğu pencerenin arkasına geçip yalnızca gözleri kenardan görünecek kadar batar.
bool PetWindow::hideBehind()
{
    if (m_mode != Mode::Ground || !m_support.hwnd || m_bed != Bed::None)
        return false;
    m_walkTo.reset();
    m_mode = Mode::Hide;
    m_hideDepth = 0;
    m_hideT = rnd(9, 18);
    m_hideDriftT = rnd(1.5, 3);
    m_hideX = m_fx;
    WinSys::placeBelow(winId(), m_support.hwnd);
    return true;
}

void PetWindow::popOut(bool found, bool announce)
{
    if (m_mode != Mode::Hide)
        return;
    WinSys::setTopmost(winId(), true);
    m_mode = Mode::Air;
    m_vx = 0;
    m_vy = -std::sqrt(2 * kGravity * (m_hideDepth + 80 * m_S));
    m_hideDepth = 0;
    m_robot.squashImpulse(-6);
    if (announce)
        emit hideEnded(found);
}

// ---------------------------------------------------------------- pencereye tırmanma

std::optional<QPointF> PetWindow::gripPoint()
{
    const std::optional<QRect> nr = WinSys::windowRect(m_gripHwnd);
    if (!nr)
        return std::nullopt;
    QRectF w = nativeToLogical(*nr);
    QScreen* s = QGuiApplication::screenAt(w.center().toPoint());
    const QRectF a = (s ? s : QGuiApplication::primaryScreen())->availableGeometry();
    if (w.width() > a.width() * .95 && w.height() > a.height() * .95) // ekranı kaplıyor: tutununca biraz küçülecek
        w = a.adjusted(a.width() * .04, a.height() * .04, -a.width() * .04, -a.height() * .04);
    // Kolu kenara yetişsin: gövdesi dışarıda, orada yer yoksa içeride
    const double reach = 66 * m_S, body = 88 * m_S;
    const auto room = [&](int side) { return side > 0 ? a.right() - w.right() : w.left() - a.left(); };
    if (m_leapT <= 0) {
        m_gripSide = m_fx > w.center().x() ? 1 : -1;
        if (room(m_gripSide) < reach + body && room(-m_gripSide) >= reach + body)
            m_gripSide = -m_gripSide;
        m_gripOut = room(m_gripSide) >= reach + body ? 1 : -1;
    }
    const double x = (m_gripSide > 0 ? w.right() : w.left()) + m_gripSide * m_gripOut * reach;
    const double y = clampd(w.top() + std::min(w.height() * .42, 190.0) + 95 * m_S, a.top() + 255 * m_S, a.bottom() - 4);
    return QPointF(x, y);
}

bool PetWindow::climb(quintptr hwnd)
{
    if (locked() || m_bed != Bed::None || holding() || chasing()
        || (m_mode != Mode::Ground && m_mode != Mode::Air && m_mode != Mode::Charge))
        return false;
    m_gripHwnd = hwnd;
    m_leapT = 0;
    if (!gripPoint())
        return false;
    m_walkTo.reset();
    m_support = {};
    m_supportRect = {};
    m_leapFrom = {m_fx, m_fy};
    m_leapT = 1e-6;
    m_gripT = 0;
    m_climbed = false;
    m_vx = m_vy = 0;
    m_mode = Mode::Leap;
    m_robot.grabSide = -m_gripSide * m_gripOut;
    m_robot.squashImpulse(-6);
    return true;
}

void PetWindow::updateGrip(double dt)
{
    const std::optional<QPointF> to = gripPoint();
    m_gripT += dt;
    if (!to || m_gripT > 9) {
        letGo(); // pencere kapandı
        return;
    }
    constexpr double kClimb = .75;
    const double below = 105 * m_S; // önce aşağıdan yakalar, sonra tırmanır
    if (m_mode == Mode::Leap) {
        const QPointF at = *to + QPointF(0, below);
        const double sec = clampd(QLineF(m_leapFrom, at).length() / 1150, .42, 1.0);
        m_leapT += dt / sec;
        const double u = std::min(1.0, m_leapT);
        const QPointF p = m_leapFrom + (at - m_leapFrom) * u - QPointF(0, std::sin(u * 3.14159265) * (90 + 120 * sec) * m_S);
        m_fx = p.x();
        m_fy = p.y();
        if (u >= 1) {
            m_mode = Mode::Grip;
            m_gripT = 0;
            m_robot.squashImpulse(4);
            m_robot.antennaKick(m_gripSide * 4);
            emit gripped(m_gripHwnd);
        }
        return;
    }
    // Pencere kayınca ona asılı kalır, biraz geriden gelir: savruluyor gibi
    const double u = std::min(1.0, m_gripT / kClimb), k = 1 - std::exp(-dt * 26);
    const double step = std::abs(std::sin(u * 3 * 3.14159265)) * 5 * m_S * (u < 1 ? 1 : 0); // kesik kesik çekiş
    m_fx += (to->x() - m_fx) * k;
    m_fy += (to->y() + below * (1 - u) + step - m_fy) * k;
    if (u < 1) {
        m_robot.walking = 1;
        m_robot.walkPh += dt * 15;
    } else if (!m_climbed) {
        m_climbed = true;
        emit climbed();
    }
}

void PetWindow::letGo()
{
    if (!gripping())
        return;
    const int away = m_gripSide * m_gripOut;
    place({m_fx, m_fy}, QPointF(away * 130, -260));
}

// Yalnızca yanında başka ekran olmayan kenarlar; yoksa saklanan yarısı komşu ekranda görünürdü.
int PetWindow::outerEdge(QPointF g) const
{
    QScreen* s = QGuiApplication::screenAt(g.toPoint());
    if (!s)
        return 0;
    const QRect a = s->availableGeometry(), full = s->geometry();
    const int y = int(g.y());
    if (g.x() <= a.left() + 14 && !QGuiApplication::screenAt(QPoint(full.left() - 5, y)))
        return -1;
    if (g.x() >= a.right() - 14 && !QGuiApplication::screenAt(QPoint(full.right() + 5, y)))
        return 1;
    return 0;
}

void PetWindow::updateEdge(double dt)
{
    const QRect a = screenArea();
    const double line = m_edgeSide < 0 ? a.left() : a.right() + 1;
    if (std::abs(line - m_edgeX) > 2) {
        leaveEdge(); // ekran düzeni değişti
        return;
    }
    const QPointF c = QCursor::pos();
    const bool cursorNear = std::abs(c.x() - m_edgeX) < (m_edgeOut > .5 ? 135 : 60) * m_S && c.y() > m_fy - 245 * m_S && c.y() < m_fy + 10;
    const double want = cursorNear || m_peek || petting() ? 1 : 0;
    m_edgeOut += (want - m_edgeOut) * (1 - std::exp(-dt * 9));
    // Saklıyken yüzünün yarısı görünür, uzanınca tamamı
    m_fx = m_edgeX - m_edgeSide * m_robot.character().edgeShift(m_edgeOut) * m_S;
    m_fy = clampd(m_fy, a.top() + 240 * m_S, a.bottom() + 1);
}

void PetWindow::leaveEdge()
{
    if (m_mode != Mode::Edge)
        return;
    place(QPointF(m_edgeX - m_edgeSide * 62 * m_S, m_fy), QPointF(-m_edgeSide * 260, -420));
}

void PetWindow::recall()
{
    if (locked())
        return;
    cancelBed();
    if (m_mode == Mode::Hide)
        popOut(false, false);
    QScreen* s = QGuiApplication::screenAt(QCursor::pos());
    if (!s)
        s = QGuiApplication::primaryScreen();
    const QRect a = s->availableGeometry();
    place(QPointF(a.center().x(), a.top() + 240 * m_S), QPointF());
    m_fellOff = true;
    show();
}

void PetWindow::place(QPointF feet, QPointF velocity)
{
    m_fx = feet.x();
    m_fy = feet.y();
    m_lastFx = m_fx;
    m_vx = velocity.x();
    m_vy = velocity.y();
    m_walkTo.reset();
    m_support = {};
    m_supportRect = {};
    m_mode = Mode::Air;
    syncWindow();
}

void PetWindow::fall(double vx)
{
    m_mode = Mode::Air;
    m_vx = vx;
    m_vy = 0;
    m_walkTo.reset();
    m_fellOff = true;
    m_support = {};
    m_supportRect = {};
}

void PetWindow::land(double impact)
{
    m_vx = m_vy = 0;
    m_mode = Mode::Ground;
    m_support = platformAt(m_fx, m_fy).value_or(Platform{m_fx - 1, m_fx + 1, m_fy, 0});
    m_supportRect = {};
    if (m_support.hwnd) {
        if (const std::optional<QRect> r = WinSys::windowRect(m_support.hwnd))
            m_supportRect = nativeToLogical(*r);
    }
    m_robot.squashImpulse(clampd(impact / 380, 1.5, 9));
    m_robot.antennaKick(impact * .004);
    const bool fell = m_fellOff;
    m_fellOff = false;
    emit landed(impact, fell);
}

// ---------------------------------------------------------------- kare güncellemesi

void PetWindow::step(double dt)
{
    m_worldT -= dt;
    if (m_worldT <= 0) {
        m_worldT = .1;
        refreshWorld();
    }
    if (m_support.hwnd && !m_puppet && (m_mode == Mode::Ground || m_mode == Mode::Hide))
        followSupport(dt);

    if (m_holdT > 0)
        updateHold(dt);
    else if (m_chaseT > 0)
        updateChase(dt);
    if (m_bed != Bed::None)
        updateBed();

    const double prevY = m_fy;
    const QRectF b = desktopBounds();
    m_walkDir = 0;

    if (m_mode == Mode::Charge && !m_puppet) {
        m_chargeT -= dt;
        if (m_chargeT <= 0) {
            m_mode = Mode::Air;
            m_vy = -m_jumpV;
            m_vx = m_jumpVx;
            m_support = {};
            m_supportRect = {};
            m_robot.squashImpulse(-7);
        }
    }

    if (m_mode == Mode::Air && !m_puppet) {
        const double prevX = m_fx;
        m_vy += kGravity * dt;
        m_fx += m_vx * dt;
        m_fy += m_vy * dt;
        const double m = 40 * m_S;
        if (m_fx < b.left() + m || m_fx > b.right() - m) {
            m_fx = clampd(m_fx, b.left() + m, b.right() - m);
            m_vx *= -.4;
        }
        // Tabanı robotun üstünde kalan komşu monitör (ya da monitör arası boşluk) duvardır.
        const std::optional<double> column = columnBottom(m_fx);
        if (!column || std::max(prevY, m_fy) > *column + 1) {
            m_fx = prevX;
            m_vx *= -.4;
        }
        if (m_fy - 240 * m_S < b.top()) {
            m_fy = b.top() + 240 * m_S;
            m_vy = std::max(m_vy, 0.0);
        }
        // groundAt, prevY'nin altındaki ilk zemini; hiç yoksa sütunun en alt zeminini verir.
        // Böylece robot bir şekilde zeminin altına düşmüşse de hemen zemine oturur.
        const double g = groundAt(m_fx, prevY);
        if (m_bed == Bed::Hopping && m_vy > 0 && m_fy >= m_bedWin->standPoint().y()) {
            // Yatağa atlarken şiltenin hizasına indi: bundan sonrasını yatak çizer.
            m_mode = Mode::Ground;
            m_vx = m_vy = 0;
            m_fx = m_bedWin->standPoint().x();
            m_fy = groundAt(m_fx, m_fy);
            m_support = platformAt(m_fx, m_fy).value_or(Platform{m_fx - 1, m_fx + 1, m_fy, 0});
            m_bed = Bed::Lying;
            m_bedWin->setRobotInside(true);
            m_bedWin->setLying(true);
            m_robot.squashImpulse(3);
        } else if (m_fy >= g) {
            const double impact = m_vy;
            m_fy = g;
            land(impact);
        }
        m_robot.stretch = clampd(-std::abs(m_vy) / 5200, -.13, 0);
    } else {
        m_robot.stretch *= std::exp(-dt * 12);
    }

    if (m_mode == Mode::Ground && !m_puppet) {
        const double run = (chasing() || holding() ? 2.3 : 1) * m_speedK * (1 - .45 * m_robot.cond.tiptoe); // parmak ucunda yavaş
        const double speed = 95 * m_S / .75 * run;
        if (m_walkTo) {
            m_walkDir = *m_walkTo > m_fx ? 1 : -1;
            const double nx = m_fx + m_walkDir * speed * dt;
            const std::optional<double> column = columnBottom(nx);
            if (!column || *column < m_fy - 40 * m_S) {
                // Önünde daha yüksek tabanlı bir monitörün kenarı var: duvar, dur.
                m_walkTo.reset();
                m_walkDir = 0;
            } else {
                m_fx = nx;
                m_robot.walkPh += dt * 11 * std::sqrt(run);
                if (std::abs(*m_walkTo - m_fx) < 3)
                    m_walkTo.reset();
            }
        }
        if (m_support.hwnd) {
            if (m_fx < m_support.x1 || m_fx > m_support.x2)
                fall(m_walkDir * speed); // pencerenin kenarından düştü
            else
                m_fy = m_support.y;
        } else {
            // Görev çubuğu: zemin değiştiyse (başka monitör, görev çubuğu taşındı) düş ya da üste çık.
            const double g = groundAt(m_fx, m_fy);
            if (g > m_fy + 2) {
                fall(m_walkDir * speed);
            } else {
                if (g < m_fy - 2)
                    m_robot.squashImpulse(2);
                m_fy = g;
            }
        }
    }

    if (m_mode == Mode::Hide && !m_puppet) {
        const double target = m_robot.character().hideDepth() * m_S;
        m_hideDepth += (target - m_hideDepth) * (1 - std::exp(-dt * 3));
        m_hideT -= dt;
        m_hideDriftT -= dt;
        if (m_hideDriftT <= 0) {
            // Kenarın arkasında sağa sola kayarak etrafı kollar.
            m_hideDriftT = rnd(2.5, 5);
            m_hideX = clampd(m_fx + rnd(-160, 160), m_support.x1 + 30 * m_S, m_support.x2 - 30 * m_S);
        }
        if (std::abs(m_hideX - m_fx) > 2) {
            m_walkDir = m_hideX > m_fx ? 1 : -1;
            m_fx += m_walkDir * 60 * m_S / .75 * dt;
            m_robot.walkPh += dt * 9;
        }
        m_fy = m_support.y + m_hideDepth;
        const QPointF head(m_fx, m_support.y - 10 * m_S);
        const bool cursorNear = m_clock.elapsed() - m_cursorMovedAt < 600 && QLineF(QCursor::pos(), head).length() < 140;
        if (m_hideDepth > target * .85 && cursorNear)
            popOut(true);
        else if (m_hideT <= 0)
            popOut(false);
    }

    if (m_mode == Mode::Edge)
        updateEdge(dt);
    else if (gripping())
        updateGrip(dt);

    Robot& r = m_robot;
    r.walking = m_walkDir != 0 ? std::min(1.0, r.walking + dt * 5) : std::max(0.0, r.walking - dt * 5);
    const double airT = (m_mode == Mode::Air || m_mode == Mode::Drag || m_mode == Mode::Leap) ? 1 : 0;
    r.air += (airT - r.air) * (1 - std::exp(-dt * 8));
    const double vxNow = (m_fx - m_lastFx) / std::max(dt, .001);
    r.ax = (vxNow - m_lastVx) / std::max(dt, .001);
    m_lastFx = m_fx;
    m_lastVx = vxNow;
    const double leanT = m_mode == Mode::Drag ? clampd(-m_dvx * .012, -22, 22)
                       : m_mode == Mode::Edge ? -m_edgeSide * 9.0
                       : m_mode == Mode::Grip ? clampd(-vxNow * .07, -26, 26) - m_gripSide * m_gripOut * 6.0
                                               : m_walkDir * (holding() ? 11 : chasing() || m_speedK > 1.2 ? 7 : 4) + m_extraLean;
    r.lean += (leanT - r.lean) * (1 - std::exp(-dt * 10));
    if (m_mode == Mode::Drag) {
        // İmleç durunca fırlatma hızı söner; bekletip bırakınca olduğu yerden düşer.
        m_dvx *= std::exp(-dt * 6);
        m_dvy *= std::exp(-dt * 6);
    }

    const QPoint cursor = QCursor::pos();
    if (cursor != m_lastCursor) {
        m_lastCursor = cursor;
        m_cursorMovedAt = m_clock.elapsed();
    }
    if (m_glanceT > 0 && m_glanceDir) {
        m_glanceT -= dt;
        r.lookDir(m_glanceDir->x(), m_glanceDir->y());
    } else if (m_walkDir != 0 && m_mode != Mode::Hide) {
        r.lookDir(m_walkDir * .9, .1);
    } else {
        r.aim(cursor, QPointF(m_fx, m_fy) + m_robot.character().headPoint(m_robot) * m_S, m_clock.elapsed() - m_cursorMovedAt < 2500, dt);
    }
    r.grab += ((holding() || m_mode == Mode::Grip ? 1.0 : 0.0) - r.grab) * (1 - std::exp(-dt * 12));
    r.pet += ((petting() ? 1.0 : 0.0) - r.pet) * (1 - std::exp(-dt * 8));
    r.fx = !locked();
    if (!m_puppet) {
        r.heading = m_mode == Mode::Edge ? -m_edgeSide : m_mode == Mode::Hide ? 0 : bedLocked() ? m_bedWin->head() * (m_bedWin->den() ? -1 : 1) : int(m_walkDir);
        r.run = (chasing() || holding() ? 2.3 : 1) * m_speedK;
    }
    r.climbing = m_mode == Mode::Grip;
    r.lying = m_bed == Bed::Lying;
    r.update(dt);
    m_bedWin->tick(dt);
    if (holding()) {
        // İmleç Gardi'nin elinde: her karede elin ucuna taşınır.
        const QPointF h = handPoint();
        m_heldAt = QPoint(int(std::lround(h.x())), int(std::lround(h.y())));
        QCursor::setPos(m_heldAt);
        m_lastCursor = m_heldAt;
    }

    m_petSense.tick(dt);
    syncWindow();
    // Tüylü beden daha pahalı çizilir: yerinde sakince dururken iki karede bir yeter
    m_calmFrame = r.character().animal() && m_mode == Mode::Ground && m_walkDir == 0 && !holding() && !petting() && !m_calmFrame;
    if (!m_calmFrame)
        update();
}

// ---------------------------------------------------------------- kovalamaca

bool PetWindow::chase(double sec)
{
    if (m_mode == Mode::Drag || m_mode == Mode::Hide || m_mode == Mode::Edge || gripping() || holding() || m_bed != Bed::None)
        return false;
    m_chaseT = sec;
    m_chaseJumpCd = .6;
    return true;
}

QPointF PetWindow::handPoint() const
{
    return QPointF(m_fx, m_fy) + m_robot.handLocal() * m_S;
}

void PetWindow::updateChase(double dt)
{
    m_chaseT -= dt;
    m_chaseJumpCd -= dt;
    if (m_chaseT <= 0) {
        endChase(ChaseEnd::GaveUp);
        return;
    }
    const QPointF c = QCursor::pos();
    const QPointF l = (c - QPointF(m_fx, m_fy)) / m_S;

    // Yakalama: imleç gövdesine ya da kollarının erişebileceği yere geldi. Fare tuşu basılıyken
    // (sen bir şey sürüklüyorken) yakalamaz.
    if (m_mode != Mode::Drag && l.x() > -95 && l.x() < 95 && l.y() > -245 && l.y() < 12 && !WinSys::mouseButtonDown()) {
        m_chaseT = 0;
        m_holdT = rnd(3.5, 5.5);
        m_tugT = rnd(.25, .5);
        m_tugDir = l.x() < 0 ? 1 : -1; // önce imleci yakaladığı yönün tersine çeker
        m_robot.grabSide = l.x() < 0 ? -1 : 1;
        m_robot.antennaKick(4);
        m_robot.squashImpulse(3);
        emit caught();
        return;
    }

    if (m_mode != Mode::Ground)
        return;
    const double dx = c.x() - m_fx;
    const double rise = m_fy - c.y(); // imleç ayakların ne kadar üstünde
    if (std::abs(dx) > 30 * m_S)
        walkTo(c.x());
    else
        m_walkTo.reset();
    if (m_chaseJumpCd <= 0 && std::abs(dx) < 420 * m_S && rise > 190 * m_S) {
        // İmlece doğru sıçra: yayın tepesinde imleç gövdesinin ortasına denk gelsin.
        const double up = std::min(rise - 120 * m_S, 820.0);
        const double vy = std::sqrt(2 * kGravity * up);
        m_walkTo.reset();
        m_mode = Mode::Charge;
        m_chargeT = .09;
        m_jumpV = vy;
        m_jumpVx = clampd(dx / (vy / kGravity), -1700, 1700);
        m_robot.squashImpulse(5);
        m_chaseJumpCd = rnd(1.1, 1.8);
    }
}

void PetWindow::updateHold(double dt)
{
    if (WinSys::mouseButtonDown() || WinSys::escapeDown()) {
        endChase(ChaseEnd::Escaped);
        return;
    }
    m_holdT -= dt;
    if (m_holdT <= 0) {
        endChase(ChaseEnd::Released);
        return;
    }
    // Sen fareyi çekerken Gardi de biraz sürüklenir ama bırakmaz.
    const QPoint pull = QCursor::pos() - m_heldAt;
    if (m_mode == Mode::Ground && pull.x() != 0) {
        const double nx = m_fx + clampd(pull.x() * .3, -14, 14);
        if (columnBottom(nx))
            m_fx = nx;
    }
    if (m_mode != Mode::Ground)
        return;
    m_tugT -= dt;
    if (m_tugT <= 0) {
        // Yön değiştir; arada bir de zıplayarak silkele.
        m_tugT = rnd(.3, .75);
        m_tugDir = -m_tugDir;
        m_robot.antennaKick(m_tugDir * 2);
        if (rnd01() < .2) {
            jump(.3, m_tugDir * 200);
            return;
        }
    }
    walkTo(m_fx + m_tugDir * 120 * m_S);
}

void PetWindow::endChase(ChaseEnd how, bool announce)
{
    if (!chasing() && !holding())
        return;
    m_chaseT = m_holdT = 0;
    m_walkTo.reset();
    if (announce)
        emit chaseEnded(how);
}

// ---------------------------------------------------------------- yatak

void PetWindow::goToBed()
{
    if (m_bed != Bed::None || m_mode == Mode::Drag || m_mode == Mode::Edge || gripping()) // kenardaysa olduğu yerde uyur
        return;
    endChase(ChaseEnd::Escaped, false);
    popOut(false, false);
    openBed();
    raise(); // Gardi yatağın önünde yürüsün
    m_bed = Bed::Going;
}

void PetWindow::openBed()
{
    // Bulunduğu ekranın görev çubuğu üstünde, en yakın köşe; yastık duvar tarafında.
    const QRect a = screenArea();
    const int head = freeCorner(m_fx > a.center().x() ? 1 : -1);
    const double half = 180 * m_S, margin = 10;
    const double cx = head > 0 ? a.right() + 1 - margin - half : a.left() + margin + half;
    if (!m_robot.character().animal())
        m_bedWin->open(QPointF(cx, a.bottom() + 1), head, m_S);
    else if (const std::optional<double> tree = m_den ? m_den(a) : std::nullopt)
        m_bedWin->open(QPointF(*tree, a.bottom() + 1), *tree > a.center().x() ? 1 : -1, m_S, BedWindow::Place::UnderTree);
    else
        m_bedWin->open(QPointF(cx, a.bottom() + 1), head, m_S, BedWindow::Place::OwnPine);
}

void PetWindow::moveBed()
{
    if (m_bed == Bed::Going || m_bed == Bed::Hopping) {
        cancelBed(); // birazdan yeniden yola çıkar
    } else if (bedLocked()) {
        openBed();
        m_fx = m_bedWin->floorX();
        m_support = platformAt(m_fx, m_fy).value_or(Platform{m_fx - 1, m_fx + 1, m_fy, 0});
        syncWindow();
    }
}

void PetWindow::wakeUp()
{
    switch (m_bed) {
    case Bed::Going:
    case Bed::Hopping:
        cancelBed();
        break;
    case Bed::Lying:
        m_bed = Bed::Rising;
        m_bedWin->setLying(false);
        break;
    default:
        break;
    }
}

void PetWindow::cancelBed()
{
    if (m_bed == Bed::None)
        return;
    m_bed = Bed::None;
    m_walkTo.reset();
    m_bedWin->fold();
}

void PetWindow::updateBed()
{
    switch (m_bed) {
    case Bed::Going: {
        if (m_mode == Mode::Drag) {
            cancelBed();
            return;
        }
        if (m_mode != Mode::Ground)
            return;
        const double spot = m_bedWin->standPoint().x() - (m_bedWin->den() ? 0 : m_bedWin->head() * 250 * m_S); // yatağın ayak ucu
        if (m_support.hwnd) {
            // Pencerenin üstünde: yatak tarafındaki kenardan aşağı atlar.
            if (!m_walkTo)
                walkTo(spot > m_fx ? m_support.x2 + 40 : m_support.x1 - 40);
            return;
        }
        if (std::abs(spot - m_fx) > 4) {
            if (!m_walkTo)
                walkTo(spot);
            return;
        }
        if (m_bedWin->den()) { // ağacın dibine vardı: olduğu yerde uzanıp kıvrılır
            m_walkTo.reset();
            m_bed = Bed::Lying;
            m_bedWin->setRobotInside(true);
            m_bedWin->setLying(true);
            return;
        }
        // Ayak ucundan yatağa zıplar.
        const double power = 1.35, vy = std::sqrt(2 * kGravity * 120 * m_S * power);
        jump(power, (m_bedWin->standPoint().x() - m_fx) / (2 * vy / kGravity));
        m_bed = Bed::Hopping;
        m_bedAirborne = false;
        return;
    }
    case Bed::Hopping:
        if (m_mode == Mode::Drag)
            cancelBed();
        else if (m_mode != Mode::Ground)
            m_bedAirborne = true;
        else if (m_bedAirborne) // şilteyi ıskaladı, yeniden dener
            m_bed = Bed::Going;
        return;
    case Bed::Rising:
        if (m_bedWin->lie() <= 0) {
            // Yatakta doğruldu: dışarı atlar, yatak katlanır.
            const QPointF from = m_bedWin->standPoint();
            const int head = m_bedWin->head();
            const bool den = m_bedWin->den();
            m_bed = Bed::None;
            m_bedWin->fold();
            place(from, den ? QPointF(0, 0) : QPointF(-head * 330, -720));
            if (den)
                m_robot.beast.shakeT = .9; // kalkınca bir silkelenir
        }
        return;
    default:
        return;
    }
}

void PetWindow::showEvent(QShowEvent*)
{
    if (m_bed != Bed::None)
        m_bedWin->show();
}

void PetWindow::hideEvent(QHideEvent*)
{
    m_bedWin->hide();
}

void PetWindow::syncWindow()
{
    const QPointF f = feetLocal();
    move(int(std::lround(m_fx - f.x())), int(std::lround(m_fy - f.y())));
}

void PetWindow::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(), Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setRenderHint(QPainter::Antialiasing);

    if (locked())
        return; // Gardi yatakta, onu yatak penceresi çiziyor
    const QPointF f = feetLocal();
    if (m_mode != Mode::Drag && m_mode != Mode::Hide && m_mode != Mode::Edge && !gripping()) {
        const double g = groundAt(m_fx, m_fy);
        const double gy = f.y() + (g - m_fy);
        if (gy < height()) {
            const double k = clampd(1 - (g - m_fy) / (360 * m_S), .25, 1);
            const double rx = m_robot.character().shadow() * m_S * (.5 + .5 * k), ry = 10 * m_S * (.5 + .5 * k);
            p.save();
            p.translate(f.x(), gy);
            p.scale(1, ry / rx);
            QRadialGradient sh(QPointF(0, 0), rx);
            sh.setColorAt(0, QColor(15, 25, 35, int(105 * k)));
            sh.setColorAt(.6, QColor(15, 25, 35, int(50 * k)));
            sh.setColorAt(1, QColor(15, 25, 35, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(sh);
            p.drawEllipse(QPointF(0, 0), rx, rx);
            p.restore();
        }
    }
    m_robot.paint(p, f, m_S);
}

// ---------------------------------------------------------------- fare

void PetWindow::mousePressEvent(QMouseEvent* e)
{
    if (!hit(e->position())) {
        e->ignore();
        return;
    }
    if (holding()) {
        endChase(ChaseEnd::Escaped); // tıklayarak kurtuldun
        return;
    }
    if (e->button() == Qt::RightButton) {
        emit menuRequested(e->globalPosition().toPoint());
        return;
    }
    if (e->button() != Qt::LeftButton)
        return;
    if (m_mode == Mode::Hide) {
        popOut(true); // kenardan görünen kafasına tıkladın: buldun!
        return;
    }
    m_dragging = true;
    m_prevMode = m_mode;
    m_mode = Mode::Drag;
    m_walkTo.reset();
    m_support = {};
    m_supportRect = {};
    m_dragOff = e->globalPosition() - QPointF(m_fx, m_fy);
    m_pressPos = e->globalPosition();
    m_moved = 0;
    m_dvx = m_dvy = 0;
    m_reversals.clear();
    m_lastSign = 0;
    m_shaking = false;
    m_pressTimer.start();
    m_moveTimer.start();
    setCursor(Qt::ClosedHandCursor);
}

void PetWindow::mouseMoveEvent(QMouseEvent* e)
{
    const QPointF gp = e->globalPosition();
    if (m_dragging) {
        const double dt = std::max(.001, m_moveTimer.nsecsElapsed() / 1e9);
        m_moveTimer.restart();
        const QRectF b = desktopBounds();
        double nx = clampd(gp.x() - m_dragOff.x(), b.left() + 40 * m_S, b.right() - 40 * m_S);
        if (!columnBottom(nx))
            nx = m_fx; // monitörler arası boşluğa sürüklenemez
        const double ny = clampd(gp.y() - m_dragOff.y(), b.top() + 232 * m_S, columnBottom(nx).value_or(b.bottom()));
        m_dvx = m_dvx * .5 + (nx - m_fx) / dt * .5;
        m_dvy = m_dvy * .5 + (ny - m_fy) / dt * .5;
        m_moved = std::max(m_moved, QLineF(gp, m_pressPos).length());
        m_fx = nx;
        m_fy = ny;

        // Sallama: kısa sürede çok sayıda yön değişimi
        const qint64 now = m_clock.elapsed();
        if (std::abs(m_dvx) > 420) {
            const int s = m_dvx > 0 ? 1 : -1;
            if (m_lastSign && s != m_lastSign)
                m_reversals.append(now);
            m_lastSign = s;
        }
        while (!m_reversals.isEmpty() && now - m_reversals.first() > 1500)
            m_reversals.removeFirst();
        if (m_reversals.size() >= 4)
            m_shaking = true;
        syncWindow();
        return;
    }

    setCursor(hit(e->position()) ? Qt::OpenHandCursor : Qt::ArrowCursor);
    // Okşama: fare tuşsuzken kafanın üstünde gezinir; yürüyorsa durup okşanmayı bekler
    if (e->buttons() == Qt::NoButton && (m_mode == Mode::Ground || m_mode == Mode::Edge) && !holding() && !locked() && headHit(e->position())) {
        const bool react = m_petSense.move(gp, m_S);
        if (m_petSense.petting())
            stopWalking();
        if (react)
            emit petted();
    } else {
        m_petSense.leave();
    }
}

void PetWindow::mouseReleaseEvent(QMouseEvent* e)
{
    if (!m_dragging || e->button() != Qt::LeftButton)
        return;
    m_dragging = false;
    setCursor(Qt::OpenHandCursor);
    if (m_moved < 6 && m_pressTimer.elapsed() < 350) {
        // Tıklama: yerinde kalır, altındaki kenarı yeniden bulur.
        m_vx = m_vy = 0;
        if (m_prevMode == Mode::Ground) {
            m_mode = Mode::Ground;
            m_support = platformAt(m_fx, m_fy).value_or(Platform{m_fx - 1, m_fx + 1, m_fy, 0});
            if (m_support.hwnd) {
                if (const std::optional<QRect> r = WinSys::windowRect(m_support.hwnd))
                    m_supportRect = nativeToLogical(*r);
            }
        } else if (m_prevMode == Mode::Edge) {
            m_mode = Mode::Edge;
        } else {
            m_mode = Mode::Air; // zıplarken tıklandı: tıklama sayılır, sonra yere düşer
        }
        emit poked();
        return;
    }
    if (const int side = outerEdge(e->globalPosition())) {
        const QRect a = QGuiApplication::screenAt(e->globalPosition().toPoint())->availableGeometry();
        m_edgeSide = side;
        m_edgeX = side < 0 ? a.left() : a.right() + 1;
        m_edgeOut = 1;
        m_vx = m_vy = 0;
        m_mode = Mode::Edge;
        emit tucked();
        return;
    }
    m_mode = Mode::Air;
    m_vx = clampd(m_dvx, -1600, 1600);
    m_vy = clampd(m_dvy, -1600, 1600);
    emit released(m_shaking);
}

void PetWindow::leaveEvent(QEvent*)
{
    m_petSense.leave();
}

// ---------------------------------------------------------------- üstüne bırakılanlar

namespace {

// Yerel dosya ve klasör sürükleniyorsa yolları; bir web bağlantısı ya da yazıysa boş
QStringList localPaths(const QMimeData* data)
{
    QStringList all;
    const QList<QUrl> urls = data ? data->urls() : QList<QUrl>{};
    for (const QUrl& u : urls) {
        if (!u.isLocalFile())
            return {};
        all << u.toLocalFile();
    }
    return all;
}

// Sürükleyen programa ne yapıldığını bırakılan pencere söyler; "taşındı" denirse Explorer aslını kendisi siler.
// Burada yalnızca "bağ kuruldu", o olmazsa "kopyalandı" denir: ikisinde de asıl yerinde kalır. setDropAction önerilmeyen
// bir eylemi sessizce varsayılana çevirir (Shift basılıyken varsayılan "taşı"dır), onun için önce önerilene bakılır ve
// sonuç yeniden okunur. İkisi de önerilmiyorsa bırakılan kabul edilmez.
bool acceptHarmless(QDropEvent* e)
{
    for (const Qt::DropAction a : {Qt::LinkAction, Qt::CopyAction}) {
        if (!(e->possibleActions() & a))
            continue;
        e->setDropAction(a);
        if (e->dropAction() == a) {
            e->accept();
            return true;
        }
    }
    e->setDropAction(Qt::IgnoreAction);
    e->ignore();
    return false;
}

} // namespace

void PetWindow::setOffers(const void* who, bool on)
{
    if (on)
        m_takers.insert(who);
    else
        m_takers.remove(who);
    setAcceptDrops(!m_takers.isEmpty());
    m_bedWin->setAcceptDrops(!m_takers.isEmpty());
}

void PetWindow::shareOffers(QWidget* w)
{
    w->setAcceptDrops(acceptDrops());
    w->installEventFilter(this);
}

bool PetWindow::event(QEvent* e) { return offer(e) || QWidget::event(e); }
bool PetWindow::eventFilter(QObject* o, QEvent* e) { return offer(e) || QWidget::eventFilter(o, e); }

bool PetWindow::offer(QEvent* e)
{
    switch (e->type()) {
    case QEvent::DragEnter: {
        auto* d = static_cast<QDragEnterEvent*>(e);
        const QStringList paths = localPaths(d->mimeData());
        m_offer = !paths.isEmpty() && acceptHarmless(d);
        if (m_offer)
            emit offering(paths);
        else
            d->ignore();
        return true;
    }
    case QEvent::DragMove: // tuşlar değiştikçe öneri de değişir
        if (!m_offer || !acceptHarmless(static_cast<QDragMoveEvent*>(e)))
            e->ignore();
        return true;
    case QEvent::DragLeave:
        if (std::exchange(m_offer, false))
            emit offerGone();
        return true;
    case QEvent::Drop: {
        auto* d = static_cast<QDropEvent*>(e);
        const QStringList paths = localPaths(d->mimeData());
        m_offer = false;
        if (!paths.isEmpty() && acceptHarmless(d)) {
            if (taker && taker(paths))
                emit offerGone();
            else
                emit offered(paths);
        } else {
            d->setDropAction(Qt::IgnoreAction);
            d->ignore();
            emit offerGone();
        }
        return true;
    }
    default:
        return false;
    }
}
