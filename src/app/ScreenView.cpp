#include "ScreenView.h"

#include "CardKit.h"

#include <QCloseEvent>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QScreen>
#include <QSettings>

using gardi::ScreenState;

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
    setMinimumSize(320, 200);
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
    update();
}

void ScreenView::refresh()
{
    bool all = false;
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
        }
        all = all || !(m_pointer == l.pointer);
        m_pointer = l.pointer;
        m_delay = l.delay;
    }
    if (all || before != pictureRect())
        update();
}

void ScreenView::ask()
{
    const bool seen = isVisible() && !isMinimized();
    const QSize s = size() * devicePixelRatioF();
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
    const double dpr = devicePixelRatioF(), w = width() * dpr, h = height() * dpr;
    double scale = std::min(w / m_picture->w, h / m_picture->h);
    if (std::abs(scale - 1) < 0.01)
        scale = 1;
    const double pw = std::round(m_picture->w * scale), ph = std::round(m_picture->h * scale);
    return {std::floor((w - pw) / 2) / dpr, std::floor((h - ph) / 2) / dpr, pw / dpr, ph / dpr};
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
        if (m_pointer.shown && !m_look.isNull() && m_screen.w > 0 && m_screen.h > 0) {
            const double sx = r.width() / m_screen.w, sy = r.height() / m_screen.h;
            p.setClipRect(r);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.drawImage(QRectF(r.x() + (m_pointer.x - m_hot.x()) * sx, r.y() + (m_pointer.y - m_hot.y()) * sy, m_look.width() * sx, m_look.height() * sy), m_look);
            p.setClipping(false);
        }
    }
    const QString text = trouble();
    if (text.isEmpty())
        return;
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
    ask();
}
void ScreenView::changeEvent(QEvent* e)
{
    if (e->type() == QEvent::WindowStateChange)
        m_settle.start();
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

void ScreenView::toggleFull() { isFullScreen() ? showNormal() : showFullScreen(); }
void ScreenView::mouseDoubleClickEvent(QMouseEvent*) { toggleFull(); }
void ScreenView::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_F11 || (e->key() == Qt::Key_Escape && isFullScreen()))
        toggleFull();
    else
        QWidget::keyPressEvent(e);
}
