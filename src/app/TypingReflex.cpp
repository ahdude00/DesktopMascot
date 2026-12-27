#include "PlayCore.h"
#include "Reflex.h"
#include "Sculpt.h"
#include "WinSys.h"

#include <QCursor>
#include <QSettings>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <deque>
#include <memory>
#include <utility>
#include <vector>

// Yazdıkça şapka kazanır. Hangi tuşa basıldığı hiç bilinmez: yalnızca Windows'un "son girdi" zamanının değiştiği
// görülür; imleç yerindeyse ve fareye dokunulmuyorsa bu bir tuş sayılır. Bu yüzden sayı yaklaşıktır.

using namespace PlayKit;

namespace {

constexpr int kCaps = Sculpt::kCaps, kItems = kCaps + Sculpt::kGlasses;

// Sıradaki hediye kaç vuruşta gelir: ilki 1500, her kazanılandan sonra 750 fazla, sonuncusu 12000; hepsi yaklaşık yüz bin
constexpr int goalAfter(int won) { return 1500 + 750 * won; }

// Sıraları Sculpt'takiyle aynı ve ayarlarda saklanır; yenisi sona eklenir
QString nameOf(int item)
{
    static const QStringList names{
        QStringLiteral("Fötr şapka"),      QStringLiteral("Aşçı başlığı"),   QStringLiteral("Korsan şapkası"), QStringLiteral("Kaşif şapkası"),
        QStringLiteral("Ressam beresi"),   QStringLiteral("Kral tacı"),      QStringLiteral("Büyücü şapkası"), QStringLiteral("Kaptan şapkası"),
        QStringLiteral("Silindir şapka"),  QStringLiteral("Çiçek tacı"),     QStringLiteral("Kovboy şapkası"), QStringLiteral("Viking miğferi"),
        QStringLiteral("Yuvarlak gözlük"), QStringLiteral("Kırmızı gözlük"), QStringLiteral("Monokl")};
    return names.value(item);
}

QString giftLine(int item, bool last)
{
    return (last ? QStringLiteral("%1! Hepsi tamam, koleksiyon benim 🎉") : QStringLiteral("Sen yazdın, ben kazandım: %1 ✨")).arg(nameOf(item));
}

// 3'ü, 6'sı…
QString withSuffix(int n)
{
    static const char16_t* const ones[] = {u"ı", u"i", u"si", u"ü", u"ü", u"i", u"sı", u"si", u"i", u"u"};
    return QStringLiteral("%1'%2").arg(n).arg(n == 10 ? QStringLiteral("u") : QString::fromUtf16(ones[n % 10]));
}

// ---------------------------------------------------------------- vuruş sayacı

class KeyMeter {
public:
    void reset()
    {
        m_known = false;
        m_changes.clear();
        m_half = false;
    }
    // Her karede; yeni bir vuruş olduysa true. Girdi yokken tek bir sistem çağrısıdır.
    bool poll(double dt)
    {
        m_t += dt;
        m_hand = std::max(0.0, m_hand - dt);
        const quint32 stamp = WinSys::lastInput();
        if (m_known && stamp == m_stamp)
            return false;
        const bool first = !m_known;
        m_known = true;
        m_stamp = stamp;
        const QPoint at = QCursor::pos();
        const bool mouse = at != m_at || WinSys::mouseButtonDown();
        m_at = at;
        if (mouse || first) {
            m_hand = 2; // eli farede: tekerlek imleci oynatmaz, tuşla karışmasın
            return false;
        }
        while (!m_changes.empty() && m_t - m_changes.front() > 1)
            m_changes.pop_front();
        m_changes.push_back(m_t);
        if (m_changes.size() > 26) { // kimse bu kadar hızlı yazamaz: kaydırma ya da basılı tutulan tuş
            m_hand = 1;
            m_changes.clear();
        }
        if (m_hand > 0)
            return false;
        m_half = !m_half; // basmak ve bırakmak ayrı girdilerdir
        return !m_half;
    }

private:
    bool m_known = false, m_half = false;
    quint32 m_stamp = 0;
    QPoint m_at;
    double m_t = 0, m_hand = 0; // son bir saniyedeki girdiler; farede kalan süre
    std::deque<double> m_changes;
};

// ---------------------------------------------------------------- davul: ara ara yazışına eşlik eder

double sharpness(PetWindow* pet) { return pet->scale() * pet->devicePixelRatioF() * 1.25; } // o ekranda net görüneceği ölçek

struct Beat {
    int hits = 0;     // çalınmayı bekleyen vuruşlar
    bool over = false; // Claude çalışmaya başladı
};

class Drumming final : public Playground::Activity {
public:
    Drumming(Playground* pg, std::shared_ptr<Beat> beat)
        : Activity(pg), m_beat(std::move(beat))
    {
    }
    ~Drumming() override { robot().drum = 0; }
    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->walking() || robot().desk > .01)
            return false;
        Sculpt::warm(Sculpt::Part::Bongo, sharpness(pet));
        robot().sitting = robot().character().animal();
        m_beat->hits = 0;
        m_beat->over = false;
        return true;
    }
    void step(double dt) override
    {
        m_t += dt;
        m_rest += dt;
        m_wait -= dt;
        if (std::exchange(m_beat->hits, 0) > 0) {
            m_rest = 0;
            m_due = true;
        }
        if (m_due && m_wait <= 0 && robot().drum > .8 && !m_closing) { // hızlı yazsan da sakin bir tempo
            m_due = false;
            m_wait = .24;
            robot().tap(m_side);
            robot().antennaKick(m_side * .7);
            robot().squashImpulse(.12);
            m_side = -m_side;
        }
        if (m_beat->over || m_rest > 2.2 || m_t > 9)
            m_closing = true;
        double& d = robot().drum;
        d = m_closing ? std::max(0.0, d - dt / .3) : std::min(1.0, d + dt / .4);
    }
    void stop() override { m_closing = true; }
    bool done() const override { return m_closing && pet->robot().drum <= 0; }
    std::optional<Mood> mood() const override { return std::nullopt; } // yüzünü değiştirmez

private:
    std::shared_ptr<Beat> m_beat;
    double m_t = 0, m_rest = 0, m_wait = 0;
    int m_side = 1;
    bool m_due = false, m_closing = false;
};

// ---------------------------------------------------------------- hediye: kutu açılır, içinden çıkan başına konar

class Unboxing final : public Playground::Activity {
public:
    Unboxing(Playground* pg, int item, bool last, std::function<void()> worn)
        : Activity(pg), m_item(item), m_last(last), m_worn(std::move(worn))
    {
    }
    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet())
            return false;
        Robot& r = robot();
        const bool animal = r.character().animal();
        const double away = (animal ? 212 : 122) * S, half = 36 * S;
        const std::pair<double, double> span = pet->supportSpan();
        const double x = fx();
        const auto fits = [&](int s) { return x + s * away - half > span.first && x + s * away + half < span.second; };
        m_dir = animal ? (r.beast.turnTo < 0 ? -1 : 1) : x < pet->screenArea().center().x() ? 1 : -1;
        if (!fits(m_dir))
            m_dir = -m_dir;
        if (!fits(m_dir))
            return false; // daracık bir pencerenin üstünde
        if (animal)
            r.beast.turnTo = m_dir;
        m_box = QPointF(x + m_dir * away, pet->feet().y());
        Sculpt::warm(part(), sharpness(pet) * 1.15);
        Sculpt::warm(Sculpt::Part::Present, sharpness(pet) * 1.45);
        PropWindow* w = makeWindow();
        w->paintFn = [this](QPainter& p) { paint(p); };
        w->setArea(QRectF(std::min(x, m_box.x()) - 110 * S, pet->feet().y() - 380 * S, away + 220 * S, 390 * S));
        w->want(true);
        sfx(Sound::Fx::Boing, 1.2, .6);
        return true;
    }
    void step(double dt) override
    {
        const double was = m_t;
        m_age += dt;
        m_t += dt;
        if (was < kOpen && m_t >= kOpen && m_age < 7 && !Sculpt::warm(part(), sharpness(pet) * 1.15))
            m_t = was; // içindeki daha yontuluyor: kutu kıpırdamaya devam eder
        const auto at = [&](double t) { return was < t && m_t >= t; };
        if (m_t < kLand)
            pet->glance(QPointF(m_dir, m_t < kOpen ? .5 : -.2), .3);
        if (at(.1))
            feel(Mood::Curious, 1.6);
        if (at(kOpen)) {
            sfx(Sound::Fx::Twinkle, 1.2, .7);
            burst(m_box + QPointF(0, -42 * S), 26);
            wins[0]->raise(); // uçan şey başının önünden gelir
        }
        if (at(kLand) && !m_cut) {
            land();
            sfx(Sound::Fx::Tada, 1.1, .7);
            feel(Mood::Happy, 5);
            robot().squashImpulse(3.4);
            say(giftLine(m_item, m_last), 4500);
            if (m_last)
                burst(head(), 70);
        }
        if (at(kLand + .7) && !m_cut && pet->isIdle())
            pet->jump(.35);
        for (Bit& b : m_bits) {
            b.v.ry() += 620 * S * dt;
            b.v *= std::exp(-dt * 1.6);
            b.at += b.v * dt;
            b.spin += b.turn * dt;
            b.life -= dt;
        }
        m_bits.erase(std::remove_if(m_bits.begin(), m_bits.end(), [](const Bit& b) { return b.life <= 0; }), m_bits.end());
        m_fade = m_cut || m_t > kLand + (m_last ? 2.6 : 1.4) ? m_fade - dt / .35 : 1;
        wins[0]->update();
    }
    void stop() override { m_cut = true; }
    bool done() const override { return m_fade <= 0; }
    std::optional<Mood> mood() const override { return std::nullopt; }

private:
    static constexpr double kOpen = 1.5, kLand = 2.7;
    struct Bit {
        QPointF at, v;
        double spin, turn, life, size;
        QColor col;
    };

    Sculpt::Part part() const
    {
        return m_item < kCaps ? Sculpt::capPart(m_item, pet->robot().character().animal()) : Sculpt::glassPart(m_item - kCaps);
    }
    QPointF head() const // konacağı yer
    {
        const bool animal = pet->robot().character().animal(), cap = m_item < kCaps;
        const QPointF h = pet->robot().character().headPoint(pet->robot());
        return pet->feet() + (h + (animal ? cap ? QPointF(0, -28) : QPointF(m_dir * 15, 2) : QPointF(0, cap ? -54 : -7))) * S;
    }
    void land()
    {
        if (std::exchange(m_landed, true))
            return;
        Robot& r = robot();
        if (m_item < kCaps) { // uçan şapka gözden kaybolduğu anda başındaki belirir
            r.wear.capKind = m_item;
            r.wear.cap = 1;
        } else {
            r.wear.glassKind = m_item - kCaps;
            r.wear.glasses = 1;
        }
        m_worn();
    }
    void burst(QPointF from, int n)
    {
        static const QColor cols[] = {QColor(0xFF, 0xC8, 0x2E), QColor(0x2F, 0xD8, 0xC2), QColor(0xFF, 0x6F, 0xA6), QColor(0x7C, 0x5C, 0xF0), QColor(0xFF, 0xFF, 0xFF)};
        for (int i = 0; i < n; ++i) {
            const double a = rnd(-kPi * .95, -kPi * .05), v = rnd(160, 420) * S;
            m_bits.push_back({from, QPointF(std::cos(a) * v, std::sin(a) * v), rnd(0, 360), rnd(-400, 400), rnd(.7, 1.5), rnd(3, 6.5) * S, cols[i % 5]});
        }
    }
    void paint(QPainter& p) const
    {
        const double fade = clampd(m_fade, 0, 1);
        // Kutu: zıplayarak gelir, içinde bir şey kıpırdar, kapağı fırlar
        const double in = easeOutBack(m_t / .4), open = clampd((m_t - kOpen) / .7, 0, 1);
        const double shake = m_t > .5 && m_t < kOpen ? std::sin(m_age * 34) * 5 * std::max(0.0, std::sin((m_age - .5) * 2 * kPi * 1.5)) : 0;
        p.save();
        p.translate(m_box);
        p.setOpacity(fade);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(15, 25, 35, 46));
        p.drawEllipse(QPointF(0, 0), 32 * S * in, 5 * S);
        p.scale(S * 1.3 * in, S * 1.3 * in);
        p.rotate(shake);
        const double lid = -24.6;
        if (open > 0) { // içinden vuran ışık
            QRadialGradient g(QPointF(0, lid), 46);
            const double k = std::sin(std::min(1.0, open * 1.4) * kPi * .5) * (1 - clampd((m_t - kLand) / .6, 0, 1));
            g.setColorAt(0, QColor(255, 236, 160, int(220 * k)));
            g.setColorAt(1, QColor(255, 220, 120, 0));
            p.setBrush(g);
            p.drawEllipse(QPointF(0, lid), 46, 46);
        }
        p.save();
        p.setClipRect(QRectF(-60, lid, 120, 60), Qt::IntersectClip);
        Sculpt::sculptLater(p, Sculpt::Part::Present);
        p.restore();
        if (open > 0) // ağzı
            p.fillPath(roundRect(-20.4, lid - 1.4, 40.8, 3.4, 1.7), QColor(0x5E, 0x12, 0x1C));
        p.save();
        p.translate(m_dir * 46 * open, -70 * std::sin(open * kPi * .72) + 26 * open * open);
        p.translate(0, lid);
        p.rotate(m_dir * 130 * open);
        p.translate(0, -lid);
        p.setOpacity(fade * (1 - smooth((open - .6) / .4)));
        p.setClipRect(QRectF(-60, lid - 60, 120, 60), Qt::IntersectClip);
        Sculpt::sculptLater(p, Sculpt::Part::Present);
        p.restore();
        p.restore();

        if (m_t > kOpen && !m_landed && !m_cut) { // kutudan yükselir, bir yay çizip başına iner
            const double u = smooth((m_t - kOpen) / (kLand - kOpen));
            const QPointF a = m_box + QPointF(0, -26 * S), c = head(), top = (a + c) / 2 + QPointF(0, -150 * S);
            const QPointF q = a * ((1 - u) * (1 - u)) + top * (2 * u * (1 - u)) + c * (u * u);
            const bool animal = pet->robot().character().animal();
            const double size = (m_item < kCaps ? animal ? .64 : 1.06 : animal ? .42 : 1) * lerp(.35, 1, std::min(1.0, u * 2.2));
            p.save();
            p.translate(q);
            p.rotate(m_dir * -16 * std::sin(u * 2 * kPi));
            p.scale((animal && m_dir > 0 ? -1 : 1) * S * size, S * size);
            if (m_item >= kCaps)
                p.translate(0, 66); // gözlüğün kendi yeri kafanın koordinatlarındadır
            Sculpt::sculptLater(p, part());
            p.restore();
        }
        for (const Bit& b : m_bits) {
            p.save();
            p.setOpacity(std::min(1.0, b.life * 2.5));
            p.translate(b.at);
            p.rotate(b.spin);
            p.fillRect(QRectF(-b.size / 2, -b.size * .3, b.size, b.size * .6), b.col);
            p.restore();
        }
    }

    int m_item, m_dir = 1;
    bool m_last, m_cut = false, m_landed = false;
    std::function<void()> m_worn;
    double m_t = 0, m_age = 0, m_fade = 1;
    QPointF m_box;
    std::vector<Bit> m_bits;
};

// ---------------------------------------------------------------- huy

class Typing final : public Reflex {
public:
    Typing()
    {
        const QSettings s;
        m_count = std::max(0, s.value(QStringLiteral("yazma/sayac")).toInt());
        for (const QString& x : s.value(QStringLiteral("yazma/sira")).toString().split(QLatin1Char(','), Qt::SkipEmptyParts))
            if (const int i = x.toInt(); i >= 0 && i < kItems && std::find(m_order.begin(), m_order.end(), i) == m_order.end())
                m_order.push_back(i);
        m_won = std::clamp(s.value(QStringLiteral("yazma/kazanilan")).toInt(), 0, int(m_order.size()));
        m_count = std::min(m_count, most());
        shuffleRest();
        m_cap = owned(s.value(QStringLiteral("yazma/sapka"), -1).toInt());
        m_glass = owned(s.value(QStringLiteral("yazma/gozluk"), -1).toInt());
        m_new = owned(s.value(QStringLiteral("yazma/bugun"), -1).toInt());
        m_day = QDate::fromString(s.value(QStringLiteral("yazma/gun")).toString(), Qt::ISODate);
    }

    QString id() const override { return QStringLiteral("yazma"); }
    QString label() const override { return QStringLiteral("Sen yazdıkça şapka kazanır"); }
    void watch(bool on) override
    {
        m_on = on;
        m_meter.reset();
        m_recent.clear();
        m_line.clear();
        if (!on)
            save();
    }
    bool working() const override { return m_cap >= 0 || m_glass >= 0; } // seçtiği şapka, saymasa da başında kalır

    void tick(double dt, ReflexCtx& c) override
    {
        m_t += dt;
        if (m_on && m_meter.poll(dt))
            stroke();
        if (m_demo >= 0)
            demo(dt, c);
        else if (m_on)
            enjoy(dt, c);
        m_beat->over = c.claude() && m_demo < 0;
        if (!m_line.isEmpty() && (c.offer(m_line, 4500) || (m_lineT -= dt) <= 0))
            m_line.clear();
        m_showT = std::max(0.0, m_showT - dt);
        m_partyT = std::max(0.0, m_partyT - (m_showT > 0 ? 0 : dt));
        if ((m_dayT -= dt) <= 0) { // yenisini kazandığı gün takar, ertesi gün kendi seçtiğine döner
            m_dayT = 1;
            if (m_new >= 0 && c.now().date() != m_day) {
                m_new = -1;
                save();
            }
        }
        dress(c);
    }

    QList<Action> actions(ReflexCtx& c) override
    {
        const QString group = QStringLiteral("Şapkalar");
        const auto count = [&](bool caps) { return int(std::count_if(m_order.begin(), m_order.begin() + m_won, [&](int i) { return (i < kCaps) == caps; })); };
        QList<Action> out;
        out.append({QStringLiteral("%1 şapkanın %2, %3 gözlüğün %4").arg(kCaps).arg(withSuffix(count(true))).arg(kItems - kCaps).arg(withSuffix(count(false))), [] {}, false, group});
        if (m_won < kItems)
            out.append({QStringLiteral("Sıradakine yaklaşık %1 tuş kaldı").arg(std::max(0, goalAfter(m_won) - m_count)), [] {}, false, group});
        const auto rows = [&](bool caps, const QString& none) {
            if (count(caps) == 0)
                return;
            const int on = worn(caps);
            out.append({none, [this, &c, caps] { choose(c, -1, caps); }, true, group, on < 0});
            for (int i = caps ? 0 : kCaps; i < (caps ? kCaps : kItems); ++i)
                if (owned(i) >= 0)
                    out.append({nameOf(i), [this, &c, i, caps] { choose(c, i, caps); }, true, group, on == i});
        };
        rows(true, QStringLiteral("Şapkasız"));
        rows(false, QStringLiteral("Gözlüksüz"));
        return out;
    }

    void simulate(ReflexCtx&) override // kısa bir davul, sonra sahte bir hediye; hiçbir şey kazanılmaz
    {
        m_demo = m_won < kItems ? m_order[size_t(m_won)] : int(rnd01() * kItems) % kItems;
        m_demoT = 0;
        m_demoStep = 0;
        m_demoWorn = false;
    }

    QString selfTest() override
    {
        const QPoint at = QCursor::pos();
        return QStringLiteral("songirdi=%1 bosta=%2sn imlec=%3,%4 faretusu=%5 sayac=%6/%7 kazanilan=%8/%9")
            .arg(WinSys::lastInput()).arg(WinSys::idleSeconds(), 0, 'f', 1).arg(at.x()).arg(at.y()).arg(int(WinSys::mouseButtonDown()))
            .arg(m_count).arg(goalAfter(std::min(m_won, kItems - 1))).arg(m_won).arg(kItems);
    }

private:
    void shuffleRest() // kazanılmamışları karıştırır; ilk hediye hep şapkadır
    {
        std::vector<int> rest;
        for (int i = 0; i < kItems; ++i)
            if (std::find(m_order.begin(), m_order.end(), i) == m_order.end())
                rest.push_back(i);
        for (size_t i = rest.size(); i > 1; --i)
            std::swap(rest[i - 1], rest[size_t(rnd01() * double(i)) % i]);
        if (m_order.empty())
            std::iter_swap(rest.begin(), std::find_if(rest.begin(), rest.end(), [](int i) { return i < kCaps; }));
        m_order.insert(m_order.end(), rest.begin(), rest.end());
    }
    int owned(int item) const { return std::find(m_order.begin(), m_order.begin() + m_won, item) != m_order.begin() + m_won ? item : -1; }
    int worn(bool caps) const { return m_new >= 0 && (m_new < kCaps) == caps ? m_new : caps ? m_cap : m_glass; }

    void save() const
    {
        QSettings s;
        QStringList order;
        for (int i : m_order)
            order << QString::number(i);
        s.setValue(QStringLiteral("yazma/sayac"), m_count);
        s.setValue(QStringLiteral("yazma/sira"), order.join(QLatin1Char(',')));
        s.setValue(QStringLiteral("yazma/kazanilan"), m_won);
        s.setValue(QStringLiteral("yazma/sapka"), m_cap);
        s.setValue(QStringLiteral("yazma/gozluk"), m_glass);
        s.setValue(QStringLiteral("yazma/bugun"), m_new);
        s.setValue(QStringLiteral("yazma/gun"), m_day.toString(Qt::ISODate));
    }

    // Hiç ara vermeden yazarsan en çok bir sonraki hediye de dolar, ötesi birikmez
    int most() const { return goalAfter(m_won) + (m_won + 1 < kItems ? goalAfter(m_won + 1) : 0); }
    void stroke()
    {
        ++m_beat->hits;
        m_recent.push_back(m_t);
        if (m_won >= kItems)
            return;
        m_count = std::min(m_count + 1, most());
        if (m_count % 50 == 0)
            save();
    }

    void enjoy(double dt, ReflexCtx& c)
    {
        while (!m_recent.empty() && m_t - m_recent.front() > 10)
            m_recent.pop_front();
        // Hediye, sen yazmaya ara verince gelir; hiç ara vermiyorsan on dakika sonra sessizce
        if (m_won < kItems && m_count >= goalAfter(m_won)) {
            m_waited += dt;
            if (m_showT <= 0 && !c.playing() && (c.user() != Mind::User::Focused || m_waited > 600) && c.mayAct())
                gift(c);
            return;
        }
        // Arada bir, düzenli yazarken yaklaşık on saniyelik davul
        m_drumT -= dt;
        if (m_drumT <= 0 && m_recent.size() >= 25 && !c.claude() && c.free() && c.pet().isIdle()) {
            m_drumT = c.fast() ? 15 : rnd(120, 240);
            c.play([beat = m_beat](Playground* pg) { return std::make_unique<Drumming>(pg, beat); });
        }
    }

    void gift(ReflexCtx& c)
    {
        const int item = m_order[size_t(m_won)];
        m_count -= goalAfter(m_won);
        ++m_won;
        m_waited = 0;
        m_new = item;
        m_day = c.now().date();
        save(); // gösteri yarıda kalsa da onundur
        unbox(c, item, m_won == kItems);
    }

    void unbox(ReflexCtx& c, int item, bool last)
    {
        m_flying = item;
        const auto worn = [this, last] {
            if (std::exchange(m_flying, -1) < 0)
                return;
            m_showT = 10;
            m_demoWorn = true;
            if (last)
                m_partyT = 60;
        };
        if (!c.play([item, last, worn](Playground* pg) { return std::make_unique<Unboxing>(pg, item, last, worn); }, [worn](bool) { worn(); })) {
            worn(); // kutuya yer yok (dar bir pencerenin üstünde, kenarda): gösterisiz takar, sözünü yine söyler
            m_line = giftLine(item, last);
            m_lineT = 20;
        }
    }

    void demo(double dt, ReflexCtx& c)
    {
        m_demoT += dt;
        if (m_demoStep == 0) {
            m_demoStep = 1;
            c.play([beat = m_beat](Playground* pg) { return std::make_unique<Drumming>(pg, beat); });
        } else if (m_demoStep == 1) {
            if (std::fmod(m_demoT, .3) < dt && m_demoT < 3.5)
                ++m_beat->hits;
            if (!c.playing() && c.mayAct()) {
                m_demoStep = 2;
                unbox(c, m_demo, false);
            }
        }
        if (m_demoT > 25)
            m_demo = -1;
    }

    void choose(ReflexCtx& c, int item, bool caps)
    {
        (caps ? m_cap : m_glass) = item;
        if (m_new >= 0 && (m_new < kCaps) == caps)
            m_new = -1;
        m_showT = 0;
        m_demo = -1;
        save();
        dress(c);
        if (item >= 0)
            c.tell(QStringLiteral("Nasıl, yakıştı mı? 😊"), 2200);
    }

    void dress(ReflexCtx& c)
    {
        Wear w;
        int cap = worn(true), glass = worn(false);
        if (m_demo >= 0 && m_demoWorn)
            (m_demo < kCaps ? cap : glass) = m_demo;
        const bool shows = m_showT > 0;
        if (m_flying >= 0 && m_flying < kCaps) { // başı açılır, yenisini bekler
            w.capRank = 2;
            w.capKind = m_flying;
        } else if (cap >= 0) {
            w.cap = 1;
            w.capKind = cap;
            w.capRank = shows && (cap == m_new || m_demo >= 0) ? 2 : m_cap >= 0 ? 1 : 0; // kendi seçtiği varsa yenisi de Noel şapkasının önünde kalır
        }
        if (glass >= 0 && m_flying < kCaps) {
            w.glasses = m_flying == glass ? 0 : 1;
            w.glassKind = glass - kCaps;
        }
        w.party = m_partyT > 0 && !shows && m_flying < 0 ? 1 : 0;
        c.look().wear = w;
    }

    KeyMeter m_meter;
    std::shared_ptr<Beat> m_beat = std::make_shared<Beat>();
    std::vector<int> m_order; // hediyelerin sırası; ilk m_won tanesi kazanıldı
    int m_won = 0, m_count = 0;
    int m_cap = -1, m_glass = -1; // elle seçtikleri
    int m_new = -1;               // bugün kazandığı
    QDate m_day;
    bool m_on = false;
    double m_t = 0, m_dayT = 0, m_waited = 0, m_drumT = 20;
    double m_showT = 0, m_partyT = 0; // yeni şapkayı her şeyin önünde gösterir; sonuncusundan sonra parti
    int m_flying = -1;                // kutudan çıkmış, başına geliyor
    QString m_line;                   // söylenmeyi bekleyen söz ve ne kadar daha beklenir
    double m_lineT = 0;
    std::deque<double> m_recent;      // son on saniyedeki vuruşlar
    int m_demo = -1, m_demoStep = 0;
    double m_demoT = 0;
    bool m_demoWorn = false;
};

} // namespace

std::unique_ptr<Reflex> makeTyping() { return std::make_unique<Typing>(); }
