#include "DeskPlay.h"
#include "DeskSys.h"
#include "Job.h"
#include "Night.h"
#include "PetWindow.h"
#include "PlayCore.h"
#include "Reflex.h"

#include <algorithm>
#include <utility>

namespace {

// Akşam Windows'u koyu görünüme alır, sabah eski hâline döndürür.
class NightLook final : public Reflex {
public:
    QString id() const override { return QStringLiteral("gece"); }
    QString label() const override { return QStringLiteral("Akşamları ekranı karartır"); }
    QString asks() const override { return QStringLiteral("Geç oldu 🌙 Akşamları ekranı karartayım mı?"); }
    bool available() const override { return DeskSys::theme().apps >= 0; }

    void watch(bool on) override
    {
        m_on = on;
        m_next = on ? 3 : 0;
        m_want = Night::Do::None;
        m_night.forgetSeen();
    }
    bool working() const override { return m_write.running() || (!m_on && m_night.mine()); } // kapanınca kendi değişikliğini geri alır

    void tick(double dt, ReflexCtx& c) override
    {
        if (m_trialT > 0 && (m_trialT -= dt) <= 0)
            c.look().wear.nightcap = 0;
        if (const auto ok = m_write.take()) {
            m_night.applied(DeskSys::theme());
            if (*ok && m_back)
                m_night.forget();
            else if (!*ok && !m_back)
                m_night.skip(c.now());
            m_want = Night::Do::None;
            m_next = !*ok ? 300 : m_on ? kLook : 0; // karartırken kapatıldıysa hemen geri alınır
        }
        if (m_write.running())
            return;
        if (!m_on) {
            if (m_night.mine() && (m_next -= dt) <= 0) {
                m_next = 300; // yazılamadıysa arada yeniden dener
                giveBack();
            }
            return;
        }
        m_next = std::min(m_next, c.fast() ? 3.0 : kLook) - dt;
        if (m_next <= 0) {
            m_next = kLook;
            const Night::Do want = m_night.look(c.now(), DeskSys::theme());
            if (want != m_want)
                m_waited = 0;
            m_want = want;
        }
        if (m_want == Night::Do::Darken && !m_acting && c.idle() < 120 && c.mayAct())
            act(true, c);
        if (m_want == Night::Do::Restore && !m_acting) {
            // Sabah olunca oyuna uygun bir an kollar ama bütün gün beklemez; tam ekrandayken ekranı kırpıştırmaz
            m_waited += c.hidden() ? 0 : dt;
            if ((c.idle() < 120 && c.mayAct()) || m_waited > 180)
                act(false, c);
        }
    }

    void simulate(ReflexCtx& c) override // Windows'un ayarına dokunmaz
    {
        m_trialDark = !m_trialDark;
        c.look().wear.nightcap = m_trialDark ? 1 : 0;
        m_trialT = 25;
        if (m_trialDark)
            c.play([](Playground* pg) { return makeLampOut(pg, {}); });
        else
            c.play([](Playground* pg) { return makeSunUp(pg, {}); });
    }

    QString selfTest() override
    {
        const Night::Theme t = DeskSys::theme();
        return QStringLiteral("uygulama=%1 sistem=%2 degistirdim=%3").arg(t.apps).arg(t.system).arg(int(m_night.mine()));
    }

private:
    static constexpr double kLook = 60; // saniye

    // Işık, karakter lambayı söndürdüğü an değişir; oyun olmazsa ya da yarıda kalırsa hemen.
    void act(bool dark, ReflexCtx& c)
    {
        m_acting = true;
        const auto now = [this, dark, &c] {
            if (!std::exchange(m_acting, false))
                return;
            m_want = Night::Do::None;
            if (dark && m_on)
                darken(c);
            else if (!dark)
                giveBack();
        };
        if (!c.play([dark, now](Playground* pg) { return dark ? makeLampOut(pg, now) : makeSunUp(pg, now); }, [now](bool) { now(); }))
            now();
        else if (c.user() == Mind::User::Free)
            c.offer(dark ? QStringLiteral("Işıkları kısıyorum, gözlerin dinlensin 🌙") : QStringLiteral("Günaydın! Perdeleri açtım ☀️"), 4000);
    }
    void darken(ReflexCtx& c)
    {
        const Night::Theme now = DeskSys::theme(); // oyun sürerken sen değiştirmiş olabilirsin
        if (now.apps != 1 && now.system != 1)
            return;
        const Night::Theme t = m_night.darken(now);
        if (t == Night::Theme{}) { // eski hâli saklanamadı: dokunma
            m_night.skip(c.now());
            return;
        }
        m_back = false;
        m_write.start([t] { return DeskSys::setTheme(t); });
    }
    void giveBack()
    {
        const auto t = m_night.restore(DeskSys::theme());
        if (!t) {
            m_night.forget();
            return;
        }
        m_back = true;
        m_write.start([t = *t] { return DeskSys::setTheme(t); });
    }

    Night m_night;
    Night::Do m_want = Night::Do::None;
    Job<bool> m_write;
    bool m_on = false, m_acting = false, m_back = false, m_trialDark = false;
    double m_next = 3, m_waited = 0, m_trialT = 0;
};

// Gece başlığı. Hiçbir şeyi değiştirmez, sormaz.
class Pajamas final : public Reflex {
public:
    QString id() const override { return QStringLiteral("pijama"); }
    QString label() const override { return QStringLiteral("Geceleri pijama başlığını takar"); }
    void watch(bool) override { m_night = m_yawns = false; }
    void tick(double dt, ReflexCtx& c) override
    {
        m_trialT = std::max(0.0, m_trialT - dt);
        const bool night = m_trialT > 0 || Night::isNight(c.now().time());
        if (night && !std::exchange(m_night, night))
            m_yawns = true;
        m_night = night;
        c.look().wear.nightcap = night ? 1 : 0;
        if (m_yawns && night && c.free() && c.idle() < 120) { // takınca bir kez esner
            m_yawns = false;
            c.feel(Mood::Sleepy, 3);
            c.sfx(Sound::Fx::Yawn);
            c.pet().robot().squashImpulse(-2);
        }
    }
    void simulate(ReflexCtx&) override { m_trialT = 25; }
    QString selfTest() override { return QStringLiteral("gece=%1").arg(int(Night::isNight(QTime::currentTime()))); }

private:
    bool m_night = false, m_yawns = false;
    double m_trialT = 0;
};

} // namespace

std::unique_ptr<Reflex> makeNight() { return std::make_unique<NightLook>(); }
std::unique_ptr<Reflex> makePajamas() { return std::make_unique<Pajamas>(); }
