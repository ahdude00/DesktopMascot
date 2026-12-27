#pragma once

#include "Play.h"
#include "Robot.h"
#include "Sculpt.h"
#include "Sound.h"

#include <QList>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <optional>
#include <vector>

// İki ayaklı karakterlerin ortak iskeleti, ayak ortası (0,0) olan robot birimlerinde; yaklaşık 235 birim
// boyundadırlar. Dört ayaklıların iskeleti Animal.h'dedir.
namespace Body {
inline constexpr double kShoulderX = 38, kShoulderY = -66; // kolun döndüğü yer
inline constexpr double kArm = 30;                         // omuzdan ele
inline constexpr double kFootX = 21, kFootY = -9;
inline constexpr double kHeadY = -84;                      // kafanın döndüğü yer (boyun)
inline constexpr double kEarX = 90, kEarY = -44;           // elini kulağına götürünce, kafa koordinatlarında
} // namespace Body

// Bir karakterin görünümü, sesi, sözleri ve sevdiği oyunlar. Bu sınıfın kendisi Gardi'dir: yeni bir
// karakter ondan türer, yalnızca farklı olan yerlerini değiştirir ve all() listesine eklenir. Değiştirmediği
// her şey Gardi'deki gibi kalır; duygular, uyarılar, oyunlar ve fizik zaten ortaktır.
class Character {
public:
    virtual ~Character() = default;

    static const Character& gardi();
    static const std::vector<const Character*>& all();
    static const Character& byId(const QString& id); // bilinmiyorsa Gardi

    virtual QString id() const { return QStringLiteral("gardi"); } // ayarlarda saklanır, değişmemeli
    virtual QString name() const { return QStringLiteral("Gardi"); }

    // ---- kişilik
    virtual QString hello() const; // seçilince
    virtual QStringList jokes() const;
    virtual QStringList petLines() const; // başı okşanınca
    virtual std::optional<Sound::Fx> moodSound(Mood m) const; // duyguya girerken
    virtual double voice(Sound::Fx) const { return 1; } // sesin perde çarpanı; kalın ses için < 1
    virtual QList<Playground::Kind> games(bool snowing) const;

    virtual QStringList hatchLines() const; // yumurtadan çıkınca
    virtual Sculpt::Part egg() const { return Sculpt::Part::Capsule; }

    virtual bool plays(Playground::Kind k) const; // bu oyuna bedeni uygun mu

    // ---- beden ölçüleri, ayak ortası (0,0)
    virtual bool animal() const { return false; } // dört ayaklı: bütün bedenini paintFigure ile kendisi çizer
    virtual QRectF box() const { return {-105.8, -284, 230, 300}; } // penceresinin kapladığı alan
    virtual QRectF hitBox(const Robot&) const { return {-82, -236, 164, 240}; }  // tıklanan yer
    virtual QRectF headBox(const Robot&) const { return {-82, -236, 164, 152}; } // okşanan yer
    virtual QPointF headPoint(const Robot&) const { return {0, -143}; }          // balon ve düğmeler buna göre durur
    virtual QPointF hand(const Robot&) const { return {}; }                      // elindeki şeyin yeri, baktığı yön +x
    virtual QPointF grip(const Robot&) const { return {}; }                      // imleci tuttuğu yer
    virtual double hideDepth() const { return 128; } // pencerenin arkasına saklanınca ne kadar batar
    virtual double edgeShift(double out) const { return -20 + 72 * out; } // ekranın kenarından ne kadar içeride
    virtual double shadow() const { return 60; }
    virtual QRectF iconBox(bool) const { return {-82.5, -238.6, 165, 165}; } // simgede görünen yeri

    virtual void live(Robot&, double) const {} // her karede: kendi iskeletinin hareketleri
    virtual void paintFigure(QPainter&, const Robot&, const Look&) const {}

    // ---- görünüm; her biri kendi parçasının koordinatlarında çizer
    virtual void paintFoot(QPainter& p, const Look& v, int side) const;             // ayağın ortası (0,0)
    virtual void paintArm(QPainter& p, const Look& v, int side, double len) const;  // omuz (0,0), el (0,len)
    virtual void paintBody(QPainter& p, const Look& v) const;                       // ayak ortası (0,0)
    virtual void paintHead(QPainter& p, const Look& v) const;                       // boyun (0,0)
    virtual void paintPalm(QPainter& p, const Look& v, int side) const;             // kulaktaki avuç, boyun (0,0)
    virtual void paintSanta(QPainter& p, const Look& v) const;                      // yılbaşı şapkası, boyun (0,0)
    virtual void paintWear(QPainter& p, const Look& v) const;                       // kulaklık ve öteki başlıklar, boyun (0,0)

protected:
    virtual void paintEye(QPainter& p, const Look& v, double cx, double cy, const EyeParams& e, int side, EyeShape shape) const;
    virtual void paintMouth(QPainter& p, const Look& v, double mx, double my) const;
    void paintLamp(QPainter& p, const Look& v) const;
    void paintHats(QPainter& p, const Look& v, bool side) const; // başlığın oturduğu yer (0,0); side: hayvanın yandan görünen başı
    static void paintDrop(QPainter& p, QPointF at, double size, double alpha); // ter damlası
};
