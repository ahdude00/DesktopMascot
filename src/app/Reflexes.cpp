#include "Reflexes.h"
#include "Brain.h"
#include "Bubble.h"
#include "PetWindow.h"
#include "PlayCore.h"
#include "Util.h"
#include "WinSys.h"

#include <QAction>
#include <QApplication>
#include <QCursor>
#include <QElapsedTimer>
#include <QHash>
#include <QLineF>
#include <QMenu>
#include <QSettings>
#include <algorithm>
#include <utility>

namespace {

constexpr double kStage = 5;   // mayAct'ten ya da oyundan sonra sahne bu kadar saniye daha onundur
constexpr double kStay = 20;   // soru bu kadar durur
constexpr double kTrial = 30;  // deneme bu kadar sürer
constexpr double kPack = 6;    // kesilen oyun bu kadar saniyede toplanmazsa beklenmez

QString keyOf(const Reflex& r) { return QStringLiteral("huy/") + r.id(); }

} // namespace

// ---------------------------------------------------------------- huyun gördüğü yüz

bool ReflexCtx::mayAct() { return m_all.mayAct(*this); }
bool ReflexCtx::offer(const QString& text, int ms, bool again) { return m_all.offer(*this, text, ms, again); }
bool ReflexCtx::urgent(const QString& text, int ms) { return m_all.urgent(*this, text, ms); }
void ReflexCtx::tell(const QString& text, int ms) { m_all.m_brain.tell(text, ms); }
bool ReflexCtx::ask(const QString& question, const QString& yes, const QString& no, std::function<void(Answer)> then, bool now)
{
    return m_all.ask(*this, question, yes, no, std::move(then), now);
}
bool ReflexCtx::play(std::function<std::unique_ptr<Activity>(Playground*)> make, std::function<void(bool)> after)
{
    return m_all.play(*this, make, std::move(after));
}
bool ReflexCtx::playing() const { return m_all.m_player == this; }
void ReflexCtx::sfx(Sound::Fx fx, double pitch, double gain)
{
    if (!hidden() && (user() != Mind::User::Focused || m_all.m_trial == this))
        m_all.m_brain.sfx(fx, pitch, gain);
}
void ReflexCtx::feel(Mood m, double sec)
{
    if (!hidden() && m_all.m_brain.settled())
        m_all.m_brain.setTemp(m, sec);
}
void ReflexCtx::hush(bool on)
{
    m_hush = on;
    if (!on)
        m_hushLifted = false;
}
void ReflexCtx::summon()
{
    Brain& b = m_all.m_brain;
    b.touched();
    if (b.wantsSleep() || b.m_sleeping)
        b.wake();
    if (b.m_play.kind() != Playground::Kind::Hatch) // önce yumurtasından çıksın
        b.m_play.stop();
    b.m_pendingPlay = Playground::Kind::None;
    b.m_pendingChase = false;
    b.m_wantPlay.reset();
    b.m_pet->stopChase();
    b.m_pet->popOut(false, false);
    b.m_pet->leaveEdge();
    m_all.m_stage = this;
    m_all.m_stageUntil = m_all.m_t + kStage;
}
void ReflexCtx::visiting(bool on) { m_all.m_brain.m_visiting = on; }
void ReflexCtx::absent(bool on) { m_all.m_brain.setAbsent(on); }
void ReflexCtx::hold()
{
    if (m_all.clear(*this))
        m_all.take(*this);
    m_all.m_brain.pauseAuto(1);
}
void ReflexCtx::clearBubble()
{
    m_all.m_brain.m_bubbleTimer.stop();
    m_all.m_brain.restoreBubble();
}
bool ReflexCtx::asking() const { return m_all.m_brain.m_card.isVisible(); }
bool ReflexCtx::free() const { return m_all.clear(*this); }
bool ReflexCtx::quiet() const { return m_all.m_brain.quiet(); }
bool ReflexCtx::hidden() const { return m_all.m_brain.m_busy; }
bool ReflexCtx::claude() const { return m_all.m_brain.m_working; }
bool ReflexCtx::fast() const { return m_all.m_brain.m_fast; }
double ReflexCtx::idle() const { return m_all.m_brain.m_idle; }
Mind::User ReflexCtx::user() const { return m_all.m_brain.m_mind.user(); }
QDateTime ReflexCtx::now() const { return m_all.clock(); }
PetWindow& ReflexCtx::pet() { return *m_all.m_brain.m_pet; }

// ---------------------------------------------------------------- ayar

Reflexes::Reflexes(Brain& brain)
    : m_brain(brain)
{
    const QSettings s;
    m_day = s.value(QStringLiteral("huybutce/gun")).toString();
    m_count = s.value(QStringLiteral("huybutce/sayi")).toInt();
    m_said = s.value(QStringLiteral("huybutce/sozler")).toStringList();
    m_last = s.value(QStringLiteral("huybutce/son")).toDateTime();
    for (std::unique_ptr<Reflex>& r : allReflexes())
        add(std::move(r));
}

// Ayar tek değerdir: "evet", "hayir" ya da yanıtsız kalan sorular: "2 2026-12-26". Hiç yoksa daha sorulmamıştır.
ReflexCtx& Reflexes::add(std::unique_ptr<Reflex> r)
{
    m_all.push_back(std::unique_ptr<ReflexCtx>(new ReflexCtx(*this, std::move(r))));
    ReflexCtx& c = *m_all.back();
    const QString v = QSettings().value(keyOf(*c.m_reflex)).toString();
    c.m_granted = v == QLatin1String("evet") || c.m_reflex->asks().isEmpty();
    if (const QStringList parts = v.split(QLatin1Char(' ')); parts.size() == 2) {
        c.m_asked = parts[0].toInt();
        c.m_askedOn = QDate::fromString(parts[1], Qt::ISODate);
    }
    c.m_on = v != QLatin1String("hayir") && c.m_asked < kAsks;
    if (c.m_on)
        c.m_reflex->watch(true);
    return c;
}

void Reflexes::save(const ReflexCtx& c) const
{
    const QString asked = QStringLiteral("%1 %2").arg(c.m_asked).arg(c.m_askedOn.toString(Qt::ISODate));
    QSettings().setValue(keyOf(*c.m_reflex), c.m_asked > 0 ? asked : c.m_on ? QStringLiteral("evet") : QStringLiteral("hayir"));
}

void Reflexes::setOn(ReflexCtx& c, bool on)
{
    const bool was = std::exchange(c.m_on, on);
    c.m_granted = on || c.m_reflex->asks().isEmpty();
    c.m_asked = 0;
    save(c);
    if (on != was)
        c.m_reflex->watch(on);
    if (on)
        return;
    rest(c);
    if (m_question && m_question->who == &c)
        answer(Answer::Dropped);
    if (m_player == &c)
        m_brain.m_play.stop();
}

void Reflexes::rest(ReflexCtx& c)
{
    c.m_look = {};
    c.hush(false);
    c.m_want = 0;
}

// ---------------------------------------------------------------- bütçe

void Reflexes::rollDay()
{
    const QString today = clock().date().toString(Qt::ISODate);
    if (today == m_day)
        return;
    m_day = today;
    m_count = 0;
    m_said.clear();
}

bool Reflexes::affordable()
{
    rollDay();
    const qint64 since = m_last.isValid() ? m_last.secsTo(clock()) : kGap;
    return m_count < kDaily && (since < 0 || since >= (m_brain.m_fast ? 20 : kGap)); // eksi: saat geri alınmış
}

void Reflexes::spend(bool counts)
{
    rollDay();
    m_count += counts;
    m_last = clock();
    QSettings s;
    s.setValue(QStringLiteral("huybutce/gun"), m_day);
    s.setValue(QStringLiteral("huybutce/sayi"), m_count);
    s.setValue(QStringLiteral("huybutce/sozler"), m_said);
    s.setValue(QStringLiteral("huybutce/son"), m_last);
}

// ---------------------------------------------------------------- uygunluk

bool Reflexes::calm() const
{
    const Brain& b = m_brain;
    return !b.m_busy && !b.quiet() && !b.m_sleeping && !b.wantsSleep() && b.settled() && b.m_asks.isEmpty() && !b.m_card.isVisible()
        && b.m_play.kind() != Playground::Kind::Hatch && !b.m_shaker.running() && !b.m_climbTo && !b.m_arrange.isVisible() && b.m_pet->mode() != PetWindow::Mode::Drag
        && !QApplication::activePopupWidget();
}

bool Reflexes::clear(const ReflexCtx& c) const
{
    const Brain& b = m_brain;
    if (!calm() || b.m_ring.isOpen() || m_question)
        return false;
    if (b.m_play.active())
        return m_player == &c;
    const PetWindow& pet = *b.m_pet;
    return (pet.mode() == PetWindow::Mode::Ground || pet.atEdge()) && pet.bedState() == PetWindow::Bed::None && !pet.chasing()
        && !pet.holding() && !b.m_fetching && !b.m_wantPlay && !b.m_pendingChase && b.m_pendingPlay == Playground::Kind::None
        && (!m_stage || m_stage == &c || m_t > m_stageUntil);
}

void Reflexes::take(ReflexCtx& c)
{
    if (!holds(c))
        m_paid = false;
    m_stage = &c;
    m_stageUntil = m_t + kStage;
}

// ---------------------------------------------------------------- iş, söz, soru, oyun

bool Reflexes::mayAct(ReflexCtx& c)
{
    if (!active(c))
        return false;
    if (!c.m_granted) {
        c.m_want = 1;
        return false;
    }
    if (m_brain.m_play.active() || !clear(c))
        return false;
    take(c);
    return true;
}

bool Reflexes::offer(ReflexCtx& c, const QString& text, int ms, bool again)
{
    Brain& b = m_brain;
    if (!active(c) || !clear(c) || b.m_away)
        return false;
    const bool paid = holds(c) && m_paid;
    if (b.m_bubble->isVisible() && !paid)
        return false;
    if (&c != m_trial) {
        if (b.m_mind.user() == Mind::User::Focused)
            return false;
        rollDay();
        const QString mark = QString::number(qHash(text, 0), 16);
        const bool said = m_said.contains(mark);
        if (said && !again)
            return true;
        if (!paid && !affordable())
            return false;
        if (!said)
            m_said << mark;
        spend(!paid);
    }
    if (!paid) {
        take(c);
        m_paid = true;
    }
    b.say(text, ms);
    return true;
}

bool Reflexes::urgent(ReflexCtx& c, const QString& text, int ms)
{
    Brain& b = m_brain;
    if (!active(c) || !calm() || b.m_away || b.m_ring.isOpen() || b.m_bubble->isVisible())
        return false;
    if (&c != m_trial)
        spend(false); // sayılmaz ama arkasından hemen başka söz de gelmez
    b.say(text, ms);
    return true;
}

void Reflexes::sayInPlay(const QString& text, int ms)
{
    if (m_player)
        offer(*m_player, text, ms);
}

bool Reflexes::ask(ReflexCtx& c, const QString& question, const QString& yes, const QString& no, std::function<void(Answer)> then, bool now)
{
    Brain& b = m_brain;
    const bool trial = now || &c == m_trial;
    if (!active(c) || !clear(c) || b.m_play.active() || b.m_away || b.m_bubble->isVisible())
        return false;
    if (!trial && (b.m_mind.user() == Mind::User::Focused || (c.m_again.isValid() && clock() < c.m_again) || !affordable()))
        return false;
    // Düğmeler imlecin altında belirmesin: başka yere basarken yanlışlıkla cevaplanmasın
    if (WinSys::mouseButtonDown() || QLineF(QCursor::pos(), b.ringCenter()).length() < b.m_ring.width() / 2.0)
        return false;
    take(c);
    m_paid = true;
    if (!trial)
        spend(true);
    b.m_pet->stopWalking();
    b.m_pet->robot().wave(1.2);
    b.setTemp(Mood::Happy, 4);
    b.sfx(Sound::Fx::Hmm);
    b.say(question);
    const int serial = ++m_questions;
    const auto reply = [this, serial](Answer a) {
        return [this, serial, a] {
            if (m_question && m_question->serial == serial)
                answer(a);
        };
    };
    b.m_ring.open({{QStringLiteral("✅"), yes, reply(Answer::Yes)}, {QStringLiteral("❌"), no, reply(Answer::No)}}, kStay);
    m_question = Question{&c, std::move(then), b.m_ring.serial(), b.m_saySerial, serial};
    return true;
}

// Halka açık kaldıkça bekler. Başka bir halka, başka bir söz, sürükleme, uyarı, sessizlik ya da tam ekran soruyu düşürür.
void Reflexes::watchQuestion(double dt)
{
    if (!m_question)
        return;
    Question& q = *m_question;
    q.age += dt;
    const Ring& r = m_brain.m_ring;
    const bool mine = r.serial() == q.ring;
    if (mine && r.isOpen() && calm() && q.said == m_brain.m_saySerial)
        return;
    // Soru dururken hiç dokunmadıysan görmemişsindir, yanıtsız sayılmaz
    answer(mine && !r.isOpen() && r.expired() && WinSys::idleSeconds() < q.age ? Answer::Ignored : Answer::Dropped);
}

void Reflexes::answer(Answer a)
{
    Brain& b = m_brain;
    const Question q = *std::exchange(m_question, std::nullopt);
    if (b.m_ring.serial() == q.ring)
        b.m_ring.dismiss();
    if (b.m_saySerial == q.said)
        b.restoreBubble();
    if (a == Answer::Yes || a == Answer::No) {
        b.touched();
        b.pauseAuto(4);
        b.setTemp(a == Answer::Yes ? Mood::Happy : Mood::Calm, 2);
    }
    if (a != Answer::Dropped) {
        q.who->m_dropped = 0;
    } else if (q.who != m_trial) { // hemen yeniden sormaz: 1, 4, 9… saat sonra
        const int n = ++q.who->m_dropped;
        q.who->m_again = clock().addSecs(qint64(3600) * n * n);
    }
    if (q.then)
        q.then(a);
}

void Reflexes::askPermission(ReflexCtx& c)
{
    if (c.m_want <= 0 || c.m_granted || !active(c))
        return;
    if (&c != m_trial && (c.m_asked >= kAsks || c.m_askedOn == clock().date()))
        return;
    ask(c, c.m_reflex->asks(), QStringLiteral("Evet"), QStringLiteral("Hayır"), [this, &c](Answer a) {
        switch (a) {
        case Answer::Yes:
            setOn(c, true);
            break;
        case Answer::No:
            setOn(c, false);
            m_brain.say(QStringLiteral("Tamam, karışmam 👌 Fikrin değişirse sağ tık menümde"), 4000);
            break;
        case Answer::Ignored:
            if (&c == m_trial)
                break; // denemeydi
            c.m_askedOn = clock().date();
            ++c.m_asked;
            save(c);
            if (c.m_asked >= kAsks) { // ilgilenmiyor: bırakır, menüden açılabilir
                c.m_on = false;
                c.m_reflex->watch(false);
                rest(c);
            }
            break;
        case Answer::Dropped:
            break;
        }
    });
}

bool Reflexes::play(ReflexCtx& c, const std::function<std::unique_ptr<Playground::Activity>(Playground*)>& make, std::function<void(bool)> after)
{
    Brain& b = m_brain;
    if (!active(c) || b.m_play.active() || !clear(c) || b.m_pet->atEdge())
        return false;
    b.m_pet->stopWalking();
    m_player = &c; // begin() konuşabilir
    b.m_selfStart = true;
    const bool ok = b.m_play.start(make);
    b.m_selfStart = false;
    if (!ok) {
        m_player = nullptr;
        return false;
    }
    m_after = std::move(after);
    m_cutT = 0;
    take(c);
    b.m_selfPlay = true;
    b.m_playStarted = b.m_clock.elapsed();
    b.m_bubble->raise();
    return true;
}

// Oyunu sürükleme de böler. Kesilen oyun toplanır; ekranda görünmüyorsa ya da toplanamıyorsa iş onu beklemez.
void Reflexes::updatePlay(double dt)
{
    if (!m_player)
        return;
    Brain& b = m_brain;
    m_stageUntil = m_t + kStage;
    if (b.m_pet->mode() == PetWindow::Mode::Drag && !b.m_play.cut())
        b.m_play.stop();
    m_cutT = b.m_play.cut() ? m_cutT + dt : 0;
    if (b.m_busy || m_cutT > kPack)
        b.m_play.drop();
}

void Reflexes::playEnded(bool whole)
{
    m_player = nullptr;
    if (const auto after = std::exchange(m_after, nullptr))
        after(whole);
}

void Reflexes::characterChanged()
{
    if (m_player)
        m_brain.m_play.stop(); // sahne eski bedene göre kuruldu
}

// ---------------------------------------------------------------- görünüm ve sessizlik

void Reflexes::applyLooks()
{
    Wear w;
    Cond d;
    m_mood.reset();
    int weight = 0;
    const auto more = [](double& a, double b) { a = std::max(a, clampd(b, 0, 1)); };
    for (const std::unique_ptr<ReflexCtx>& c : m_all) {
        const ReflexLook& l = c->m_look;
        more(w.phones, l.wear.phones);
        more(w.nightcap, l.wear.nightcap);
        more(w.party, l.wear.party);
        if (l.wear.glasses > w.glasses) {
            w.glasses = std::min(1.0, l.wear.glasses);
            w.glassKind = l.wear.glassKind;
        }
        if (l.wear.capRank > w.capRank || (l.wear.capRank == w.capRank && l.wear.cap > w.cap)) {
            w.cap = clampd(l.wear.cap, 0, 1);
            w.capKind = l.wear.capKind;
            w.capRank = l.wear.capRank;
        }
        more(d.hunger, l.cond.hunger);
        more(d.sweat, l.cond.sweat);
        more(d.bloat, l.cond.bloat);
        more(d.tiptoe, l.cond.tiptoe);
        if (l.mood && (!m_mood || l.weight > weight)) {
            m_mood = l.mood;
            weight = l.weight;
        }
    }
    m_brain.m_pet->robot().wearTo = w;
    m_brain.m_pet->robot().condTo = d;
}

bool Reflexes::hushed() const
{
    return std::any_of(m_all.begin(), m_all.end(), [](const auto& c) { return c->m_hush && !c->m_hushLifted; });
}

void Reflexes::liftHush()
{
    for (const std::unique_ptr<ReflexCtx>& c : m_all)
        c->m_hushLifted = c->m_hush;
}

// ---------------------------------------------------------------- döngü

void Reflexes::tick(double dt)
{
    m_t += dt;
    watchQuestion(dt);
    updatePlay(dt);
    updateTrial();
    for (const std::unique_ptr<ReflexCtx>& c : m_all) {
        c->m_want = std::max(0.0, c->m_want - dt);
        if (active(*c) || c->m_reflex->working())
            c->m_reflex->tick(dt, *c);
        askPermission(*c);
    }
    applyLooks();
}

// ---------------------------------------------------------------- deneme ve menü

void Reflexes::simulate(ReflexCtx& c)
{
    Brain& b = m_brain;
    b.touched();
    b.m_play.stop();
    b.m_pet->popOut(false, false);
    b.m_pet->leaveEdge();
    m_stage = nullptr;
    m_trialNext = &c;
    m_trialUntil = m_t + 10; // bu kadar bekler
}

void Reflexes::updateTrial()
{
    if (m_trialNext && clear(*m_trialNext) && !m_brain.m_play.active() && !m_brain.m_bubble->isVisible()) {
        if (m_trial && m_trial != m_trialNext && !m_trial->m_on)
            rest(*m_trial);
        m_trial = std::exchange(m_trialNext, nullptr);
        m_trialUntil = m_t + kTrial;
        m_trial->m_reflex->simulate(*m_trial);
        return;
    }
    if (m_t < m_trialUntil || (m_trial && (m_player == m_trial || m_question)))
        return;
    if (std::exchange(m_trialNext, nullptr))
        m_brain.tell(QStringLiteral("Şu an olmaz, biraz sonra 😅"), 1800);
    if (ReflexCtx* c = std::exchange(m_trial, nullptr); c && !c->m_on)
        rest(*c);
}

void Reflexes::fillMenu(QMenu& m)
{
    m.clear();
    qDeleteAll(m.findChildren<QMenu*>(QString(), Qt::FindDirectChildrenOnly));
    QHash<QString, QMenu*> groups;
    QList<std::pair<ReflexCtx*, Reflex::Action>> extra;
    for (const std::unique_ptr<ReflexCtx>& p : m_all) {
        ReflexCtx* c = p.get();
        if (!c->m_reflex->available())
            continue;
        QAction* a = m.addAction(c->m_reflex->label() + (c->m_on && !c->m_granted ? QStringLiteral(" (önce sorar)") : QString()));
        a->setCheckable(true);
        a->setChecked(c->m_on);
        QObject::connect(a, &QAction::toggled, &m, [this, c](bool on) { setOn(*c, on); });
        for (const Reflex::Action& x : c->m_reflex->actions(*c))
            if (!x.front && !x.ring)
                extra.append({c, x});
    }
    if (!extra.isEmpty())
        m.addSeparator();
    for (const auto& [c, x] : std::as_const(extra)) {
        QMenu* to = &m;
        if (!x.group.isEmpty()) {
            QMenu*& g = groups[x.group];
            to = g = g ? g : m.addMenu(x.group);
        }
        QAction* a = to->addAction(x.label);
        a->setEnabled(x.enabled);
        a->setCheckable(x.ticked);
        a->setChecked(x.ticked);
        QObject::connect(a, &QAction::triggered, &m, x.run);
    }
}

QList<Ring::Item> Reflexes::ringItems()
{
    QList<Reflex::Action> all;
    for (const std::unique_ptr<ReflexCtx>& c : m_all)
        for (const Reflex::Action& x : c->m_reflex->actions(*c))
            if (x.enabled && !x.icon.isEmpty())
                all.append(x);
    QList<Ring::Item> items;
    for (const Reflex::Action& x : std::as_const(all)) {
        const auto same = std::count_if(all.cbegin(), all.cend(), [&x](const Reflex::Action& y) { return y.brief == x.brief; });
        items.append({x.icon, same > 1 && !x.what.isEmpty() ? x.what : x.brief, x.run});
    }
    return items;
}

QList<Reflex::Action> Reflexes::front()
{
    QList<Reflex::Action> all;
    for (const std::unique_ptr<ReflexCtx>& c : m_all)
        for (const Reflex::Action& x : c->m_reflex->actions(*c))
            if (x.front)
                all.append(x);
    return all;
}

void Reflexes::fillTrials(QMenu& m)
{
    m.clear();
    for (const std::unique_ptr<ReflexCtx>& p : m_all) {
        ReflexCtx* c = p.get();
        QObject::connect(m.addAction(c->m_reflex->label()), &QAction::triggered, &m, [this, c] { simulate(*c); });
    }
}

QString Reflexes::selfTest()
{
    const auto all = allReflexes();
    QString out = QStringLiteral("%1 huy\n").arg(all.size());
    for (const std::unique_ptr<Reflex>& r : all) {
        QElapsedTimer t;
        t.start();
        const QString line = r->selfTest();
        out += QStringLiteral("%1 (%2 ms): %3\n").arg(r->id()).arg(t.elapsed()).arg(line.isEmpty() ? QStringLiteral("-") : line);
    }
    return out;
}
