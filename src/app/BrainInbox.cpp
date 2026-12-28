#include "Brain.h"
#include "Bubble.h"
#include "Character.h"
#include "PetWindow.h"
#include "Util.h"
#include "WinSys.h"

#include <QSettings>
#include <algorithm>
#include <cmath>

// Outlook ve Teams bildirimlerini hatırlatır: gelince bir kez nazikçe, bakmazsan 5 ve 15 dakika sonra, ardından seyrekleşerek.
// Bildirimi kapatınca, uygulamayı açınca ya da Gardi'ye tıklayıp gidince susar.

namespace {

// Kaçıncı dakikalarda söylenir (bilgisayarın başında geçen süre). Sonuncudan sonra yalnızca düğmesi durur.
constexpr double kTimes[] = {0, 5, 15, 30, 45, 60};
constexpr int kTold = int(std::size(kTimes));

const QStringList& programsOf(Inbox::App a)
{
    static const QStringList mail{QStringLiteral("outlook.exe"), QStringLiteral("olk.exe"), QStringLiteral("hxoutlook.exe")};
    static const QStringList teams{QStringLiteral("ms-teams.exe"), QStringLiteral("teams.exe")};
    return a == Inbox::App::Mail ? mail : teams;
}

QString shortened(const QString& s, int n)
{
    return s.size() <= n ? s : s.left(n - 1).trimmed() + QStringLiteral("…");
}

QString one(const QStringList& l) { return l.at(int(rnd01() * double(l.size())) % l.size()); }

} // namespace

int Brain::waiting(Inbox::App a) const
{
    return int(std::count_if(m_notes.begin(), m_notes.end(), [a](const Pending& p) { return p.note.app == a; }));
}

QString Brain::noteCount() const
{
    QStringList parts;
    if (const int n = waiting(Inbox::App::Mail))
        parts << QStringLiteral("%1 mail").arg(n);
    if (const int n = waiting(Inbox::App::Teams))
        parts << QStringLiteral("%1 Teams mesajı").arg(n);
    return parts.join(QStringLiteral(", "));
}

void Brain::loadInbox()
{
    const QSettings s;
    m_mailOn = s.value(QStringLiteral("inbox/mail"), false).toBool();
    m_teamsOn = s.value(QStringLiteral("inbox/teams"), false).toBool();
    m_noteText = s.value(QStringLiteral("inbox/text"), true).toBool();
    m_inbox.watch(m_mailOn || m_teamsOn);
}

void Brain::setReminders(Inbox::App a, bool on)
{
    const bool mail = a == Inbox::App::Mail, before = m_mailOn || m_teamsOn;
    (mail ? m_mailOn : m_teamsOn) = on;
    QSettings().setValue(mail ? QStringLiteral("inbox/mail") : QStringLiteral("inbox/teams"), on);
    if (!on)
        dropNotes(a);
    const bool any = m_mailOn || m_teamsOn;
    if (any && !before)
        m_inboxReady = m_inboxWarned = false; // o an duran eski bildirimler yeni sayılmaz
    m_inbox.watch(any);
    if (on)
        tell(mail ? QStringLiteral("Tamam! Mail gelince haber veririm, bakmazsan hatırlatırım 📧") : QStringLiteral("Tamam! Teams'ten yazan olursa haber veririm 💬"), 4000);
}

void Brain::setNoteText(bool on)
{
    m_noteText = on;
    QSettings().setValue(QStringLiteral("inbox/text"), on);
}

void Brain::dropNotes(Inbox::App a)
{
    m_notes.erase(std::remove_if(m_notes.begin(), m_notes.end(), [a](const Pending& p) { return p.note.app == a; }), m_notes.end());
    if (m_noteOpen && *m_noteOpen == a)
        m_noteOpen.reset();
}

// Uygulamanın penceresini getirir; bakmış sayılırsın
void Brain::openNotes(Inbox::App a)
{
    QString launcher;
    for (const Pending& p : std::as_const(m_notes))
        if (p.note.app == a)
            launcher = p.note.launcher;
    m_noteOpen.reset();
    m_bubbleTimer.stop();
    m_bubble->hideBubble();
    if (!WinSys::openApp(programsOf(a), launcher)) {
        say(QStringLiteral("Penceresini açamadım, sen bir bakıver 😅"), 2600, true);
        return;
    }
    dropNotes(a);
}

void Brain::updateInbox(double dt)
{
    if (!m_mailOn && !m_teamsOn)
        return;
    const qint64 now = m_clock.elapsed();
    if (QVector<Inbox::Note> all; m_inbox.changed(&all)) {
        const auto listed = [&](qint64 id) { return std::any_of(all.begin(), all.end(), [id](const Inbox::Note& n) { return n.id == id; }); };
        // Kapatılan bildirim görülmüştür
        m_notes.erase(std::remove_if(m_notes.begin(), m_notes.end(), [&](const Pending& p) { return !listed(p.note.id); }), m_notes.end());
        // Yeni olan, bir önceki listede olmayandır. Kimliğin büyüklüğüne bakılmaz: Windows veritabanını yeniden kurunca baştan başlar.
        QSet<qint64> ids;
        for (const Inbox::Note& n : std::as_const(all)) {
            ids.insert(n.id);
            if (m_inboxReady && !m_noteIds.contains(n.id) && (n.app == Inbox::App::Mail ? m_mailOn : m_teamsOn))
                m_notes.append({n});
        }
        m_noteIds = ids;
        m_inboxReady = true; // ilk okumada duranlar eskidir, onları sayıp dökmez
    }
    if (m_inbox.broken() && !std::exchange(m_inboxWarned, true))
        tell(QStringLiteral("Windows'un bildirimlerini okuyamıyorum; mail ve Teams'i hatırlatamayacağım 😕"), 6000);
    if (m_notes.isEmpty())
        return;

    // O uygulama önündeyse zaten bakıyorsun
    m_noteCheckT -= dt;
    if (m_noteCheckT <= 0) {
        m_noteCheckT = .6;
        const QString front = m_away ? QString() : WinSys::programOf(WinSys::foregroundWindow());
        for (const Inbox::App a : {Inbox::App::Mail, Inbox::App::Teams})
            if (!front.isEmpty() && programsOf(a).contains(front) && waiting(a)) {
                dropNotes(a);
                if (m_noteBubble && m_bubble->isVisible())
                    m_bubble->hideBubble();
                m_noteBubble = false;
            }
    }
    if (!m_away)
        for (Pending& p : m_notes)
            p.age += dt;

    // Susması gereken yerde susar; sırası gelince söyler
    if (m_away || quiet() || m_sleeping || wantsSleep() || !m_alerts.isEmpty() || !m_asks.isEmpty() || m_card.isVisible() || m_ring.isOpen()
        || m_bubble->isVisible() || m_pet->dragged() || m_play.kind() == Playground::Kind::Hatch || now < m_noteGap)
        return;
    const double minute = m_fast ? 2 : 60;
    // Sen sessizdeyken gelip geçen toplantı hatırlatması artık anlamsız
    m_notes.erase(std::remove_if(m_notes.begin(), m_notes.end(), [](const Pending& p) { return p.told == 0 && p.note.meeting && p.age > 120; }), m_notes.end());
    QVector<int> fresh;
    int stage = 0;
    double oldest = 0;
    for (int i = 0; i < m_notes.size(); ++i) {
        const Pending& p = m_notes[i];
        oldest = std::max(oldest, p.age);
        if (p.told == 0)
            fresh << i;
        else if (p.told < kTold && p.age >= kTimes[p.told] * minute)
            stage = std::max(stage, p.told);
    }
    if (fresh.isEmpty() && stage == 0)
        return;
    m_noteGap = now + 9000;
    const bool single = !fresh.isEmpty() ? fresh.size() == 1 : m_notes.size() == 1;
    const Inbox::Note n = m_notes[fresh.isEmpty() ? m_notes.size() - 1 : fresh.last()].note;
    const QString who = shortened(n.who, 40);
    const bool mail = n.app == Inbox::App::Mail;
    m_noteOpen = n.app;
    m_noteOpenUntil = now + 9000;
    m_noteBubble = true;

    if (!fresh.isEmpty()) {
        QString text;
        if (!single)
            text = QStringLiteral("Sana gelenler var: ") + noteCount() + QStringLiteral(" 📬");
        else if (n.call)
            text = (m_notes[fresh.last()].age > 30 ? QStringLiteral("📞 %1 aramıştı") : QStringLiteral("📞 %1 arıyor!")).arg(who);
        else if (n.meeting)
            text = QStringLiteral("⏰ Toplantı: %1").arg(who);
        else
            text = mail ? QStringLiteral("%1 mail attı 📧").arg(who) : QStringLiteral("%1 Teams'ten yazdı 💬").arg(who);
        if (single && m_noteText && !n.text.isEmpty())
            text += QLatin1Char('\n') + shortened(n.text, 70);
        sfx(Sound::Fx::Chirp);
        setTemp(n.call ? Mood::Surprised : Mood::Happy, 4);
        m_pet->robot().wave(1.2);
        say(text, 8000);
        for (const int i : std::as_const(fresh))
            m_notes[i].told = 1;
        // Arama ve toplantı o an içindir, sonradan ısrar edilmez
        m_notes.erase(std::remove_if(m_notes.begin(), m_notes.end(), [](const Pending& p) { return p.told && (p.note.call || p.note.meeting); }), m_notes.end());
        return;
    }

    const int minutes = std::max(1, int(std::lround(oldest / minute)));
    if (stage == 1) {
        sfx(Sound::Fx::Hmm);
        setTemp(Mood::Curious, 4);
        if (character().animal() && m_pet->isIdle())
            m_pet->robot().beast.standT = 3;
        say(single ? (mail ? one({QStringLiteral("%1 mail atmıştı, bakmadın 👀"), QStringLiteral("Bir mailin duruyor: %1 👀")})
                           : one({QStringLiteral("%1 Teams'ten yazmıştı, bakmadın 👀"), QStringLiteral("Teams'te seni bekleyen var: %1 👀")})).arg(who)
                   : QStringLiteral("Bakmadıkların: ") + noteCount() + QStringLiteral(" 👀"),
            8000);
    } else {
        if (m_play.active() && m_selfPlay)
            m_play.stop();
        sfx(Sound::Fx::Nag);
        setTemp(Mood::Angry, 5);
        m_pet->jump(.7);
        say((single ? who : noteCount()) + QStringLiteral(" %1 dakikadır bekliyor! 😤\nTıkla, açayım").arg(minutes), 9000);
    }
    for (Pending& p : m_notes) // hepsini birden söyledi: sıradaki vakti gelene kadar susar
        while (p.told < kTold && p.age >= kTimes[p.told] * minute)
            ++p.told;
}
