#include "Dance.h"
#include "Music.h"
#include "PetWindow.h"
#include "PlayCore.h"
#include "Reflex.h"
#include "Util.h"

#include <QSettings>
#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace {

// Müzik çalınca kulaklığını takar, arada bir kalkıp vuruşlara uyarak dans eder, aralarda başını sallar.
class MusicReflex final : public Reflex {
public:
    QString id() const override { return QStringLiteral("muzik"); }
    QString label() const override { return QStringLiteral("Müzik çalınca dans eder"); }

    void watch(bool on) override
    {
        m_on = on;
        m_ear.listen(0);
        m_listener.clear();
        m_rhythm->over = true; // sahnedeki dans varsa toplansın
        m_rhythm = std::make_shared<Rhythm>();
        m_tuning = m_mic = m_phones = false;
        m_nod = m_gone = m_fake = 0;
        m_nextDance = m_nextNod = 0;
    }

    void tick(double dt, ReflexCtx& c) override
    {
        if (m_fake > 0) {
            fakeMusic(dt, c);
            return;
        }
        if (!m_on)
            return;
        for (const Audio::Now& n : m_ear.take()) {
            m_listener.feed(n);
            m_mic = !n.mics.isEmpty();
            if (m_tuning || m_nod > 0 || c.playing())
                m_rhythm->beat.feed(n.t, m_listener.peak());
        }
        const bool music = m_listener.secs() >= kSure && !m_mic;
        m_gone = music ? 0 : m_gone + dt; // iki şarkı arasında kulaklığı çıkarıp takmasın
        m_phones = music || (m_phones && m_gone < 3 && !m_mic);
        const bool here = c.user() == Mind::User::Free || c.user() == Mind::User::Light;
        const bool awake = c.pet().bedState() == PetWindow::Bed::None;
        c.look().wear.phones = m_phones && awake ? 1 : 0;

        if (c.playing()) {
            m_rhythm->over = !music || !m_listener.alone() || m_listener.silence() > 1.2 || !here;
        } else {
            m_nextDance -= dt;
            m_nextNod -= dt;
            const bool fit = music && m_listener.alone() && here && c.free();
            if (!fit)
                m_tuning = false, m_nod = 0;
            else if (m_nod <= 0 && !m_tuning && m_nextDance <= 0)
                m_tuning = true;
            else if (m_nod <= 0 && !m_tuning && m_nextNod <= 0)
                m_nod = kNod;
            if (m_tuning)
                tryDance(c);
            else if (m_nod > 0)
                nod(dt, c);
        }
        // Yükseklik ancak vuruşa uyarken sık okunur
        const bool close = m_tuning || m_nod > 0 || c.playing();
        m_ear.listen(Audio::Sounds | Audio::Tracks | Audio::Mics, close ? .034 : 2);
    }

    void simulate(ReflexCtx& c) override
    {
        m_fake = 28;
        m_danced = false;
        m_rhythm = std::make_shared<Rhythm>(); // vuruşu bilinmeyen müzik gibi: saniyede iki
        c.look().wear.phones = 1;
    }
    QString selfTest() override { return AudioWatch::selfTest(); }

private:
    static constexpr double kSure = 8;  // bu kadar süren müzikte harekete geçer
    static constexpr double kTune = 5;  // danstan önce bu kadar dinler
    static constexpr double kNod = 16;  // ilk birkaç saniyesi vuruşu bulmakla geçer

    void tryDance(ReflexCtx& c)
    {
        const Beat& beat = m_rhythm->beat;
        if (beat.heard() < kTune)
            return;
        if (beat.speech()) { // podcast ya da sesli kitap olabilir
            m_tuning = false;
            m_nextDance = 90;
            m_nextNod = 45;
            return;
        }
        if (!c.mayAct())
            return;
        dance(c, c.fast() ? 15 : rnd(20, 38), beat.sure() < .25);
    }
    void dance(ReflexCtx& c, double sec, bool calm)
    {
        static const char* const lines[] = {"Bu şarkı tam benlik! 🎧", "Dayanamadım, dans vakti! 🎶", "Ooo, güzel parça 🎵"};
        m_tuning = false;
        m_rhythm->over = false;
        DanceCue cue{m_rhythm, sec, calm, {}};
        if (c.user() == Mind::User::Free) // günde bir söz: aynı gün aynı cümle, o da bir kez söylenir
            cue.line = QString::fromUtf8(lines[c.now().date().dayOfYear() % 3]);
        c.play([cue](Playground* pg) { return makeMusicDance(pg, cue); });
        m_nextDance = c.fast() ? 20 : rnd(150, 300);
        m_nextNod = rnd(12, 25);
    }
    // Olduğu yerde, küçük küçük
    void nod(double dt, ReflexCtx& c)
    {
        m_nod -= dt;
        Beat& beat = m_rhythm->beat;
        const int at = int(beat.count(Audio::clock()));
        if (beat.heard() > 4 && (beat.speech() || beat.sure() < .2))
            m_nod = 0; // vuruşu yok
        else if (at != m_beat && beat.heard() > 4 && c.pet().isIdle()) {
            c.pet().robot().squashImpulse(1.5);
            c.pet().robot().antennaKick(at % 2 ? .9 : -.9);
        }
        m_beat = at;
        if (m_nod <= 0)
            m_nextNod = rnd(25, 60);
    }
    void fakeMusic(double dt, ReflexCtx& c)
    {
        m_fake -= dt;
        if (!m_danced && c.mayAct()) {
            m_danced = true;
            dance(c, 14, false);
        }
        if (m_fake <= 0) {
            m_fake = 0;
            m_rhythm->over = true;
            c.look().wear.phones = 0;
        }
    }

    AudioWatch m_ear;
    Listener m_listener;
    std::shared_ptr<Rhythm> m_rhythm = std::make_shared<Rhythm>();
    bool m_on = false, m_mic = false, m_phones = false, m_tuning = false, m_danced = false;
    double m_nextDance = 0, m_nextNod = 0, m_nod = 0, m_gone = 0, m_fake = 0;
    int m_beat = 0;
};

// Müzik çalarken bir videonun sesi başlarsa müziği duraklatır, o susunca yalnızca kendi durdurduğunu sürdürür.
class PauseReflex final : public Reflex {
public:
    QString id() const override { return QStringLiteral("duraklat"); }
    QString label() const override { return QStringLiteral("Video açınca müziği durdurur"); }
    QString asks() const override { return QStringLiteral("Video açınca müziği ben durdurayım mı?"); }

    void watch(bool on) override
    {
        m_on = on;
        m_ear.listen(0); // cevabı beklenen komut da unutulur: durdurduğunu bir daha açmaz
        m_pauser.clear();
        if (on)
            m_pauser.ignored = QSettings().value(keep()).toStringList();
        else
            QSettings().remove(keep()); // kapatıp açmak baştan başlatır
        m_sent = false;
        m_line = 0;
    }

    void tick(double dt, ReflexCtx& c) override
    {
        if (m_fake > 0) { // denemede gerçek müziğe dokunmaz
            m_fake -= dt;
            if (c.mayAct()) {
                m_fake = 0;
                paused(c);
            }
        }
        if (m_line > 0 && ((m_line -= dt) <= 0 || c.offer(QStringLiteral("Müziği durdurdum, video bitince sürdürürüm ⏸️"))))
            m_line = 0;
        if (!m_on)
            return;
        for (const Audio::Now& n : m_ear.take())
            m_pauser.feed(n);
        if (std::exchange(m_pauser.ignoredChanged, false))
            QSettings().setValue(keep(), m_pauser.ignored);
        if (const std::optional<bool> ok = m_ear.answer(); ok && m_sent) {
            m_sent = false;
            m_pauser.done(*ok);
            if (*ok && m_pausing) {
                paused(c);
            } else if (*ok) {
                c.feel(Mood::Happy, 2);
                c.pet().robot().antennaKick(2.5);
            }
        }
        if (!m_sent) {
            // Sürdürmek yeni bir iş değil, yarım kalanı bitirmektir: sahneyi beklemez ama yersizse vazgeçer
            const Pauser::Do todo = m_pauser.wants(c.hidden() || c.quiet() || c.idle() > 600);
            if (todo == Pauser::Do::Resume || (todo == Pauser::Do::Pause && c.mayAct())) {
                m_pausing = todo == Pauser::Do::Pause;
                m_ear.command(m_pauser.app(), !m_pausing);
                m_pauser.sent();
                m_sent = true;
            }
        }
        m_ear.listen(Audio::Sounds | Audio::Tracks | Audio::Mics, m_pauser.rate());
    }

    void simulate(ReflexCtx&) override { m_fake = 10; }
    QString selfTest() override { return QStringLiteral("muzik satırındaki çalarlar"); }

private:
    static QString keep() { return QStringLiteral("duraklat/karisma"); }
    void paused(ReflexCtx& c)
    {
        c.feel(Mood::Wink, 2.5);
        if (c.free())
            c.pet().robot().wave(1);
        m_line = 6;
    }

    AudioWatch m_ear;
    Pauser m_pauser;
    bool m_on = false, m_sent = false, m_pausing = false;
    double m_line = 0, m_fake = 0;
};

} // namespace

std::unique_ptr<Reflex> makeMusic() { return std::make_unique<MusicReflex>(); }
std::unique_ptr<Reflex> makePause() { return std::make_unique<PauseReflex>(); }
