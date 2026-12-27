#pragma once

#include "Character.h"

#include <QColor>
#include <QTransform>
#include <vector>

// Bir hayvanın çizimi: dört ayak üstünde, sola bakarken, ayak ortası (0,0) olan robot birimlerinde.
// "Up" başı yukarıda, "Low" başı önde duruştur; noktaları bire bir eşleşir ve aralarında geçilir.
struct AnimalShape {
    using Points = std::vector<QPointF>;
    struct Leg {
        Points outline;
        std::vector<Points> claws;
        QPointF hip;   // gövdeye bağlandığı yer
        double shift;  // öne bakarken gövdeye göre kayması
    };
    struct Head {
        QPointF at;    // boynun ucu
        double pitch;  // burnunun eğimi, derece; artı aşağı
        double size;
    };
    Points bodyUp, bodyLow, mantleUp, mantleLow; // gövdenin silüeti ve sırtındaki açık renk örtü
    Points backBody, backBand, backMantle;       // arkasına bakarken: gövde, boynundaki ve sırtındaki örtü
    Leg legs[4];                                 // ön, ön, arka, arka
    Points head, stripe, sneer, jaw;             // kafa: boyun (0,0), burun +x yönünde
    QPointF eye, mouth, cheek, snout, crown, ear; // kafanın koordinatlarında
    Head up, low, back;
    QPointF neck, rump, tail;                    // boynun, sağrının ve kuyruğun döndüğü yerler
    QColor dark, darkLo, light, lightLo, claw;
};

// Dört ayaklı karakterlerin ortak iskeleti: yürüme, koşma, zıplama, oturma, yatma, kazma, tırmanma, arkasına
// bakma ve sallanan kuyruk. Yeni bir hayvan yalnızca çizimini (shape) ve kişiliğini verir.
class Animal : public Character {
public:
    bool animal() const override { return true; }
    bool plays(Playground::Kind k) const override;
    QList<Playground::Kind> games(bool snowing) const override;

    void live(Robot& r, double dt) const override;
    void paintFigure(QPainter& p, const Robot& r, const Look& v) const override;

    QRectF box() const override { return {-190, -350, 380, 400}; }
    QRectF hitBox(const Robot& r) const override;
    QRectF headBox(const Robot& r) const override;
    QPointF headPoint(const Robot& r) const override;
    QPointF hand(const Robot& r) const override;
    QPointF grip(const Robot& r) const override; // imleci ağzıyla tutar
    double hideDepth() const override { return 96; }
    double edgeShift(double out) const override { return -118 + 74 * out; }
    double shadow() const override { return 118; }
    QRectF iconBox(bool santaHat) const override;

protected:
    virtual const AnimalShape& shape() const = 0;

private:
    struct Pose;
    Pose pose(const Robot& r, const Look& v) const;
    void paintGlasses(QPainter& p, const Look& v, QPointF eye) const;
    void paintHeadAt(QPainter& p, const Robot& r, const Look& v, const Pose& q) const;
};
