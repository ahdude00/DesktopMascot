#pragma once

#include "AudioWatch.h"

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>
#include <memory>
#include <optional>
#include <vector>

// Dinlenenlerden çıkarılan kararlar: müzik mi, vuruşu nerede, kim duraklatılmalı, toplantı var mı. Windows, pencere
// ya da saat bilmezler; zaman okunanların içindedir. Şüphede kalan hep "hayır" der.
namespace Audio {

constexpr double kAudible = .004; // bunun altı sessizlik (-48 dB)

struct Player { // o an çalan müzik
    QString program;
    double peak = 0;
};
// Kesinlikle müzik çalan program. Tarayıcıda müzikle video ayrılamaz: hiç sayılmaz. Film de açan çalarlar (VLC, Medya
// Yürütücü) ancak Windows "müzik" diyorsa sayılır.
std::optional<Player> musicPlayer(const Now& n);

bool mayCommand(const Now& n, const QString& app, bool play); // o kimlikte tek çalar var ve durumu uygun

} // namespace Audio

// Ses yüksekliğinden basit vuruş kestirimi: yükselişlerin kendine benzerliğinden tempo, katlanmasından faz.
class Beat {
public:
    void feed(double t, double level);
    void clear() { *this = Beat{}; }
    double count(double t); // o ana dek kaç vuruş; hep ilerler, tam sayılar vuruşun üstüne düşer
    double period() const { return m_period; }
    double sure() const { return m_sure; } // 0 hiç .. 1 metronom
    double heard() const { return m_all.empty() ? 0 : m_all.back().t - m_all.front().t; } // elindeki kayıt, saniye
    bool speech() const; // müzikten çok konuşmaya benziyor: sık sık susuyor

private:
    struct Point {
        double t, level, rise;
    };
    void analyze();

    std::vector<Point> m_all;
    double m_avg = 0, m_next = 0, m_period = .5, m_sure = 0;
    double m_other = 0;
    int m_votes = 0;
    double m_phase = 0; // vuruşun olduğu bir an
    bool m_known = false;
    double m_count = 0, m_countT = -1;
};

// Bir süredir müzik çalıyor mu, üstüne başka ses biniyor mu
class Listener {
public:
    void feed(const Audio::Now& n);
    void clear() { *this = Listener{}; }
    double secs() const { return m_secs; }        // müziğin süresi; kısa sessizlikler bölmez
    bool alone() const { return m_other < 1; }    // başka programın sesi (video, görüşme) yok
    double peak() const { return m_peak; }        // son okunan yüksekliği
    double silence() const { return m_gap; }      // kaç saniyedir duyulmuyor

private:
    double m_t = -1, m_secs = 0, m_gap = 0, m_other = 0, m_peak = 0;
    QString m_program;
};

// Video sesi başlayınca müziği duraklatıp sonra yalnızca kendi durdurduğunu sürdürme kararı. Oyun, sohbet gibi başka
// programların sesi ne durdurur ne de sürdürmeyi geciktirir.
class Pauser {
public:
    enum class Do { Nothing, Pause, Resume };
    void feed(const Audio::Now& n);
    void clear();
    // blocked: şu an sürdürmek yersiz (tam ekran, sessiz, başında değilsin); uzun sürerse tümden vazgeçilir
    Do wants(bool blocked);
    QString app() const { return m_app; }
    void sent();             // komut yollandı
    void done(bool ok);      // cevabı geldi
    bool holding() const { return m_st == St::Held || m_st == St::Pausing || m_st == St::Resuming; }
    double rate() const { return m_near || holding() ? .2 : 2; } // yükseklikler ne sıklıkta okunsun
    // Müziği elle geri açıp birlikte dinlediğin programların özetleri; huy bunları saklar
    QStringList ignored;
    bool ignoredChanged = false;

private:
    enum class St { Idle, Pausing, Held, Resuming };
    void drop(bool byUser);

    St m_st = St::Idle;
    double m_t = -1, m_since = 0;            // bu duruma ne zaman geçti
    double m_loud = 0, m_open = 0, m_still = 0, m_dim = 0, m_late = 0, m_lateT = -1, m_offT = 0;
    double m_rest = 0;                       // kullanıcı karıştı ya da olmadı: ötekiler bu kadar susana dek karışma
    double m_at = -1;                        // durduğu yer; kayarsa kullanıcı dokunmuştur
    bool m_near = false, m_mic = false, m_settled = false;
    QString m_app, m_other;                  // çaların kimliği; duraklatmaya yol açan program
    QString m_suspect;                       // müziği elle geri açtın: bu programla birlikte mi dinleyeceksin?
    double m_both = 0;                       // ne kadar birlikte çaldılar
};

// Mikrofon bir süredir kullanımda mı (toplantı). Hep mikrofon tutan programlar sayılmaz.
class Meeting {
public:
    static constexpr double kStart = 10, kEnd = 8, kLong = 4 * 3600;
    void feed(const Audio::Now& n);
    void clear();
    bool on() const { return m_on; }
    // Dört saatten uzun süre mikrofon tuttuğu görülenlerin özetleri; huy bunları saklar
    QStringList always;
    bool alwaysChanged = false;

private:
    struct Use {
        double from = 0, seen = -1;
        double gone = 0; // kaç saniyedir listede yok
    };
    double m_t = -1;
    bool m_on = false;
    QHash<QString, Use> m_uses;
};
