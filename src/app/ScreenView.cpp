#include "ScreenView.h"

#include "CardKit.h"

#include <QCloseEvent>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <QScreen>
#include <QSettings>
#include <algorithm>
#include <cmath>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

using gardi::Act;
using gardi::ScreenState;

namespace {
constexpr int kBar = 42;
QString wantKey() { return QStringLiteral("baglanti/ekraniKullan"); }
} // namespace

struct ScreenView::Latest {
    std::mutex lock;
    ScreenView* to = nullptr;
    bool told = false; // pencereye haber verildi, daha bakmadı
    int frames = 0;    // son sayımdan beri
    int delay = 0;
    std::shared_ptr<const gardi::Picture> picture;
    std::optional<ScreenState> state;
    gardi::Size screen;
    gardi::Pointer pointer;
    std::optional<gardi::Look> look;

    template <typename F>
    void put(F f)
    {
        const std::lock_guard<std::mutex> hold(lock);
        f();
        if (to && !std::exchange(told, true))
            QMetaObject::invokeMethod(to, [w = to] { w->refresh(); }, Qt::QueuedConnection);
    }
};

void ScreenView::Door::heard(const gardi::Key& from, const gardi::Bytes& message)
{
    const std::lock_guard<std::mutex> hold(m_lock);
    if (m_viewer)
        m_viewer->heard(from, message);
}

ScreenView::ScreenView(const gardi::Key& host, const QString& name, gardi::ScreenWire wire)
    : m_host(host), m_name(name), m_latest(std::make_shared<Latest>())
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setWindowIcon(QGuiApplication::windowIcon());
    setMinimumSize(360, 240);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    m_want = QSettings().value(wantKey(), true).toBool();
    count();
    m_latest->to = this;

    gardi::ScreenViewer::Events e;
    e.picture = [l = m_latest](std::shared_ptr<const gardi::Picture> p, int delay) {
        l->put([&] {
            l->picture = std::move(p);
            l->delay = delay;
            ++l->frames;
        });
    };
    e.state = [l = m_latest](ScreenState s, gardi::Size screen) {
        l->put([&] {
            l->state = s;
            l->screen = screen;
        });
    };
    e.pointer = [l = m_latest](const gardi::Pointer& p) { l->put([&] { l->pointer = p; }); };
    e.look = [l = m_latest](const gardi::Look& k) { l->put([&] { l->look = k; }); };
    m_viewer = std::make_unique<gardi::ScreenViewer>(host, std::move(wire), gardi::windowsDecoder, std::move(e));
    m_door->m_viewer = m_viewer.get();

    m_settle.setSingleShot(true);
    m_settle.setInterval(150); // kenarından çekilirken her ara boy istenmesin
    connect(&m_settle, &QTimer::timeout, this, [this] { ask(); });
    m_edge.setSingleShot(true);
    m_edge.setInterval(350); // üst kenara bir uğrayıp geçen el çubuğu açmasın
    connect(&m_edge, &QTimer::timeout, this, [this] {
        m_bar = isFullScreen() && m_mouse.y() >= 0 && m_mouse.y() <= 1;
        update();
    });
    m_pace.setSingleShot(true);
    m_pace.setInterval(5); // çok hızlı farelerde aradakiler atlanır
    connect(&m_pace, &QTimer::timeout, this, [this] { flush(); });
    m_second.setInterval(1000);
    connect(&m_second, &QTimer::timeout, this, [this] { count(); });

    if (!restoreGeometry(QSettings().value(QStringLiteral("baglanti/ekranPenceresi")).toByteArray())) {
        const QRect free = QGuiApplication::primaryScreen()->availableGeometry();
        resize(free.size() * 0.7);
        move(free.center() - rect().center());
    }
}

ScreenView::~ScreenView()
{
    if (m_using && !m_elsewhere && say)
        say(gardi::write({Act::Leave}));
    {
        const std::lock_guard<std::mutex> hold(m_door->m_lock);
        m_door->m_viewer = nullptr;
    }
    {
        const std::lock_guard<std::mutex> hold(m_latest->lock);
        m_latest->to = nullptr;
    }
    m_viewer.reset();
}

void ScreenView::setLinked(bool on)
{
    if (on == m_linked)
        return;
    m_linked = on;
    m_state.reset();
    if (on)
        m_viewer->linked();
    steer();
    update();
}

void ScreenView::setUsable(bool on)
{
    m_usable = on;
    steer();
    update();
}

void ScreenView::setElsewhere(bool on)
{
    m_elsewhere = on;
    steer();
}

void ScreenView::refresh()
{
    bool all = false, looks = false;
    const QRectF before = pictureRect();
    {
        const std::lock_guard<std::mutex> hold(m_latest->lock);
        Latest& l = *m_latest;
        l.told = false;
        all = l.picture || l.state || l.look;
        if (l.picture)
            m_picture = std::exchange(l.picture, nullptr);
        if (const auto s = std::exchange(l.state, std::nullopt)) {
            m_state = s;
            if (l.screen.w > 0)
                m_screen = l.screen;
        }
        if (const auto k = std::exchange(l.look, std::nullopt)) {
            m_look = QImage(k->px.data(), k->w, k->h, k->w * 4, QImage::Format_ARGB32_Premultiplied).copy();
            m_hot = {k->hotX, k->hotY};
            looks = true;
        }
        looks = looks || m_pointer.shown != l.pointer.shown;
        all = all || !(m_pointer == l.pointer);
        m_pointer = l.pointer;
        m_delay = l.delay;
    }
    steer();
    if (looks)
        cursor(m_mouse);
    if (all || before != pictureRect())
        update();
}

void ScreenView::ask()
{
    const bool seen = isVisible() && !isMinimized();
    const QSize s = (size() - QSize(0, isFullScreen() ? 0 : kBar)) * devicePixelRatioF();
    m_viewer->show(seen ? gardi::Size{s.width(), s.height()} : gardi::Size{});
}

void ScreenView::count()
{
    int frames;
    {
        const std::lock_guard<std::mutex> hold(m_latest->lock);
        frames = std::exchange(m_latest->frames, 0);
    }
    QString title = m_name + QStringLiteral(" ekranı");
    if (frames > 0 && m_linked) // ekran duruyorsa kare gelmez, söylenecek hız da yoktur
        title += QStringLiteral("  ·  saniyede %1 kare, %2 ms").arg(frames).arg(m_delay);
    if (title != windowTitle())
        setWindowTitle(title);
}

QRectF ScreenView::pictureRect() const
{
    if (!m_picture || m_picture->w < 1 || m_picture->h < 1)
        return {};
    // Ekranın noktalarıyla hesaplanır: boyu tutuyorsa hiç ölçeklenmez, yazı keskin kalır
    const double dpr = devicePixelRatioF(), top = isFullScreen() ? 0 : kBar, w = width() * dpr, h = (height() - top) * dpr;
    double scale = std::min(w / m_picture->w, h / m_picture->h);
    if (std::abs(scale - 1) < 0.01)
        scale = 1;
    const double pw = std::round(m_picture->w * scale), ph = std::round(m_picture->h * scale);
    return {std::floor((w - pw) / 2) / dpr, top + std::floor((h - ph) / 2) / dpr, pw / dpr, ph / dpr};
}

QString ScreenView::trouble() const
{
    if (!m_linked)
        return QStringLiteral("Kablo bekleniyor");
    if (!m_state)
        return QStringLiteral("Görüntü bekleniyor…");
    switch (*m_state) {
    case ScreenState::Showing: return m_picture ? QString() : QStringLiteral("Görüntü bekleniyor…");
    case ScreenState::Protected: return QStringLiteral("Orada Windows'un izin ekranı ya da kilit ekranı açık.\nOnu buradan göremem, geçince görüntü sürer.");
    case ScreenState::NoDisplay: return QStringLiteral("Öbür bilgisayarın açık bir ekranı yok");
    case ScreenState::NoVideo: return QStringLiteral("Bu iki bilgisayardan birinin Windows'unda\nvideo parçaları yok (Medya Özellik Paketi)");
    case ScreenState::Failed: break;
    }
    return QStringLiteral("Öbür bilgisayarın ekranını alamadım, deniyorum");
}

void ScreenView::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(0x12, 0x16, 0x1A));
    const QRectF r = pictureRect();
    if (!r.isEmpty()) {
        const QImage image(m_picture->px.data(), m_picture->w, m_picture->h, m_picture->w * 4, QImage::Format_RGB32);
        p.setRenderHint(QPainter::SmoothPixmapTransform, std::abs(r.width() * devicePixelRatioF() - m_picture->w) > 0.5);
        p.drawImage(r, image);
        if (!(m_using && onPicture(m_mouse)) && m_pointer.shown && !m_look.isNull() && m_screen.w > 0 && m_screen.h > 0) {
            const double sx = r.width() / m_screen.w, sy = r.height() / m_screen.h;
            p.setClipRect(r);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.drawImage(QRectF(r.x() + (m_pointer.x - m_hot.x()) * sx, r.y() + (m_pointer.y - m_hot.y()) * sy, m_look.width() * sx, m_look.height() * sy), m_look);
            p.setClipping(false);
        }
    }
    const QString text = trouble();
    if (text.isEmpty())
        return paintBar(p);
    p.setRenderHint(QPainter::Antialiasing);
    if (!r.isEmpty())
        p.fillRect(rect(), QColor(0x12, 0x16, 0x1A, 170)); // eski görüntü arkada kalır
    p.setFont(CardKit::fontOf(16, QFont::DemiBold));
    const QRectF words = p.boundingRect(QRectF(rect()).adjusted(24, 0, -24, 0), Qt::AlignCenter | Qt::TextWordWrap, text);
    p.setPen(QPen(CardKit::kOutline, 2));
    p.setBrush(Qt::white);
    p.drawRoundedRect(words.adjusted(-22, -14, 22, 14), 14, 14);
    p.setPen(CardKit::kInk);
    p.drawText(words, Qt::AlignCenter | Qt::TextWordWrap, text);
    paintBar(p);
}

// ---------------------------------------------------------------- çubuk

QRectF ScreenView::barRect() const
{
    if (!isFullScreen())
        return QRectF(0, 0, width(), kBar);
    const double w = std::min(620.0, double(width()));
    return m_bar ? QRectF((width() - w) / 2, 0, w, kBar) : QRectF();
}
QRectF ScreenView::useRect() const
{
    const QRectF b = barRect();
    return b.isEmpty() ? b : QRectF(b.x() + 8, 6, 158, kBar - 12);
}
QRectF ScreenView::fullRect() const
{
    const QRectF b = barRect();
    return b.isEmpty() ? b : QRectF(b.x() + 174, 6, isFullScreen() ? 142 : 98, kBar - 12);
}
QString ScreenView::hint() const
{
    if (!m_linked || !trouble().isEmpty())
        return {};
    if (!m_usable)
        return QStringLiteral("Karşılayıcı yenilenince kullanabilirsin");
    if (!m_want)
        return QStringLiteral("Yalnızca bakıyorsun");
    return m_using ? QStringLiteral("Ctrl+Alt+Esc ile bırak") : QStringLiteral("Kullanmak için görüntüye tıkla");
}

void ScreenView::paintBar(QPainter& p)
{
    const QRectF b = barRect();
    if (b.isEmpty())
        return;
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(b, Qt::white);
    p.fillRect(QRectF(b.x(), b.bottom() - 2, b.width(), 2), CardKit::kOutline);
    const auto button = [&](const QRectF& r) {
        p.setPen(Qt::NoPen);
        p.setBrush(r.contains(m_mouse) ? QColor(0xDF, 0xE7, 0xED) : QColor(0xEE, 0xF2, 0xF5));
        p.drawRoundedRect(r, 8, 8);
        p.setPen(CardKit::kInk);
    };
    const QRectF use = useRect(), full = fullRect();
    p.setFont(CardKit::fontOf(13, QFont::DemiBold));
    p.setOpacity(m_usable ? 1 : 0.45);
    button(use);
    const QRectF knob(use.x() + 10, use.center().y() - 8, 30, 16);
    p.drawText(use.adjusted(48, 0, -4, 0), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("Fare ve klavye"));
    p.setPen(Qt::NoPen);
    p.setBrush(m_want && m_usable ? QColor(0x2F, 0x9E, 0x5B) : QColor(0xB8, 0xC2, 0xCA));
    p.drawRoundedRect(knob, 8, 8);
    p.setBrush(Qt::white);
    p.drawEllipse(QPointF(m_want && m_usable ? knob.right() - 8 : knob.left() + 8, knob.center().y()), 6, 6);
    p.setOpacity(1);
    button(full);
    p.drawText(full, Qt::AlignCenter, isFullScreen() ? QStringLiteral("Tam ekrandan çık") : QStringLiteral("Tam ekran"));
    p.setFont(CardKit::fontOf(13, QFont::Normal));
    p.setPen(CardKit::kDim);
    const QRectF rest(full.right() + 14, 0, b.right() - full.right() - 26, kBar - 2);
    p.drawText(rest, Qt::AlignVCenter | Qt::AlignRight, p.fontMetrics().elidedText(hint(), Qt::ElideRight, int(std::max(0.0, rest.width()))));
}

// ---------------------------------------------------------------- kullanma

void ScreenView::steer()
{
    const bool now = m_want && !m_released && m_usable && m_linked && !m_elsewhere && isVisible() && isActiveWindow() && m_state == ScreenState::Showing && m_picture;
    if (now == m_using)
        return;
    m_using = now;
    m_told.reset();
    m_spot.reset();
    m_buttons.clear();
    m_keys.clear();
    // Fare kenardan geçtiyse orası artık onundur: "cik" onu da bıraktırırdı
    if (say && (now || !m_elsewhere))
        say(gardi::write({now ? Act::Window : Act::Leave})); // bırakınca orada basılı kalan da bırakılır
    if (now && onPicture(m_mouse))
        point(m_mouse);
    cursor(m_mouse);
    if (onUse)
        onUse(now);
    update();
}

bool ScreenView::onPicture(QPointF at) const { return pictureRect().contains(at) && !barRect().contains(at); }

void ScreenView::point(QPointF at)
{
    const QRectF r = pictureRect();
    if (!m_using || r.isEmpty() || m_screen.w < 1 || m_screen.h < 1)
        return;
    const auto part = [](double v, double from, double size, int n) { return std::clamp(int(std::floor((v - from) / size * n)), 0, n - 1); };
    m_spot = QPoint(part(at.x(), r.x(), r.width(), m_screen.w), part(at.y(), r.y(), r.height(), m_screen.h));
    if (!m_pace.isActive())
        flush();
}
void ScreenView::flush()
{
    if (!m_using || !m_spot || m_spot == m_told)
        return;
    m_told = m_spot;
    say(gardi::write({Act::At, m_spot->x(), m_spot->y()}));
    m_pace.start();
}

// Görüntünün üstünde buradaki imleç oradakinin kılığına girer: el görüntüyü beklemez
void ScreenView::cursor(QPointF at)
{
    if (!m_using || !onPicture(at) || !m_pointer.shown || m_look.isNull() || m_screen.w < 1)
        return unsetCursor();
    const double dpr = devicePixelRatioF(), k = std::max(0.75, pictureRect().width() * dpr / m_screen.w);
    QPixmap shape = QPixmap::fromImage(std::abs(k - 1) < 0.02 ? m_look : m_look.scaled(m_look.size() * k, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    shape.setDevicePixelRatio(dpr);
    setCursor(QCursor(shape, int(std::lround(m_hot.x() * k / dpr)), int(std::lround(m_hot.y() * k / dpr))));
}

void ScreenView::mouseMoveEvent(QMouseEvent* e)
{
    const bool was = onPicture(m_mouse), wasBar = barRect().contains(m_mouse);
    m_mouse = e->position();
    if (isFullScreen()) {
        if (m_mouse.y() > 1)
            m_edge.stop();
        else if (!m_bar && !m_edge.isActive() && m_buttons.empty())
            m_edge.start();
        if (m_bar && !barRect().adjusted(-12, 0, 12, 12).contains(m_mouse)) {
            m_bar = false;
            update();
        }
    }
    const bool now = onPicture(m_mouse);
    if (now || !m_buttons.empty()) // sürüklerken görüntünün dışına taşan el kenarda kalır
        point(m_mouse);
    if (now != was) {
        cursor(m_mouse);
        update();
    }
    if (wasBar || barRect().contains(m_mouse))
        update();
}

static int buttonOf(Qt::MouseButton b)
{
    switch (b) {
    case Qt::LeftButton: return 1;
    case Qt::RightButton: return 2;
    case Qt::MiddleButton: return 3;
    case Qt::BackButton: return 4;
    case Qt::ForwardButton: return 5;
    default: return 0;
    }
}

void ScreenView::mousePressEvent(QMouseEvent* e)
{
    m_mouse = e->position();
    if (barRect().contains(m_mouse)) {
        if (e->button() != Qt::LeftButton)
            return;
        if (useRect().contains(m_mouse) && m_usable) {
            m_want = !m_want;
            m_released = false;
            QSettings().setValue(wantKey(), m_want);
            steer();
        } else if (fullRect().contains(m_mouse)) {
            toggleFull();
        }
        update();
        return;
    }
    if (!onPicture(m_mouse))
        return;
    if (m_released) {
        m_released = false;
        steer();
        update();
    }
    const int b = buttonOf(e->button());
    if (!m_using || !b)
        return;
    m_pace.stop();
    point(m_mouse); // düğme, imleç yerine vardıktan sonra
    m_buttons.insert(b);
    say(gardi::write({Act::Button, b, 1}));
}

void ScreenView::mouseReleaseEvent(QMouseEvent* e)
{
    m_mouse = e->position();
    const int b = buttonOf(e->button());
    if (!m_using || !m_buttons.count(b))
        return;
    m_pace.stop();
    point(m_mouse);
    m_buttons.erase(b);
    say(gardi::write({Act::Button, b, 0}));
}

void ScreenView::wheelEvent(QWheelEvent* e)
{
    m_mouse = e->position();
    if (!m_using || !onPicture(m_mouse))
        return;
    m_pace.stop();
    point(m_mouse);
    const QPoint d = e->angleDelta();
    if (!d.isNull())
        say(gardi::write({Act::Wheel, d.y(), -d.x()})); // Qt yatayı Windows'un tersine sayar
}

void ScreenView::leaveEvent(QEvent*)
{
    m_mouse = {-1, -1};
    m_edge.stop();
    if (m_bar)
        m_bar = false;
    update();
}

bool ScreenView::key(int vk, int scan, bool extended, bool down)
{
    constexpr int kEscape = 0x1B, kWinLeft = 0x5B, kWinRight = 0x5C, kPacket = 0xE7, kScanCtrl = 0x1D, kScanAlt = 0x38;
    if (!m_using || vk == kWinLeft || vk == kWinRight)
        return false;
    const auto held = [this](int s) { return std::any_of(m_keys.begin(), m_keys.end(), [s](const auto& k) { return k[1] == s; }); };
    if (down && vk == kEscape && held(kScanCtrl) && held(kScanAlt)) {
        m_released = true;
        steer();
        if (isFullScreen())
            toggleFull();
        update();
        return true;
    }
    if (vk == kPacket) // emoji panosu gibi şeylerin yazdığı harfin tuşu yok
        return true;
    // Sayı tuşlarının adı Shift'le değişir: basılırken neyse bırakılırken de o söylenir
    const auto same = std::find_if(m_keys.begin(), m_keys.end(), [&](const auto& k) { return scan ? k[1] == scan && k[2] == int(extended) : k[0] == vk; });
    if (same != m_keys.end())
        vk = (*same)[0];
    else if (!down)
        return false; // buraya gelmeden basılmış
    if (down)
        m_keys.insert({vk, scan, extended});
    else
        m_keys.erase(same);
    say(gardi::write({Act::Key, vk, scan, extended, down}));
    return true;
}

bool ScreenView::nativeEvent(const QByteArray& type, void* message, qintptr* result)
{
#ifdef Q_OS_WIN
    const MSG* m = static_cast<const MSG*>(message);
    switch (m->message) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP:
        if (key(int(m->wParam & 0xFF), int(m->lParam >> 16 & 0xFF), (m->lParam >> 24 & 1) != 0, m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN)) {
            *result = 0;
            return true;
        }
        break;
    case WM_CHAR:
    case WM_SYSCHAR:
    case WM_DEADCHAR:
    case WM_SYSDEADCHAR:
        if (m_using) { // oraya giden tuşun buradaki harfi
            *result = 0;
            return true;
        }
        break;
    }
#endif
    return QWidget::nativeEvent(type, message, result);
}

void ScreenView::resizeEvent(QResizeEvent*) { m_settle.start(); }
void ScreenView::showEvent(QShowEvent*)
{
    m_second.start();
    m_settle.start(0);
}
void ScreenView::hideEvent(QHideEvent*)
{
    m_second.stop();
    steer();
    ask();
}
void ScreenView::changeEvent(QEvent* e)
{
    if (e->type() == QEvent::WindowStateChange)
        m_settle.start();
    if (e->type() == QEvent::ActivationChange || e->type() == QEvent::WindowStateChange)
        steer();
    QWidget::changeEvent(e);
}
void ScreenView::closeEvent(QCloseEvent* e)
{
    if (isFullScreen())
        showNormal(); // tam ekranken saklanan yer pencereninki olsun
    QSettings().setValue(QStringLiteral("baglanti/ekranPenceresi"), saveGeometry());
    e->accept();
    if (onClosed)
        onClosed();
}

void ScreenView::toggleFull()
{
    m_bar = false;
    isFullScreen() ? showNormal() : showFullScreen();
}
void ScreenView::mouseDoubleClickEvent(QMouseEvent* e)
{
    if (m_using || !onPicture(e->position()) || (m_want && m_usable))
        mousePressEvent(e); // orada da çift tıklama olsun
    else
        toggleFull();
}
void ScreenView::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_F11 || (e->key() == Qt::Key_Escape && isFullScreen()))
        toggleFull();
    else
        QWidget::keyPressEvent(e);
}
