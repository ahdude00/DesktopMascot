#pragma once

#include <QPointF>
#include <QRectF>
#include <QVector>
#include <QWidget>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

// Bütün ekranlara yağan kar. Pencerelerin üstünde ve görev çubuğunda birikir, pencerelerin altından
// sarkıtlar uzar. Pencere oynayınca üstündekiler aşağı dökülür. Tıklamaları engellemez.
//
// Her ekranda tek bir saydam katman vardır ve her karede yalnızca değişen küçük parçaları tazelenir; tam ekran
// bir pencereyi baştan boyamak işlemciyi boşuna yorardı.
class Snow {
public:
    struct Window {
        quintptr hwnd;
        QRectF rect;
    };

    Snow();
    ~Snow();

    void setOn(bool on); // kapanınca birikenler de silinir
    bool on() const { return m_on; }
    void setShown(bool on); // tam ekran uygulamada gizlenir
    void raise();
    void tick(double dt, const QVector<Window>& windows); // pencereler üstten alta sırayla

    // --- Gardi'nin kar işleri. area: ekranın kullanılabilir alanı; kütle birimi: bir piksel yükseklikte bir sütun
    double level(const QRect& area) const;                   // görev çubuğundaki ortalama yükseklik, piksel
    double heightAt(double x, double y) const;               // zemindeki yükseklik
    double take(const QRect& area, double x0, double x1);    // aradaki karı alır, kütlesini döndürür
    void add(const QRect& area, double x, double mass);      // yığın olarak bırakır
    void burst(QPointF at, double mass, int pieces, QPointF v, double spread); // parçalar uçuşur, düşünce birikir
    void throwBall(QPointF from, QPointF to, double sec, double r, std::function<void()> onHit);
    std::optional<QPointF> findIcicle(QPointF from, double maxDx) const; // atılabilecek bir sarkıtın ortası
    bool knock(QPointF at, double r);                        // oradaki sarkıtları düşürür
    // Masaüstü simgeleri (resimlerinin kareleri). Yeri değişenin ya da silinenin karı dökülür.
    void setIcons(const QVector<QRectF>& icons);
    double onWindow(double x, double y) const;               // o pencere kenarındaki ortalama kar
    void shove(double x0, double x1, double y, double vx);   // pencere üstündeki karı yandan aşağı iter
    void fill(double k);                                     // denemek için: hemen k oranında doldurur

    static constexpr double kGroundMax = 14, kWindowMax = 11;

private:
    friend class SnowLayer;
    struct Ground {
        QRect area;
        std::vector<float> h;
        double cap = kGroundMax; // ekranı kaplayan pencere varken daha alçak: altındaki durum çubuğu görünsün
        std::unique_ptr<QWidget> layer;
        QVector<QRectF> dirty;
        double y() const { return area.bottom() + 1; }
    };
    struct Icicle {
        double x, len, max, w, rate; // x: pencerenin soluna göre
    };
    struct Cap { // bir pencerenin üstündeki kar ve altındaki sarkıtlar
        quintptr hwnd;
        QRectF rect;
        std::vector<float> h;
        std::vector<Icicle> ice;
        QVector<QPair<double, double>> top, bottom; // görünen kenar parçaları (ekran koordinatı)
        double still = 0, nextIce = 3;
        bool seen = true;
    };
    struct Perch { // bir masaüstü simgesinin tepesindeki kar
        QRectF rect;
        double snow = 0; // 0..1
        int seed = 0;    // biçimi ve şapkası buna göre
        QVector<QPair<double, double>> open; // pencerelerin örtmediği kısmı
        QRectF reach() const { return rect.adjusted(-8, -30, 14, -rect.height() + 16); }
    };
    struct Flake {
        int g;
        double x, y, v, r, ph, sway;
        QRectF last;
    };
    struct Clump { // düşen kar topağı ya da kopmuş sarkıt
        QPointF p, v;
        double mass, r, rot, spin, len; // len > 0: sarkıt
        double life;                    // > 0: birikmez, bu sürede söner
        QRectF last;
    };
    struct Ball {
        QPointF from, v;
        double t, sec, r;
        std::function<void()> hit;
        QRectF last;
    };

    void syncScreens();
    void syncWindows(const QVector<Window>& windows);
    void shed(Perch& k);
    void shed(Cap& c, double fromX, double toX, bool ice);
    void step(double dt);
    void deposit(std::vector<float>& h, double pos, double mass, double cap, double taper);
    Ground* groundAt(double x, double y);
    const Ground* groundAt(double x, double y) const { return const_cast<Snow*>(this)->groundAt(x, y); }
    Ground* groundOf(const QRect& area);
    void mark(const QRectF& r);
    void markGround(Ground& g, double x0, double x1);
    void flush();
    void paint(QPainter& p, const QRectF& r, const Ground& g) const;
    Flake newFlake(int g, bool anywhere) const;

    bool m_on = false, m_shown = true;
    double m_acc = 0, m_screenT = 0, m_settleT = 0, m_iceGap = 8, m_t = 0;
    int m_settles = 0;
    std::vector<Ground> m_grounds;
    std::vector<Cap> m_caps;
    std::vector<Perch> m_perches;
    std::vector<Flake> m_flakes;
    std::vector<Clump> m_clumps;
    std::vector<Ball> m_balls;
};
