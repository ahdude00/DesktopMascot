#pragma once

#include <QImage>
#include <QPixmap>
#include <QPointF>
#include <QWidget>
#include <memory>
#include <vector>

// Yılbaşı ağacı: ekranın alt köşesinde hep durur. Fareye tamamen geçirgendir, altındaki pencereyi kullanmanı
// engellemez. Durağan kısmı bir kez çizilir; yalnızca ışıklar, yıldız ve birkaç kar tanesi tazelenir.
class Tree : public QWidget {
public:
    Tree();
    ~Tree() override;

    void setCorner(int side); // -1 sol, 1 sağ
    int side() const { return m_side; }
    void setMargin(double px); // ağacın ekranın kenarına uzaklığı
    double margin() const { return m_margin; }
    static constexpr double kMargin = 34;
    QRect area() const { return m_area; } // durduğu ekranın kullanılabilir alanı
    double feetX() const;                 // ağacın ortası, ekran koordinatında
    void place(double S);                 // ekran düzeni değiştiyse yerini yeniler
    void tick(double dt);
    void sparkle(double sec) { m_sparkT = sec; } // ışıklar hızla döner
    void fireworks(double sec) { m_fireT = sec; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    struct Flake {
        double x, y, v, r, ph;
    };
    struct Spark {
        QPointF p, v;
        double life, max;
        QColor c;
    };
    void renderStill();   // hemen hazır olan yassı çizim
    void requestSculpt(); // üç boyutlusu bir iş parçacığında hazırlanır, bitince yerine geçer

    QRect m_area;
    QPixmap m_still;
    bool m_sculpted = false;
    struct Job;
    std::shared_ptr<Job> m_job;
    int m_side = -1;
    double m_margin = kMargin;
    double m_S = 0, m_t = 0, m_frame = 0, m_checkT = 0, m_sparkT = 0, m_fireT = 0, m_nextBurst = 0;
    std::vector<Flake> m_flakes;
    std::vector<Spark> m_sparks;
};
