#pragma once

#include "Robot.h"
#include "Sound.h"

#include <QList>
#include <QObject>
#include <QPoint>
#include <functional>
#include <memory>
#include <optional>

class PetWindow;
class Snow;
class QWidget;

// Gardi'nin kendi kendine oyunları: ekranın köşesinde futbol, görev çubuğunda çiçek toplama,
// şezlongda kokteylle deniz keyfi, cadı süpürgesiyle ekranlarda uçuş. Sahne (kale, top, çiçekler,
// deniz, şezlong, süpürge) ayrı şeffaf pencerelerde çizilir. Gardi'yi PetWindow yürütür; şezlongda ya da
// süpürgedeyken onu sahne penceresi çizer.
// Ne zaman oynayacağına Brain karar verir; oyun konuşmak, ses ve duygu için sinyal yollar.
class Playground : public QObject {
    Q_OBJECT
public:
    enum class Kind { None, Football, Flowers, Beach, Broom, Burrow, Roll, Dance, Hatch, Reflex, // Reflex: bir huyun kendi oyunu; sonrakiler karda
                      Sweep, Snowball, Snowman, Sled, Angel, Slide, BigBall };
    class Activity;

    explicit Playground(PetWindow* pet, QObject* parent = nullptr);
    ~Playground() override;

    Kind kind() const;
    bool active() const { return bool(m_act); }
    bool start(Kind k); // Gardi müsait değilse false
    bool start(const std::function<std::unique_ptr<Activity>(Playground*)>& make); // huyun oyunu
    void drop();        // hemen, toplanmadan biter (görünmüyorken)
    bool cut() const { return m_cut; } // şimdiki (ya da az önce biten) oyun yarıda kesildi
    void stop();        // nazikçe bitirir: sahne toplanır, şezlongdan kalkar
    void step(double dt);
    void setShown(bool on); // tam ekran uygulama açıkken sahne gizlenir
    bool shown() const { return m_shown; }
    std::optional<Mood> mood() const; // oyunun Gardi'ye verdiği ruh hali
    QList<QWidget*> windows() const;  // test için: görünen sahne pencereleri
    static QString label(Kind k);

    PetWindow* pet() const { return m_pet; }
    Snow* snow() const { return m_snow; }
    void setSnow(Snow* s) { m_snow = s; }

signals:
    void said(const QString& text, int ms);
    void sound(Sound::Fx fx, double pitch, double gain);
    void moodFor(Mood m, double sec);
    void poked(); // sahneye (ör. şezlonga) tıklandı
    void menuRequested(const QPoint& globalPos);
    void finished(Playground::Kind k);

private:
    bool begin(std::unique_ptr<Activity> a);
    void finish();

    PetWindow* m_pet;
    Snow* m_snow = nullptr;
    std::unique_ptr<Activity> m_act;
    bool m_shown = true, m_cut = false;
};
