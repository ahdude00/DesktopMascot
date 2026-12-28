#include "Brain.h"
#include "Character.h"
#include "BedWindow.h"
#include "Bubble.h"
#include "PetWindow.h"
#include "Util.h"
#include "WinSys.h"
#include "Wordle.h"

#include <QClipboard>
#include <QCursor>
#include <QDate>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QSettings>
#include <QUrl>
#include <QStandardPaths>
#include <QFileInfo>
#include <QFile>
#include <QDir>
#include <QDesktopServices>
#include <QStringList>
#include <QStyleHints>
#include <QTime>
#include <utility>

namespace {

// Uyarı seviyelerinin başladığı saniyeler: hemen, 2 dk, 5 dk, 10 dk. Hızlı test modunda 4'er saniye.
const double kLevelsNormal[4] = {0, 120, 300, 600};
const double kLevelsFast[4] = {0, 4, 8, 12};

// Bu kadar saniyedir girdi yoksa terminal önde olsa bile ona bakmıyorsun sayılır.
constexpr double kWatchingIdle = 15;

QString kindText(ClaudeEvent::Kind k)
{
    switch (k) {
    case ClaudeEvent::Stop: return QStringLiteral("Claude işini bitirdi ✅");
    case ClaudeEvent::Permission: return QStringLiteral("Claude izin istiyor 🔐");
    case ClaudeEvent::Question: return QStringLiteral("Claude sana soru soruyor 💬");
    case ClaudeEvent::Error: return QStringLiteral("Claude hata alıp durdu ⚠️");
    default: return QStringLiteral("Claude seni bekliyor ⏳");
    }
}

RGB kindColor(ClaudeEvent::Kind k)
{
    switch (k) {
    case ClaudeEvent::Stop: return {63, 185, 80};
    case ClaudeEvent::Permission: return {217, 119, 87};
    case ClaudeEvent::Error: return {235, 70, 70};
    default: return {88, 166, 255};
    }
}

// Konuşurken sesinin perdesi duygusuna göre
double talkPitch(Mood m)
{
    switch (m) {
    case Mood::Happy: case Mood::Love: case Mood::Laugh: case Mood::Wink: return 1.15;
    case Mood::Surprised: return 1.25;
    case Mood::Curious: return 1.1;
    case Mood::Alert: return 1.05;
    case Mood::Sad: return .8;
    case Mood::Angry: return .78;
    case Mood::Sleepy: case Mood::Asleep: return .75;
    case Mood::Bored: return .85;
    default: return 1;
    }
}

QString pick(const QStringList& list)
{
    return list.at(int(rnd01() * list.size()) % list.size());
}

} // namespace

Brain::Brain(PetWindow* pet, Bubble* bubble, QObject* parent)
    : QObject(parent), m_pet(pet), m_bubble(bubble), m_play(pet)
{
    QSettings s;
    m_auto = s.value(QStringLiteral("auto"), true).toBool();
    m_fast = s.value(QStringLiteral("fast"), false).toBool();
    m_base = moodFromKey(s.value(QStringLiteral("mood"), QStringLiteral("sakin")).toString()).value_or(Mood::Calm);

    m_pet->setCharacter(Character::byId(s.value(QStringLiteral("character")).toString()));

    connect(m_pet, &PetWindow::poked, this, &Brain::onPoked);
    connect(m_pet, &PetWindow::petted, this, &Brain::onPetted);
    connect(m_pet, &PetWindow::released, this, &Brain::onReleased);
    connect(m_pet, &PetWindow::landed, this, &Brain::onLanded);
    connect(m_pet, &PetWindow::tucked, this, &Brain::onTucked);
    connect(m_pet, &PetWindow::gripped, this, [this](quintptr hwnd) {
        sfx(Sound::Fx::Bop, .9);
        if (!startShake(hwnd, true)) // pencere öne gelir, Gardi yukarı çekerken bekler
            m_pet->letGo();
    });
    connect(m_pet, &PetWindow::climbed, this, [this] {
        sfx(Sound::Fx::Grumble, 1.5, .7);
        m_shaker.go();
    });
    connect(m_pet, &PetWindow::hideEnded, this, &Brain::onHideEnded);
    connect(m_pet, &PetWindow::riding, this, &Brain::onRiding);
    connect(m_pet, &PetWindow::caught, this, &Brain::onCaught);
    connect(m_pet, &PetWindow::bedPoked, this, &Brain::onBedPoked);
    connect(m_pet, &PetWindow::chaseEnded, this, &Brain::onChaseEnded);

    connect(&m_play, &Playground::said, this, [this](const QString& text, int ms) {
        if (m_play.kind() == Playground::Kind::Reflex) {
            m_reflexes.sayInPlay(text, ms); // ortak konuşma bütçesinden
            return;
        }
        if ((m_selfPlay || m_selfStart) && m_mind.user() == Mind::User::Focused)
            return; // sen çalışırken oynar ama konuşarak bölmez
        say(text, ms);
    });
    connect(&m_play, &Playground::sound, this, [this](Sound::Fx fx, double pitch, double gain) {
        if (!(m_selfPlay || m_selfStart) || m_mind.user() != Mind::User::Focused)
            sfx(fx, pitch, gain);
    });
    connect(&m_play, &Playground::moodFor, this, [this](Mood m, double sec) { setTemp(m, sec); });
    connect(&m_play, &Playground::poked, this, &Brain::onPlayPoked);
    connect(&m_play, &Playground::finished, this, [this](Playground::Kind k) {
        if (k != Playground::Kind::Hatch)
            m_mind.played((m_clock.elapsed() - m_playStarted) / 1000.0);
        m_selfPlay = false;
        if (k == Playground::Kind::Reflex)
            m_reflexes.playEnded(!m_play.cut());
        pauseAuto(1.5);
        const Playground::Kind next = std::exchange(m_pendingPlay, Playground::Kind::None);
        if (std::exchange(m_pendingChase, false)) {
            QTimer::singleShot(400, this, [this] {
                if (!m_play.active() && m_alerts.isEmpty() && !m_sleeping && !m_busy && !wantsSleep())
                    chase();
            });
            return;
        }
        if (next != Playground::Kind::None)
            QTimer::singleShot(400, this, [this, next] { startPlay(next); });
    });

    m_card.onChoice = [this](AskCard::Choice c) { onAskChoice(c); };

    m_bubbleTimer.setSingleShot(true);
    connect(&m_bubbleTimer, &QTimer::timeout, this, &Brain::restoreBubble);

    m_mind.setSpeed(m_fast ? 10 : 1);
    m_shake = s.value(QStringLiteral("shake"), true).toBool();
    m_pomodoro = s.value(QStringLiteral("pomodoro"), true).toBool();
    m_pomo.setSpeed(m_fast ? 60 : 1);
    m_greetedYear = s.value(QStringLiteral("newyear/greeted"), 0).toInt();
    m_tree.setCorner(s.value(QStringLiteral("newyear/side"), -1).toInt());
    m_tree.setMargin(s.value(QStringLiteral("newyear/margin"), Tree::kMargin).toDouble());
    m_festive.setSpots(s.value(QStringLiteral("newyear/house"), Festive::kHouse).toDouble(), s.value(QStringLiteral("newyear/sign"), Festive::kSign).toDouble());
    m_newYear = s.value(QStringLiteral("newyear/on"), true).toBool();
    m_snowWanted = s.value(QStringLiteral("newyear/snow"), true).toBool();
    m_play.setSnow(&m_snow);
    loadInbox();
    m_weather = std::clamp(s.value(QStringLiteral("newyear/weather"), -1).toInt(), -1, 3);
    if (m_weather >= 0)
        m_snow.setWeather(Snow::Weather(m_weather));
    m_snow.onWeather = [this](Snow::Weather w) { onWeather(w); };
    m_pet->setDen([this](const QRect& area) { return m_newYear && area == m_tree.area() ? std::optional<double>(m_tree.feetX()) : std::nullopt; });
    m_decor = s.value(QStringLiteral("newyear/decor"), true).toBool();
    m_santaFlies = s.value(QStringLiteral("newyear/santa"), true).toBool();
    m_festive.nextPdf = [this] { return nextGiftPdf(); };
    m_festive.onPdf = [this](const QString& path) { openGiftPdf(path); };
    m_festive.onOpenedByUser = [this](const QString& line) {
        touched();
        openedGift(line);
    };
    applyFestive();
    if (m_newYear) {
        m_snow.setOn(m_snowWanted);
        m_tree.place(m_pet->scale());
        m_tree.show();
        m_pet->robot().santa = 1;
    }
    m_clock.start();
    m_frame.start();
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &Brain::tick);
    m_timer.start(16);

    if (!s.value(QStringLiteral("hint/ring"), false).toBool())
        QTimer::singleShot(4000, this, &Brain::giveHint);
}

void Brain::giveHint()
{
    if (m_play.kind() == Playground::Kind::Hatch) { // önce yumurtadan çıksın
        QTimer::singleShot(4000, this, &Brain::giveHint);
        return;
    }
    if (m_busy || !m_alerts.isEmpty() || QSettings().value(QStringLiteral("hint/ring")).toBool())
        return; // bir sonraki açılışta söyler; düğmeleri kendin bulduysan hiç söylemez
    QSettings().setValue(QStringLiteral("hint/ring"), true);
    say(m_claude ? QStringLiteral("Bana tıkla, düğmelerim açılsın. Çift tıklarsan Claude'a götürürüm; ekranın kenarına sürüklersen saklanırım 👀")
                 : QStringLiteral("Bana tıkla, düğmelerim açılsın. Ayarlar sağ tıkta; ekranın kenarına sürüklersen saklanırım 👀"),
        9000);
}

void Brain::hatch()
{
    if (!m_play.start(Playground::Kind::Hatch))
        return;
    m_selfPlay = false;
    m_playStarted = m_clock.elapsed();
}

void Brain::saveSettings()
{
    QSettings s;
    s.setValue(QStringLiteral("auto"), m_auto);
    s.setValue(QStringLiteral("fast"), m_fast);
    s.setValue(QStringLiteral("mood"), QString::fromLatin1(moodDef(m_base).key));
}

void Brain::setBaseMood(Mood m, bool persist)
{
    touched();
    m_base = m;
    m_bedtime = false;
    m_temp.reset();
    m_sleeping = false;
    pauseAuto(20);
    if (persist)
        saveSettings();
}

void Brain::setAutoMode(bool on, bool persist)
{
    m_auto = on;
    if (persist)
        saveSettings();
}

void Brain::setFastMode(bool on)
{
    m_fast = on;
    m_mind.setSpeed(on ? 10 : 1);
    m_pomo.setSpeed(on ? 60 : 1);
    saveSettings();
}

void Brain::pauseAuto(double sec)
{
    m_autoPauseUntil = m_clock.elapsed() + qint64(sec * 1000);
}

void Brain::setTemp(Mood m, double sec)
{
    m_temp = std::make_pair(m, m_clock.elapsed() + qint64(sec * 1000));
}

void Brain::say(const QString& text, int ms, bool always)
{
    if (m_card.isVisible())
        return; // izin kartı açıkken üstüne konuşmaz
    if (m_busy || (quiet() && !always))
        return; // tam ekran uygulama, sunum ya da sessizlik: balon da görünmez
    if (m_ring.isOpen())
        m_ring.dismiss(); // üst üste binmesinler
    m_bubble->say(text);
    ++m_saySerial;
    m_talkPending = true;
    if (ms > 0)
        m_bubbleTimer.start(ms);
    else
        m_bubbleTimer.stop();
}

void Brain::restoreBubble()
{
    if (!m_busy && !quiet() && !m_card.isVisible() && !settled() && m_level > 0)
        m_bubble->say(alertText());
    else
        m_bubble->hideBubble();
}

void Brain::touched()
{
    m_mind.interacted();
    m_dozeUntil = 0;
}

void Brain::tellJoke()
{
    setTemp(Mood::Wink, 3);
    QStringList jokes = m_pet->robot().character().jokes();
    if (!m_claude) // onu tanımayan bu şakayı anlamaz
        jokes = jokes.filter(QRegularExpression(QStringLiteral("^(?!.*Claude)")));
    say(pick(jokes), 3200);
    m_pet->jump(.4);
}

void Brain::wordle(int length)
{
    const Wordle::Tip t = Wordle::suggest(length);
    if (t.word.isEmpty())
        return;
    touched();
    m_play.stop();
    pauseAuto(14);
    m_sleeping = false;
    m_pet->popOut(false, false);
    QGuiApplication::clipboard()->setText(Wordle::upper(t.word));

    const QString n = QString::number(length);
    const QStringList intros = t.wild
        ? QStringList{
              QStringLiteral("Bugün cesur oynayalım, kimse bunu beklemez 😈"),
              QStringLiteral("İstatistiği boş ver, içimden bu geliyor 🎲"),
              QStringLiteral("Riskli ama efsane bir açılış:"),
              QStringLiteral("Gizli silahım, sadece sana söylüyorum 🤫"),
          }
        : QStringList{
              QStringLiteral("%1 harfli Wordle mı? Bilimsel olarak şöyle başla:").arg(n),
              QStringLiteral("Harf radarım taradı, buldu 📡"),
              QStringLiteral("Arkadaşlarına söyleme ama:"),
              QStringLiteral("Antenime gelen sinyal bugün bunu diyor 📶"),
              QStringLiteral("Gizli dosyalarımdan %1 harflik bir açılış 🗂️").arg(n),
              QStringLiteral("Robot sezgisi + harf istatistiği ="),
              QStringLiteral("Bugünün şanslı açılışı 🍀"),
          };
    QStringList seconds = {
        QStringLiteral("Hepsi gri gelirse B planı:"),
        QStringLiteral("Sonra şununla süpür:"),
        QStringLiteral("Yedekte bekleyen:"),
    };
    if (t.shared == 0)
        seconds << QStringLiteral("İkinci hamle, tek ortak harf yok:");

    QStringList spaced;
    for (QChar c : Wordle::upper(t.word))
        spaced << QString(c);
    QString text = pick(intros) + QStringLiteral("\n\n   ") + spaced.join(QLatin1Char(' ')) + QStringLiteral("\n\n");
    text += t.wild ? QStringLiteral("Nadir harflerle rakipleri şaşırt.")
                   : QStringLiteral("%1 ünlü, Türkçe harf kapsamı: %%2")
                         .arg(t.vowels)
                         .arg(qRound(t.coverage));
    if (!t.second.isEmpty())
        text += QLatin1Char('\n') + pick(seconds) + QLatin1Char(' ') + Wordle::upper(t.second);
    text += QStringLiteral("\n(Panoya kopyaladım 📋)");

    setTemp(t.wild ? Mood::Wink : Mood::Curious, 4);
    m_pet->robot().antennaKick(3);
    m_pet->jump(.35);
    say(text, 12000, true);
}

// ---------------------------------------------------------------- ana döngü

// Tam ekran uygulama ya da sunum varken Gardi tamamen gizlenir; misafirken gittiğinde de
void Brain::showOrHide(bool busy)
{
    if (busy == m_busy)
        return;
    m_busy = busy;
    m_play.setShown(!busy);
    if (busy) {
        m_pet->hide();
        m_snow.setShown(false);
        m_festive.setShown(false);
        m_icons.watch(false);
        m_tree.hide();
        m_ring.dismiss();
        m_ring.hide();
        releaseAsks({}); // görünmeyen kart Claude'u bekletmesin
        m_bubble->hide();
    } else {
        m_festive.setShown(true);
        applyFestive();
        m_snow.setShown(true); // önce kar ve ağaç, sonra Gardi: önlerinde dursun
        if (m_newYear)
            m_tree.show();
        m_pet->show();
        restoreBubble();
    }
}

void Brain::setAbsent(bool on)
{
    m_absent = on;
    if (on) { // yarım bir şey bırakmaz: bir sonraki gelişinde müsait olsun
        m_play.drop();
        m_sleeping = false;
        m_pet->wakeUp();
        m_pet->popOut(false, false);
        m_pet->leaveEdge();
    } else {
        m_cameAt = m_clock.elapsed();
        m_idle = 0;
        m_away = false;
    }
    showOrHide(on || WinSys::userBusy());
}

void Brain::tick()
{
    const double real = clampd(m_frame.nsecsElapsed() / 1e9, 0, 5); // mola sayacı kare atlansa da şaşmasın
    const double dt = std::min(real, .05);
    m_frame.restart();
    const qint64 now = m_clock.elapsed();

    if (now - m_lastPoll > 500) {
        const double since = clampd((now - m_lastPoll) / 1000.0, 0, 2);
        m_lastPoll = now;
        m_idle = WinSys::idleSeconds();
        if (m_cameAt) // o bilgisayara çoktandır dokunulmamış olabilir: gelir gelmez uyumasın
            m_idle = std::min<double>(m_idle, double(now - *m_cameAt) / 1000);
        m_mind.observe(m_idle, m_fast ? 15 : 60, since);
        const bool busy = WinSys::userBusy();
        showOrHide(busy || m_absent);
    }
    m_shaker.tick(real);
    if (!m_busy)
        updateClimb();
    if (m_busy) {
        updateBreak(real); // tam ekranda çalışırken de süre işler, hatırlatma çıkınca gelir
        m_reflexes.tick(real); // durumları güncel kalsın; bir şey başlatamazlar
        updateHush();
        if (m_purr > 0)
            Sound::setPurr(m_purr = 0);
        return;
    }

    const double awayAfter = m_fast ? 15 : 60, sleepAfter = m_fast ? 30 : 300;
    const bool away = m_idle > awayAfter;
    if (away != m_away) {
        m_away = away;
        if (!away)
            onUserBack();
    }
    if (!m_sleeping && !m_working && !m_visiting && m_idle > sleepAfter && settled()
        && (m_pet->mode() == PetWindow::Mode::Ground || m_pet->atEdge())) {
        m_sleeping = true;
        m_pet->stopWalking();
        m_bubble->hideBubble();
    }
    if (m_sleeping && m_idle < 1) {
        // Sen gelince gözlerini açar, yatakta biraz gerinir, sonra kalkar.
        m_sleeping = false;
        const bool inBed = m_pet->bedState() == PetWindow::Bed::Lying;
        m_bedLingerUntil = inBed ? now + 2200 : 0;
        setTemp(inBed ? Mood::Sleepy : Mood::Happy, 2.2);
        say(inBed ? QStringLiteral("Hı? Aa, geldin! 🥱") : QStringLiteral("Aa, geldin! 👋"), 2400);
        if (!inBed) {
            m_pet->robot().wave(1.4);
            sfx(Sound::Fx::Hi);
        }
        pauseAuto(5);
    }

    // Uyurken (ya da "Uyuyor" seçiliyken) ekranın köşesindeki yatağına gider; bildirim gelince kalkar.
    if ((m_sleeping || wantsSleep() || now < m_bedLingerUntil) && settled()) {
        if (m_play.kind() == Playground::Kind::Hatch)
            ; // önce yumurtasından çıkar
        else if (m_play.active())
            m_play.stop(); // oyunu toplayınca yatağa gider
        else
            m_pet->goToBed();
    } else {
        m_pet->wakeUp();
    }

    updateAlerts(dt);
    updateWork(dt);
    updateAsks(dt);
    {
        Mind::Context c;
        c.user = m_mind.user();
        c.working = m_working;
        c.hour = QTime::currentTime().hour();
        m_mind.tick(dt, c, m_sleeping || now < m_dozeUntil || m_pet->bedState() == PetWindow::Bed::Lying);
    }
    if (m_wantPlay
        && ((m_pet->mode() == PetWindow::Mode::Ground && m_pet->bedState() == PetWindow::Bed::None) || now > m_wantPlayUntil)) {
        const Playground::Kind k = *std::exchange(m_wantPlay, std::nullopt);
        if (!startPlay(k))
            say(QStringLiteral("Şu an olmaz, biraz sonra 😅"), 1800, true);
    }
    if (m_play.active() && m_selfPlay && quiet())
        m_play.stop(); // "Sessiz" dedin: kendi başlattığı oyunu toplar

    updateBreak(real);
    updateCoffee(dt);
    updateInbox(dt);
    m_reflexes.tick(real);
    updateHush();
    if (const bool q = quiet(); q != m_wasQuiet) { // bir huy da susturabilir (toplantı)
        m_wasQuiet = q;
        if (q)
            goQuiet();
    }
    updateNewYear(dt);
    if (QVector<DesktopIcons::Icon> icons; m_icons.changed(&icons)) {
        QVector<Snow::Icon> at;
        for (const DesktopIcons::Icon& i : std::as_const(icons))
            at.append({PetWindow::nativeToLogical(i.at), i.top});
        m_snow.setIcons(at);
    }
    leaveTracks();
    m_snow.tick(real, m_pet->windows());

    if (m_edgePeek && m_pet->isIdle()) {
        // Pencerenin kenarına vardı: aşağı bakar.
        m_edgePeek = false;
        if (m_pet->onWindow()) {
            const double dir = m_pet->feet().x() < m_pet->screenArea().center().x() ? -.5 : .5;
            m_pet->glance(QPointF(dir, 1), 2.2);
            setTemp(Mood::Surprised, 2);
            if (m_mind.user() == Mind::User::Free)
                say(pick({QStringLiteral("Yüksekmiş burası 😳"), QStringLiteral("Aşağısı ne kadar derin!"),
                      QStringLiteral("Atlasam mı, atlamasam mı…")}),
                2200);
        }
    }

    const bool tempActive = m_temp && now < m_temp->second;
    if (m_auto && settled() && !m_sleeping && !wantsSleep() && m_pet->isIdle() && !m_play.active() && !tempActive && !m_ring.isOpen()
        && now > m_autoPauseUntil) {
        m_nextAuto -= dt;
        if (m_nextAuto <= 0) {
            autoAct();
            m_nextAuto = m_mind.pause(context());
        }
    }

    m_play.step(dt);
    const Mood mood = resolveMood();
    m_pet->robot().setMood(mood);
    sounds(mood, dt);
    // Uyarı ya da açık düğmeler varken kenardaki Gardi başını uzatır
    m_pet->setPeek(!m_alerts.isEmpty() || m_ring.isOpen() || m_card.isVisible() || m_bubble->isVisible());
    if (m_ring.isOpen())
        m_pet->stopWalking();
    m_pet->step(dt);
    if (m_pet->dragged() || (m_ring.isOpen() && WinSys::escapeDown()))
        m_ring.dismiss();
    m_ring.follow(ringCenter(), m_pet->screenArea(), m_bubble->isVisible() ? QRectF(m_bubble->geometry()) : QRectF());
    m_ring.tick(dt);
    m_card.place(m_pet->speaker(), m_pet->scale(), m_pet->screenArea(), m_pet->facesLeft(),
                 m_pet->mode() == PetWindow::Mode::Ground || m_pet->atEdge());
    m_card.tick(dt);
    m_bubble->follow(m_pet->speaker(), m_pet->scale(), m_pet->screenArea(), m_pet->facesLeft());
    m_bubble->tick(dt);
}

Mood Brain::resolveMood()
{
    if (m_pet->holding() || m_pet->gripping())
        return Mood::Laugh; // pencereyi sallarken gözlerini sıkar
    if (m_pet->chasing() && m_pet->mode() != PetWindow::Mode::Drag)
        return Mood::Happy;
    if (m_temp && m_clock.elapsed() < m_temp->second)
        return m_temp->first;
    m_temp.reset();
    if (const std::optional<Mood> m = m_play.mood(); m && settled())
        return *m;
    if (m_pet->petting() && m_pet->bedState() == PetWindow::Bed::None && m_alerts.isEmpty())
        return Mood::Happy;
    if (m_pet->mode() == PetWindow::Mode::Drag)
        return m_pet->shaking() ? Mood::Dizzy : Mood::Surprised;
    switch (m_pet->bedState()) {
    case PetWindow::Bed::Going:
    case PetWindow::Bed::Hopping:
    case PetWindow::Bed::Rising:
        return Mood::Sleepy;
    case PetWindow::Bed::Lying:
        return Mood::Asleep;
    default:
        break;
    }
    if (!settled())
        return m_level >= 4 ? Mood::Angry : Mood::Alert;
    if (m_sleeping || m_bedtime)
        return Mood::Asleep;
    if (const std::optional<Mood> m = m_reflexes.mood(); m && m_base == Mood::Calm)
        return *m;
    return m_base;
}

QPointF Brain::ringCenter() const
{
    return m_pet->speaker() + QPointF(0, -143 * m_pet->scale());
}

Mind::Context Brain::context() const
{
    Mind::Context c;
    c.user = m_mind.user();
    c.calm = quiet();
    c.working = m_working;
    c.onWindow = m_pet->onWindow();
    c.canHop = m_pet->pickJumpTarget(false).has_value();
    c.hour = QTime::currentTime().hour();
    c.snow = m_snow.on() ? std::min(1.0, std::max(m_snow.level(m_pet->screenArea()), m_pet->onWindow() ? m_snow.onWindow(m_pet->feet().x(), m_pet->feet().y()) : 0) / 8) : 0;
    return c;
}

// Ne yapacağını Mind seçer, burada yaptırılır.
void Brain::autoAct()
{
    switch (m_mind.choose(context())) {
    case Mind::Act::Rest:
    case Mind::Act::Count:
        break;
    case Mind::Act::Look:
        if (m_working)
            m_lookUpT = rnd(1.5, 3); // işten başını kaldırıp sana bakar
        else if (character().animal() && rnd01() < .55) { // dikilip etrafı kolaçan eder
            m_pet->robot().beast.standT = rnd(2.6, 4.6);
            m_pet->glance(QPointF(rnd01() < .5 ? -1 : 1, 0), rnd(1.2, 2));
        } else
            m_pet->glance(QPointF(rnd(-1, 1), rnd(-.6, .3)), rnd(1.5, 3));
        break;
    case Mind::Act::Stretch:
        if (character().animal() && rnd01() < .6) {
            shakeOff();
            break;
        }
        m_pet->robot().antennaKick(rnd01() < .5 ? -2.5 : 2.5);
        m_pet->robot().squashImpulse(-2);
        break;
    case Mind::Act::Yawn:
        setTemp(Mood::Sleepy, 3);
        break;
    case Mind::Act::Doze: {
        const double sec = m_fast ? 8 : rnd(20, 40);
        m_dozeUntil = m_clock.elapsed() + qint64(sec * 1000);
        setTemp(Mood::Asleep, sec);
        break;
    }
    case Mind::Act::Stroll:
        if (m_newYear && rnd01() < .3 && !m_pet->onWindow() && m_pet->screenArea() == m_tree.area()) {
            m_treeVisit = true; // ağacın yanına gider, ışıklarıyla oynar
            m_pet->walkTo(m_tree.feetX() - m_tree.side() * 135 * m_pet->scale());
        } else {
            m_pet->walkRandom();
        }
        break;
    case Mind::Act::Hop:
        if (const std::optional<QPointF> t = m_pet->pickJumpTarget(false))
            m_pet->jumpTo(*t);
        break;
    case Mind::Act::Hide:
        m_pet->hideBehind();
        break;
    case Mind::Act::Peek:
        m_pet->walkToEdge();
        m_edgePeek = true;
        break;
    case Mind::Act::Wave:
        m_pet->robot().wave(1.4);
        if (m_mind.user() == Mind::User::Free)
            sfx(Sound::Fx::Hi);
        break;
    case Mind::Act::Joke:
        tellJoke(); // kendi şakası, onunla ilgilendiğin anlamına gelmez
        break;
    case Mind::Act::NightHint:
        setTemp(Mood::Sleepy, 5);
        say(QStringLiteral("Saat %1… yatsana artık 🥱").arg(QTime::currentTime().toString(QStringLiteral("HH:mm"))), 3500);
        break;
    case Mind::Act::Invite:
        // İmleci kendiliğinden kovalamaz: davet eder, tıklarsan başlar.
        m_inviteUntil = m_clock.elapsed() + 9000;
        setTemp(Mood::Wink, 3);
        say(pick({QStringLiteral("Kovalamaca? Tıkla, başlayalım 😼"), QStringLiteral("Canım sıkıldı… imleci kovalayayım mı? Tıkla 👀"),
                  QStringLiteral("Bir tur kovalamaca? Bana tıkla 😏")}),
            6000);
        break;
    case Mind::Act::Game: {
        // Karakterin sevdiği oyunlardan biri; son ikisinin aynısı olmasın
        QList<Playground::Kind> kinds = m_pet->robot().character().games(m_snow.on());
        for (const Playground::Kind k : {m_lastPlay, m_playBefore}) {
            QList<Playground::Kind> rest = kinds;
            rest.removeAll(k);
            if (!rest.isEmpty())
                kinds = rest;
        }
        m_selfStart = true;
        m_selfPlay = startPlay(kinds.at(int(rnd01() * kinds.size()) % kinds.size()));
        if (!m_selfPlay && character().plays(Playground::Kind::Burrow)) // pencerenin üstünde oynanmıyorsa iner, kazar
            m_selfPlay = startPlay(Playground::Kind::Burrow);
        m_selfStart = false;
        break;
    }
    case Mind::Act::Sweep:
        m_selfStart = true;
        // Süpürge tutamayan, karı altından geçerek dağıtır
        m_selfPlay = startPlay(character().plays(Playground::Kind::Sweep) ? Playground::Kind::Sweep : Playground::Kind::Burrow);
        m_selfStart = false;
        break;
    }
}

// ---------------------------------------------------------------- karda

void Brain::shakeOff()
{
    m_pet->robot().beast.shakeT = .8;
    if (m_snow.on())
        for (int i = 0; i < 4; ++i)
            m_snow.burst(m_pet->feet() + QPointF(rnd(-80, 80), rnd(-120, -70)) * m_pet->scale(), 0, 5, {rnd(-110, 110), -100}, 120);
}

// Yürüdüğü karda ayak izi bırakır; izler zamanla dolar
void Brain::leaveTracks()
{
    if (!m_snow.on() || !m_pet->walking() || m_pet->puppet() || m_pet->mode() != PetWindow::Mode::Ground || !m_pet->isVisible())
        return;
    const bool animal = character().animal();
    const double S = m_pet->scale(), x = m_pet->feet().x();
    if (std::abs(x - m_stepX) < m_stepGap)
        return;
    const int dir = x > m_stepX ? 1 : -1;
    m_stepX = x;
    m_stepGap = (animal ? rnd(30, 44) : rnd(32, 42)) * S;
    m_snow.tread(x - dir * (animal ? 52 : 16) * S, m_pet->feet().y(), (animal ? 9 : 13) * S);
}

void Brain::onWeather(Snow::Weather w)
{
    if (!settled() || quiet() || m_sleeping || m_working || m_play.active() || !m_alerts.isEmpty() || m_mind.user() == Mind::User::Focused)
        return;
    const bool animal = character().animal();
    if (animal && w == Snow::Weather::Storm)
        m_pet->robot().beast.standT = 3.5; // dikilip bakar
    switch (w) {
    case Snow::Weather::Clear: say(pick({QStringLiteral("Hava açtı 🌤️"), QStringLiteral("Kar durdu, manzaraya bak 🌤️")}), 2200); break;
    case Snow::Weather::Soft: say(pick({QStringLiteral("Kar başladı ❄️"), QStringLiteral("Lapa lapa yağıyor ❄️")}), 2200); break;
    case Snow::Weather::Fairy: say(pick({QStringLiteral("Şu kristallere bak ✨"), QStringLiteral("Her tanesi ayrı güzel ✨")}), 2200); break;
    case Snow::Weather::Storm:
        say(animal ? pick({QStringLiteral("Tipi mi? Kürküm kalın, gelsin 😤"), QStringLiteral("Rüzgâr çıktı! 🌬️")})
                   : pick({QStringLiteral("Tipi geliyor, tutun! 🌬️"), QStringLiteral("Brrr, rüzgâra bak! 🥶")}),
            2400);
        break;
    }
}

void Brain::setWeather(int w)
{
    m_weather = w;
    QSettings().setValue(QStringLiteral("newyear/weather"), w);
    m_snow.setWeather(w < 0 ? std::nullopt : std::optional<Snow::Weather>(Snow::Weather(w)));
}

// ---------------------------------------------------------------- pencere sallama

void Brain::setShakeWindow(bool on)
{
    m_shake = on;
    if (!on)
        m_shaker.finish();
    QSettings().setValue(QStringLiteral("shake"), on);
}

bool Brain::startShake(quintptr hwnd, bool hold)
{
    if (!m_shaker.start(hwnd, hold))
        return false;
    // Pencere öne geldi; Gardi, balonu ve izin kartı onun da önünde kalsın
    m_snow.raise();
    m_festive.raise();
    const std::initializer_list<QWidget*> ours{&m_tree, m_pet, m_bubble, &m_ring, &m_card};
    for (QWidget* w : ours)
        if (w->isVisible())
            w->raise();
    return true;
}

void Brain::callToWindow(quintptr hwnd)
{
    constexpr qint64 kAgain = 10000; // aynı pencere peş peşe sallanmasın
    if (!m_shake || !hwnd || quiet() || m_away)
        return; // başında değilsen dönünce sallar
    if (m_busy && WinSys::foregroundWindow() != hwnd)
        return; // tam ekran bir şey izliyor ya da sunum yapıyorsun
    const qint64 now = m_clock.elapsed();
    if (m_shookAt.contains(hwnd) && now - m_shookAt.value(hwnd) < kAgain)
        return;
    m_shookAt.insert(hwnd, now);
    m_climbTo = hwnd; // önce Gardi oraya atlayıp tutunur
    m_climbUntil = now + 3500;
    updateClimb();
}

void Brain::updateClimb()
{
    if (m_pet->gripping() && !m_shaker.running() && m_pet->mode() == PetWindow::Mode::Grip)
        m_pet->letGo(); // sallama bitti
    if (m_shaker.running() && !m_pet->gripping())
        m_shaker.go(); // sen Gardi'yi tutup aldıysan pencere beklemesin
    if (!m_climbTo)
        return;
    // Kenarda saklanıyorsa ya da pencere simge durumundaysa tırmanmaz; oyunu toplayana, yataktan kalkana dek bekler
    if (m_pet->climb(m_climbTo)) {
        m_climbTo = 0;
    } else if (m_pet->atEdge() || !WinSys::windowRect(m_climbTo) || m_clock.elapsed() > m_climbUntil) {
        startShake(std::exchange(m_climbTo, 0));
    }
}

void Brain::tryShake()
{
    quintptr hwnd = m_sessionWindows.value(m_lastSession, 0);
    if (!hwnd)
        hwnd = WinSys::foregroundWindow();
    if (hwnd && !WinSys::isOwnWindow(hwnd) && WinSys::windowRect(hwnd)) {
        m_play.stop();
        m_climbTo = hwnd;
        m_climbUntil = m_clock.elapsed() + 3500;
        return;
    }
    say(QStringLiteral("Bu pencereyi sallayamadım 😅"), 2200, true);
}

// ---------------------------------------------------------------- mola

void Brain::setPomodoro(bool on)
{
    m_pomodoro = on;
    m_pomo.restart();
    QSettings().setValue(QStringLiteral("pomodoro"), on);
}

void Brain::takeBreak()
{
    m_pomo.startBreak();
    say(QStringLiteral("Beş dakika mola, hak ettin! ☕"), 3000, true);
}

void Brain::updateBreak(double dt)
{
    if (!m_pomodoro)
        return;
    // Şu an söylenemiyorsa (tam ekran, sessizlik, izin kartı, açık düğmeler, başka bir söz) biraz bekler
    const bool hold = m_busy || quiet() || m_card.isVisible() || m_ring.isOpen() || (m_bubble->isVisible() && m_alerts.isEmpty())
                   || m_pet->mode() == PetWindow::Mode::Drag;
    switch (m_pomo.tick(dt, m_idle, hold)) {
    case Pomodoro::Event::BreakDue:
        sfx(Sound::Fx::Twinkle);
        setTemp(Mood::Happy, 3);
        m_pet->robot().wave(2.2);
        say(pick({QStringLiteral("25 dakika doldu! Şimdi 5 dakika mola ☕"), QStringLiteral("Mola zamanı! Kalk, bir su iç, uzaklara bak 👀"),
                  QStringLiteral("25 dakikadır çalışıyorsun. 5 dakika ara verelim mi? ☕")}),
            9000);
        break;
    case Pomodoro::Event::BreakOver:
        sfx(Sound::Fx::Hi);
        setTemp(Mood::Happy, 2);
        say(pick({QStringLiteral("Mola bitti, hadi devam! 💪"), QStringLiteral("5 dakika doldu. Yeni 25 dakika başlıyor 🚀")}), 6000);
        break;
    case Pomodoro::Event::None:
        break;
    }
}

// Mola boyunca elinde kahvesi vardır, ara sıra yudumlar.
void Brain::updateCoffee(double dt)
{
    Robot& r = m_pet->robot();
    const bool sip = m_pomodoro && m_pomo.onBreak() && m_alerts.isEmpty() && !m_sleeping && !wantsSleep() && !m_play.active()
                  && m_pet->mode() == PetWindow::Mode::Ground && m_pet->bedState() == PetWindow::Bed::None && !m_pet->holding()
                  && !m_pet->chasing() && !m_pet->puppet();
    if (!sip) {
        if (r.held == Held::Coffee) {
            r.held = Held::None;
            r.armPose = 0;
        }
        return;
    }
    if (r.held == Held::None)
        m_sipT = 0;
    r.held = Held::Coffee;
    r.armPose = std::min(1.0, r.armPose + dt * 4);
    m_sipT = std::fmod(m_sipT + dt, 9);
    const double up = m_sipT < 6 ? 0 : std::sin((m_sipT - 6) / 3 * 3.14159265); // dokuz saniyede bir yudum
    r.armAngle = 62 + 78 * up;
}

// ---------------------------------------------------------------- karakter

const Character& Brain::character() const
{
    return m_pet->robot().character();
}

void Brain::setCharacter(const Character& c)
{
    if (&c == &character())
        return;
    if (m_play.active() && !c.plays(m_play.kind()))
        m_play.stop();
    m_reflexes.characterChanged();
    m_pet->setCharacter(c);
    QSettings().setValue(QStringLiteral("character"), c.id());
    touched();
    if (m_pet->bedState() != PetWindow::Bed::None) {
        m_pet->moveBed(); // uykusu bölünmesin, kendi yatağında sessizce değişir
        return;
    }
    if (m_play.kind() == Playground::Kind::Hatch)
        return; // yumurtası da değişti; kendini çıkınca tanıtır
    m_pet->robot().squashImpulse(6);
    sfx(Sound::Fx::Pop);
    if (m_alerts.isEmpty()) {
        setTemp(Mood::Happy, 2.5);
        say(c.hello(), 2600);
    }
}

// ---------------------------------------------------------------- yılbaşı

void Brain::setNewYear(bool on)
{
    m_newYear = on;
    QSettings().setValue(QStringLiteral("newyear/on"), on);
    m_snow.setShown(!m_busy);
    m_snow.setOn(on && m_snowWanted);
    m_tree.setVisible(on && !m_busy);
    applyFestive();
    if (on) {
        m_tree.place(m_pet->scale());
        m_tree.sparkle(3);
        m_pet->raise();
    }
    m_pet->moveBed();
}

void Brain::setTreeSide(int side)
{
    m_tree.setCorner(side);
    m_tree.place(m_pet->scale());
    m_tree.sparkle(2);
    m_pet->moveBed();
    QSettings().setValue(QStringLiteral("newyear/side"), m_tree.side());
}

void Brain::arrangeDecor()
{
    if (!m_newYear || m_busy)
        return;
    m_arrange.things = [this] {
        const double S = m_pet->scale(), t = m_tree.feetX();
        QVector<Arrange::Thing> all{{QStringLiteral("Ağaç"), t, 92 * S, 318 * S}};
        if (m_decor)
            all << Arrange::Thing{QStringLiteral("Ev"), m_festive.spotX(m_festive.house()), 90 * S, 152 * S}
                << Arrange::Thing{QStringLiteral("Tabela"), m_festive.spotX(m_festive.sign()), 66 * S, 146 * S};
        return all;
    };
    m_arrange.move = [this](int which, double x) { moveDecor(which, x); };
    m_arrange.reset = [this] {
        m_tree.setMargin(Tree::kMargin);
        m_tree.place(m_pet->scale());
        m_festive.setSpots(Festive::kHouse, Festive::kSign);
        saveDecor();
    };
    m_arrange.done = [this] {
        saveDecor();
        m_pet->moveBed(); // ağacın dibinde uyuyorsa o da gelir
        m_tree.sparkle(2);
    };
    m_arrange.open(m_tree.area());
}

void Brain::moveDecor(int which, double x)
{
    const QRect a = m_tree.area();
    const double S = m_pet->scale();
    x = clampd(x, a.left() + 60 * S, a.right() - 60 * S);
    if (which == 0) { // ekranın öbür yarısına geçince köşesi de değişir; ev ve tabela hep ortaya bakan yanındadır
        const int side = x < a.center().x() ? -1 : 1;
        if (side != m_tree.side())
            m_tree.setCorner(side);
        m_tree.setMargin((side < 0 ? x - a.left() : a.right() + 1 - x) - 125 * S);
        m_tree.place(S);
        return;
    }
    const double units = clampd((m_tree.feetX() - x) * m_tree.side() / S, -a.width() / S, a.width() / S);
    m_festive.setSpots(which == 1 ? units : m_festive.house(), which == 2 ? units : m_festive.sign());
}

void Brain::saveDecor()
{
    QSettings s;
    s.setValue(QStringLiteral("newyear/side"), m_tree.side());
    s.setValue(QStringLiteral("newyear/margin"), m_tree.margin());
    s.setValue(QStringLiteral("newyear/house"), m_festive.house());
    s.setValue(QStringLiteral("newyear/sign"), m_festive.sign());
}

void Brain::setClaude(bool on)
{
    if (on == m_claude)
        return;
    m_claude = on;
    if (on)
        return;
    releaseAsks({});
    dismissAlerts();
    m_work.clear();
    m_working = false;
    m_sessionWindows.clear();
    m_shaker.finish();
}

void Brain::setSnowing(bool on)
{
    m_snowWanted = on;
    QSettings().setValue(QStringLiteral("newyear/snow"), on);
    m_snow.setShown(!m_busy);
    m_snow.setOn(on && m_newYear);
    applyFestive();
    if (on && m_newYear) { // kar katmanı yeni açıldı: Gardi ve ağaç önünde kalsın
        m_tree.raise();
        m_pet->raise();
    } else if (m_play.kind() >= Playground::Kind::Sweep) {
        m_play.stop();
    }
}

void Brain::applyFestive()
{
    m_festive.setOn(m_newYear && m_decor, m_newYear && m_santaFlies);
    if (m_newYear && m_santaFlies)
        QDir().mkpath(giftFolder()); // kolay bulunsun
    m_icons.watch(m_newYear && m_snowWanted && !m_busy);
    if (!m_newYear || !m_santaFlies)
        m_fetching = false;
}

void Brain::setDecor(bool on)
{
    m_decor = on;
    QSettings().setValue(QStringLiteral("newyear/decor"), on);
    applyFestive();
}

void Brain::setSantaFlies(bool on)
{
    m_santaFlies = on;
    QSettings().setValue(QStringLiteral("newyear/santa"), on);
    applyFestive();
}

void Brain::callSanta()
{
    m_festive.flyNow();
}

// Noel Baba'nın bıraktığı hediyeyi görünce koşup açar. Sen tıklarsan sen açmış olursun.
void Brain::updateGift()
{
    const std::optional<double> gift = m_festive.giftX();
    const bool free = gift && !m_play.active() && !m_working && settled() && !quiet() && !m_sleeping && !wantsSleep() && !m_away
                   && !m_pet->chasing() && !m_pet->holding() && !m_pet->dragged() && !m_ring.isOpen() && m_pet->bedState() == PetWindow::Bed::None
                   && m_pet->screenArea() == m_tree.area();
    if (!free) {
        if (std::exchange(m_fetching, false))
            m_pet->setSpeed(1);
        return;
    }
    if (!m_fetching) {
        if (!m_pet->isIdle())
            return;
        m_fetching = true;
        m_fetchDir = m_pet->feet().x() < *gift ? 1 : -1;
        if (m_mind.user() != Mind::User::Focused)
            say(pick({QStringLiteral("Hediye mi o? 🎁"), QStringLiteral("Noel Baba bir şey düşürdü! 🎁")}), 1600);
    }
    pauseAuto(2);
    m_pet->setSpeed(1.7);
    const double reach = (character().animal() ? 150 : 62) * m_pet->scale();
    if (!m_pet->walkOnGround(*gift - m_fetchDir * reach))
        return;
    m_fetching = false;
    m_pet->setSpeed(1);
    m_pet->robot().beast.turnTo = m_fetchDir;
    m_pet->glance(QPointF(m_fetchDir * .8, .4), 3);
    openedGift(m_festive.openGift());
}

// Dosya Gezgini'ndeki gibi: içindeki sayılar sayı olarak karşılaştırılır, "2" "10"dan önce gelir
static bool nameBefore(const QString& a, const QString& b)
{
    const auto run = [](const QString& s, qsizetype i, bool digits) {
        const qsizetype from = i;
        while (i < s.size() && (s[i] >= QLatin1Char('0') && s[i] <= QLatin1Char('9')) == digits)
            ++i;
        return s.mid(from, i - from);
    };
    qsizetype i = 0, j = 0;
    for (bool digits = false; i < a.size() || j < b.size(); digits = !digits) {
        const QString x = run(a, i, digits), y = run(b, j, digits);
        i += x.size();
        j += y.size();
        int c = 0;
        if (digits) {
            QString p = x, q = y;
            while (p.startsWith(QLatin1Char('0')))
                p.remove(0, 1);
            while (q.startsWith(QLatin1Char('0')))
                q.remove(0, 1);
            c = p.size() != q.size() ? int(p.size() - q.size()) : p.compare(q);
        } else {
            c = QString::localeAwareCompare(x.toLower(), y.toLower());
        }
        if (c)
            return c < 0;
    }
    return a < b; // yalnızca büyük küçük harfi ya da baştaki sıfırı farklı
}

QString Brain::giftFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/Noel Babanın Hediyeleri");
}

void Brain::openGiftFolder()
{
    if (!QDir().mkpath(giftFolder()) || !QDesktopServices::openUrl(QUrl::fromLocalFile(giftFolder())))
        say(QStringLiteral("Hediye klasörünü açamadım 😕"), 2600, true);
}

// Klasör her hediyede yeniden okunur: eklenen de silinen de hemen geçerlidir. Son çıkanın adı saklanır, sıradaki ondan
// sonra gelendir; o dosya silinmiş olsa bile sıra bozulmaz. Sonuncudan sonra başa döner.
QString Brain::nextGiftPdf()
{
    QDir dir(giftFolder());
    QStringList files = dir.entryList({QStringLiteral("*.pdf")}, QDir::Files | QDir::Readable);
    if (files.isEmpty())
        return {};
    std::sort(files.begin(), files.end(), nameBefore);
    QSettings s;
    const QString last = s.value(QStringLiteral("newyear/lastgift")).toString();
    const auto next = last.isEmpty() ? files.begin() : std::upper_bound(files.begin(), files.end(), last, nameBefore);
    const QString file = next == files.end() ? files.first() : *next;
    s.setValue(QStringLiteral("newyear/lastgift"), file);
    return dir.absoluteFilePath(file);
}

void Brain::openGiftPdf(const QString& path)
{
    touched();
    sfx(Sound::Fx::Pop);
    if (!QFileInfo(path).isFile())
        say(QStringLiteral("Aa, dosya yerinde yok 😮"), 2600, true);
    else if (QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
        setTemp(Mood::Love, 3);
    else
        say(QStringLiteral("PDF'i açamadım 😕 Bilgisayarında PDF açan bir program var mı?"), 4000, true);
}

void Brain::openedGift(const QString& line)
{
    setTemp(Mood::Happy, 3.5);
    sfx(Sound::Fx::Tada);
    m_tree.sparkle(3);
    if (m_pet->isIdle())
        m_pet->jump(.45);
    if (m_mind.user() != Mind::User::Focused)
        say(line, 4000);
}

void Brain::fillSnow()
{
    m_snow.fill(.9);
}

void Brain::celebrate()
{
    m_tree.fireworks(12);
    m_tree.sparkle(12);
    setTemp(Mood::Laugh, 5);
    sfx(Sound::Fx::Tada);
    if (m_pet->isIdle())
        m_pet->jump(.8);
    const QDate today = QDate::currentDate();
    say(QStringLiteral("Mutlu yıllar! 🎉 %1 sana bol bol yeşil test getirsin!").arg(today.month() == 1 ? today.year() : today.year() + 1), 9000);
}

void Brain::updateNewYear(double dt)
{
    Robot& r = m_pet->robot();
    r.santa = m_newYear ? std::min(1.0, r.santa + dt / .4) : std::max(0.0, r.santa - dt / .3);
    m_pet->reserveCorner(m_newYear ? m_tree.area() : QRect(), m_tree.side());
    if (!m_newYear) {
        m_treeVisit = false;
        return;
    }
    m_tree.tick(dt);
    m_festive.tick(dt, m_pet->scale(), m_tree.area(), m_tree.feetX(), m_tree.side(), quiet());
    updateGift();
    if (m_treeVisit && m_pet->isIdle()) {
        m_treeVisit = false;
        if (std::abs(m_pet->feet().x() - m_tree.feetX()) < 160 * m_pet->scale()) {
            m_tree.sparkle(5);
            m_pet->glance(QPointF(m_tree.side(), -.5), 3);
            if (m_mind.user() == Mind::User::Free)
                say(pick({QStringLiteral("Işıkları ben taktım 🎄"), QStringLiteral("Bu hediyelerden biri benim mi? 🎁"),
                          QStringLiteral("Ne güzel parlıyor ✨")}),
                    2400);
        }
    }
    // Yeni yılın ilk günü, seni ilk gördüğünde (gece yarısı çalışıyorsan tam o an) bir kez kutlar
    const QDate today = QDate::currentDate();
    if (today.month() == 1 && today.day() == 1 && today.year() != m_greetedYear && !m_away && !m_sleeping && !quiet()
        && m_alerts.isEmpty() && !m_card.isVisible() && !m_bubble->isVisible() && m_clock.elapsed() > 3000) {
        m_greetedYear = today.year();
        QSettings().setValue(QStringLiteral("newyear/greeted"), m_greetedYear);
        celebrate();
    }
}

// ---------------------------------------------------------------- izin kartı

// Şüphede kalınca karar vermez: gösterilemeyen, görülmeyen ya da cevapsız kalan her istek terminale bırakılır.
void Brain::onAsk(const PermissionAsk& a)
{
    ClaudeEvent e;
    e.kind = ClaudeEvent::Permission;
    e.sessionId = a.sessionId;
    e.project = a.project;
    // Soru ve plan onayı evet/hayır değildir, terminalde cevaplanır
    const bool simple = a.tool != QLatin1String("AskUserQuestion") && a.tool != QLatin1String("ExitPlanMode");
    if (!simple || m_busy || quiet() || describeAsk(a.tool, a.input).tooLong) {
        emit askAnswered(a.id, PermissionAsk::None);
        if (simple)
            onClaudeEvent(e);
        return;
    }
    trackWork(e);
    const bool known = hasAsk(a.sessionId);
    m_asks.append({a});
    showAsk();
    if (!known)
        addAlert(e, true);
}

void Brain::onAskGone(quint64 id)
{
    for (int i = 0; i < m_asks.size(); ++i) {
        if (m_asks[i].a.id != id)
            continue;
        const QString session = m_asks[i].a.sessionId;
        m_asks.removeAt(i);
        showAsk();
        if (!hasAsk(session))
            removeAlerts(session, true);
        return;
    }
}

bool Brain::hasAsk(const QString& session) const
{
    return std::any_of(m_asks.begin(), m_asks.end(), [&](const Ask& k) { return k.a.sessionId == session; });
}

void Brain::releaseAsks(const QString& session, const QString& toolHash)
{
    bool changed = false;
    for (int i = int(m_asks.size()) - 1; i >= 0; --i) {
        const PermissionAsk a = m_asks[i].a;
        if ((!session.isEmpty() && a.sessionId != session) || (!toolHash.isEmpty() && !a.toolHash.isEmpty() && a.toolHash != toolHash))
            continue;
        m_asks.removeAt(i);
        changed = true;
        emit askAnswered(a.id, PermissionAsk::None);
    }
    if (changed)
        showAsk();
}

void Brain::showAsk()
{
    if (m_asks.isEmpty()) {
        m_shownAsk = 0;
        m_card.hide();
        return;
    }
    const PermissionAsk& a = m_asks.first().a;
    if (a.id != m_shownAsk) {
        m_shownAsk = a.id;
        m_ring.dismiss();
        m_bubbleTimer.stop();
        m_bubble->hideBubble();
        m_card.present(a.project, describeAsk(a.tool, a.input), int(m_asks.size()) - 1);
    } else {
        m_card.setWaiting(int(m_asks.size()) - 1);
    }
}

void Brain::onAskChoice(AskCard::Choice c)
{
    if (m_asks.isEmpty() || m_asks.first().a.id != m_shownAsk)
        return;
    const PermissionAsk a = m_asks.takeFirst().a;
    touched();
    emit askAnswered(a.id, c == AskCard::Choice::Allow ? PermissionAsk::Allow
                         : c == AskCard::Choice::Deny  ? PermissionAsk::Deny
                                                       : PermissionAsk::None);
    showAsk();
    if (c == AskCard::Choice::Terminal) {
        releaseAsks(a.sessionId);
        m_lastSession = a.sessionId;
        goToTerminal();
    }
    if (hasAsk(a.sessionId))
        return;
    removeAlerts(a.sessionId, true);
    if (c != AskCard::Choice::Terminal) {
        ClaudeEvent e; // cevabı aldı, işine dönüyor
        e.kind = ClaudeEvent::Prompt;
        e.sessionId = a.sessionId;
        trackWork(e);
        sfx(Sound::Fx::Chirp);
    }
}

void Brain::updateAsks(double dt)
{
    // Sen buradayken iki dakika cevapsız kalan isteği bırakır. Başında değilsen dönmeni bekler, ama Claude
    // Code'un on dakikalık sınırından önce.
    constexpr double kPresent = 120, kTotal = 540;
    for (int i = int(m_asks.size()) - 1; i >= 0; --i) {
        Ask& k = m_asks[i];
        k.age += dt;
        k.present += m_away ? 0 : dt;
        if (k.present < kPresent && k.age < kTotal)
            continue;
        const quint64 id = k.a.id;
        m_asks.removeAt(i);
        emit askAnswered(id, PermissionAsk::None); // uyarı kalır: soru hâlâ terminalde
        showAsk();
    }
}

void Brain::simulateAsk()
{
    static quint64 fake = ~quint64(0); // köprünün verdiği kimliklerle çakışmasın
    PermissionAsk a;
    a.id = fake--;
    a.sessionId = QStringLiteral("test");
    a.project = QStringLiteral("Test");
    a.tool = QStringLiteral("Bash");
    a.input = {{QStringLiteral("command"), QStringLiteral("echo \"Bu yalnızca bir deneme, hiçbir şey çalışmaz\"")},
               {QStringLiteral("description"), QStringLiteral("Örnek komut")}};
    onAsk(a);
}

// ---------------------------------------------------------------- Claude çalışırken

// Hangi oturumda Claude'un çalıştığını olaylardan izler.
void Brain::trackWork(const ClaudeEvent& e)
{
    const qint64 now = m_clock.elapsed();
    if (e.kind == ClaudeEvent::End) {
        m_work.remove(e.sessionId);
        return;
    }
    Work& w = m_work[e.sessionId];
    w.last = now;
    switch (e.kind) {
    case ClaudeEvent::Prompt:
        w.on = true;
        break;
    case ClaudeEvent::Resume:
    case ClaudeEvent::ToolFail:
        // Her olay ayrı bir süreçten gelir; son aracın olayı "bitti"den sonra varabilir.
        if (now - w.stopped > 3000)
            w.on = true;
        break;
    default: // bitti, hata, izin, soru ya da bekleme
        w.on = false;
        w.stopped = now;
        break;
    }
    m_working = m_working || w.on; // kapanmasına updateWork bakar
}

void Brain::updateWork(double dt)
{
    // Esc ile durdurulan oturumdan olay gelmez: uzun süre ses çıkmazsa çalışmıyor sayılır.
    constexpr qint64 kStale = 5 * 60000;
    const qint64 now = m_clock.elapsed();
    m_working = false;
    for (auto it = m_work.begin(); it != m_work.end();) {
        if (now - it->last > kStale) {
            it = m_work.erase(it);
            continue;
        }
        m_working = m_working || it->on;
        ++it;
    }

    // Masa, Gardi yerinde ve uyanıkken durur; kalkması gerekince hemen toplanır.
    Robot& r = m_pet->robot();
    const bool atDesk = m_working && !m_pomo.onBreak() && settled() && !m_sleeping && !m_play.active() && !wantsSleep()
                     && m_pet->mode() == PetWindow::Mode::Ground && m_pet->bedState() == PetWindow::Bed::None && !m_pet->walking()
                     && !m_pet->chasing() && !m_pet->holding() && !m_pet->puppet();
    if (atDesk && now < m_dozeUntil) { // iş çıktı, uyanır
        m_dozeUntil = 0;
        m_temp.reset();
    }
    m_lookUpT = std::max(0.0, m_lookUpT - dt);
    r.desk = atDesk ? std::min(1.0, r.desk + dt / .5) : std::max(0.0, r.desk - dt / .2);
    const double gaze = atDesk && m_lookUpT <= 0 && !m_pet->petting() ? 1 : 0;
    r.deskGaze += (gaze - r.deskGaze) * (1 - std::exp(-dt * 6));
}

// Bir araç hata verdi: olağan bir şey, bu yüzden yalnızca kırmızı bir ışık ve irkilme. Üst üste gelirse kaşını kaldırır.
void Brain::onToolFail()
{
    const qint64 now = m_clock.elapsed();
    m_fails.append(now);
    while (!m_fails.isEmpty() && now - m_fails.first() > 60000)
        m_fails.removeFirst();
    if (!m_alerts.isEmpty())
        return;
    m_softUntil = now + 1500;
    m_pet->robot().led = kindColor(ClaudeEvent::Error);
    m_pet->robot().antennaKick(3);
    if (m_fails.size() >= 3 && now - m_lastFailFace > 120000) {
        m_lastFailFace = now;
        m_lookUpT = 2.5;
        setTemp(Mood::Curious, 2.5);
    }
}

void Brain::simulateWork()
{
    ClaudeEvent e;
    e.sessionId = QStringLiteral("test");
    e.kind = ClaudeEvent::Prompt;
    trackWork(e);
    QTimer::singleShot(20000, this, [this, e]() mutable {
        e.kind = ClaudeEvent::End;
        trackWork(e);
    });
}

void Brain::chase()
{
    if (grumbleInBed())
        return;
    if (m_play.active()) {
        m_pendingPlay = Playground::Kind::None;
        m_pendingChase = true; // oyunu toplayıp sonra kovalar
        m_play.stop();
        return;
    }
    m_sleeping = false;
    m_pet->popOut(false, false);
    m_pet->leaveEdge();
    if (!m_pet->chase(rnd(10, 14)))
        return;
    pauseAuto(16);
    say(pick({QStringLiteral("Yakalayacağım seni! 😼"), QStringLiteral("Kaç kaç, geliyorum!"),
              QStringLiteral("Dur bakalım fare!"), QStringLiteral("Hazır ol, geliyorum! 🏃")}),
        2000);
}

bool Brain::grumbleInBed()
{
    if (!wantsSleep() || m_pet->bedState() == PetWindow::Bed::None)
        return false;
    m_pet->robot().antennaKick(2);
    say(pick({QStringLiteral("Zzz… beş dakika daha 😴"), QStringLiteral("Hımm… uyuyorum ben…"),
              QStringLiteral("Uyandırmasana… 🥱")}),
        2200);
    return true;
}

void Brain::onBedPoked()
{
    touched();
    m_pet->robot().antennaKick(2);
    clicked(countClick());
}

void Brain::onCaught()
{
    say(pick({QStringLiteral("Yakaladım! 😆"), QStringLiteral("Hah! Artık benimsin!"), QStringLiteral("Bırakmam, bırakmam!"),
              QStringLiteral("Gel buraya, gel gel!")}),
        2400);
}

void Brain::onChaseEnded(PetWindow::ChaseEnd how)
{
    pauseAuto(5);
    switch (how) {
    case PetWindow::ChaseEnd::GaveUp:
        setTemp(Mood::Sad, 2.4);
        say(pick({QStringLiteral("Of, çok hızlısın! 😮‍💨"), QStringLiteral("Pes ediyorum… bu seferlik."),
                  QStringLiteral("Bir dahakine yakalarım!")}),
            2400);
        break;
    case PetWindow::ChaseEnd::Released:
        setTemp(Mood::Wink, 2.2);
        say(pick({QStringLiteral("Hehe, al bakalım! 😜"), QStringLiteral("Tamam tamam, geri veriyorum."),
                  QStringLiteral("Bu seferlik bıraktım!")}),
            2400);
        m_pet->jump(.4);
        break;
    case PetWindow::ChaseEnd::Escaped:
        setTemp(Mood::Surprised, 1.8);
        say(pick({QStringLiteral("Hey! Kaçtın 😤"), QStringLiteral("Hile yaptın ama!"), QStringLiteral("Kaygan fareymiş…")}),
            2200);
        break;
    }
}

void Brain::onHideEnded(bool found)
{
    if (found) {
        setTemp(Mood::Laugh, 1.6);
        say(pick({QStringLiteral("Ce-e! Buldun beni! 😄"), QStringLiteral("Eyvah, yakalandım!")}), 2000);
    } else {
        setTemp(Mood::Wink, 1.8);
        say(QStringLiteral("Beni bulamadın! 😜"), 2000);
    }
    pauseAuto(4);
}

void Brain::onRiding()
{
    if (m_shaker.running())
        return; // pencereyi kendisi sallıyor
    setTemp(Mood::Happy, 1.6);
    sfx(Sound::Fx::Whee);
    say(pick({QStringLiteral("Vııı! 🎢"), QStringLiteral("Hızlı gidiyoruz!")}), 1500);
}

// ---------------------------------------------------------------- Claude bildirimleri

void Brain::onClaudeEvent(const ClaudeEvent& e)
{
    // Kart zaten soruyor; aynı isteğin ayrıca gelen bildirimi ikinci bir uyarı olmasın
    if ((e.kind == ClaudeEvent::Permission || e.kind == ClaudeEvent::Waiting) && hasAsk(e.sessionId))
        return;
    if (e.kind == ClaudeEvent::Resume || e.kind == ClaudeEvent::ToolFail) {
        // Terminalde izin verilmiş. Paralel çalışan başka bir aracın bitmesi ise kartı kapatmaz.
        releaseAsks(e.sessionId, e.toolHash);
        if (hasAsk(e.sessionId))
            return;
    } else {
        releaseAsks(e.sessionId);
    }
    trackWork(e);
    switch (e.kind) {
    case ClaudeEvent::ToolFail:
        removeAlerts(e.sessionId, true); // araç çalıştı, yani izin beklemesi bitti
        onToolFail();
        break;
    case ClaudeEvent::End:
        m_sessionWindows.remove(e.sessionId);
        removeAlerts(e.sessionId, false);
        break;
    case ClaudeEvent::Prompt: {
        // Mesajı yazdığın pencere, o oturumun terminalidir.
        const quintptr fg = WinSys::foregroundWindow();
        if (fg && !WinSys::isOwnWindow(fg))
            m_sessionWindows.insert(e.sessionId, fg);
        m_lastSession = e.sessionId;
        removeAlerts(e.sessionId, false);
        break;
    }
    case ClaudeEvent::Resume:
        removeAlerts(e.sessionId, true);
        break;
    default:
        addAlert(e, true);
        break;
    }
}

void Brain::simulate(ClaudeEvent::Kind kind)
{
    ClaudeEvent e;
    e.kind = kind;
    e.sessionId = QStringLiteral("test");
    e.project = QStringLiteral("Test");
    addAlert(e, false);
}

void Brain::dismissAlerts()
{
    if (m_alerts.isEmpty())
        return;
    releaseAsks({});
    const int prev = m_level;
    m_alerts.clear();
    onAllResolved(prev);
}

void Brain::addAlert(const ClaudeEvent& e, bool allowSoft)
{
    m_pet->stopChase(); // bildirim oyundan önemli
    m_play.stop();
    m_pendingPlay = Playground::Kind::None;
    m_pendingChase = false;
    m_wantPlay.reset();
    for (Alert& a : m_alerts) {
        if (a.sessionId != e.sessionId)
            continue;
        // "Seni bekliyor" hatırlatması mevcut uyarının yerini almaz, yoksa ısrar seviyesi sıfırlanırdı.
        if (e.kind == ClaudeEvent::Waiting)
            return;
        a.kind = e.kind;
        if (!e.project.isEmpty())
            a.project = e.project;
        a.shownFor = 0;
        callToWindow(a.hwnd);
        sfx(e.kind == ClaudeEvent::Stop ? Sound::Fx::Done : Sound::Fx::Alert);
        if (m_level > 0)
            say(alertText());
        return;
    }

    const quintptr hwnd = m_sessionWindows.value(e.sessionId, 0);
    if (allowSoft && hwnd && WinSys::foregroundWindow() == hwnd && m_idle < kWatchingIdle) {
        softNotice(e.kind); // zaten terminale bakıyorsun
        return;
    }

    m_pet->popOut(false, false); // saklanıyorsa hemen ortaya çık
    m_edgePeek = false;

    Alert a;
    a.kind = e.kind;
    a.sessionId = e.sessionId;
    a.project = e.project;
    a.hwnd = hwnd;
    m_alerts.append(a);
    callToWindow(hwnd);
    m_sleeping = false;
    m_dozeUntil = 0;
    m_temp.reset();
    sfx(e.kind == ClaudeEvent::Stop ? Sound::Fx::Done : Sound::Fx::Alert);
    if (m_level > 0)
        say(alertText());
}

void Brain::removeAlerts(const QString& sessionId, bool onlyWaiting)
{
    const int prev = m_level;
    bool removed = false;
    for (int i = m_alerts.size() - 1; i >= 0; --i) {
        const Alert& a = m_alerts.at(i);
        if (a.sessionId == sessionId && (!onlyWaiting || a.kind != ClaudeEvent::Stop)) {
            m_alerts.removeAt(i);
            removed = true;
        }
    }
    if (!removed)
        return;
    if (m_alerts.isEmpty())
        onAllResolved(prev);
    else if (m_level > 0)
        say(alertText());
}

void Brain::updateAlerts(double dt)
{
    Robot& r = m_pet->robot();
    if (m_alerts.isEmpty()) {
        r.ledTarget = m_clock.elapsed() < m_softUntil ? 1 : 0;
        return;
    }

    // Claude'un terminaline geçtiysen uyarı kendiliğinden kapanır; terminal önde ama sen yoksan bekler.
    const bool watching = m_idle < kWatchingIdle && m_clock.elapsed() >= m_welcomeUntil;
    const quintptr fg = WinSys::foregroundWindow();
    const int prev = m_level;
    for (int i = m_alerts.size() - 1; i >= 0; --i) {
        Alert& a = m_alerts[i];
        a.shownFor += dt;
        if (!m_away && !quiet()) // sessizken ısrar da etmez
            a.age += dt;
        if (watching && a.hwnd && a.hwnd == fg && a.shownFor > .4)
            m_alerts.removeAt(i);
    }
    if (m_alerts.isEmpty()) {
        onAllResolved(prev);
        return;
    }

    double maxAge = 0;
    for (const Alert& a : m_alerts)
        maxAge = std::max(maxAge, a.age);
    const double* th = m_fast ? kLevelsFast : kLevelsNormal;
    int level = 1;
    for (int i = 1; i < 4; ++i)
        if (maxAge >= th[i])
            level = i + 1;
    if (level != m_level) {
        m_level = level;
        m_actT = .3;
        onLevel(level);
    }

    m_actT -= dt;
    if (m_actT <= 0 && !m_away) {
        switch (m_level) {
        case 2:
            r.wave(1.4);
            m_actT = m_fast ? 2.2 : 8;
            break;
        case 3:
            if (m_pet->isIdle())
                m_pet->jump(.9);
            else if (m_pet->atEdge())
                m_pet->robot().antennaKick(4);
            m_actT = m_fast ? 1.5 : 3;
            break;
        case 4:
            if (m_pet->isIdle())
                m_pet->jump(.35);
            else if (m_pet->atEdge())
                m_pet->robot().antennaKick(5);
            m_actT = .8;
            break;
        default:
            m_actT = 1e9;
        }
    }

    const bool now = settled();
    if (now && !m_wasSettled && !m_bubbleTimer.isActive())
        m_bubble->hideBubble(); // haberi verdi; ışığı yanık kalır
    m_wasSettled = now;
    r.led = kindColor(m_alerts.last().kind);
    r.ledTarget = 1;
}

bool Brain::settled() const
{
    return std::all_of(m_alerts.begin(), m_alerts.end(),
                       [this](const Alert& a) { return a.kind == ClaudeEvent::Stop && a.shownFor > 12 && m_clock.elapsed() > m_nagUntil; });
}

void Brain::onLevel(int level)
{
    if (level > 1) { // oynuyorsa bırakır, bir süre ısrar eder, sonra işine döner
        m_nagUntil = m_clock.elapsed() + 15000;
        if (m_selfPlay)
            m_play.stop();
    }
    say(alertText());
    switch (level) {
    case 1:
        if (m_pet->isIdle() && !quiet())
            m_pet->jump(.5);
        break;
    case 3:
        m_pet->walkToScreenCenter();
        [[fallthrough]];
    case 4:
        // Gardi'nin sesi kapalıysa eskisi gibi Windows uyarı sesi
        if (Sound::enabled())
            sfx(Sound::Fx::Nag);
        else
            WinSys::chime();
        break;
    default:
        break;
    }
}

void Brain::onAllResolved(int previousLevel)
{
    m_level = 0;
    m_pet->robot().ledTarget = 0;
    if (previousLevel >= 2) {
        setTemp(Mood::Happy, 2.5);
        sfx(Sound::Fx::Tada);
        say(QStringLiteral("Teşekkürler! 💛"), 2200);
        m_pet->jump(.5);
    } else {
        m_bubbleTimer.stop();
        m_bubble->hideBubble();
        setTemp(Mood::Happy, 1.2);
    }
    pauseAuto(6);
}

void Brain::softNotice(ClaudeEvent::Kind kind)
{
    m_softUntil = m_clock.elapsed() + 2500;
    m_pet->robot().led = kindColor(kind);
    sfx(Sound::Fx::Chirp, 1.1, .6);
    if (kind == ClaudeEvent::Stop) {
        setTemp(Mood::Happy, 1.2);
        return;
    }
    setTemp(Mood::Curious, 1.5);
    switch (kind) {
    case ClaudeEvent::Permission: say(QStringLiteral("İzin istiyor 🔐"), 2200); break;
    case ClaudeEvent::Question: say(QStringLiteral("Sana bir soru var 💬"), 2200); break;
    case ClaudeEvent::Error: say(QStringLiteral("Claude hata aldı ⚠️"), 2200); break;
    default: say(QStringLiteral("Seni bekliyor ⏳"), 2200); break;
    }
}

QString Brain::alertText() const
{
    if (m_alerts.isEmpty())
        return {};
    switch (m_level) {
    case 2: return QStringLiteral("Hey! Claude seni bekliyor 👋");
    case 3: return QStringLiteral("Bakmayacak mısın?!");
    case 4: return QStringLiteral("BAK ARTIK! 😤");
    default: break;
    }
    const Alert& top = m_alerts.last();
    QString t = kindText(top.kind);
    if (!top.project.isEmpty())
        t = top.project + QStringLiteral(": ") + t;
    if (m_alerts.size() > 1)
        t += QStringLiteral(" (+%1)").arg(m_alerts.size() - 1);
    return t;
}

// ---------------------------------------------------------------- etkileşim

int Brain::countClick()
{
    const qint64 now = m_clock.elapsed();
    const int fast = QGuiApplication::styleHints()->mouseDoubleClickInterval();
    m_streak = !m_clicks.isEmpty() && now - m_clicks.last() <= fast ? m_streak + 1 : 1;
    while (!m_clicks.isEmpty() && now - m_clicks.first() > 2000)
        m_clicks.removeFirst();
    m_clicks.append(now);
    return m_streak;
}

void Brain::onPoked()
{
    touched();
    const int n = countClick();
    if (m_noteOpen && m_alerts.isEmpty() && m_clock.elapsed() < m_noteOpenUntil) { // "mailin var" dedi, tıkladın
        openNotes(*m_noteOpen);
        return;
    }
    if (m_play.active() && m_alerts.isEmpty()) {
        onPlayPoked();
        return;
    }
    if (!m_alerts.isEmpty()) {
        // Uyarı varken tek tık yeter: seni doğrudan Claude'un terminaline götürür.
        const Alert top = m_alerts.last();
        if (top.hwnd)
            WinSys::activateWindow(top.hwnd);
        releaseAsks(top.sessionId);
        removeAlerts(top.sessionId, false);
        return;
    }
    if (!m_asks.isEmpty()) { // uyarı kapandı ama kart duruyor
        onAskChoice(AskCard::Choice::Terminal);
        return;
    }
    if (n == 1 && m_clock.elapsed() < m_inviteUntil) {
        // Daveti kabul ettin. İmleç şu an tam üstünde; kaçman için biraz süre verir.
        m_inviteUntil = 0;
        setTemp(Mood::Laugh, 1.6);
        say(pick({QStringLiteral("Kaç bakalım! 3… 2… 1…"), QStringLiteral("Üçe kadar sayıyorum, kaç! 🏃")}), 2400);
        pauseAuto(6);
        QTimer::singleShot(2600, this, [this] {
            if (m_alerts.isEmpty() && !m_sleeping && !m_busy && !m_play.active())
                chase();
        });
        return;
    }
    clicked(n);
}

// Tek tık düğmeleri açar (ya da kapatır), çift tık terminale götürür, durmadan tıklamak kızdırır.
void Brain::clicked(int n)
{
    pauseAuto(4);
    if (m_clock.elapsed() < m_sulkUntil)
        return;
    if (m_clicks.size() >= 5) {
        m_clicks.clear();
        m_sulkUntil = m_clock.elapsed() + 1500;
        m_ring.dismiss();
        setTemp(Mood::Angry, 2.5);
        say(QStringLiteral("Yeter ama! 😤"), 2000, true);
        m_pet->jump(.3);
        return;
    }
    if (n == 2 && m_claude) {
        m_ring.dismiss();
        goToTerminal();
    } else if (n >= 2) {
        setTemp(Mood::Laugh, 1.3);
        sfx(Sound::Fx::Giggle);
    } else if (m_ring.isOpen()) {
        m_ring.dismiss();
    } else {
        if (!wantsSleep()) {
            setTemp(Mood::Happy, 1);
            sfx(Sound::Fx::Giggle, 1, .6);
        }
        openRing();
    }
}

void Brain::openRing()
{
    QSettings().setValue(QStringLiteral("hint/ring"), true);
    m_bubbleTimer.stop();
    m_bubble->hideBubble();
    QList<Ring::Item> items;
    if (const int count = waiting(Inbox::App::Mail))
        items.append({QStringLiteral("📧"), QStringLiteral("%1 mail").arg(count), [this] { openNotes(Inbox::App::Mail); }});
    if (const int count = waiting(Inbox::App::Teams))
        items.append({QStringLiteral("💬"), QStringLiteral("%1 Teams").arg(count), [this] { openNotes(Inbox::App::Teams); }});
    if (wantsSleep()) {
        items.append({QStringLiteral("☀️"), QStringLiteral("Uyan"), [this] { wake(); }});
    } else {
        items.append({QStringLiteral("🎮"), QStringLiteral("Oyna"), [this] { openPlayRing(); }, true});
        items.append({QStringLiteral("😴"), QStringLiteral("Uyu"), [this] { bedtime(); }});
    }
    items.append({quiet() ? QStringLiteral("🔔") : QStringLiteral("🤫"), quiet() ? QStringLiteral("Konuş") : QStringLiteral("Sessiz"),
                  [this] { setQuiet(!quiet()); }});
    if (m_pomodoro) {
        if (m_pomo.onBreak())
            items.append({QStringLiteral("💪"), QStringLiteral("Devam"), [this] {
                              m_pomo.restart();
                              say(QStringLiteral("Hadi bakalım, 25 dakika! 💪"), 2400, true);
                          }});
        else // düğmenin altında molaya kalan süre yazar
            items.append({QStringLiteral("☕"), QStringLiteral("%1 dk").arg(int(std::ceil(m_pomo.left() / 60))), [this] { takeBreak(); }});
    }
    if (!m_sessionWindows.isEmpty())
        items.append({QStringLiteral("💻"), QStringLiteral("Terminal"), [this] { goToTerminal(); }});
    if (m_pet->atEdge())
        items.append({QStringLiteral("👋"), QStringLiteral("Çık"), [this] { m_pet->leaveEdge(); }});
    items.append(m_reflexes.ringItems());
    m_ring.open(items);
}

void Brain::openPlayRing()
{
    auto game = [this](const QString& icon, const QString& label, Playground::Kind k) {
        return Ring::Item{icon, label, [this, k] { play(k); }};
    };
    QList<Ring::Item> items;
    const auto offer = [&](const QString& icon, const QString& label, Playground::Kind k) {
        if (character().plays(k)) // yalnızca bedenine uyan oyunlar
            items << game(icon, label, k);
    };
    offer(QStringLiteral("⚽"), QStringLiteral("Futbol"), Playground::Kind::Football);
    offer(QStringLiteral("🌼"), QStringLiteral("Çiçek"), Playground::Kind::Flowers);
    offer(QStringLiteral("🏖️"), QStringLiteral("Deniz"), Playground::Kind::Beach);
    offer(QStringLiteral("🧹"), QStringLiteral("Süpürge"), Playground::Kind::Broom);
    items << QList<Ring::Item>{
                 {QStringLiteral("🐭"), QStringLiteral("Kovala"), [this] {
                      touched();
                      say(QStringLiteral("Kaç bakalım! 3… 2… 1…"), 1400);
                      QTimer::singleShot(1500, this, [this] {
                          if (m_alerts.isEmpty() && !m_busy)
                              chase();
                      });
                  }},
                 {QStringLiteral("🔤"), QStringLiteral("Wordle"), [this] { openWordleRing(); }, true}};
    if (character().plays(Playground::Kind::Burrow)) {
        items.prepend(game(QStringLiteral("💃"), QStringLiteral("Dans"), Playground::Kind::Dance));
        items.prepend(game(QStringLiteral("🌀"), QStringLiteral("Top ol"), Playground::Kind::Roll));
        items.prepend(game(QStringLiteral("🕳️"), QStringLiteral("Tünel"), Playground::Kind::Burrow));
    }
    if (m_snow.on())
        items.prepend({QStringLiteral("❄️"), QStringLiteral("Kar"), [this] { openSnowRing(); }, true});
    m_ring.open(items);
}

void Brain::openSnowRing()
{
    auto game = [this](const QString& icon, const QString& label, Playground::Kind k) {
        return Ring::Item{icon, label, [this, k] { play(k); }};
    };
    QList<Ring::Item> items;
    const auto offer = [&](const QString& icon, const QString& label, Playground::Kind k) {
        if (character().plays(k))
            items << game(icon, label, k);
    };
    offer(QStringLiteral("🧹"), QStringLiteral("Süpür"), Playground::Kind::Sweep);
    offer(QStringLiteral("⚪"), QStringLiteral("Kar topu"), Playground::Kind::Snowball);
    offer(QStringLiteral("⛄"), QStringLiteral("Kardan adam"), Playground::Kind::Snowman);
    offer(QStringLiteral("⛸️"), QStringLiteral("Kay"), Playground::Kind::Slide);
    offer(QStringLiteral("⚪"), QStringLiteral("Dev top"), Playground::Kind::BigBall);
    offer(QStringLiteral("🌀"), QStringLiteral("Top ol"), Playground::Kind::Roll);
    offer(QStringLiteral("🛷"), QStringLiteral("Kızak"), Playground::Kind::Sled);
    if (character().animal())
        offer(QStringLiteral("❄️"), QStringLiteral("Sırtüstü"), Playground::Kind::Angel);
    else
        offer(QStringLiteral("👼"), QStringLiteral("Kar meleği"), Playground::Kind::Angel);
    m_ring.open(items);
}

void Brain::openWordleRing()
{
    QList<Ring::Item> items;
    for (int n = 5; n <= 8; ++n)
        items.append({QString::number(n), QStringLiteral("harf"), [this, n] { wordle(n); }});
    m_ring.open(items);
}

void Brain::goToTerminal()
{
    // Önce son yazdığın oturum; o pencere kapandıysa bilinen bir başkası
    while (!m_sessionWindows.isEmpty()) {
        auto it = m_sessionWindows.find(m_lastSession);
        if (it == m_sessionWindows.end())
            it = m_sessionWindows.begin();
        if (WinSys::activateWindow(it.value()))
            return;
        m_sessionWindows.erase(it);
    }
    say(QStringLiteral("Claude'un penceresini henüz bilmiyorum. Ona bir mesaj yaz, öğreneyim 💻"), 3500, true);
}

void Brain::setQuiet(bool on)
{
    if (on == quiet())
        return;
    if (!on) {
        m_quietUntil = -1;
        m_reflexes.liftHush();
        sfx(Sound::Fx::Hi);
        say(QStringLiteral("Buradayım! 👋"), 1600);
        return;
    }
    say(QStringLiteral("Tamam, bir saat sessizim 🤫"), 2200);
    m_quietUntil = m_clock.elapsed() + 60 * 60000;
    goQuiet();
}

void Brain::goQuiet()
{
    if (!m_bubbleTimer.isActive())
        m_bubble->hideBubble(); // duran uyarı; süreli söz kendisi kapanır
    releaseAsks({}); // kart da bir balondur
    Sound::setPurr(m_purr = 0);
    m_talkPending = false;
    for (Alert& a : m_alerts)
        a.age = 0;
}

// Ayarlar hiç değişmez: toplantıda kapanıp açılsa da kar ve oyunlar eskisi gibi döner.
void Brain::updateHush()
{
    if (const bool on = m_reflexes.hushed(); on != m_wasHushed) {
        m_wasHushed = on;
        if (on) {
            m_hushAt = m_clock.elapsed();
            m_hushWeather = m_snow.weather();
            m_snow.setWeather(Snow::Weather::Clear);
            if (m_play.kind() != Playground::Kind::Hatch)
                m_play.stop();
        } else {
            m_snow.setWeather(m_weather >= 0 ? Snow::Weather(m_weather) : m_hushWeather);
            if (m_weather < 0)
                m_snow.setWeather(std::nullopt); // birazdan yine kendiliğinden döner
            const double sec = double(m_clock.elapsed() - m_hushAt) / 1000;
            m_tellAlerts = std::any_of(m_alerts.begin(), m_alerts.end(), [sec](const Alert& a) { return a.shownFor < sec; });
        }
    }
    if (!m_tellAlerts || m_busy || quiet() || m_away || m_sleeping || m_ring.isOpen() || m_card.isVisible() || m_bubble->isVisible())
        return;
    m_tellAlerts = false;
    if (m_alerts.isEmpty())
        return;
    sfx(m_alerts.last().kind == ClaudeEvent::Stop ? Sound::Fx::Done : Sound::Fx::Alert);
    say(alertText(), settled() ? 8000 : 0);
}

void Brain::bedtime()
{
    m_play.stop();
    m_wantPlay.reset();
    m_temp.reset();
    m_bedtime = true;
    say(QStringLiteral("İyi uykular… beni tıklayıp uyandırabilirsin 😴"), 2600);
}

void Brain::wake()
{
    if (m_base == Mood::Asleep)
        setBaseMood(Mood::Calm);
    m_bedtime = m_sleeping = false;
    m_bedLingerUntil = 0;
    setTemp(Mood::Sleepy, 1.6);
    say(QStringLiteral("Hııı… günaydın! ☀️"), 2000);
    pauseAuto(8);
}

void Brain::onTucked()
{
    touched();
    m_play.stop();
    setTemp(Mood::Wink, 2);
    say(QStringLiteral("Burada bekliyorum 👀"), 1800);
}

void Brain::onPetted()
{
    touched();
    if (m_pet->bedState() == PetWindow::Bed::Lying) {
        // Uykusunda okşanınca uyanmaz, gülümser
        m_pet->robot().antennaKick(1);
        say(pick({QStringLiteral("Mmm… 😌"), QStringLiteral("Zzz… hıhı… orası… 💤"), QStringLiteral("Mırr… zzz…")}), 2000);
        return;
    }
    if (!m_alerts.isEmpty()) {
        say(QStringLiteral("Önce Claude'a bak! 😅"), 1800);
        return;
    }
    setTemp(Mood::Love, 3.6);
    say(pick(m_pet->robot().character().petLines()), 2400);
    pauseAuto(6);
}

void Brain::onReleased(bool shaken)
{
    touched();
    if (shaken) {
        setTemp(Mood::Dizzy, 4);
        say(QStringLiteral("Başım dönüyooor…"), 2600);
    } else {
        setTemp(Mood::Surprised, .9);
    }
    pauseAuto(6);
}

void Brain::onLanded(double impact, bool fellOff)
{
    if (impact > 1500)
        sfx(Sound::Fx::Bonk);
    else if (impact > 250)
        sfx(Sound::Fx::Bop, rnd(.9, 1.1), clampd(impact / 1100, .35, 1));
    if (impact > 1500 && m_alerts.isEmpty()) {
        setTemp(Mood::Dizzy, 2.5);
        say(QStringLiteral("Ay! Yavaş ol biraz."), 2000);
    } else if (fellOff) {
        setTemp(Mood::Surprised, 1.4);
        say(QStringLiteral("Hoop!"), 1200);
    }
}

// ---------------------------------------------------------------- sesler

bool Brain::sfx(Sound::Fx fx, double pitch, double gain)
{
    if (quiet())
        return false;
    // Sen yokken (bir dakikadır dokunulmadıysa) yalnızca Claude uyarıları ses çıkarır.
    const bool important = fx == Sound::Fx::Alert || fx == Sound::Fx::Done || fx == Sound::Fx::Nag;
    if (m_away && !important)
        return false;
    if (!Sound::play(fx, pitch * m_pet->robot().character().voice(fx), gain))
        return false;
    m_sfxAt = m_clock.elapsed();
    return true;
}

void Brain::sounds(Mood mood, double dt)
{
    const qint64 now = m_clock.elapsed();
    // Aynı anda hem olay sesi hem duygu sesi hem bip bop çalıp kakofoni olmasın: ilk gelen kazanır.
    if (mood != m_soundMood) {
        const bool first = m_soundMood == Mood::Count;
        m_soundMood = mood;
        if (const std::optional<Sound::Fx> fx = m_pet->robot().character().moodSound(mood); fx && !first && now - m_sfxAt > 300)
            sfx(*fx, rnd(.93, 1.08));
    }
    if (m_pet->holding() && now - m_sfxAt > 1700)
        sfx(Sound::Fx::Laugh, rnd(.95, 1.15)); // imleci tutarken kahkahalar

    const PetWindow::Mode mode = m_pet->mode();
    if (m_soundMode == PetWindow::Mode::Charge && mode == PetWindow::Mode::Air)
        sfx(Sound::Fx::Boing, rnd(.9, 1.15));
    m_soundMode = mode;

    // Uyku sesleri yattıktan sonraki ilk birkaç dakikayla sınırlı; "Uyuyor" seçili kalsa da bütün gün horlamaz.
    const bool lying = m_pet->bedState() == PetWindow::Bed::Lying;
    if (!lying)
        m_sleepSounds = 10;
    const int dream = m_pet->bedWindow()->dream();
    if (dream >= 0 && dream != m_soundDream && m_sleepSounds > 0 && sfx(Sound::Fx::Twinkle))
        --m_sleepSounds;
    m_soundDream = dream;

    if (lying && mood == Mood::Asleep && dream < 0 && m_sleepSounds > 0) {
        m_snoreT -= dt;
        if (m_snoreT <= 0) {
            m_snoreT = rnd(4.5, 7);
            if (sfx(Sound::Fx::Snore, rnd(.9, 1.1)))
                --m_sleepSounds;
        }
    } else {
        m_snoreT = 3;
    }

    // Yalnızca değişince bildirilir; menüdeki "Mırlama" denemesini ezmesin.
    const double purr = m_pet->petting() && !m_away && !quiet() ? (m_pet->bedState() == PetWindow::Bed::None ? 1 : .6) : 0;
    if (purr != m_purr)
        Sound::setPurr(m_purr = purr);

    if (m_talkPending) {
        m_talkPending = false;
        if (now - m_sfxAt > 300)
            sfx(Sound::Fx::Talk, talkPitch(mood) * rnd(.95, 1.05));
    }
}

// ---------------------------------------------------------------- oyunlar

void Brain::play(Playground::Kind k)
{
    touched();
    if (grumbleInBed())
        return;
    m_sleeping = false;
    m_pet->popOut(false, false);
    m_pet->leaveEdge();
    if (m_play.active()) {
        if (m_play.kind() == k)
            return;
        m_pendingPlay = k; // önce şimdikini toplar
        m_pendingChase = false;
        m_play.stop();
        return;
    }
    // Havadaysa, saklandığı yerden ya da yataktan çıkıyorsa önce yere iner
    m_wantPlay = k;
    m_wantPlayUntil = m_clock.elapsed() + 6000;
}

bool Brain::startPlay(Playground::Kind k)
{
    if (!settled() || m_sleeping || wantsSleep() || m_pet->bedState() != PetWindow::Bed::None
        || m_pet->chasing() || m_pet->holding())
        return false;
    m_pet->popOut(false, false);
    if (!m_play.start(k))
        return false;
    m_playBefore = std::exchange(m_lastPlay, k);
    m_selfPlay = false;
    m_playStarted = m_clock.elapsed();
    m_bubble->raise();
    return true;
}

void Brain::onPlayPoked()
{
    touched();
    m_pendingPlay = Playground::Kind::None;
    m_pendingChase = false;
    m_play.stop();
    setTemp(Mood::Happy, 1.6);
    say(pick({QStringLiteral("Geldim geldim! 😊"), QStringLiteral("Hı? Beni mi çağırdın?"), QStringLiteral("Tamam, oyun bitti 😄")}), 1800);
}

void Brain::onUserBack()
{
    if (m_alerts.isEmpty())
        return;
    m_welcomeUntil = m_clock.elapsed() + 3400;
    callToWindow(m_alerts.last().hwnd); // sen yokken sallamadı, şimdi göstersin
    say(QStringLiteral("Sen yokken Claude seni bekledi (%1)").arg(m_alerts.size()), 3500);
}
