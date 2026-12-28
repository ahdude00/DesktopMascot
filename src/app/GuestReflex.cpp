#include "FileSys.h"
#include "Guest.h"
#include "Job.h"
#include "LinkPlay.h"
#include "PetWindow.h"
#include "PlayCore.h"
#include "Reflex.h"

#include <QFileInfo>
#include <algorithm>
#include <utility>

namespace {

// Misafirken tek huyu: çağrılınca gelir, getirdiğini verir, işi bitince ya da istenince gider. Gitmişken görünmez.
class GuestReflex final : public Reflex {
public:
    QString id() const override { return QStringLiteral("misafir"); }
    QString label() const override { return QStringLiteral("Misafir"); }
    void watch(bool) override {}
    bool working() const override { return true; }

    void tick(double dt, ReflexCtx& c) override
    {
        if (!std::exchange(m_met, true)) {
            c.absent(true);
            Guest::listen([this, &c](const QJsonObject& o) { hear(o, c); });
            Guest::say(Guest::op("hazir"));
        }
        m_gotT = std::max(0.0, m_gotT - dt);
        if ((m_earlyT -= dt) <= 0)
            m_early.clear();
        switch (m_st) {
        case St::Out:
            return;
        case St::Coming:
            if (c.play([side = m_side, parcel = !m_parcel.isEmpty()](Playground* pg) { return makeArrival(pg, side, parcel); }, [this](bool) {
                    if (m_st != St::Entering) // bu arada gizlendi
                        return;
                    m_st = St::Here;
                    m_t = 0;
                })) {
                m_st = St::Entering;
                Guest::say(Guest::op("geldim"));
            } else if ((m_t += dt) > kTry) { // tam ekran bir uygulama var ya da başka bir engel
                gone(c, "olmaz");
            }
            break;
        case St::Entering:
            break;
        case St::Here:
            m_t += dt;
            if (std::exchange(m_leave, false)) {
                c.summon(); // oyununu, uykusunu bırakır
                m_st = St::Leaving;
                m_t = 0;
                break;
            }
            if (!m_line.isEmpty()) {
                c.tell(std::exchange(m_line, {}), 6000);
                m_t = 0;
            }
            if (m_stay) {
                if (!std::exchange(m_greeted, true))
                    c.tell(QStringLiteral("Geldim! 👋 Göndermek için üstüme tıkla"), 4000);
                break;
            }
            c.hold(); // kalmaya gelmedi: kendi kendine oyuna dalmaz
            if ((!m_waiting && m_t > kLinger && !c.pet().dragged()) || m_t > kLongest)
                leave();
            break;
        case St::Leaving:
            if (c.play([side = m_side](Playground* pg) { return makeLeaving(pg, side); }, [this, &c](bool) {
                    if (m_st == St::Going)
                        gone(c, "gitti");
                }))
                m_st = St::Going;
            else if ((m_t += dt) > kTry)
                gone(c, "gitti");
            break;
        case St::Going:
            break;
        }
    }

    QList<Action> actions(ReflexCtx&) override
    {
        QList<Action> all;
        const bool here = m_st == St::Here;
        Action back{QStringLiteral("Ana bilgisayara dön"), [this] { leave(); }, here};
        back.front = true;
        back.icon = QStringLiteral("🏠");
        back.brief = QStringLiteral("Dön");
        all << back;
        if (m_gotT > 0) {
            Action open{QStringLiteral("Geleni aç"), [this] { reveal(); }, true};
            open.front = true;
            open.icon = QStringLiteral("📦");
            open.brief = QStringLiteral("Aç");
            all << open;
        }
        return all;
    }

private:
    enum class St { Out, Coming, Entering, Here, Leaving, Going };
    static constexpr double kTry = 4, kLinger = 7, kLongest = 30 * 60, kGot = 10 * 60, kEarly = 20; // saniye

    void hear(const QJsonObject& o, ReflexCtx& c)
    {
        const QString op = o.value(QLatin1String("op")).toString();
        if (op == QLatin1String("gel") && m_st == St::Out) {
            if (Guest::become)
                Guest::become(o.value(QLatin1String("kim")).toString());
            m_side = o.value(QLatin1String("yan")).toInt() < 0 ? -1 : 1;
            m_parcel = o.value(QLatin1String("paket")).toString().left(200);
            m_stay = o.value(QLatin1String("kal")).toBool();
            m_greeted = m_leave = false;
            m_line = std::exchange(m_early, {});
            m_waiting = !m_parcel.isEmpty() && m_line.isEmpty();
            m_t = 0;
            m_st = St::Coming;
            c.absent(false);
        } else if (op == QLatin1String("don")) {
            if (o.value(QLatin1String("hemen")).toBool())
                gone(c, "gitti");
            else
                leave();
        } else if (op == QLatin1String("paket")) {
            got(o);
        }
    }

    void got(const QJsonObject& o)
    {
        const int how = o.value(QLatin1String("sonuc")).toInt(-1), missing = o.value(QLatin1String("eksik")).toInt();
        const QString name = o.value(QLatin1String("ad")).toString().left(40), at = o.value(QLatin1String("yer")).toString();
        if (!at.isEmpty()) {
            m_got = at;
            m_gotT = kGot;
        }
        const QString said = how == 0 ? QStringLiteral("“%1” geldi 📦\nTıkla, açayım").arg(name)
                           : how == 1 ? QStringLiteral("“%1” geldi ama %2 dosya eksik 😕").arg(name).arg(missing)
                           : how == 3 ? QStringLiteral("“%1” için burada yer yok 😕").arg(name)
                                      : QStringLiteral("“%1” gelemedi 😕").arg(name);
        if (m_st == St::Out) { // küçük dosya ondan önce vardı: birazdan gelince söyler
            m_early = said;
            m_earlyT = kEarly;
        } else {
            m_line = said;
            m_waiting = false;
        }
    }

    void leave()
    {
        m_leave = m_st == St::Coming || m_st == St::Entering || m_st == St::Here; // daha giriyorsa önce girer
    }
    void gone(ReflexCtx& c, const char* why)
    {
        m_st = St::Out;
        m_line.clear();
        m_parcel.clear();
        c.absent(true);
        Guest::say(Guest::op(why));
    }
    void reveal()
    {
        if (!m_got.isEmpty())
            Job<bool>().start([path = m_got] { return FileSys::reveal(path); });
        m_t = 0;
    }

    St m_st = St::Out;
    int m_side = 1;
    bool m_met = false, m_stay = false, m_greeted = false, m_waiting = false, m_leave = false; // m_waiting: getirdiği daha inmedi
    QString m_parcel, m_line, m_early, m_got;
    double m_t = 0, m_gotT = 0, m_earlyT = 0;
};

} // namespace

std::unique_ptr<Reflex> makeGuest() { return std::make_unique<GuestReflex>(); }
