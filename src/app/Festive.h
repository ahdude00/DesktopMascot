#pragma once

#include "Snow.h"

#include <QDate>
#include <QImage>
#include <QRect>
#include <QString>
#include <QVector>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

// Yılbaşı süsleri: ekranların tepesinde ışık teli, ağacın yanında kurabiye ev ve geri sayım tabelası, ara ara
// geyikli kızağıyla geçip hediye bırakan Noel Baba. Hediye dışında hepsi tıklamaları alttakine geçirir.
class Festive {
public:
    Festive();
    ~Festive();

    void setOn(bool decor, bool santa);
    void setShown(bool on); // tam ekran uygulamada gizlenir
    void raise();
    // treeX: ağacın ortası; side: ağacın köşesi. calm: "Sessiz"ken Noel Baba geçmez
    void tick(double dt, double S, const QRect& area, double treeX, int side, const QVector<Snow::Window>& windows, bool calm);
    void flyNow(); // denemek için

    std::optional<double> giftX() const; // yere inmiş, açılmayı bekleyen hediye
    QString openGift();                  // açar; içinden ne çıktığını söyler
    std::function<void(const QString&)> onOpenedByUser;

    static QString countdown(const QDate& today, int hour, QString* small); // tabelanın iki satırı

private:
    class Pane;
    struct Lights {
        QRect area;
        std::unique_ptr<Pane> pane;
        QVector<QPair<double, double>> open; // pencerelerin örtmediği parçalar
        QImage still;                        // tel ve sönük ampuller
        QVector<QImage> lit;
    };
    enum class Gift { None, Falling, Landed, Opening };

    void syncLights(const QVector<Snow::Window>& windows);
    void tickSanta(double dt, bool calm);
    bool sleighReady(double k) const;
    void tickGift(double dt);
    void paintLights(QPainter& p, Lights& l) const;
    void paintCorner(QPainter& p) const;
    void paintSanta(QPainter& p) const;
    void paintGift(QPainter& p) const;

    bool m_decor = false, m_santa = false, m_shown = true;
    double m_S = .62, m_t = 0, m_treeX = 0, m_lightT = 0, m_cornerT = 0, m_checkT = 0;
    QRect m_area;
    int m_side = -1;
    std::vector<Lights> m_lights;
    std::unique_ptr<Pane> m_corner;

    std::unique_ptr<Pane> m_sky;
    bool m_flying = false;
    double m_next = 0, m_x = 0, m_y = 0, m_dropAt = 0;
    int m_dir = 1;

    std::unique_ptr<Pane> m_box;
    Gift m_gift = Gift::None;
    double m_gx = 0, m_gy = 0, m_gT = 0;
    int m_inside = 0;
};
