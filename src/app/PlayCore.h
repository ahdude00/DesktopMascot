#pragma once

// Play.cpp ile SnowPlay.cpp'nin ortak temeli: çizim yardımcıları, sahne penceresi ve oyunların taban sınıfı.

#include "Play.h"
#include "Character.h"
#include "PetWindow.h"
#include "Util.h"

#include <QLineF>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QStringList>
#include <QTransform>
#include <QWidget>
#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace PlayKit {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kGravity = 2600; // PetWindow ile aynı

inline const QColor kOutline(23, 34, 42);
inline const QColor kWood(0xC9, 0x8B, 0x5B), kWoodLo(0x9C, 0x65, 0x3D);
inline const QColor kLeaf(0x4E, 0x9A, 0x3E), kLeafLo(0x35, 0x74, 0x2B);

inline double smooth(double t)
{
    t = clampd(t, 0, 1);
    return t * t * (3 - 2 * t);
}

inline double easeOutBack(double t)
{
    t = clampd(t, 0, 1);
    const double c1 = 1.70158, c3 = c1 + 1, u = t - 1;
    return 1 + c3 * u * u * u + c1 * u * u;
}

inline QPainterPath roundRect(double x, double y, double w, double h, double r)
{
    QPainterPath p;
    p.addRoundedRect(QRectF(x, y, w, h), r, r);
    return p;
}

inline QPainterPath circle(QPointF c, double r)
{
    QPainterPath p;
    p.addEllipse(c, r, r);
    return p;
}

inline QLinearGradient vgrad(double y0, double y1, const QColor& a, const QColor& b)
{
    QLinearGradient g(0, y0, 0, y1);
    g.setColorAt(0, a);
    g.setColorAt(1, b);
    return g;
}

inline QPen roundPen(const QColor& c, double w)
{
    return QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
}

inline void fillStroke(QPainter& p, const QPainterPath& path, const QBrush& fill, double w = 3)
{
    p.fillPath(path, fill);
    p.strokePath(path, roundPen(kOutline, w));
}

inline QString pick(const QStringList& list)
{
    return list.at(int(rnd01() * list.size()) % list.size());
}

inline double lerp(double a, double b, double k) { return a + (b - a) * k; }

// Sahne penceresi: şeffaf, her zaman üstte; içi küresel (ekran) koordinatlarında çizilir.
// Boş pikseller tıklamayı alttaki pencereye geçirir.
class PropWindow : public QWidget {
public:
    std::function<void(QPainter&)> paintFn;
    std::function<bool(QMouseEvent*)> pressFn; // true dönerse tıklama işlendi

    explicit PropWindow(Playground* pg)
        : m_pg(pg)
    {
        setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool | Qt::NoDropShadowWindowHint
                       | Qt::WindowDoesNotAcceptFocus);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_NoSystemBackground);
        setWindowTitle(QStringLiteral("Gardi oyun"));
    }

    void setArea(const QRectF& r)
    {
        setGeometry(QRect(int(std::floor(r.left())), int(std::floor(r.top())), int(std::ceil(r.width())) + 1,
                          int(std::ceil(r.height())) + 1));
    }
    // İstenen görünürlük; tam ekran uygulamada Playground hepsini gizler.
    void want(bool on)
    {
        m_want = on;
        setVisible(on && m_pg->shown());
    }
    bool wanted() const { return m_want; }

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
        if (pressFn && pressFn(e))
            return;
        if (e->button() == Qt::RightButton)
            emit m_pg->menuRequested(e->globalPosition().toPoint());
        else if (e->button() == Qt::LeftButton)
            emit m_pg->poked();
    }

private:
    Playground* m_pg;
    bool m_want = false;
};

} // namespace PlayKit

// ---------------------------------------------------------------- oyunların ortak tabanı

class Playground::Activity {
public:
    explicit Activity(Playground* pg)
        : pg(pg), pet(pg->pet()), S(pet->scale())
    {
    }
    virtual ~Activity()
    {
        // Gardi'yi oyundan önceki hâline döndür
        Robot& r = pet->robot();
        r.held = Held::None;
        r.heldSide = 1;
        r.bouquet.clear();
        r.armPose = r.kick = r.shades = r.earCup = r.hat = r.gape = r.hug = 0;
        r.heading = 0;
        r.sitting = r.digging = r.armBoth = false;
        r.beast.bend = r.beast.spin = r.beast.flat = r.beast.dance = 0;
        pet->setSpeed(1);
        pet->setLean(0);
        if (pet->puppet())
            pet->setPuppet(false);
    }
    virtual Kind kind() const { return Kind::Reflex; } // huyların oyunları bunu değiştirmez
    virtual bool begin() = 0;
    virtual void step(double dt) = 0;
    virtual void stop() = 0;
    virtual bool done() const = 0;
    virtual std::optional<Mood> mood() const { return Mood::Happy; }

    void setShown(bool on)
    {
        for (PlayKit::PropWindow* w : wins)
            w->setVisible(on && w->wanted());
    }
    QList<QWidget*> windows() const
    {
        QList<QWidget*> v;
        for (PlayKit::PropWindow* w : wins)
            if (w->isVisible())
                v.append(w);
        return v;
    }

protected:
    PlayKit::PropWindow* makeWindow()
    {
        m_owned.push_back(std::make_unique<PlayKit::PropWindow>(pg));
        wins.append(m_owned.back().get());
        pet->shareOffers(wins.last());
        return m_owned.back().get();
    }
    void say(const QString& text, int ms) { emit pg->said(text, ms); }
    void sfx(Sound::Fx fx, double pitch = 1, double gain = 1) { emit pg->sound(fx, pitch, gain); }
    void feel(Mood m, double sec) { emit pg->moodFor(m, sec); }
    Robot& robot() { return pet->robot(); }
    double fx() const { return pet->feet().x(); }

    Playground* pg;
    PetWindow* pet;
    double S;
    QList<PlayKit::PropWindow*> wins;

private:
    std::vector<std::unique_ptr<PlayKit::PropWindow>> m_owned;
};

// EggPlay.cpp: açılışta yumurtadan çıkma
std::unique_ptr<Playground::Activity> makeHatch(Playground* pg);

// AnimalPlay.cpp. Tünel:
std::unique_ptr<Playground::Activity> makeBurrow(Playground* pg);
// Yuvarlanma, dans, karnının üstünde kayma, kartopu yuvarlama
std::unique_ptr<Playground::Activity> makeRomp(Playground* pg, Playground::Kind k);

// SnowPlay.cpp: süpürme, kar topu, kardan adam. Kar kapalıysa boş döner.
std::unique_ptr<Playground::Activity> makeSnowActivity(Playground* pg, Playground::Kind k);
