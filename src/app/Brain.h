#pragma once

#include "AskCard.h"
#include "Arrange.h"
#include "ClaudeBridge.h"
#include "DesktopIcons.h"
#include "Festive.h"
#include "Inbox.h"
#include "Mind.h"
#include "Play.h"
#include "Reflexes.h"
#include "Pomodoro.h"
#include "Ring.h"
#include "Robot.h"
#include "Snow.h"
#include "Sound.h"
#include "Tree.h"

#include "WindowShaker.h"

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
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

    void wordle(int length);
    void chase();
    void play(Playground::Kind k); // menüden: futbol, çiçek, deniz
    Playground& playground() { return m_play; }
    void simulate(ClaudeEvent::Kind kind);
    void simulateAsk();  // sahte bir izin kartı
    void simulateWork(); // 20 saniyelik sahte bir Claude çalışması
    bool claudeWorking() const { return m_working; }
    void dismissAlerts();
    bool hasAlerts() const { return !m_alerts.isEmpty(); }
    bool quiet() const { return m_clock.elapsed() < m_quietUntil || m_reflexes.hushed(); }
    void setQuiet(bool on); // bir saat: ses ve balon yok, uyarı yalnızca ışıkla
    Reflexes& reflexes() { return m_reflexes; } // kendiliğinden yaptıkları
    void closeRing() { m_ring.dismiss(); }
    const Character& character() const;
    void setCharacter(const Character& c); // hemen değişir ve hatırlanır
    bool newYear() const { return m_newYear; } // yılbaşı teması: köşede ağaç, Gardi'de şapka
    void setNewYear(bool on);
    int treeSide() const { return m_tree.side(); }
    void setTreeSide(int side);
    // Belgeler'deki "Noel Babanın Hediyeleri" klasörü: içindeki PDF'ler hediyelerden adlarına göre sırayla çıkar
    static QString giftFolder();
    void openGiftFolder();
    void arrangeDecor(); // ağacı, evi ve tabelayı sürükleyerek yerleştirme
    bool claude() const { return m_claude; } // Claude Code bağlantısı; kapalıyken adı hiçbir yerde geçmez
    void setClaude(bool on);
    // Outlook ve Teams hatırlatmaları (BrainInbox.cpp); ikisi de istenmedikçe kapalıdır
    bool reminders(Inbox::App a) const { return a == Inbox::App::Mail ? m_mailOn : m_teamsOn; }
    void setReminders(Inbox::App a, bool on);
    bool noteText() const { return m_noteText; } // konusunu da göster
    void setNoteText(bool on);
    void tell(const QString& text, int ms) { say(text, ms, true); } // menüden gelen bir isteğin cevabı
    bool snowing() const { return m_snowWanted; } // temanın karı
    void setSnowing(bool on);
    int weather() const { return m_weather; } // -1: kendiliğinden döner, yoksa Snow::Weather
    void setWeather(int w);
    void setAbsent(bool on); // ekranda hiç yok; tam ekran uygulamadaki gibi gizlenir
    void hatch(); // açılışta karakter yumurtasından çıkar
    void fillSnow(); // denemek için: hemen biriktirir
    void celebrate(); // yeni yıl kutlaması
    bool decor() const { return m_decor; } // ışık teli, kurabiye ev, geri sayım
    void setDecor(bool on);
    bool santaFlies() const { return m_santaFlies; } // ara ara Noel Baba geçer
    void setSantaFlies(bool on);
    void callSanta(); // denemek için: hemen geçer
    bool pomodoro() const { return m_pomodoro; } // 25/5 mola hatırlatıcısı
    void setPomodoro(bool on);
    void takeBreak();
    bool shakeWindow() const { return m_shake; } // Claude beklerken penceresini salla
    void setShakeWindow(bool on);
    void tryShake(); // denemek için: Claude'un son penceresini, bilinmiyorsa öndekini
    void goToTerminal(); // Claude'un en son çalıştığı pencere

public slots:
    void onClaudeEvent(const ClaudeEvent& e);
    void onAsk(const PermissionAsk& a);
    void onAskGone(quint64 id);

signals:
    void askAnswered(quint64 id, PermissionAsk::Decision d);

private:
    friend class Reflexes;
    friend class ReflexCtx;

    struct Alert {
        ClaudeEvent::Kind kind;
        QString sessionId;
        QString project;
        quintptr hwnd = 0;  // Claude'un çalıştığı terminal penceresi (biliniyorsa)
        double age = 0;     // sen bilgisayarın başındayken geçen bekleme süresi
        double shownFor = 0;
    };

    struct Pending {
        Inbox::Note note;
        double age = 0; // sen bilgisayarın başındayken geçen süre
        int told = 0;   // kaç kez söylendi
    };
    void showOrHide(bool busy);
    void loadInbox();
    void updateInbox(double dt);
    void openNotes(Inbox::App a);
    void dropNotes(Inbox::App a);
    int waiting(Inbox::App a) const;
    QString noteCount() const;

    void tick();
    Mood resolveMood();
    void setTemp(Mood m, double sec);
    void say(const QString& text, int ms = 0, bool always = false); // always: sessizken de (sen istedin)
    void restoreBubble();
    void goQuiet(); // sessizlik başladı
    void updateHush(); // toplantı: oyun ve kar durur, bitince döner; birikeni bir kez söyler
    QPointF ringCenter() const;
    void pauseAuto(double sec);
    void autoAct();
    void tellJoke();
    void trackWork(const ClaudeEvent& e);
    void updateWork(double dt);
    void updateBreak(double dt);
    void updateCoffee(double dt);
    void updateNewYear(double dt);
    void updateGift();
    void openedGift(const QString& line);
    QString nextGiftPdf();
    void openGiftPdf(const QString& path);
    void applyFestive();
    void moveDecor(int which, double x);
    void saveDecor();
    void callToWindow(quintptr hwnd); // seni bekleyen pencereye tırmanıp sallar
    bool startShake(quintptr hwnd, bool hold = false);
    void updateClimb();
    // Uyarı yok ya da yalnızca "bitti" haberi var ve gördün sayılır: Gardi ışığı yanık, kendi işine döner
    bool settled() const;
    void onToolFail();
    Mind::Context context() const;

    void addAlert(const ClaudeEvent& e, bool allowSoft);
    void updateAsks(double dt);
    void showAsk();                         // sıradaki isteği karta koyar, yoksa kartı kapatır
    void onAskChoice(AskCard::Choice c);
    void releaseAsks(const QString& session, const QString& toolHash = {}); // karar vermeden bırakır; boş: hepsi
    bool hasAsk(const QString& session) const;
    void removeAlerts(const QString& sessionId, bool onlyWaiting);
    void updateAlerts(double dt);
    void onLevel(int level);
    void onAllResolved(int previousLevel);
    void softNotice(ClaudeEvent::Kind kind);
    QString alertText() const;

    void onPoked();
    void onTucked();
    int countClick();   // art arda kaçıncı tıklama (çift tıklama 2)
    void clicked(int n);
    void openRing();
    void openPlayRing();
    void openSnowRing();
    void openWordleRing();
    void bedtime();     // sen uyandırana kadar uyur
    void wake();
    bool wantsSleep() const { return m_base == Mood::Asleep || m_bedtime; }
    void onPetted();
    void onReleased(bool shaken);
    void onLanded(double impact, bool fellOff);
    void onHideEnded(bool found);
    void onRiding();
    void onCaught();
    void onChaseEnded(PetWindow::ChaseEnd how);
    void onBedPoked();
    void leaveTracks();
    void giveHint(); // ilk açılışta düğmeleri anlatır
    void shakeOff(); // hayvan silkelenir, üstündeki kar uçuşur
    void onWeather(Snow::Weather w);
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
    Ring m_ring;
    AskCard m_card;
    Tree m_tree;
    Arrange m_arrange;
    Snow m_snow;
    DesktopIcons m_icons; // masaüstündeki simgeler; onların da üstünde kar birikir
    Festive m_festive;
    bool m_decor = true, m_santaFlies = true;
    bool m_fetching = false; // Noel Baba'nın bıraktığı hediyeye gidiyor
    int m_fetchDir = 1;
    bool m_snowWanted = true;
    WindowShaker m_shaker;
    bool m_shake = true;
    QHash<quintptr, qint64> m_shookAt;
    quintptr m_climbTo = 0;       // tırmanmayı beklediği pencere
    qint64 m_climbUntil = 0;
    bool m_newYear = true, m_treeVisit = false;
    int m_greetedYear = 0; // yeni yılı en son hangi yıl kutladı

    Pomodoro m_pomo;
    bool m_pomodoro = true;
    double m_sipT = 0;
    QTimer m_timer, m_bubbleTimer;
    QElapsedTimer m_frame, m_clock;

    Mood m_base = Mood::Calm;
    std::optional<std::pair<Mood, qint64>> m_temp;
    bool m_auto = true, m_fast = false;
    bool m_sleeping = false, m_away = false, m_busy = false;
    double m_idle = 0, m_nextAuto = 4;
    Mind m_mind;
    qint64 m_autoPauseUntil = 0, m_lastPoll = -1000, m_softUntil = 0;

    QList<Alert> m_alerts;
    QHash<QString, quintptr> m_sessionWindows;

    // Claude'un şu an çalıştığı oturumlar
    struct Work {
        bool on = false;
        qint64 last = 0;      // son olay
        qint64 stopped = -100000;
    };
    QHash<QString, Work> m_work;
    bool m_working = false;       // en az bir oturum çalışıyor
    double m_lookUpT = 0;         // masadayken başını kaldırıp bakıyor
    QList<qint64> m_fails;
    qint64 m_lastFailFace = -10000000;
    int m_level = 0;
    bool m_wasSettled = true;
    bool m_absent = false, m_visiting = false;
    std::optional<qint64> m_cameAt; // misafirken son gelişi
    qint64 m_nagUntil = 0; // seviye arttı: bu ana kadar oyuna dönmez
    double m_actT = 0;
    int m_weather = -1;
    bool m_claude = false;
    Inbox m_inbox;
    QVector<Pending> m_notes;
    bool m_mailOn = false, m_teamsOn = false, m_noteText = true;
    bool m_inboxReady = false, m_inboxWarned = false, m_noteBubble = false;
    QSet<qint64> m_noteIds; // son okunan listedeki bildirimler
    qint64 m_noteGap = 0, m_noteOpenUntil = 0;
    std::optional<Inbox::App> m_noteOpen; // az önce söylediği; tıklayınca açılır
    double m_noteCheckT = 0;
    double m_stepX = 0, m_stepGap = 0; // karda son ayak izinin yeri
    struct Ask {
        PermissionAsk a;
        double age = 0, present = 0; // toplam bekleme; bunun sen buradayken geçeni
    };
    QList<Ask> m_asks;
    quint64 m_shownAsk = 0;
    QList<qint64> m_clicks;
    qint64 m_sulkUntil = 0;         // çok tıklandı, kızgın: bir süre tıklamaya bakmaz
    int m_streak = 0;               // çift tıklama hızında art arda tıklama
    QString m_lastSession;          // en son mesaj yazdığın oturum
    qint64 m_quietUntil = -1;
    bool m_wasQuiet = false, m_wasHushed = false, m_tellAlerts = false;
    qint64 m_hushAt = 0;
    Snow::Weather m_hushWeather = Snow::Weather::Soft; // toplantıdan önceki hava
    int m_saySerial = 0; // kaçıncı söz
    bool m_bedtime = false;         // "Uyu" dedin
    std::optional<Playground::Kind> m_wantPlay; // yere inince başlayacak oyun
    qint64 m_wantPlayUntil = 0;
    bool m_edgePeek = false; // kenara yürüyor, varınca aşağı bakacak
    qint64 m_inviteUntil = 0; // kovalamaca daveti geçerli: tıklarsan başlar
    qint64 m_dozeUntil = 0;
    qint64 m_welcomeUntil = 0;   // "sen yokken…" balonu okunana kadar uyarılar kendiliğinden kapanmaz
    qint64 m_bedLingerUntil = 0; // uyandıktan sonra yatakta biraz daha gerinir

    bool m_talkPending = false;  // balon açıldı; başka bir ses çalmazsa bip bop der
    qint64 m_sfxAt = -100000;    // son sesin çaldığı an
    Mood m_soundMood = Mood::Count;
    PetWindow::Mode m_soundMode = PetWindow::Mode::Ground;
    int m_soundDream = -1;
    double m_purr = 0;

    qint64 m_playStarted = 0;
    bool m_selfStart = false;     // oyun şu an kendiliğinden başlatılıyor
    bool m_selfPlay = false;      // oyunu kendi başlattı; sen işe dönünce toplar
    Playground::Kind m_lastPlay = Playground::Kind::None, m_playBefore = Playground::Kind::None, m_pendingPlay = Playground::Kind::None;
    bool m_pendingChase = false;  // oyun toplanınca imleci kovalayacak
    double m_snoreT = 3;
    int m_sleepSounds = 0; // bu uykuda kalan horlama/rüya sesi hakkı; bütün gün horlamasın

    Reflexes m_reflexes{*this}; // en sonda: ötekilerden önce yıkılır
};
