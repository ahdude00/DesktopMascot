#pragma once

#include "Character.h"
#include "Robot.h"
#include "Snow.h"
#include "Util.h"

#include <QElapsedTimer>
#include <QRectF>
#include <QSet>
#include <QStringList>
#include <QVector>
#include <QWidget>
#include <memory>
#include <functional>
#include <optional>

class BedWindow;

// Gardi'nin şeffaf, her zaman üstte duran penceresi. Fizik (yer çekimi, zıplama, yürüme),
// üzerinde durulabilen platformlar (görev çubukları ve pencere üst kenarları), saklanma,
// sürükle-bırak ve fare etkileşimleri burada; ne zaman ne yapacağına Brain karar verir.
class PetWindow : public QWidget {
    Q_OBJECT
public:
    enum class Mode { Ground, Charge, Air, Drag, Hide, Edge, Leap, Grip }; // Edge: ekranın yanından başını uzatıyor; Leap, Grip: bir pencereye atlıyor, tutunuyor
    enum class Bed { None, Going, Hopping, Lying, Rising }; // yatağa yürüyor / atlıyor / yatıyor / kalkıyor
    enum class ChaseEnd { GaveUp, Released, Escaped }; // yakalayamadı / kendisi bıraktı / sen kurtuldun

    explicit PetWindow(QWidget* parent = nullptr);
    ~PetWindow() override;

    Robot& robot() { return m_robot; }
    void setCharacter(const Character& c); // penceresi de onun boyuna göre ayarlanır
    bool facesLeft() const { return m_robot.character().animal() && m_robot.beast.turnTo < 0; } // sözleri sırtını kapatmasın
    QPointF speaker() const; // balon, düğmeler ve kart için: başı Gardi'ninki kadar yukarıda olan bir ayak noktası
    Mode mode() const { return m_mode; }
    bool shaking() const { return m_shaking; }
    bool isIdle() const
    {
        return m_mode == Mode::Ground && !m_walkTo && !chasing() && !holding() && m_bed == Bed::None && !petting() && !m_puppet;
    }
    bool petting() const; // şu an başı okşanıyor (ayaktayken ya da yatakta)
    Bed bedState() const { return m_bed; }
    const BedWindow* bedWindow() const { return m_bedWin.get(); }
    bool chasing() const { return m_chaseT > 0; }
    bool holding() const { return m_holdT > 0; }
    bool onWindow() const { return m_mode == Mode::Ground && m_support.hwnd != 0; }
    bool hiding() const { return m_mode == Mode::Hide; }
    bool atEdge() const { return m_mode == Mode::Edge; }
    bool dragged() const { return m_mode == Mode::Drag && m_moved >= 6; } // tıklama değil, sürükleme
    QPointF feet() const { return {m_fx, m_fy}; }
    double scale() const { return m_S; }
    QRect screenArea() const;
    static QRectF nativeToLogical(const QRect& r); // fiziksel ekran pikseli -> Qt koordinatı
    const QVector<Snow::Window>& windows() const { return m_windows; } // görünen pencereler, üstten alta

    void step(double dt);
    void jump(double power, double vx = 0);
    bool jumpTo(QPointF target);
    std::optional<QPointF> pickJumpTarget(bool windowsOnly) const;
    void walkTo(double x);
    void walkRandom();
    void walkToEdge();
    void walkToScreenCenter();
    void stopWalking() { m_walkTo.reset(); }
    // Görev çubuğunda x'e yürür; bir pencerenin üstündeyse önce o taraftaki kenardan iner. Vardıysa true.
    bool walkOnGround(double x);
    bool walking() const { return m_walkTo.has_value(); }
    std::pair<double, double> supportSpan() const { return {m_support.x1, m_support.x2}; } // üstünde durduğu kenar
    void setSpeed(double k) { m_speedK = k; } // yürüme hızı çarpanı (oyunlarda koşar)
    void setLean(double deg) { m_extraLean = deg; } // öne/yana eğilme (çiçek koparırken)
    // Kukla: Gardi yerinde durur, kendi penceresi onu çizmez ve tıklanmaz; onu bir sahne penceresi
    // (ör. şezlong) çizer.
    void setPuppet(bool on);
    bool puppet() const { return m_puppet; }
    // Kuklayken fizik çalışmaz; ayakların yerini (ör. uçan süpürge) sahne söyler, konuşma balonu da onu izler.
    void setPuppetFeet(QPointF feet);
    void glance(QPointF dir, double sec);
    bool hideBehind();
    void popOut(bool found, bool announce = true);
    // Sürüklenip ekranın dış kenarına bırakılınca oraya saklanır; imleç yaklaşınca ya da peek açıkken uzanır.
    void setPeek(bool on) { m_peek = on; }
    void leaveEdge(); // içeri zıplar
    // Köşesi dolu ekran (yılbaşı ağacı): yatak, kale ve şezlong o ekranda öbür köşeye kurulur.
    void reserveCorner(const QRect& area, int side) { m_reserved = area; m_reservedSide = side; }
    int freeCorner(int want) const { return m_reserved.isValid() && screenArea() == m_reserved ? -m_reservedSide : want; }
    // Pencerenin yan kenarına atlar, tutunup tırmanır (gripped, sonra climbed). Pencere sallanınca o da savrulur.
    bool climb(quintptr hwnd);
    void letGo();
    bool gripping() const { return m_mode == Mode::Leap || m_mode == Mode::Grip; }
    void recall(); // imlecin olduğu ekranın üstünden aşağı bırakır
    // İmleci sec saniye kovalar; yakalarsa bir süre tutup sağa sola çekiştirir.
    // Herhangi bir fare tuşu ya da Esc imleci hemen kurtarır.
    bool chase(double sec);
    void stopChase() { endChase(ChaseEnd::Escaped, false); }
    // Ekranın en yakın alt köşesinde yatak açar, oraya yürüyüp yatar. wakeUp yorganı atıp kalkar.
    void goToBed();
    // Hayvanlar bir ağacın dibinde uyur. find: o ekrandaki ağacın x'i; yoksa kendi çamının altında yatar.
    void setDen(std::function<std::optional<double>(const QRect& area)> find) { m_den = std::move(find); }
    void moveBed(); // karakter ya da ağaç değişti: uykusunu bölmeden doğru yere geçer
    void wakeUp();
    void place(QPointF feet, QPointF velocity); // verilen noktadan havaya bırakır
    QString describeWorld() const;              // test/hata ayıklama için platform listesi

    // Explorer'dan üstüne dosya ya da klasör bırakılabilir. Onları alıp götürmez, yalnızca yollarını öğrenir.
    // who: isteyen huy; en az biri istedikçe açık kalır
    void setOffers(const void* who, bool on);
    bool offersToOthers(const void* who) const { return m_takers.size() > int(m_takers.contains(who)); }
    // Bırakılanı önce o görür (öbür bilgisayara taşıma): true dönerse offered yayılmaz. O da beklememeli.
    std::function<bool(const QStringList&)> taker;
    void handOver(const QStringList& paths) { emit offered(paths); } // taker vazgeçti, ötekilere kaldı
    // Onun yerine çizilen pencere (yatak, sahne): oraya bırakmak da ona bırakmaktır
    void shareOffers(QWidget* w);

signals:
    void poked();
    void petted();
    void released(bool shaken);
    void landed(double impact, bool fellOff);
    void hideEnded(bool found);
    void gripped(quintptr hwnd); // kenara tutundu
    void climbed();              // yukarı çekti kendini, sallamaya hazır
    void tucked(); // kenara saklandı
    void riding();
    void caught();
    void bedPoked();
    void chaseEnded(PetWindow::ChaseEnd how);
    void menuRequested(const QPoint& globalPos);
    // Bırakan program cevap bekler: bunlara bağlanan hiçbir şey beklememeli
    void offering(const QStringList& paths); // üstüne getirildi, daha bırakılmadı
    void offerGone();                        // bırakmadan uzaklaştı
    void offered(const QStringList& paths);

protected:
    bool event(QEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;

private:
    // Üzerinde durulabilen yatay kenar. hwnd == 0 ise bir görev çubuğunun üstüdür.
    struct Platform {
        double x1 = 0, x2 = 0, y = 0;
        quintptr hwnd = 0;
    };

    QPointF feetLocal() const;
    QPointF toRobot(QPointF widgetPos) const;
    bool hit(QPointF widgetPos) const;
    bool offer(QEvent* e); // sürükleyip bırakma olayıysa işler
    bool headHit(QPointF widgetPos) const;
    double groundAt(double x, double y) const;
    std::optional<Platform> platformAt(double x, double y) const;
    std::optional<double> columnBottom(double x) const;
    QRectF desktopBounds() const;
    void refreshWorld();
    void followSupport(double dt);
    void land(double impact);
    int outerEdge(QPointF global) const; // -1 sol, 1 sağ, 0 kenarda değil
    void updateEdge(double dt);
    std::optional<QPointF> gripPoint(); // tutunduğu pencerede ayaklarının yeri
    void updateGrip(double dt);
    void fall(double vx);
    void syncWindow();
    void updateChase(double dt);
    void updateHold(double dt);
    void endChase(ChaseEnd how, bool announce = true);
    QPointF handPoint() const;
    void updateBed();
    void openBed();
    void cancelBed();
    bool bedLocked() const { return m_bed == Bed::Lying || m_bed == Bed::Rising; }
    bool locked() const { return bedLocked() || m_puppet; }

    Robot m_robot;
    double m_S = .62;
    Mode m_mode = Mode::Ground;
    double m_fx = 0, m_fy = 0, m_vx = 0, m_vy = 0;
    std::optional<double> m_walkTo;
    double m_walkDir = 0;
    double m_chargeT = 0, m_jumpV = 0, m_jumpVx = 0;
    bool m_fellOff = false;
    double m_lastFx = 0, m_lastVx = 0;

    QVector<Platform> m_platforms;
    QVector<Snow::Window> m_windows;
    double m_worldT = 0;
    Platform m_support;     // üzerinde durduğu (ya da arkasına saklandığı) kenar
    QRectF m_supportRect;   // destek pencerenin son bilinen dikdörtgeni
    qint64 m_lastRideSignal = -100000;

    double m_hideDepth = 0, m_hideT = 0, m_hideDriftT = 0, m_hideX = 0;
    int m_edgeSide = 0;                 // hangi kenarda
    double m_edgeX = 0, m_edgeOut = 0;  // kenarın x'i; 0 saklı .. 1 uzanmış
    bool m_peek = false;
    quintptr m_gripHwnd = 0;
    int m_gripSide = 1, m_gripOut = 1;  // hangi kenar; 1 dışından, -1 içinden asılıyor
    double m_gripT = 0, m_leapT = 0;
    bool m_climbed = false;
    QPointF m_leapFrom;
    QRect m_reserved;
    int m_reservedSide = 0;
    std::optional<QPointF> m_glanceDir;
    double m_glanceT = 0;

    bool m_dragging = false;
    Mode m_prevMode = Mode::Ground;
    QPointF m_dragOff, m_pressPos;
    double m_moved = 0, m_dvx = 0, m_dvy = 0;
    int m_lastSign = 0;
    QVector<qint64> m_reversals;
    bool m_shaking = false;
    QElapsedTimer m_pressTimer, m_moveTimer;

    double m_chaseT = 0, m_chaseJumpCd = 0;
    double m_holdT = 0, m_tugT = 0, m_tugDir = 1;
    QPoint m_heldAt; // imleci en son koyduğumuz yer; kullanıcının çekişi buna göre ölçülür

    std::unique_ptr<BedWindow> m_bedWin;
    Bed m_bed = Bed::None;
    bool m_bedAirborne = false;
    std::function<std::optional<double>(const QRect&)> m_den;

    PetSense m_petSense;
    QSet<const void*> m_takers;
    bool m_offer = false; // üstünde sürüklenen bir dosya ya da klasör var
    bool m_puppet = false, m_calmFrame = false;
    double m_speedK = 1, m_extraLean = 0;

    QElapsedTimer m_clock;
    QPoint m_lastCursor;
    qint64 m_cursorMovedAt = -100000;
};
