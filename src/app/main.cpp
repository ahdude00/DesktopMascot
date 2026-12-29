#include "BedWindow.h"
#include "Brain.h"
#include "Character.h"
#include "Bubble.h"
#include "ClaudeBridge.h"
#include "ClaudeSetup.h"
#include "DeskSys.h"
#include "DesktopIcons.h"
#include "Drives.h"
#include "Layout.h"
#include "Mind.h"
#include "Night.h"
#include "Guest.h"
#include "PetWindow.h"
#include "Play.h"
#include "Shover.h"
#include "Snow.h"
#include "Sound.h"
#include "Sorting.h"
#include "Tidy.h"
#include "WinSys.h"
#include "Wordle.h"

#include <QActionGroup>
#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <map>
#include <optional>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

// Geliştirici aracı: tüm duyguları tek bir PNG'ye çizer.  Gardi.exe --sheet duygular.png [porsuk]
int renderSheet(const QString& path, const Character& who)
{
    const int cellW = who.animal() ? 400 : 260, cellH = 300, cols = 7;
    const int rows = (int(Mood::Count) + cols - 1) / cols;
    QImage img(cellW * cols, cellH * rows, QImage::Format_ARGB32_Premultiplied);
    img.fill(QColor(0xBF, 0xDC, 0xE6));
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    for (int i = 0; i < int(Mood::Count); ++i) {
        Robot r{Mood(i)};
        r.setCharacter(who);
        for (int f = 0; f < 30; ++f)
            r.update(1.0 / 60); // parçacıklar belirsin
        const QPointF feet((i % cols) * cellW + cellW / 2.0, (i / cols) * cellH + cellH - 20);
        r.paint(p, feet, 1.0);
        p.setPen(QColor(0x17, 0x22, 0x2A));
        p.drawText(QRectF(feet.x() - cellW / 2.0, feet.y(), cellW, 20), Qt::AlignCenter, moodDef(Mood(i)).label);
    }
    p.end();
    return img.save(path) ? 0 : 1;
}

// Geliştirici aracı: mevcut monitör düzeninde düşme/fırlatma/yürüme senaryolarını pencere
// göstermeden çalıştırır ve sonuçları dosyaya yazar.  Gardi.exe --physics-test sonuc.txt
int physicsTest(const QString& path)
{
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    QTextStream ts(&out);
    for (QScreen* s : QGuiApplication::screens()) {
        const QRect a = s->availableGeometry();
        ts << "ekran x=" << a.left() << ".." << a.right() + 1 << " taban=" << a.bottom() + 1 << "\n";
    }
    PetWindow pet;
    auto run = [&](const char* name, QPointF from, QPointF v, std::optional<double> walkTo) {
        pet.place(from, v);
        for (int i = 0; i < 600 && pet.mode() != PetWindow::Mode::Ground; ++i)
            pet.step(1.0 / 60);
        if (walkTo) {
            pet.walkTo(*walkTo);
            for (int i = 0; i < 3000 && !pet.isIdle(); ++i)
                pet.step(1.0 / 60);
            for (int i = 0; i < 600 && pet.mode() != PetWindow::Mode::Ground; ++i)
                pet.step(1.0 / 60);
        }
        const QPointF f = pet.feet();
        ts << name << ": son konum x=" << qRound(f.x()) << " y=" << qRound(f.y())
           << (pet.mode() == PetWindow::Mode::Ground ? " (yerde)" : " (HAVADA!)") << "\n";
    };
    run("ana ekrana dusme", {1000, 300}, {0, 0}, std::nullopt);
    run("sag ekrandan sola firlatma", {3000, 2300}, {-1500, -200}, std::nullopt);
    run("sol ekrandan saga firlatma", {-500, 1700}, {1500, -100}, std::nullopt);
    run("ana ekrandan saga firlatma", {2300, 1200}, {1500, -600}, std::nullopt);
    run("sag ekranda sola yurume", {3000, 2400}, {0, 0}, 1000.0);
    run("ana ekranda saga yurume", {2000, 1300}, {0, 0}, 3500.0);
    run("ana ekranda sola yurume", {500, 1300}, {0, 0}, -600.0);

    // Şu an açık olan pencerelerin üstüne zıplama ve arkasına saklanma
    auto settle = [&] {
        for (int i = 0; i < 600 && pet.mode() != PetWindow::Mode::Ground; ++i)
            pet.step(1.0 / 60);
    };
    const QStringList args = QCoreApplication::arguments();
    const qsizetype si = args.indexOf(QStringLiteral("--start"));
    const QPointF start = si >= 0 && si + 2 < args.size() ? QPointF(args.at(si + 1).toDouble(), args.at(si + 2).toDouble())
                                                         : QPointF(1000, 300);
    run("pencere testi icin baslangic", start, {0, 0}, std::nullopt);
    ts << pet.describeWorld();
    for (int k = 0; k < 4; ++k) {
        const std::optional<QPointF> t = pet.pickJumpTarget(true);
        if (!t) {
            ts << "ziplanacak pencere kenari yok\n";
            break;
        }
        const QPointF from = pet.feet();
        pet.jumpTo(*t);
        settle();
        ts << "pencereye ziplama (" << qRound(from.x()) << "," << qRound(from.y()) << ") -> hedef (" << qRound(t->x())
           << "," << qRound(t->y()) << "): vardigi (" << qRound(pet.feet().x()) << "," << qRound(pet.feet().y()) << ") "
           << (pet.onWindow() ? "pencere ustunde" : "pencere ustunde DEGIL") << "\n";
    }
    if (pet.onWindow()) {
        const double top = pet.feet().y();
        pet.hideBehind();
        for (int i = 0; i < 90; ++i)
            pet.step(1.0 / 60);
        ts << "saklanma: " << (pet.hiding() ? "saklaniyor" : "saklanMIYOR") << ", kenarin " << qRound(pet.feet().y() - top)
           << " px altinda\n";
        pet.popOut(false, false);
        settle();
        ts << "cikinca: y=" << qRound(pet.feet().y()) << (pet.onWindow() ? " ayni pencerenin ustunde" : " pencereden dustu") << "\n";
    }
    return 0;
}

// Geliştirici aracı: her uzunluk için art arda öneriler üretir.  Gardi.exe --wordle-test sonuc.txt
int wordleTest(const QString& path)
{
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    QTextStream ts(&out);
    for (int n = 5; n <= 8; ++n) {
        ts << n << " harf:";
        for (int k = 0; k < 12; ++k) {
            const Wordle::Tip t = Wordle::suggest(n);
            ts << " " << Wordle::upper(t.word) << (t.wild ? "*" : "") << "/" << Wordle::upper(t.second) << "("
               << qRound(t.coverage) << ")";
        }
        ts << "\n";
    }
    return 0;
}

// Geliştirici aracı: davranış seçimini her durum için dört saat hızlandırılmış zamanda dener ve neyi ne
// kadar yaptığını yazar.  Gardi.exe --mind-test sonuc.txt
int mindTest(const QString& path)
{
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    QTextStream ts(&out);
    struct Case {
        const char* name;
        double active, rest; // sırayla kaç saniye klavye başında, kaç saniye duruyor
        bool working;
        int hour;
    };
    const Case cases[] = {{"durmadan yaziyor", 60, 3, false, 14},     {"yaziyor, Claude calisiyor", 60, 3, true, 14},
                          {"ara sira dokunuyor", 2, 9, false, 14},    {"calisip mola veriyor", 300, 55, false, 14},
                          {"Claude'u bekliyor", 10, 50, true, 14},    {"gece, ara sira", 2, 9, false, 2},
                          {"basinda degil", 0, 1e9, false, 14}};
    for (const Case& k : cases) {
        Mind m;
        std::map<Mind::Act, int> n;
        double next = 10, sleep = 0, play = 0, played = 0, idle = 0, dozed = 0;
        int repeats = 0, inFocus = 0;
        Mind::Act last = Mind::Act::Rest;
        const double dt = .1, total = 4 * 3600;
        for (double t = 0; t < total; t += dt) {
            idle = std::fmod(t, k.active + k.rest) < k.active ? 0 : idle + dt;
            m.observe(idle, 60, dt);
            Mind::Context c;
            c.user = m.user();
            c.working = k.working;
            c.onWindow = int(t / 600) % 2 == 1;
            c.canHop = true;
            c.hour = k.hour;
            c.snow = std::min(1.0, std::fmod(t, 400) / 300);
            sleep = std::max(0.0, sleep - dt);
            m.tick(dt, c, sleep > 0);
            dozed += sleep > 0 ? dt : 0;
            if (play > 0) {
                play -= dt;
                played += dt;
                if (play <= 0) {
                    m.played(25);
                    play = 0;
                }
                continue;
            }
            if (sleep > 0 || (next -= dt) > 0)
                continue;
            const Mind::Act a = m.choose(c);
            next = m.pause(c);
            ++n[a];
            repeats += a == last && a != Mind::Act::Rest && a != Mind::Act::Look;
            last = a;
            inFocus += c.user == Mind::User::Focused && a > Mind::Act::Doze;
            if (a == Mind::Act::Game)
                play = 25;
            if (a == Mind::Act::Sweep)
                play = 12;
            if (a == Mind::Act::Doze)
                sleep = 30;
        }
        ts << k.name << ": oyun %" << qRound(100 * played / total) << ", kestirme %" << qRound(100 * dozed / total)
           << ", art arda tekrar " << repeats << ", mesgulken hareket " << inFocus << "\n   saatte:";
        for (const auto& [a, count] : n)
            ts << " " << Mind::name(a) << " " << QString::number(count / 4.0, 'f', 1);
        ts << "\n";
    }
    return 0;
}

// Geliştirici aracı: yatağa gitme, yatma ve kalkma akışını ekran yakalamadan resme döker.
//   Gardi.exe --bed-test cikti.png  (yanına cikti.txt de yazar)
int bedTest(const QString& path)
{
    QFile out(QString(path).replace(QStringLiteral(".png"), QStringLiteral(".txt")));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    QTextStream ts(&out);
    PetWindow pet;
    pet.show();
    const BedWindow* bed = pet.bedWindow();
    QList<QPair<QString, QImage>> frames;
    auto snap = [&](const QString& label) {
        const QRect area = bed->geometry().united(pet.geometry()).adjusted(-20, -20, 20, 20);
        QImage img(area.size(), QImage::Format_ARGB32_Premultiplied);
        img.fill(QColor(0xBF, 0xDC, 0xE6));
        QPainter p(&img);
        if (bed->isVisible())
            p.drawPixmap(bed->geometry().topLeft() - area.topLeft(), const_cast<BedWindow*>(bed)->grab());
        p.drawPixmap(pet.geometry().topLeft() - area.topLeft(), pet.grab());
        p.setPen(Qt::black);
        p.drawText(6, 16, label);
        frames.append({label, img});
    };
    const char* names[] = {"None", "Going", "Hopping", "Lying", "Rising"};
    PetWindow::Bed last = pet.bedState();
    double t = 0;
    auto run = [&](double sec, const QList<double>& snapsAt) {
        int next = 0;
        for (double end = t + sec; t < end; t += 1.0 / 60) {
            pet.step(1.0 / 60);
            if (pet.bedState() != last) {
                last = pet.bedState();
                ts << QString::number(t, 'f', 2) << " s: " << names[int(last)] << " (x=" << qRound(pet.feet().x()) << ")\n";
            }
            if (next < snapsAt.size() && t >= snapsAt[next]) {
                snap(QStringLiteral("%1 s %2").arg(t, 0, 'f', 1).arg(QLatin1String(names[int(pet.bedState())])));
                ++next;
            }
        }
    };
    run(1, {});
    pet.robot().setMood(Mood::Sleepy);
    pet.goToBed();
    run(6, {1.1, 1.8, 2.6, 3.2, 4.5, 6.8});
    pet.robot().setMood(Mood::Asleep);
    run(3, {9.5});
    pet.wakeUp();
    run(3, {10.2, 10.5, 10.8, 11.3, 12.8});
    ts << "son: " << names[int(pet.bedState())] << ", yatak " << (bed->isVisible() ? "acik" : "kapali")
       << ", mod " << (pet.mode() == PetWindow::Mode::Ground ? "yerde" : "havada") << "\n";

    const int cols = 4;
    const QSize cell = frames.isEmpty() ? QSize(1, 1) : frames.first().second.size();
    QImage sheet(cell.width() * cols, cell.height() * ((frames.size() + cols - 1) / cols), QImage::Format_ARGB32_Premultiplied);
    sheet.fill(Qt::white);
    QPainter p(&sheet);
    for (int i = 0; i < frames.size(); ++i)
        p.drawImage((i % cols) * cell.width(), (i / cols) * cell.height(), frames[i].second);
    p.end();
    return sheet.save(path) ? 0 : 1;
}

// Geliştirici aracı: üç oyunu da ekransız oynatıp karelerini toplar.
//   Gardi.exe --play-test cikti.png  (yanına cikti.txt de yazar)
int playTest(const QString& path)
{
    QFile out(QString(path).replace(QStringLiteral(".png"), QStringLiteral(".txt")));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    QTextStream ts(&out);
    QList<QImage> frames;
    const Playground::Kind kinds[] = {Playground::Kind::Football, Playground::Kind::Flowers, Playground::Kind::Beach,
                                      Playground::Kind::Broom};
    for (Playground::Kind kind : kinds) {
        PetWindow pet;
        pet.show();
        Playground pg(&pet);
        double t = 0;
        QObject::connect(&pg, &Playground::said, [&](const QString& s, int) { ts << QString::number(t, 'f', 1) << " sn: " << s << "\n"; });
        QObject::connect(&pg, &Playground::finished, [&](Playground::Kind) { ts << QString::number(t, 'f', 1) << " sn: bitti" << "\n"; });
        // Titreme ölçüsü: Gardi'nin kaç kez yön değiştirdiği ve kaç kez yürü/dur arasında gidip geldiği
        int reversals = 0, lastDir = 0, toggles = 0, shortRuns = 0, runFrames = 0;
        bool wasWalking = false;
        double lastX = pet.feet().x();
        auto frame = [&] {
            pet.robot().setMood(pg.mood().value_or(Mood::Calm));
            pg.step(1.0 / 60);
            pet.step(1.0 / 60);
            t += 1.0 / 60;
            const double dx = pet.feet().x() - lastX;
            lastX = pet.feet().x();
            ++runFrames;
            if (pet.walking() != wasWalking) {
                wasWalking = pet.walking();
                ++toggles;
                if (runFrames < 5)
                    ++shortRuns; // 5 kareden kısa yürüme/durma: takılma
                runFrames = 0;
            }
            if (std::abs(dx) > .3 && pet.mode() == PetWindow::Mode::Ground) {
                const int dir = dx > 0 ? 1 : -1;
                if (lastDir && dir != lastDir)
                    ++reversals;
                lastDir = dir;
            }
        };
        for (int i = 0; i < 60; ++i)
            frame();
        t = 0;
        ts << "== " << Playground::label(kind) << " başladı=" << pg.start(kind) << "\n";
        auto snap = [&] {
            QRect area = pet.geometry();
            for (QWidget* w : pg.windows())
                area = area.united(w->geometry());
            area.adjust(-10, -10, 10, 10);
            QImage img(area.size(), QImage::Format_ARGB32_Premultiplied);
            img.fill(QColor(0xBF, 0xDC, 0xE6));
            QPainter p(&img);
            for (QWidget* w : pg.windows())
                p.drawPixmap(w->geometry().topLeft() - area.topLeft(), w->grab());
            p.drawPixmap(pet.geometry().topLeft() - area.topLeft(), pet.grab());
            p.setPen(Qt::black);
            p.drawText(6, 16, QStringLiteral("%1  %2 sn").arg(Playground::label(kind)).arg(t, 0, 'f', 1));
            p.end();
            frames.append(img);
            // Her kare ayrıca: cikti_KK_NN.png (KK oyun, NN sıra)
            img.save(QString(path).replace(QStringLiteral(".png"), QStringLiteral("_%1_%2.png").arg(int(kind)).arg(frames.size(), 2, 10, QLatin1Char('0'))));
        };
        const QList<double> shots = kind == Playground::Kind::Broom ? QList<double>{.6, 1.4, 2.5, 6, 12, 20, 30}
                                  : kind == Playground::Kind::Beach ? QList<double>{1.5, 3.5, 6, 9.2, 14, 22.3, 23.4}
                                  : kind == Playground::Kind::Flowers ? QList<double>{1.5, 3, 6, 9, 13, 18, 24}
                                                                      : QList<double>{1, 3, 6, 9.5, 14, 20, 26};
        int next = 0;
        bool stopped = false, cupShot = false;
        for (int i = 0; i < 60 * 40 && pg.active(); ++i) {
            frame();
            if (kind == Playground::Kind::Beach && t >= 22 && !stopped) {
                stopped = true;
                pg.stop();
            }
            // Gol sevinci (elleri kulakta) olursa onun da bir karesi
            if (pet.robot().earCup > .99 && !cupShot) {
                cupShot = true;
                snap();
            }
            if (next < shots.size() && t >= shots[next]) {
                ++next;
                snap();
            }
        }
        if (pg.active()) {
            pg.stop();
            for (int i = 0; i < 60 * 4 && pg.active(); ++i)
                frame();
        }
        ts << "yön değiştirme=" << reversals << " kısa takılma=" << shortRuns << " yürü/dur=" << toggles << " (" << QString::number(toggles / std::max(1.0, t), 'f', 2)
           << "/sn) ";
        ts << "aktif=" << pg.active() << " kukla=" << pet.puppet() << " elinde=" << int(pet.robot().held) << "\n";
    }
    const int cols = 4;
    QSize cell;
    for (const QImage& f : frames)
        cell = cell.expandedTo(f.size());
    QImage sheet(cell.width() * cols, cell.height() * ((frames.size() + cols - 1) / cols), QImage::Format_ARGB32_Premultiplied);
    sheet.fill(Qt::white);
    QPainter p(&sheet);
    for (int i = 0; i < frames.size(); ++i)
        p.drawImage((i % cols) * cell.width(), (i / cols) * cell.height(), frames[i]);
    p.end();
    return sheet.save(path) ? 0 : 1;
}

// Geliştirici aracı: her sesi WAV olarak yazar ve spektrogramlarını tek bir resimde toplar.
//   Gardi.exe --sound-test klasor   (klasor/ses.png, klasor/ses.txt, klasor/NN.wav)
int soundTest(const QString& dir)
{
    constexpr int rate = 44100, win = 1024, hop = 512, bins = 100; // 0..4300 Hz
    constexpr double binHz = 43;
    QFile out(dir + QStringLiteral("/ses.txt"));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    QTextStream ts(&out);
    struct Row {
        QString name;
        QImage spec;
        std::vector<float> s;
    };
    QList<Row> rows;
    int maxW = 0;
    for (int i = 0; i < int(Sound::Fx::Count); ++i) {
        const auto fx = Sound::Fx(i);
        const std::vector<float> s = Sound::render(fx, 1.0, rate);
        Sound::saveWav(QStringLiteral("%1/%2.wav").arg(dir).arg(i, 2, 10, QLatin1Char('0')), s, rate);
        double peak = 0, sum = 0;
        for (float v : s) {
            peak = std::max(peak, double(std::abs(v)));
            sum += double(v) * v;
        }
        ts << i << " " << Sound::name(fx) << ": " << QString::number(s.size() / double(rate), 'f', 2) << " sn, tepe "
           << QString::number(peak, 'f', 2) << ", rms " << QString::number(std::sqrt(sum / std::max<size_t>(1, s.size())), 'f', 3)
           << "\n";
        const int frames = std::max(1, int((s.size() + hop - 1) / hop));
        QImage spec(frames, bins, QImage::Format_RGB32);
        for (int f = 0; f < frames; ++f) {
            for (int k = 0; k < bins; ++k) {
                double re = 0, im = 0;
                const double w = 2 * 3.14159265358979 * (k * binHz) / rate;
                for (int n = 0; n < win; ++n) {
                    const size_t j = size_t(f) * hop + n;
                    if (j >= s.size())
                        break;
                    const double h = .5 - .5 * std::cos(2 * 3.14159265358979 * n / win);
                    re += s[j] * h * std::cos(w * n);
                    im -= s[j] * h * std::sin(w * n);
                }
                const double db = 20 * std::log10(std::sqrt(re * re + im * im) / (win / 4) + 1e-6);
                const int c = std::clamp(int((db + 60) / 60 * 255), 0, 255);
                spec.setPixel(f, bins - 1 - k, qRgb(c, c * c / 255, 255 - c));
            }
        }
        maxW = std::max(maxW, frames);
        rows.append({Sound::name(fx), spec.scaled(frames * 2, bins * 2), s});
    }
    const int rowH = bins * 2 + 34, labelW = 130;
    QImage sheet(labelW + maxW * 2 + 10, rowH * rows.size(), QImage::Format_RGB32);
    sheet.fill(Qt::white);
    QPainter p(&sheet);
    for (int i = 0; i < rows.size(); ++i) {
        const int y = i * rowH;
        p.setPen(Qt::black);
        p.drawText(6, y + 20, rows[i].name);
        p.drawImage(labelW, y, rows[i].spec);
        // Dalga biçimi: spektrogramın altında
        const std::vector<float>& s = rows[i].s;
        const int w = rows[i].spec.width();
        p.setPen(QColor(40, 90, 160));
        for (int x = 0; x < w; ++x) {
            float m = 0;
            for (size_t j = size_t(x) * hop / 2; j < std::min(s.size(), size_t(x + 1) * hop / 2); ++j)
                m = std::max(m, std::abs(s[j]));
            p.drawLine(labelW + x, y + bins * 2 + 16 - int(m * 14), labelW + x, y + bins * 2 + 16 + int(m * 14));
        }
    }
    p.end();
    return sheet.save(dir + QStringLiteral("/ses.png")) ? 0 : 1;
}

// Geliştirici aracı: kafanın üstünde sahte fare hareketleriyle okşamayı dener (ayakta ve yatakta).
//   Gardi.exe --pet-test cikti.png  (yanına cikti.txt de yazar)
int petTest(const QString& path)
{
    QFile out(QString(path).replace(QStringLiteral(".png"), QStringLiteral(".txt")));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    QTextStream ts(&out);
    PetWindow pet;
    pet.show();
    int petted = 0;
    QObject::connect(&pet, &PetWindow::petted, [&] { ++petted; });
    QList<QImage> frames;
    auto snap = [&](QWidget* w) {
        QImage img(w->size(), QImage::Format_ARGB32_Premultiplied);
        img.fill(QColor(0xBF, 0xDC, 0xE6));
        QPainter p(&img);
        p.drawPixmap(0, 0, w->grab());
        p.end();
        frames.append(img);
    };
    auto frame = [&] {
        pet.robot().setMood(pet.bedState() == PetWindow::Bed::None ? (pet.petting() ? Mood::Happy : Mood::Calm)
                                                                   : Mood::Asleep);
        pet.step(1.0 / 60);
    };
    // Kafanın üstünde sağa sola gezinme: saniyede ~300 piksel, local(t) pencere içi konum verir
    auto rub = [&](QWidget* w, auto local, double sec, double t0) {
        for (int i = 0; i < int(sec * 60); ++i) {
            const double t = t0 + i / 60.0;
            const QPointF l = local(std::sin(t * 4.5));
            QMouseEvent ev(QEvent::MouseMove, l, w->mapToGlobal(l), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(w, &ev);
            frame();
            if (i == int(sec * 30))
                snap(w);
        }
    };
    for (int i = 0; i < 60; ++i)
        frame();
    snap(&pet);
    const double S = pet.scale();
    const QPointF feet(pet.width() * .46, pet.height() - 16 * S);
    rub(&pet, [&](double s) { return feet + QPointF(s * 55, -175) * S; }, 3.0, 0);
    ts << "ayakta: 3 sn okşama -> petted=" << petted << ", pet=" << pet.robot().pet << "\n";
    for (int i = 0; i < 60; ++i)
        frame();
    ts << "bıraktıktan 1 sn sonra petting=" << pet.petting() << ", pet=" << pet.robot().pet << "\n";

    petted = 0;
    pet.goToBed();
    for (int i = 0; i < 60 * 6; ++i)
        frame();
    const BedWindow* bed = pet.bedWindow();
    QWidget* bw = const_cast<BedWindow*>(bed);
    ts << "yatak durumu=" << int(pet.bedState()) << ", lie=" << bed->lie() << "\n";
    const double origin = bed->head() > 0 ? 270 : 195;
    rub(bw, [&](double s) { return QPointF((origin + bed->head() * (20 + s * 50)) * S, (640 - 150) * S); }, 3.0, 0);
    ts << "yatakta: 3 sn okşama -> petted=" << petted << ", pet=" << pet.robot().pet
       << ", hâlâ yatıyor=" << (pet.bedState() == PetWindow::Bed::Lying) << "\n";

    QSize cell;
    for (const QImage& f : frames)
        cell = cell.expandedTo(f.size());
    QImage sheet(cell.width() * frames.size(), cell.height(), QImage::Format_ARGB32_Premultiplied);
    sheet.fill(Qt::white);
    QPainter p(&sheet);
    for (int i = 0; i < frames.size(); ++i)
        p.drawImage(i * cell.width(), 0, frames[i]);
    p.end();
    return sheet.save(path) ? 0 : 1;
}

// Geliştirici aracı: Gardi'yi yatırıp her rüyadan bir kare yakalar.  Gardi.exe --dream-test ruyalar.png
int dreamTest(const QString& path)
{
    PetWindow pet;
    pet.show();
    pet.robot().setMood(Mood::Asleep);
    pet.goToBed();
    const BedWindow* bed = pet.bedWindow();
    QList<QImage> frames;
    QList<int> seen;
    QList<int> order;
    bool popShot = false;
    double last = 0;
    for (int i = 0; i < 60 * 600 && seen.size() < 9; ++i) {
        pet.step(1.0 / 60);
        const int d = bed->dream();
        const double t = bed->dreamTime();
        const bool wantPop = !popShot && d >= 0 && t >= .35;
        const bool wantScene = d >= 0 && !seen.contains(d) && last < 3.8 && t >= 3.8;
        last = d >= 0 ? t : 0;
        if (!wantPop && !wantScene)
            continue;
        QImage img(bed->size(), QImage::Format_ARGB32_Premultiplied);
        img.fill(QColor(0xBF, 0xDC, 0xE6));
        QPainter p(&img);
        p.drawPixmap(0, 0, const_cast<BedWindow*>(bed)->grab());
        p.end();
        frames.append(img);
        if (wantPop)
            popShot = true;
        else {
            seen.append(d);
            order.append(d);
        }
    }
    QFile out(QString(path).replace(QStringLiteral(".png"), QStringLiteral(".txt")));
    if (out.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream ts(&out);
        ts << "ruya sirasi:";
        for (int d : order)
            ts << " " << d;
        ts << "\n";
    }
    const int cols = 5;
    const QSize cell = frames.isEmpty() ? QSize(1, 1) : frames.first().size();
    QImage sheet(cell.width() * cols, cell.height() * ((frames.size() + cols - 1) / cols), QImage::Format_ARGB32_Premultiplied);
    sheet.fill(Qt::white);
    QPainter p(&sheet);
    for (int i = 0; i < frames.size(); ++i)
        p.drawImage((i % cols) * cell.width(), (i / cols) * cell.height(), frames[i]);
    p.end();
    return sheet.save(path) ? 0 : 1;
}

// Geliştirici aracı: her havayı beşer saniye gerçek ekranda yağdırıp harcadığı işlemci süresini ölçer.
//   Gardi.exe --snow-bench cikti.txt
int snowBench(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    const auto cpu = [] { // bütün iş parçacıklarının harcadığı süre, saniye
#ifdef _WIN32
        FILETIME made, gone, kernel, user;
        GetProcessTimes(GetCurrentProcess(), &made, &gone, &kernel, &user);
        const auto sec = [](const FILETIME& t) { return double((quint64(t.dwHighDateTime) << 32) | t.dwLowDateTime) * 1e-7; };
        return sec(kernel) + sec(user);
#else
        return double(std::clock()) / CLOCKS_PER_SEC;
#endif
    };
    Snow snow;
    snow.setWeather(Snow::Weather::Soft);
    snow.setOn(true);
    const QRect screen = QGuiApplication::primaryScreen()->availableGeometry();
    const QVector<Snow::Window> windows{{7, QRectF(screen.left() + 120, screen.top() + 160, screen.width() * .55, screen.height() * .5)}};
    f.write(QStringLiteral("ekran %1x%2, ölçek %3\n").arg(screen.width()).arg(screen.height()).arg(QGuiApplication::primaryScreen()->devicePixelRatio()).toUtf8());
    const std::pair<Snow::Weather, const char*> all[] = {{Snow::Weather::Clear, "acik"}, {Snow::Weather::Soft, "dogal"}, {Snow::Weather::Fairy, "masalsi"}, {Snow::Weather::Storm, "tipi"}};
    for (const auto& [weather, name] : all) {
        snow.setWeather(weather);
        snow.tick(.05, windows);
        snow.fill(.9);
        QTimer beat;
        QElapsedTimer frame, total;
        beat.setTimerType(Qt::PreciseTimer);
        frame.start();
        QObject::connect(&beat, &QTimer::timeout, [&] { snow.tick(double(frame.nsecsElapsed()) * 1e-9, windows); frame.restart(); });
        beat.start(16);
        const double before = cpu();
        total.start();
        QEventLoop loop;
        QTimer::singleShot(5000, &loop, &QEventLoop::quit);
        loop.exec();
        f.write(QStringLiteral("%1 %2\n").arg(QLatin1String(name)).arg((cpu() - before) / (double(total.nsecsElapsed()) * 1e-9) * 100, 0, 'f', 1).toUtf8());
    }
    return 0;
}

QStringList everything(const QString& root, QTextStream& ts) // klasörde ne varsa boyuyla
{
    QStringList all;
    QDirIterator it(root, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString p = it.next();
        all << QDir(root).relativeFilePath(p) + (it.fileInfo().isDir() ? QStringLiteral("/") : QStringLiteral(" %1").arg(it.fileInfo().size()));
    }
    all.sort();
    for (const QString& s : std::as_const(all))
        ts << "  " << s << "\n";
    return all;
}

bool realFolder(const QString& root) // İndirilenler, Masaüstü, Belgeler, ev…: deneme komutları bunlara dokunmaz
{
    const auto same = [](const QString& a, const QString& b) { return QFileInfo(a).canonicalFilePath().compare(QFileInfo(b).canonicalFilePath(), Qt::CaseInsensitive) == 0; };
    return same(root, FileSys::downloads()) || !Tidy::allowed(root);
}

// Geliştirici aracı: yalnızca verilen klasörde, gerçek dosyalarla. Geri alınca klasör başta neyse o olmalı.
int tidyTest(const QString& dir, const QString& path)
{
    QFile out(path);
    QTemporaryDir log; // kullanıcının geri alma günlüğüne karışmasın
    const QString root = QDir::cleanPath(QDir::fromNativeSeparators(dir));
    if (!log.isValid() || !out.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    QTextStream ts(&out);
    if (realFolder(root)) {
        ts << "bu klasöre dokunulmaz\n";
        return 1;
    }
    const auto write = [&] { return everything(root, ts); };
    const auto told = [&ts](const char* what, const Tidy::Done& d) {
        ts << what << ": tamam=" << int(d.ok) << " tasinan=" << d.moved << " acik=" << d.busy << " kalan=" << d.left << "\n";
    };
    ts << "once\n";
    const QStringList before = write();
    Tidy::Task t{root, log.path()};
    t.rest = 0;
    told("topla", Tidy::tidy(t));
    write();
    told("geri al", Tidy::undo(log.path()));
    const bool back = write() == before;
    ts << (back ? "ayni" : "FARKLI") << "\n";
    return back ? 0 : 2;
}

// Geliştirici aracı: verilen klasörün planını yazar, uygular, geri alır. Dönüş: 0 aynı, 1 düzenlenmez, 2 farklı
int sortTest(const QString& dir, const QString& way, const QString& path)
{
    QFile out(path);
    QTemporaryDir log; // kullanıcının geri alma günlüğüne karışmasın
    const QStringList ways{QStringLiteral("tur"), QStringLiteral("tarih"), QStringLiteral("akraba"), QStringLiteral("kopya")};
    const auto w = Sorting::Way(ways.indexOf(way));
    const QString root = QDir::cleanPath(QDir::fromNativeSeparators(dir));
    if (!ways.contains(way) || !log.isValid() || !out.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    QTextStream ts(&out);
    if (realFolder(root)) {
        ts << "bu klasöre dokunulmaz\n";
        return 1;
    }
    Sorting::useLog(log.path());
    const Sorting::Survey s = Sorting::survey(root);
    if (s.refusal != Sorting::Refusal::None) {
        const char* const why[] = {"", "yok", "yer", "proje", "program", "disk", "bos"};
        ts << "duzenlenmez: " << why[int(s.refusal)] << "\n";
        return 1;
    }
    const Sorting::Proposal& p = s.ways[int(w)];
    ts << "plan: dosya=" << s.files << " tasinacak=" << p.moving << " klasor=" << p.targets.size() << " bayt=" << p.bytes << " oneri=" << ways[int(s.best)]
       << " bitti=" << int(s.whole) << "\n";
    for (const Sorting::Target& t : p.targets)
        ts << "  " << t.folder << (t.exists ? "/ (var): " : "/: ") << t.files.join(QStringLiteral(" | ")) << "\n";
    const auto told = [&ts](const char* what, const Sorting::Result& r) {
        ts << what << ": tamam=" << int(r.ok) << " tasinan=" << r.moved << " acik=" << r.busy << " kalan=" << r.left << "\n";
    };
    ts << "once\n";
    const QStringList before = everything(root, ts);
    told("duzenle", Sorting::run(s.token, w));
    everything(root, ts);
    told("geri al", Sorting::undo());
    const bool back = everything(root, ts) == before && !Sorting::undoable();
    ts << (back ? "ayni" : "FARKLI") << "\n";
    return back ? 0 : 2;
}

// Yalnızca derleme sunucusu için: ÇÖP KUTUSUNU GERÇEKTEN BOŞALTIR. GARDI_COP_DENEME=1 değilse hiçbir şey yapmaz.
// Bakmakla boşaltmak arasında verilen süre kadar bekler: o sırada çöpe bir şey atılırsa dokunmamalı.
int trashTest(const QString& path, int waitMs)
{
    QFile out(path);
    if (qgetenv("GARDI_COP_DENEME") != "1" || !out.open(QIODevice::WriteOnly | QIODevice::Text))
        return 3;
    const auto write = [&out](const char* what, const QVector<Drives::Bin>& all) {
        const Trash::Sum s = Trash::sum(all);
        QString line = QStringLiteral("%1: oge=%2 bayt=%3").arg(QLatin1String(what)).arg(s.items).arg(s.bytes);
        for (const Drives::Bin& b : all)
            line += QStringLiteral(" %1%2/%3").arg(b.drive).arg(b.items).arg(b.names.size());
        out.write((line + QLatin1Char('\n')).toUtf8());
        out.flush();
    };
    const QVector<Drives::Bin> asked = Drives::bins();
    write("once", asked);
    QThread::msleep(quint32(std::max(0, waitMs)));
    const Trash::Emptied e = Trash::empty(asked);
    static const char* const how[] = {"olmadi", "degismis", "zaten-bos", "bosaldi"};
    out.write(QStringLiteral("sonuc: %1 oge=%2 bayt=%3 kalan=%4\n").arg(QLatin1String(how[int(e.how)])).arg(e.freed.items).arg(e.freed.bytes).arg(int(e.left)).toUtf8());
    write("sonra", Drives::bins());
    return 0;
}

// Verilen süre boyunca takılan/çıkarılan sürücü haberlerini sayar, sonunda takılı bellekleri yazar.
int usbTest(const QString& path, int seconds)
{
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    const bool ear = Drives::watch(true);
    QTimer::singleShot(seconds * 1000, qApp, &QCoreApplication::quit);
    QCoreApplication::exec();
    QString line = QStringLiteral("haberci=%1 haber=%2").arg(int(ear)).arg(Drives::changes());
    for (const Drives::Stick& s : Drives::sticks())
        line += QStringLiteral(" %1/%2").arg(s.drive).arg(s.device);
    Drives::watch(false);
    out.write((line + QLatin1Char('\n')).toUtf8());
    return 0;
}

// Geliştirici aracı: yalnızca adı "Gardi deneme" ile başlayan pencereleri dizer ve geri koyar. İkinci turda dizilenlerden
// biri araya girip oynatılır: o yerinde kalmalı. Sıra ve öndeki pencere hiç değişmemeli.
int windowsTest(const QString& path)
{
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    QTextStream ts(&out);
    const QString only = QStringLiteral("Gardi deneme");
    const auto text = [](const QRect& r) { return QStringLiteral("%1,%2 %3x%4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()); };
    const auto near_ = [](const QRect& a, const QRect& b) {
        return std::abs(a.x() - b.x()) <= 2 && std::abs(a.y() - b.y()) <= 2 && std::abs(a.width() - b.width()) <= 2 && std::abs(a.height() - b.height()) <= 2;
    };
    bool good = true;
    const auto check = [&](bool ok, const QString& what) {
        ts << (ok ? "  tamam " : "  HATA  ") << what << "\n";
        good = good && ok;
    };
    const auto find = [](const Layout::World& w, quintptr id) {
        return std::find_if(w.windows.begin(), w.windows.end(), [id](const Layout::Window& x) { return x.id == id; });
    };
    const auto order = [](const Layout::World& w) {
        QVector<quintptr> ids;
        for (const Layout::Window& x : w.windows)
            ids << x.id;
        return ids;
    };
    const auto ranks = [&order](const Layout::World& w, const Layout::World& first) { // ilk sıradaki yerleri, üstten alta
        QStringList l;
        for (quintptr id : order(w))
            l << QString::number(order(first).indexOf(id));
        return l.join(QLatin1Char(' '));
    };
    for (int round = 1; round <= 2; ++round) {
        const Layout::World before = DeskSys::look(true, only);
        const quintptr front = WinSys::foregroundWindow();
        ts << "tur " << round << "\n";
        for (const Layout::Screen& s : before.screens)
            ts << "  ekran " << text(s.whole) << " calisma " << text(s.work) << " olcek " << s.scale << "\n";
        for (const Layout::Window& w : before.windows)
            ts << "  pencere " << text(w.frame) << " kenar " << w.shadow.left() << "," << w.shadow.top() << "," << w.shadow.right() << "," << w.shadow.bottom() << " en az " << w.least.width() << "x"
               << w.least.height() << " en cok " << w.most.width() << "x" << w.most.height() << " buyuk=" << int(w.zoomed) << " tam=" << int(w.full) << " dizilir=" << int(w.movable) << "\n";
        const auto top = std::find_if(before.windows.begin(), before.windows.end(), [](const Layout::Window& x) { return x.movable; });
        const QVector<Layout::Place> places = top == before.windows.end() ? QVector<Layout::Place>{} : Layout::plan(before, top->screen);
        check(places.size() >= 2, QStringLiteral("yerlesim: %1 pencere, karisik=%2").arg(places.size()).arg(Layout::messy(before)));
        if (places.size() < 2)
            return 2;

        Shover shover(before, places, 80);
        shover.release();
        QElapsedTimer t;
        t.start();
        for (double last = 0; shover.moving() && t.elapsed() < 10000;) {
            QThread::msleep(15);
            const double now = double(t.elapsed()) / 1000;
            shover.tick(now - last);
            last = now;
        }
        const Layout::World after = DeskSys::look(true, only);
        for (const Layout::Place& p : places) {
            const auto w = find(after, before.windows[p.window].id);
            check(w != after.windows.end() && !w->zoomed && near_(w->frame, p.frame), QStringLiteral("dizildi: istenen %1 bulunan %2").arg(text(p.frame), w == after.windows.end() ? QString() : text(w->frame)));
        }
        for (int i = 0; i < int(before.windows.size()); ++i)
            if (std::none_of(places.begin(), places.end(), [i](const Layout::Place& p) { return p.window == i; })) {
                const auto w = find(after, before.windows[i].id);
                check(w != after.windows.end() && w->frame == before.windows[i].frame && w->zoomed == before.windows[i].zoomed, QStringLiteral("dokunulmadi: %1").arg(text(before.windows[i].frame)));
            }
        check(order(after) == order(before), QStringLiteral("sira ayni: %1").arg(ranks(after, before)));
        check(WinSys::foregroundWindow() == front, QStringLiteral("ondeki pencere ayni"));

        const QVector<DeskSys::Before> undo = shover.undo();
        quintptr moved = 0;
        QRect movedTo;
        if (round == 2) {
            moved = undo.first().id;
            movedTo = undo.first().now.translated(40, 25);
            DeskSys::move(moved, movedTo, false);
            QThread::msleep(400);
        }
        t.restart();
        const int n = DeskSys::putBack(undo);
        ts << "  geri kondu: " << n << " (" << t.elapsed() << " ms)\n";
        check(n == int(undo.size()) - (round == 2), QStringLiteral("elle oynatilan sayilmaz"));
        QThread::msleep(700);
        const Layout::World end = DeskSys::look(true, only);
        for (const Layout::Window& w : before.windows) {
            const auto e = find(end, w.id);
            const bool ok = e != end.windows.end()
                         && (w.id == moved ? near_(e->frame.marginsAdded(e->shadow), movedTo) : near_(e->frame, w.frame) && e->zoomed == w.zoomed && (!w.zoomed || near_(e->normal, w.normal)));
            check(ok, QStringLiteral("%1: once %2 simdi %3").arg(w.id == moved ? QStringLiteral("oynatilan yerinde") : QStringLiteral("geri"), text(w.frame), e == end.windows.end() ? QString() : text(e->frame)));
        }
        check(order(end) == order(before), QStringLiteral("sira ayni: %1").arg(ranks(end, before)));
        check(WinSys::foregroundWindow() == front, QStringLiteral("ondeki pencere ayni"));
    }
    ts << (good ? "hepsi tamam" : "HATALI") << "\n";
    return good ? 0 : 2;
}

// Geliştirici aracı: Windows'un görünümünü gerçekten koyuya çevirip geri alır; yanlışlıkla çalışmasın diye ortam değişkeni ister
int nightTest(const QString& path)
{
    QFile out(path);
    Night night;
    if (qEnvironmentVariable("GARDI_GECE_DENEME") != QLatin1String("1") || night.mine() || !out.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    QTextStream ts(&out);
    const auto tell = [&ts](const char* when, const Night::Theme& t) { ts << when << ": uygulama=" << t.apps << " sistem=" << t.system << "\n"; };
    const Night::Theme old = DeskSys::theme();
    tell("once", old);
    if (old.apps < 0) {
        ts << "bu Windows'ta ayar yok\n";
        return 3;
    }
    QElapsedTimer t;
    t.start();
    const bool wrote = DeskSys::setTheme(night.darken(old));
    const Night::Theme dark = DeskSys::theme();
    ts << "yazildi=" << int(wrote) << " saklandi=" << int(Night().mine()) << " (" << t.elapsed() << " ms)\n";
    tell("koyu", dark);
    const bool back = Night::giveBack();
    const Night::Theme end = DeskSys::theme();
    tell("sonra", end);
    const bool ok = wrote && back && dark.apps == 0 && dark.system <= 0 && end == old && !Night().mine();
    ts << (ok ? "ayni" : "FARKLI") << "\n";
    return ok ? 0 : 2;
}

// Öbür bilgisayarda misafir: Karşılayıcı açar. Ayarı kendine ait; tepsisi, Claude'u, süsleri yoktur, çağrılana kadar görünmez.
int guestMain(QApplication& app)
{
    {
        QSettings s;
        for (const char* off : {"newyear/on", "pomodoro", "claude/on"})
            s.setValue(QLatin1String(off), false);
        s.setValue(QStringLiteral("hint/ring"), true);
    }
    Sound::init();
    PetWindow pet;
    Bubble bubble;
    Brain brain(&pet, &bubble);
    brain.setAbsent(true);
    Guest::become = [&brain](const QString& id) {
        if (const Character& c = Character::byId(id); &c != &brain.character())
            brain.setCharacter(c);
    };
    QMenu menu;
    const auto fill = [&] {
        menu.clear();
        for (const Reflex::Action& a : brain.reflexes().front())
            menu.addAction(a.label, &brain, a.run)->setEnabled(a.enabled);
        menu.addSeparator();
        QAction* sound = menu.addAction(QStringLiteral("Sesler açık"));
        sound->setCheckable(true);
        sound->setChecked(Sound::enabled());
        QObject::connect(sound, &QAction::toggled, [](bool on) { Sound::setEnabled(on); });
        brain.closeRing();
    };
    QObject::connect(&menu, &QMenu::aboutToShow, &brain, fill);
    fill();
    QObject::connect(&pet, &PetWindow::menuRequested, &menu, [&menu](const QPoint& at) { menu.popup(at); });
    QObject::connect(&brain.playground(), &Playground::menuRequested, &menu, [&menu](const QPoint& at) { menu.popup(at); });
    return app.exec();
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("myGuard"));
    QCoreApplication::setApplicationName(QStringLiteral("Gardi"));
    app.setQuitOnLastWindowClosed(false);

    const QStringList args = app.arguments();
    if (args.contains(QStringLiteral("--misafir"))) {
        QCoreApplication::setApplicationName(QStringLiteral("Gardi Misafir"));
        Guest::begin();
        return guestMain(app);
    }
    //   Gardi.exe --misafir-paketi klasor   (öbür bilgisayara gidecek programı oraya hazırlar)
    if (const qsizetype i = args.indexOf(QStringLiteral("--misafir-paketi")); i >= 0 && i + 1 < args.size())
        return Guest::pack(QDir(args.at(i + 1)).absolutePath()) ? 0 : 1;
    if (const qsizetype i = args.indexOf(QStringLiteral("--sheet")); i >= 0 && i + 1 < args.size())
        return renderSheet(args.at(i + 1), Character::byId(args.value(i + 2)));
    if (const qsizetype i = args.indexOf(QStringLiteral("--physics-test")); i >= 0 && i + 1 < args.size())
        return physicsTest(args.at(i + 1));
    if (const qsizetype i = args.indexOf(QStringLiteral("--play-test")); i >= 0 && i + 1 < args.size())
        return playTest(args.at(i + 1));
    if (const qsizetype i = args.indexOf(QStringLiteral("--sound-test")); i >= 0 && i + 1 < args.size())
        return soundTest(args.at(i + 1));
    if (const qsizetype i = args.indexOf(QStringLiteral("--pet-test")); i >= 0 && i + 1 < args.size())
        return petTest(args.at(i + 1));
    if (const qsizetype i = args.indexOf(QStringLiteral("--dream-test")); i >= 0 && i + 1 < args.size())
        return dreamTest(args.at(i + 1));
    if (const qsizetype i = args.indexOf(QStringLiteral("--bed-test")); i >= 0 && i + 1 < args.size())
        return bedTest(args.at(i + 1));
    if (const qsizetype i = args.indexOf(QStringLiteral("--wordle-test")); i >= 0 && i + 1 < args.size())
        return wordleTest(args.at(i + 1));
    if (const qsizetype i = args.indexOf(QStringLiteral("--mind-test")); i >= 0 && i + 1 < args.size())
        return mindTest(args.at(i + 1));

    //   Gardi.exe --icons-test cikti.txt   (masaüstü simgelerinin yerlerini yazar)
    if (const qsizetype i = args.indexOf(QStringLiteral("--icons-test")); i >= 0 && i + 1 < args.size()) {
        QFile f(args.at(i + 1));
        if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
            return 1;
        DesktopIcons::Shapes known;
        for (const DesktopIcons::Icon& icon : DesktopIcons::read(&known)) { // yeri, sonra üst hattı (yüzde)
            const QRect& r = icon.at;
            QString line = QStringLiteral("%1 %2 %3 %4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height());
            for (float v : icon.top)
                line += QStringLiteral(" %1").arg(v < 0 ? -1 : int(std::lround(v * 100)));
            f.write((line + QLatin1Char('\n')).toUtf8());
        }
        return 0;
    }
    if (const qsizetype i = args.indexOf(QStringLiteral("--snow-bench")); i >= 0 && i + 1 < args.size())
        return snowBench(args.at(i + 1));

    //   Gardi.exe --inbox-test cikti.txt   (Outlook ve Teams bildirimlerini yazar)
    if (const qsizetype i = args.indexOf(QStringLiteral("--inbox-test")); i >= 0 && i + 1 < args.size()) {
        QFile f(args.at(i + 1));
        QVector<Inbox::Note> notes;
        if (!f.open(QIODevice::WriteOnly | QIODevice::Text) || !Inbox::read(&notes))
            return 1;
        for (const Inbox::Note& n : notes)
            f.write(QStringLiteral("%1|%2|%3|%4%5\n").arg(n.app == Inbox::App::Mail ? QStringLiteral("mail") : QStringLiteral("teams"), n.who, n.text,
                                                         n.call ? QStringLiteral("arama") : QString(), n.meeting ? QStringLiteral("toplanti") : QString()).toUtf8());
        return 0;
    }
    //   Gardi.exe --reflex-test cikti.txt   (her huyun bir kez okuduğunu yazar)
    if (const qsizetype i = args.indexOf(QStringLiteral("--reflex-test")); i >= 0 && i + 1 < args.size()) {
        QFile f(args.at(i + 1));
        if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
            return 1;
        f.write(Reflexes::selfTest().toUtf8());
        return 0;
    }
    //   Gardi.exe --tidy-test klasor cikti.txt   (klasörü yaşa bakmadan toplar, geri alır, ikisini de yazar)
    if (const qsizetype i = args.indexOf(QStringLiteral("--tidy-test")); i >= 0 && i + 2 < args.size())
        return tidyTest(args.at(i + 1), args.at(i + 2));
    //   Gardi.exe --sort-test klasor tur|tarih|akraba|kopya cikti.txt   (klasörü o yolla düzenler, geri alır, hepsini yazar)
    if (const qsizetype i = args.indexOf(QStringLiteral("--sort-test")); i >= 0 && i + 3 < args.size())
        return sortTest(args.at(i + 1), args.at(i + 2), args.at(i + 3));
    //   Gardi.exe --trash-test cikti.txt [ms]   (derleme sunucusu için; trashTest'e bak)
    if (const qsizetype i = args.indexOf(QStringLiteral("--trash-test")); i >= 0 && i + 1 < args.size())
        return trashTest(args.at(i + 1), args.value(i + 2).toInt());
    //   Gardi.exe --usb-test cikti.txt saniye   (o sırada bir sürücü takılıp çıkarılır)
    if (const qsizetype i = args.indexOf(QStringLiteral("--usb-test")); i >= 0 && i + 2 < args.size())
        return usbTest(args.at(i + 1), args.at(i + 2).toInt());
    //   Gardi.exe --windows-test cikti.txt   (adı "Gardi deneme" ile başlayan pencereleri dizer, geri koyar)
    if (const qsizetype i = args.indexOf(QStringLiteral("--windows-test")); i >= 0 && i + 1 < args.size())
        return windowsTest(args.at(i + 1));
    //   Gardi.exe --night-test cikti.txt   (GARDI_GECE_DENEME=1 iken Windows'u koyuya çevirir, geri alır)
    if (const qsizetype i = args.indexOf(QStringLiteral("--night-test")); i >= 0 && i + 1 < args.size())
        return nightTest(args.at(i + 1));
    //   Gardi.exe --claude-connect | --claude-disconnect   (ikincisini kaldırma programı da çağırır)
    for (const bool on : {true, false})
        if (args.contains(on ? QStringLiteral("--claude-connect") : QStringLiteral("--claude-disconnect"))) {
            const QString exe = QCoreApplication::applicationDirPath() + QStringLiteral("/gardi-notify.exe");
            if (!on)
                Night::giveBack(); // kaldırılırken Windows koyu kalmasın
            return int(on ? ClaudeSetup::connect(exe) : ClaudeSetup::disconnect(exe));
        }

    if (!WinSys::acquireSingleInstance())
        return 0; // Gardi zaten çalışıyor

    Sound::init();
    //   Gardi.exe --sound-check cikti.txt   (bir ses çalar, ses çıkışının durumunu yazar)
    if (const qsizetype i = args.indexOf(QStringLiteral("--sound-check")); i >= 0 && i + 1 < args.size()) {
        const QString path = args.at(i + 1);
        Sound::play(Sound::Fx::Hi);
        QStringList lines{Sound::status()};
        QTimer::singleShot(400, [&lines] { lines << Sound::status(); });
        QTimer::singleShot(4500, [&lines, path] {
            lines << Sound::status();
            QFile f(path);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text))
                f.write(lines.join(QLatin1Char('\n')).toUtf8());
            QCoreApplication::quit();
        });
        return app.exec();
    }
    PetWindow pet;
    Bubble bubble;
    Brain brain(&pet, &bubble);

    ClaudeBridge bridge;
    // Claude Code kullanmayan biri bu özelliği hiç görmez. Önceden bağlamış olanda açık başlar; seçim yapılınca o geçerlidir.
    const auto connectClaude = [&](bool on) {
        if (on && !bridge.listen())
            qWarning("Claude köprüsü açılamadı: %s", qPrintable(ClaudeBridge::serverName()));
        if (!on)
            bridge.close();
        brain.setClaude(on);
    };
    const QString notifyExe = QCoreApplication::applicationDirPath() + QStringLiteral("/gardi-notify.exe");
    connectClaude(QSettings().value(QStringLiteral("claude/on"), ClaudeSetup::connected() || ClaudeBridge::everUsed()).toBool());
    QObject::connect(&bridge, &ClaudeBridge::eventReceived, &brain, &Brain::onClaudeEvent);
    QObject::connect(&bridge, &ClaudeBridge::askReceived, &brain, &Brain::onAsk);
    QObject::connect(&bridge, &ClaudeBridge::askGone, &brain, &Brain::onAskGone);
    QObject::connect(&brain, &Brain::askAnswered, &bridge, &ClaudeBridge::answer);

    // Sağ tık menüsünde yalnızca ayarlar var; komutlar Gardi'nin üstünde (Brain::openRing).
    QMenu menu;
    QAction* dismissA = menu.addAction(QStringLiteral("Bildirimi kapat"), &brain, &Brain::dismissAlerts);
    // Huyların buraya koydukları: "Bir klasörü düzenle…" ve geri alması, "Bilgisayar ekle…", fareyi geçirme. Tepsi menüsü aynı satırları gösterir, onun için
    // satırlar kalıcıdır, içleri açılırken tazelenir.
    QList<QAction*> fronts;
    for (int i = 0; i < 4; ++i)
        fronts << menu.addAction(QString(), &brain, [&brain, i] {
            if (const QList<Reflex::Action> all = brain.reflexes().front(); i < all.size() && all[i].enabled)
                all[i].run();
        });
    menu.addSeparator();

    QMenu* sound = menu.addMenu(QStringLiteral("Ses"));
    QAction* soundOn = sound->addAction(QStringLiteral("Sesler açık"));
    soundOn->setCheckable(true);
    QObject::connect(soundOn, &QAction::toggled, [](bool on) { Sound::setEnabled(on); });
    sound->addSeparator();
    auto* volGroup = new QActionGroup(&menu);
    const QString volNames[Sound::kVolumes] = {QStringLiteral("Kısık"), QStringLiteral("Normal"), QStringLiteral("Yüksek")};
    for (int v = 0; v < Sound::kVolumes; ++v) {
        QAction* a = sound->addAction(volNames[v]);
        a->setCheckable(true);
        a->setChecked(Sound::volume() == v);
        volGroup->addAction(a);
        QObject::connect(a, &QAction::triggered, [v] {
            Sound::setVolume(v);
            Sound::play(Sound::Fx::Chirp, 1, 1);
        });
    }

    // Birden çok karakter olunca görünür
    QMenu* characters = menu.addMenu(QStringLiteral("Karakter"));
    characters->menuAction()->setVisible(Character::all().size() > 1);
    auto* characterGroup = new QActionGroup(&menu);
    for (const Character* c : Character::all()) {
        QAction* a = characters->addAction(QIcon(Robot::renderIcon(32, *c)), c->name());
        a->setCheckable(true);
        a->setChecked(c == &brain.character());
        characterGroup->addAction(a);
    }

    QMenu* moods = menu.addMenu(QStringLiteral("Ruh hâli"));
    auto* moodGroup = new QActionGroup(&menu);
    for (int i = 0; i < int(Mood::Count); ++i) {
        const Mood m = Mood(i);
        QAction* a = moods->addAction(moodDef(m).label);
        a->setCheckable(true);
        moodGroup->addAction(a);
        QObject::connect(a, &QAction::triggered, &brain, [&brain, m] { brain.setBaseMood(m); });
    }

    QAction* breakA = menu.addAction(QStringLiteral("25/5 mola hatırlatıcısı"));
    breakA->setCheckable(true);
    breakA->setChecked(brain.pomodoro());
    QObject::connect(breakA, &QAction::toggled, &brain, &Brain::setPomodoro);

    QMenu* claudeMenu = menu.addMenu(QStringLiteral("Claude Code"));
    QAction* claudeA = claudeMenu->addAction(QStringLiteral("Claude beklerken haber ver"));
    claudeA->setCheckable(true);
    claudeA->setChecked(brain.claude());
    QAction* shakeA = claudeMenu->addAction(QStringLiteral("Claude beklerken penceresini salla"));
    shakeA->setCheckable(true);
    shakeA->setChecked(brain.shakeWindow());
    QObject::connect(shakeA, &QAction::toggled, &brain, &Brain::setShakeWindow);
    shakeA->setEnabled(brain.claude());
    // Açınca Claude Code'un ayar dosyasına kendini ekler, kapatınca çıkarır; dosyanın kalanına dokunmaz.
    QObject::connect(claudeA, &QAction::toggled, &brain, [&, connectClaude, shakeA, notifyExe](bool on) {
        using R = ClaudeSetup::Result;
        QSettings().setValue(QStringLiteral("claude/on"), on);
        connectClaude(on);
        shakeA->setEnabled(on);
        const bool can = QFile::exists(notifyExe);
        const R r = !on ? ClaudeSetup::disconnect() : can && (!ClaudeSetup::connected() || ClaudeSetup::stale()) ? ClaudeSetup::connect(notifyExe) : R::Nothing;
        if (r == R::Unreadable || r == R::Failed)
            brain.tell(QStringLiteral("Claude'un ayar dosyasını değiştiremedim, hiç dokunmadım. Elle bağlama adımları OKUBENI dosyasında 📄"), 7000);
        else if (on)
            brain.tell(r == R::Done ? QStringLiteral("Claude Code'a bağlandım! Ayarının yedeğini aldım. Yeni açtığın oturumlarda haber veririm 🔔")
                                    : QStringLiteral("Claude beklerken haber veririm 🔔"),
                6000);
        else if (r == R::Done)
            brain.tell(QStringLiteral("Claude Code'dan ayrıldım, ayarından satırlarımı sildim 👋"), 4000);
    });
    if (brain.claude() && QFile::exists(notifyExe) && ClaudeSetup::stale())
        ClaudeSetup::connect(notifyExe); // Gardi'nin klasörü taşınmış

    QMenu* inboxMenu = menu.addMenu(QStringLiteral("Mail ve mesajlar"));
    const std::pair<Inbox::App, QString> inboxes[] = {{Inbox::App::Mail, QStringLiteral("Outlook maillerini hatırlat")}, {Inbox::App::Teams, QStringLiteral("Teams mesajlarını hatırlat")}};
    for (const auto& [which, label] : inboxes) {
        QAction* a = inboxMenu->addAction(label);
        a->setCheckable(true);
        a->setChecked(brain.reminders(which));
        const Inbox::App app = which;
        QObject::connect(a, &QAction::toggled, &brain, [&brain, app](bool on) { brain.setReminders(app, on); });
    }
    inboxMenu->addSeparator();
    QAction* noteTextA = inboxMenu->addAction(QStringLiteral("Konusunu da göster"));
    noteTextA->setCheckable(true);
    noteTextA->setChecked(brain.noteText());
    QObject::connect(noteTextA, &QAction::toggled, &brain, &Brain::setNoteText);

    QMenu* habits = menu.addMenu(QStringLiteral("Kendiliğinden yaptıkları"));

    QMenu* newYear = menu.addMenu(QStringLiteral("Yılbaşı teması"));
    QAction* newYearA = newYear->addAction(QStringLiteral("Açık"));
    newYearA->setCheckable(true);
    newYearA->setChecked(brain.newYear());
    QAction* snowA = newYear->addAction(QStringLiteral("Kar yağsın"));
    snowA->setCheckable(true);
    snowA->setChecked(brain.snowing());
    QObject::connect(snowA, &QAction::toggled, &brain, &Brain::setSnowing);
    QMenu* weather = newYear->addMenu(QStringLiteral("Hava"));
    auto* weatherGroup = new QActionGroup(&menu);
    const std::pair<int, QString> skies[] = {{-1, QStringLiteral("Kendiliğinden değişsin")}, {int(Snow::Weather::Clear), QStringLiteral("Açık")},
                                             {int(Snow::Weather::Soft), QStringLiteral("Doğal kar")}, {int(Snow::Weather::Fairy), QStringLiteral("Masalsı kar")},
                                             {int(Snow::Weather::Storm), QStringLiteral("Tipi")}};
    for (const auto& [w, label] : skies) {
        QAction* a = weather->addAction(label);
        a->setCheckable(true);
        a->setChecked(brain.weather() == w);
        weatherGroup->addAction(a);
        const int value = w;
        QObject::connect(a, &QAction::triggered, &brain, [&brain, value] { brain.setWeather(value); });
    }
    QAction* decorA = newYear->addAction(QStringLiteral("Süsler (ışıklar, kurabiye ev, geri sayım)"));
    decorA->setCheckable(true);
    decorA->setChecked(brain.decor());
    QObject::connect(decorA, &QAction::toggled, &brain, &Brain::setDecor);
    QAction* santaA = newYear->addAction(QStringLiteral("Ara ara Noel Baba geçsin"));
    santaA->setCheckable(true);
    santaA->setChecked(brain.santaFlies());
    QObject::connect(santaA, &QAction::toggled, &brain, &Brain::setSantaFlies);
    newYear->addAction(QStringLiteral("Noel Baba'nın hediye klasörünü aç"), &brain, &Brain::openGiftFolder);
    newYear->addSeparator();
    auto* sideGroup = new QActionGroup(&menu);
    QAction* arrangeA = newYear->addAction(QStringLiteral("Süslerin yerini ayarla…"), &brain, &Brain::arrangeDecor);
    for (int side : {-1, 1}) {
        QAction* a = newYear->addAction(side < 0 ? QStringLiteral("Ağaç solda") : QStringLiteral("Ağaç sağda"));
        a->setCheckable(true);
        a->setChecked(brain.treeSide() == side);
        a->setData(side);
        sideGroup->addAction(a);
        QObject::connect(a, &QAction::triggered, &brain, [&brain, side] { brain.setTreeSide(side); });
    }

    QAction* autoA = menu.addAction(QStringLiteral("Kendi haline bırak"));
    autoA->setCheckable(true);
    autoA->setChecked(brain.autoMode());
    QObject::connect(autoA, &QAction::toggled, &brain, [&brain](bool on) { brain.setAutoMode(on); });

    QAction* startA = menu.addAction(QStringLiteral("Windows ile başlat"));
    startA->setCheckable(true);
    WinSys::repairStartup();
    startA->setChecked(WinSys::startupEnabled());
    QObject::connect(startA, &QAction::toggled, [](bool on) { WinSys::setStartupEnabled(on); });

    QMenu* dev = menu.addMenu(QStringLiteral("Deneme"));
    const QList<QAction*> claudeTries{
        dev->addAction(QStringLiteral("Claude çalışıyor (20 sn)"), &brain, &Brain::simulateWork),
        dev->addAction(QStringLiteral("Claude hata aldı"), &brain, [&brain] { brain.simulate(ClaudeEvent::Error); }),
        dev->addAction(QStringLiteral("Claude işini bitirdi"), &brain, [&brain] { brain.simulate(ClaudeEvent::Stop); }),
        dev->addAction(QStringLiteral("Claude izin istiyor"), &brain, [&brain] { brain.simulate(ClaudeEvent::Permission); }),
        dev->addAction(QStringLiteral("İzin kartı"), &brain, &Brain::simulateAsk),
        dev->addAction(QStringLiteral("Claude soru soruyor"), &brain, [&brain] { brain.simulate(ClaudeEvent::Question); })};
    QMenu* habitTries = dev->addMenu(QStringLiteral("Kendiliğinden yaptıkları"));
    // Menü kapanıp önceki pencere öne dönsün diye kısa bir gecikmeyle
    dev->addAction(QStringLiteral("Pencereyi salla"), &brain, [&brain] { QTimer::singleShot(600, &brain, &Brain::tryShake); });
    dev->addAction(QStringLiteral("Mola başlat"), &brain, &Brain::takeBreak);
    dev->addAction(QStringLiteral("Karı hemen biriktir"), &brain, &Brain::fillSnow);
    dev->addAction(QStringLiteral("Yeni yıl kutlaması"), &brain, &Brain::celebrate);
    dev->addAction(QStringLiteral("Noel Baba geçsin"), &brain, &Brain::callSanta);
    QAction* fastA = dev->addAction(QStringLiteral("Hızlı mod (uyarı 4 sn, mola 25 sn)"));
    fastA->setCheckable(true);
    fastA->setChecked(brain.fastMode());
    QObject::connect(fastA, &QAction::toggled, &brain, &Brain::setFastMode);
    dev->addSeparator();
    // Bütün sesleri sırayla çalar; sonunda iki saniye mırlar.
    dev->addAction(QStringLiteral("Bütün sesleri dinle"), &app, [soundOn] {
        soundOn->setChecked(true); // kapalıysa açar; menüdeki işaret de güncellenir
        int at = 0;
        for (int i = 0; i < int(Sound::Fx::Count); ++i) {
            QTimer::singleShot(at, [i] { Sound::play(Sound::Fx(i)); });
            at += int(Sound::render(Sound::Fx(i), 1, 8000).size() / 8.0) + 450;
        }
        QTimer::singleShot(at, [] { Sound::setPurr(1); });
        QTimer::singleShot(at + 2500, [] { Sound::setPurr(0); });
    });
    QMenu* one = dev->addMenu(QStringLiteral("Tek tek dinle"));
    for (int i = 0; i < int(Sound::Fx::Count); ++i)
        one->addAction(Sound::name(Sound::Fx(i)), &app, [i] { Sound::play(Sound::Fx(i)); });
    one->addAction(QStringLiteral("Mırlama"), &app, [] {
        Sound::setPurr(1);
        QTimer::singleShot(2500, [] { Sound::setPurr(0); });
    });

    menu.addSeparator();
    menu.addAction(QStringLiteral("Çıkış"), &app, &QCoreApplication::quit);

    // Tepsi menüsü: ona ulaşamadığında gerekenler, sonra aynı ayarlar
    QMenu trayMenu;
    trayMenu.addAction(QStringLiteral("Buraya çağır"), &pet, &PetWindow::recall);
    QAction* quietA = trayMenu.addAction(QStringLiteral("Bir saat sessiz kal"));
    quietA->setCheckable(true);
    QObject::connect(quietA, &QAction::triggered, &brain, [&brain](bool on) { brain.setQuiet(on); });
    trayMenu.addSeparator();
    trayMenu.addActions(menu.actions());

    // Durum düğmelerden de değişebilir; işaretler açılırken tazelenir
    auto refresh = [&] {
        const bool known = brain.claude() || ClaudeSetup::installed(); // Claude Code yoksa menüde de adı geçmez
        claudeMenu->menuAction()->setVisible(known);
        for (QAction* a : claudeTries)
            a->setVisible(known);
        const QList<Reflex::Action> front = brain.reflexes().front();
        for (int i = 0; i < int(fronts.size()); ++i) {
            fronts[i]->setVisible(i < front.size() && (i == 0 || front[i].enabled)); // geri alınacak bir şey yoksa kalabalık etmez
            if (i < front.size()) {
                fronts[i]->setText(front[i].label);
                fronts[i]->setEnabled(front[i].enabled);
            }
        }
        brain.reflexes().fillMenu(*habits);
        habits->menuAction()->setVisible(!habits->isEmpty());
        brain.reflexes().fillTrials(*habitTries);
        habitTries->menuAction()->setVisible(!habitTries->isEmpty());
        arrangeA->setEnabled(brain.newYear());
        for (QAction* a : sideGroup->actions())
            a->setChecked(a->data().toInt() == brain.treeSide()); // sürükleyince köşe değişmiş olabilir
        brain.closeRing();
        dismissA->setVisible(brain.hasAlerts());
        soundOn->setChecked(Sound::enabled());
        moodGroup->actions().at(int(brain.baseMood()))->setChecked(true);
        quietA->setChecked(brain.quiet());
    };
    refresh();
    QObject::connect(&menu, &QMenu::aboutToShow, &brain, refresh);
    QObject::connect(&trayMenu, &QMenu::aboutToShow, &brain, refresh);

    auto trayIcon = [&brain] { return QIcon(Robot::renderIcon(64, brain.character(), brain.newYear())); };
    QSystemTrayIcon tray(trayIcon());
    for (qsizetype i = 0; i < characterGroup->actions().size(); ++i) {
        const Character* c = Character::all()[size_t(i)];
        QObject::connect(characterGroup->actions().at(i), &QAction::triggered, &brain, [&, c] {
            brain.setCharacter(*c);
            tray.setIcon(trayIcon());
        });
    }
    QObject::connect(newYearA, &QAction::toggled, &brain, [&](bool on) {
        brain.setNewYear(on);
        tray.setIcon(trayIcon());
    });
    tray.setToolTip(QStringLiteral("Gardi"));
    tray.setContextMenu(&trayMenu);
    tray.show();
    QObject::connect(&tray, &QSystemTrayIcon::activated, &pet, [&pet](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::DoubleClick)
            pet.recall();
    });
    QObject::connect(&pet, &PetWindow::menuRequested, &menu, [&menu](const QPoint& pos) { menu.popup(pos); });
    QObject::connect(&brain.playground(), &Playground::menuRequested, &menu, [&menu](const QPoint& pos) { menu.popup(pos); });

    if (!args.contains(QStringLiteral("--hide-test")) && args.filter(QStringLiteral("-demo")).isEmpty())
        brain.hatch(); // son kullanılan karakter yumurtasından çıkar
    pet.show();

    // Geliştirici aracı: verilen noktadan bırakıp birkaç saniye sonra pencerenin arkasına saklanır.
    //   Gardi.exe --hide-test 1000 300
    if (const qsizetype i = args.indexOf(QStringLiteral("--hide-test")); i >= 0 && i + 2 < args.size()) {
        const QPointF from(args.at(i + 1).toDouble(), args.at(i + 2).toDouble());
        brain.setAutoMode(false, false);
        QTimer::singleShot(800, &pet, [&pet, from] { pet.place(from, {}); });
        QTimer::singleShot(3500, &pet, [&pet] { pet.hideBehind(); });
    }
    //   Gardi.exe --bed-demo   (hemen yatağa gider; ayar kaydedilmez)
    if (args.contains(QStringLiteral("--bed-demo"))) {
        brain.setAutoMode(false, false);
        QTimer::singleShot(1200, &brain, [&brain] { brain.setBaseMood(Mood::Asleep, false); });
    }
    //   Gardi.exe --chase-demo   (kovalamacayı hemen başlatır)
    if (args.contains(QStringLiteral("--chase-demo"))) {
        brain.setAutoMode(false, false);
        QTimer::singleShot(1500, &brain, &Brain::chase);
    }
    //   Gardi.exe --wordle-demo 7   (balonu görmek için)
    if (const qsizetype i = args.indexOf(QStringLiteral("--wordle-demo")); i >= 0 && i + 1 < args.size())
        QTimer::singleShot(1500, &brain, [&brain, n = args.at(i + 1).toInt()] { brain.wordle(n); });
    return app.exec();
}
