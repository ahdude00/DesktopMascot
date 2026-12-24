#pragma once

#include "Robot.h"
#include "Util.h"

#include <QPointF>
#include <QWidget>
#include <vector>

// Gardi uyurken ekranın alt köşesinde beliren yatak: karyola, yastık, yorgan.
// Gardi yattığında robotu da yatay olarak burada çizer (PetWindow o sırada boş kalır).
// Kendi koordinatları: yatağın zemin ortası (0,0), yastık +x yönünde, birimler robotunkiyle aynı.
class BedWindow : public QWidget {
    Q_OBJECT
public:
    explicit BedWindow(const Robot* robot);

    // Karyola; hayvanların yatağı ise bir ağacın dibi: ekrandaki yılbaşı ağacının ya da kendi çamının
    enum class Place { Bed, UnderTree, OwnPine };
    // floor: yatağın zemindeki orta noktası; head: +1 yastık sağda (sağ köşe), -1 solda. Açıkken yeniden
    // çağrılırsa uykuyu bölmeden taşınır.
    void open(QPointF floor, int head, double S, Place place = Place::Bed);
    bool den() const { return m_place != Place::Bed; }
    double floorX() const { return m_floor.x(); }
    void fold();                    // katlanıp kaybolur
    void setLying(bool on);         // yatar ve yorganı çeker / yorganı atıp kalkar
    void setRobotInside(bool on) { m_robotIn = on; }
    void tick(double dt);

    bool isOpen() const { return m_open; }
    double lie() const { return m_lie; }       // 0 ayakta, 1 yatıyor
    QPointF standPoint() const;                // yatağın üstünde ayakta dururken ayak noktası
    int head() const { return m_head; }
    int dream() const { return m_dreamOn ? m_dream : -1; } // gördüğü rüya, yoksa -1
    double dreamTime() const { return m_dreamT; }
    bool petting() const { return m_pet.petting(); }

signals:
    void poked();
    void petted();
    void menuRequested(const QPoint& globalPos);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent*) override;

private:
    struct Z {
        double x, y, life, max, size;
    };

    QPointF toWidget(QPointF bed) const; // yatak birimi -> pencere pikseli
    QPointF toBed(QPointF widget) const; // pencere pikseli -> yatak birimi
    double originX() const;              // yatağın zemin ortasının pencere içindeki x'i, birim
    void paintDen(QPainter& p, double k) const;
    void paintBed(QPainter& p, double k) const;
    QPointF aloft() const; // rüya bulutu ve z'ler alçakta yatanın başına yakın durur
    void startDream();
    void paintDream(QPainter& p);

    const Robot* m_robot;
    QPointF m_floor;
    int m_head = 1;
    double m_S = .62;
    Place m_place = Place::Bed;
    bool m_open = false, m_lyingT = false, m_robotIn = false;
    double m_bedK = 0, m_lie = 0, m_blanket = 0, m_zT = 0, m_time = 0;
    std::vector<Z> m_zs;
    PetSense m_pet;

    // Rüyalar: karıştırılmış bir torbadan sırayla, hepsi bitmeden tekrar yok
    Robot m_dreamBot; // rüyadaki minik Gardi
    std::vector<int> m_bag;
    int m_dream = -1;
    bool m_dreamOn = false;
    double m_dreamT = 0, m_dreamWait = 6, m_cloudK = 0;
};
