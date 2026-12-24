#pragma once

#include "ClaudeBridge.h"
#include "Play.h"
#include "Robot.h"
#include "Sound.h"

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QTimer>
#include <optional>

#include "PetWindow.h"

class Bubble;

// Gardi'nin karar veren kısmı: hangi duyguda olacağı, kendi kendine ne yapacağı,
// Claude bildirimlerini nasıl ve ne kadar ısrarla haber vereceği.
class Brain : public QObject {
    Q_OBJECT
public:
    Brain(PetWindow* pet, Bubble* bubble, QObject* parent = nullptr);

    Mood baseMood() const { return m_base; }
    void setBaseMood(Mood m, bool persist = true);
    bool autoMode() const { return m_auto; }
    void setAutoMode(bool on, bool persist = true);
    bool fastMode() const { return m_fast; }
    void setFastMode(bool on);

    void jump();
    void wave();
    void walk();
    void joke();
    void wordle(int length);
    void chase();
    void play(Playground::Kind k); // menüden: futbol, çiçek, deniz
    Playground& playground() { return m_play; }
    void simulate(ClaudeEvent::Kind kind);
    void dismissAlerts();

public slots:
    void onClaudeEvent(const ClaudeEvent& e);

private:
    struct Alert {
        ClaudeEvent::Kind kind;
        QString sessionId;
        QString project;
        quintptr hwnd = 0;  // Claude'un çalıştığı terminal penceresi (biliniyorsa)
        double age = 0;     // sen bilgisayarın başındayken geçen bekleme süresi
        double shownFor = 0;
    };

    void tick();
    Mood resolveMood();
    void setTemp(Mood m, double sec);
    void say(const QString& text, int ms = 0);
    void restoreBubble();
    void pauseAuto(double sec);
    void autoAct();
    void tellJoke();

    void addAlert(const ClaudeEvent& e, bool allowSoft);
    void removeAlerts(const QString& sessionId, bool onlyWaiting);
    void updateAlerts(double dt);
    void onLevel(int level);
    void onAllResolved(int previousLevel);
    void softNotice(ClaudeEvent::Kind kind);
    QString alertText() const;

    void onPoked();
    void onPetted();
    void onReleased(bool shaken);
    void onLanded(double impact, bool fellOff);
    void onHideEnded(bool found);
    void onRiding();
    void onCaught();
    void onChaseEnded(PetWindow::ChaseEnd how);
    void boredPlay();
    void onBedPoked();
    bool grumbleInBed(); // "Uyuyor" seçiliyken yataktan kalkmak istemez
    void onUserBack();
    void touched(); // Gardi'yle ilgilendin: kendi kendine oyun başlatmak için sayaç sıfırlanır
    bool startPlay(Playground::Kind k);
    void onPlayPoked();

    // Sesler: duygu değişince o duygunun sesi, konuşunca bip bop, okşanınca mırlama, uykuda horlama.
    bool sfx(Sound::Fx fx, double pitch = 1, double gain = 1);
    void sounds(Mood mood, double dt);

    void saveSettings();

    PetWindow* m_pet;
    Bubble* m_bubble;
    Playground m_play;
    QTimer m_timer, m_bubbleTimer;
    QElapsedTimer m_frame, m_clock;

    Mood m_base = Mood::Calm;
    std::optional<std::pair<Mood, qint64>> m_temp;
    bool m_auto = true, m_fast = false;
    bool m_sleeping = false, m_away = false, m_busy = false;
    double m_idle = 0, m_nextAuto = 10;
    qint64 m_autoPauseUntil = 0, m_lastPoll = -1000, m_softUntil = 0;

    QList<Alert> m_alerts;
    QHash<QString, quintptr> m_sessionWindows;
    int m_level = 0;
    double m_actT = 0;
    QList<qint64> m_clicks;
    bool m_edgePeek = false; // kenara yürüyor, varınca aşağı bakacak
    qint64 m_lastAutoChase = -10000000;
    qint64 m_welcomeUntil = 0;   // "sen yokken…" balonu okunana kadar uyarılar kendiliğinden kapanmaz
    qint64 m_bedLingerUntil = 0; // uyandıktan sonra yatakta biraz daha gerinir

    bool m_talkPending = false;  // balon açıldı; başka bir ses çalmazsa bip bop der
    qint64 m_sfxAt = -100000;    // son sesin çaldığı an
    Mood m_soundMood = Mood::Count;
    PetWindow::Mode m_soundMode = PetWindow::Mode::Ground;
    int m_soundDream = -1;
    double m_purr = 0;

    qint64 m_lastInteract = 0;    // en son ne zaman Gardi'yle ilgilendin
    qint64 m_playReadyAt = 0;     // iki oyun arasında biraz ara
    Playground::Kind m_lastPlay = Playground::Kind::None, m_pendingPlay = Playground::Kind::None;
    bool m_pendingChase = false;  // oyun toplanınca imleci kovalayacak
    double m_snoreT = 3;
    int m_sleepSounds = 0; // bu uykuda kalan horlama/rüya sesi hakkı; bütün gün horlamasın
};
