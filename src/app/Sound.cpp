#include "Sound.h"
#include "Util.h"

#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QElapsedTimer>
#include <QFile>
#include <QIODevice>
#include <QMediaDevices>
#include <QSettings>
#include <QTimer>
#include <QtEndian>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>

namespace Sound {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTau = 2 * kPi;

// ---------------------------------------------------------------- sentezleyici

enum class Timbre { Pure, Soft, Robo, Buzz };

// Temel frekansın fazı ph olan dalga; üst harmonikler Nyquist'i aşmaz.
double wave(Timbre tb, double ph, double f, double nyq)
{
    switch (tb) {
    case Timbre::Pure:
        return std::sin(ph);
    case Timbre::Soft:
        return (std::sin(ph) + .25 * std::sin(2 * ph) + .08 * std::sin(3 * ph)) / 1.2;
    case Timbre::Robo: {
        const double w[] = {1, .5, .33, .2, .12};
        double s = 0;
        for (int k = 1; k <= 5 && k * f < nyq; ++k)
            s += w[k - 1] * std::sin(k * ph);
        return s / 1.7;
    }
    case Timbre::Buzz: {
        double s = 0;
        for (int k = 1; k <= 11 && k * f < nyq; k += 2)
            s += std::sin(k * ph) / k;
        return s / 1.1;
    }
    }
    return 0;
}

using Curve = std::function<double(double)>; // u (0..1) -> değer

Curve flat(double f) { return [f](double) { return f; }; }
Curve glide(double a, double b) { return [a, b](double u) { return a * std::pow(b / a, u); }; }
// Noktalar arasında üstel geçiş: {{0, a}, {.3, b}, {1, c}}
Curve path(std::vector<std::pair<double, double>> pts)
{
    return [pts](double u) {
        for (size_t i = 1; i < pts.size(); ++i) {
            if (u <= pts[i].first || i + 1 == pts.size()) {
                const auto& [u0, a] = pts[i - 1];
                const auto& [u1, b] = pts[i];
                const double k = clampd((u - u0) / std::max(1e-9, u1 - u0), 0, 1);
                return a * std::pow(b / a, k);
            }
        }
        return pts.back().second;
    };
}

struct Buf {
    std::vector<float> s;
    double rate;
    explicit Buf(int r) : rate(r) {}
    float& at(int i)
    {
        if (i >= int(s.size()))
            s.resize(size_t(i) + 1, 0.f);
        return s[size_t(i)];
    }
};

struct Note {
    double t0 = 0, dur = .1;
    Curve f;
    double amp = .5;
    Timbre tb = Timbre::Soft;
    double att = .008, rel = .03;
    double vibHz = 0, vib = 0; // titreşim hızı ve derinliği (frekans oranı)
    Curve env;                 // isteğe bağlı ek genlik eğrisi
};

double adsr(double t, double dur, double att, double rel)
{
    double a = 1;
    if (t < att)
        a = t / att;
    if (t > dur - rel)
        a = std::min(a, std::max(0.0, (dur - t) / rel));
    return a * a * (3 - 2 * a); // yumuşak kenar
}

void add(Buf& b, const Note& n)
{
    const int i0 = int(n.t0 * b.rate), cnt = int(n.dur * b.rate);
    const double nyq = b.rate * .45;
    double ph = 0;
    for (int i = 0; i < cnt; ++i) {
        const double t = i / b.rate, u = t / n.dur;
        double f = n.f(u);
        if (n.vib > 0)
            f *= 1 + n.vib * std::sin(kTau * n.vibHz * t);
        ph += kTau * f / b.rate;
        double a = n.amp * adsr(t, n.dur, n.att, n.rel);
        if (n.env)
            a *= n.env(u);
        b.at(i0 + i) += float(a * wave(n.tb, ph, f, nyq));
    }
}

// Beyaz gürültü, iki kutuplu alçak geçiren süzgeçle; high = true ise yüksek geçiren.
struct Noise {
    quint32 seed = 0x9E3779B9u ^ quint32(rnd01() * 4e9);
    double y1 = 0, y2 = 0;
    double white()
    {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 8) / double(1 << 24) * 2 - 1;
    }
    double next(double a, bool high)
    {
        const double x = white();
        y1 += a * (x - y1);
        y2 += a * (y1 - y2);
        return high ? x - y2 : y2 * 1.8;
    }
};

void noise(Buf& b, double t0, double dur, double amp, double cutHz, bool high = false, Curve env = {})
{
    Noise nz;
    const double a = 1 - std::exp(-kTau * cutHz / b.rate);
    const int i0 = int(t0 * b.rate), cnt = int(dur * b.rate);
    for (int i = 0; i < cnt; ++i) {
        const double t = i / b.rate, u = t / dur;
        double g = amp * adsr(t, dur, .02, .05);
        if (env)
            g *= env(u);
        b.at(i0 + i) += float(g * nz.next(a, high));
    }
}

// FM zil: parlak başlar, yumuşayarak söner.
void bell(Buf& b, double t0, double f, double amp, double decay)
{
    const int i0 = int(t0 * b.rate), cnt = int(decay * 4 * b.rate);
    for (int i = 0; i < cnt; ++i) {
        const double t = i / b.rate;
        const double idx = 2.4 * std::exp(-t / (decay * .5));
        const double s = std::sin(kTau * f * t + idx * std::sin(kTau * f * 1.4 * t));
        b.at(i0 + i) += float(amp * std::min(1.0, t / .004) * std::exp(-t / decay) * s);
    }
}

void normalize(Buf& b, double peak)
{
    float m = 0;
    for (float v : b.s)
        m = std::max(m, std::abs(v));
    if (m < 1e-6f)
        return;
    const float k = float(peak / m);
    for (float& v : b.s)
        v *= k;
}

// ---------------------------------------------------------------- sesler

void talk(Buf& b, double p)
{
    double t = 0;
    const int n = 3 + int(rnd01() * 5);
    for (int i = 0; i < n; ++i) {
        const double dur = rnd(.045, .11), f0 = rnd(650, 1500) * p;
        Note s{t, dur, glide(f0, f0 * rnd(.65, 1.55)), rnd(.35, .55), rnd01() < .7 ? Timbre::Pure : Timbre::Soft, .006, .02};
        if (rnd01() < .3) {
            s.vibHz = rnd(16, 28);
            s.vib = rnd(.05, .12);
        }
        add(b, s);
        t += dur + rnd(.012, .045);
    }
}

void laugh(Buf& b, double p)
{
    const int n = 5 + int(rnd01() * 3);
    double f = rnd(620, 760) * p, t = 0;
    for (int i = 0; i < n; ++i) {
        const bool last = i == n - 1;
        const double dur = last ? .2 : rnd(.07, .085);
        add(b, {t, dur, glide(f * 1.04, f * (last ? .62 : .8)), .55, Timbre::Robo, .005, last ? .1 : .025});
        noise(b, t, dur, .05, 2800);
        t += dur + rnd(.04, .055);
        f *= rnd(.94, .98);
    }
}

void giggle(Buf& b, double p)
{
    const int n = 3 + int(rnd01() * 2);
    double f = rnd(1050, 1250) * p, t = 0;
    for (int i = 0; i < n; ++i) {
        const double dur = rnd(.045, .06);
        add(b, {t, dur, path({{0, f}, {.3, f * 1.12}, {1, f * .85}}), .5, Timbre::Soft, .004, .02});
        t += dur + rnd(.035, .05);
        f *= rnd(.95, 1.02);
    }
}

void cry(Buf& b, double p)
{
    // "Uuuu… hı-hı… uuuuu" ve burun çekme
    add(b, {0, .55, glide(760 * p, 560 * p), .5, Timbre::Soft, .05, .12, 6.5, .035});
    add(b, {.62, .09, glide(640 * p, 590 * p), .45, Timbre::Soft, .01, .03});
    add(b, {.75, .09, glide(620 * p, 570 * p), .45, Timbre::Soft, .01, .03});
    add(b, {.9, .85, glide(700 * p, 380 * p), .5, Timbre::Soft, .05, .25, 6, .05});
    noise(b, 1.88, .16, .35, 2200, true, [](double u) { return u; });
    noise(b, 2.12, .11, .3, 2400, true, [](double u) { return u; });
}

void oh(Buf& b, double p)
{
    add(b, {0, .2, glide(480 * p, 1080 * p), .55, Timbre::Soft, .01, .06});
}

void dizzy(Buf& b, double p)
{
    const double dur = 1.2;
    add(b, {0, dur, [p, dur](double u) { return (760 - 380 * u) * p * (1 + .22 * std::sin(kTau * 5.5 * u * dur)); }, .5,
            Timbre::Pure, .02, .2, 0, 0, [](double u) { return 1 - .5 * u; }});
}

void grumble(Buf& b, double p)
{
    const double starts[] = {0, .2, .4}, durs[] = {.14, .14, .32};
    for (int i = 0; i < 3; ++i) {
        const double f = (200 - i * 14) * p;
        add(b, {starts[i], durs[i], glide(f, f * .88), .5, Timbre::Buzz, .01, .05, 0, 0,
                [](double u) { return .65 + .35 * std::sin(kTau * 6 * u); }});
    }
}

void aww(Buf& b, double p)
{
    add(b, {0, .65, path({{0, 650 * p}, {.35, 1050 * p}, {1, 880 * p}}), .5, Timbre::Soft, .03, .15, 5.5, .02});
    bell(b, .48, 2637 * p, .12, .18);
    bell(b, .6, 3136 * p, .1, .2);
}

void yawn(Buf& b, double p)
{
    add(b, {0, 1.3, path({{0, 420 * p}, {.3, 760 * p}, {.6, 700 * p}, {1, 260 * p}}), .45, Timbre::Soft, .12, .3});
    noise(b, 0, 1.3, .18, 1500, false, [](double u) { return std::sin(kPi * u); });
    add(b, {1.38, .1, flat(330 * p), .3, Timbre::Soft, .01, .04});
    add(b, {1.52, .12, flat(300 * p), .3, Timbre::Soft, .01, .05});
}

void chirp(Buf& b, double p)
{
    add(b, {0, .07, glide(900 * p, 1500 * p), .5, Timbre::Pure, .004, .02});
    add(b, {.11, .09, glide(1150 * p, 1900 * p), .5, Timbre::Pure, .004, .03});
}

void hmm(Buf& b, double p)
{
    add(b, {0, .32, glide(330 * p, 360 * p), .45, Timbre::Robo, .03, .05});
    add(b, {.36, .18, glide(380 * p, 780 * p), .45, Timbre::Soft, .01, .05});
}

void sigh(Buf& b, double p)
{
    noise(b, 0, .75, .3, 1200, false, [](double u) { return std::sin(kPi * u); });
    add(b, {.05, .6, glide(520 * p, 330 * p), .25, Timbre::Soft, .08, .2});
}

void hi(Buf& b, double p)
{
    add(b, {0, .08, flat(880 * p), .5, Timbre::Pure, .004, .02});
    add(b, {.11, .14, glide(1250 * p, 1400 * p), .5, Timbre::Pure, .004, .05, 9, .03});
}

void boing(Buf& b, double p)
{
    add(b, {0, .32, [p](double u) { return (250 + 520 * u) * p; }, .5, Timbre::Pure, .004, .1, 22, .12,
            [](double u) { return 1 - .6 * u; }});
}

void bop(Buf& b, double p)
{
    add(b, {0, .1, glide(260 * p, 110 * p), .6, Timbre::Soft, .002, .05});
    noise(b, 0, .02, .25, 4000);
}

void bonk(Buf& b, double p)
{
    bell(b, 0, 420 * p, .5, .12);
    bell(b, 0, 1130 * p, .2, .06);
    add(b, {0, .14, glide(240 * p, 90 * p), .5, Timbre::Soft, .002, .06});
    noise(b, 0, .03, .3, 5000);
}

void alert(Buf& b, double p)
{
    bell(b, 0, 1318.5 * p, .5, .35);
    bell(b, .22, 1046.5 * p, .5, .45);
    add(b, {.62, .14, glide(900 * p, 1450 * p), .35, Timbre::Pure, .005, .04});
}

void done(Buf& b, double p)
{
    bell(b, 0, 1046.5 * p, .45, .3);
    bell(b, .12, 1318.5 * p, .45, .3);
    bell(b, .24, 1568 * p, .5, .5);
}

void nag(Buf& b, double p)
{
    for (int i = 0; i < 3; ++i) {
        add(b, {i * .13, .07, flat(1568 * p), .5, Timbre::Pure, .003, .015});
        add(b, {i * .13, .07, flat(784 * p), .2, Timbre::Buzz, .003, .015});
    }
}

void snore(Buf& b, double p)
{
    // İçe çekiş: tırıl tırıl titreyen hırıltı; dışarı veriş: hafif ıslık ve "pfff"
    add(b, {0, 1.2, glide(88 * p, 96 * p), .45, Timbre::Buzz, .3, .25, 0, 0,
            [](double u) { return std::sin(kPi * u) * (.35 + .65 * std::abs(std::sin(kTau * 14 * u))); }});
    noise(b, 0, 1.2, .28, 700, false, [](double u) { return std::sin(kPi * u); });
    add(b, {1.45, .9, path({{0, 700 * p}, {.4, 1100 * p}, {1, 900 * p}}), .1, Timbre::Pure, .15, .3});
    noise(b, 1.45, .9, .22, 2000, false, [](double u) { return std::sin(kPi * u); });
}

void twinkle(Buf& b, double p)
{
    const double notes[] = {1046.5, 1174.7, 1318.5, 1568, 1760};
    for (int i = 0; i < 5; ++i)
        bell(b, i * .11, notes[i] * p, .3, .4);
}

void tada(Buf& b, double p)
{
    const double notes[] = {523.3, 659.3, 784, 1046.5};
    for (int i = 0; i < 4; ++i) {
        const bool last = i == 3;
        add(b, {i * .08, last ? .3 : .07, flat(notes[i] * p), .45, Timbre::Soft, .004, last ? .15 : .02, last ? 6.0 : 0.0,
                last ? .02 : 0.0});
    }
}

void whee(Buf& b, double p)
{
    add(b, {0, .75, path({{0, 380 * p}, {.6, 1500 * p}, {1, 1400 * p}}), .5, Timbre::Pure, .02, .2, 7, .025});
}

void kick(Buf& b, double p)
{
    add(b, {0, .06, glide(180 * p, 70 * p), .7, Timbre::Soft, .001, .03});
    noise(b, 0, .035, .45, 3500);
}

void goal(Buf& b, double p)
{
    // Hakem düdüğü (titreşimli yüksek ton), arkasından kabaran tezahürat ve "gooool"
    add(b, {0, .32, flat(2900 * p), .3, Timbre::Pure, .01, .04, 38, .03});
    noise(b, .3, 1.8, .4, 1800, false, [](double u) { return std::sin(kPi * std::min(1.0, u * 1.6)) * (.8 + .2 * std::sin(u * 40)); });
    add(b, {.4, 1.3, path({{0, 330 * p}, {.15, 520 * p}, {.85, 500 * p}, {1, 380 * p}}), .45, Timbre::Robo, .05, .3, 5.5, .03});
}

void pop(Buf& b, double p)
{
    add(b, {0, .07, glide(500 * p, 1300 * p), .55, Timbre::Pure, .002, .03});
    noise(b, 0, .025, .2, 6000, true);
}

void sprout(Buf& b, double p)
{
    add(b, {0, .22, glide(300 * p, 900 * p), .45, Timbre::Soft, .01, .06, 14, .04});
    bell(b, .16, 1760 * p, .15, .15);
}

void slurp(Buf& b, double p)
{
    // Pipetten çekiş: titreşen hırıltılı gürültü, sonunda "ahh"
    noise(b, 0, .45, .45, 2500, false, [](double u) { return .5 + .5 * std::sin(kTau * 9 * u * .45); });
    add(b, {.08, .35, glide(900 * p, 1200 * p), .12, Timbre::Pure, .02, .05, 30, .1});
    add(b, {.6, .4, glide(520 * p, 360 * p), .35, Timbre::Soft, .05, .2});
}

void waves(Buf& b, double p)
{
    // Kıyıya vuran dalga: kabarıp çekilen yumuşak gürültü, köpük hışırtısı
    noise(b, 0, 2.6, .5, 500 * p, false, [](double u) { return std::pow(std::sin(kPi * u), 2); });
    noise(b, .7, 1.6, .25, 3000, true, [](double u) { return std::sin(kPi * u) * (1 - u * .5); });
}

void gull(Buf& b, double p)
{
    for (int i = 0; i < 3; ++i)
        add(b, {i * .2, .16, path({{0, 1300 * p}, {.3, 1700 * p}, {1, 1100 * p}}), .45 - i * .08, Timbre::Robo, .01, .06, 25, .05});
}

void roar(Buf& b, double p)
{
    // Kabaran tribün uğultusu; içinde ritmik alkış ve tezahürat ("o-le") dalgaları
    noise(b, 0, 2.8, .55, 1400 * p, false, [](double u) { return std::min(1.0, u * 1.8) * (u > .85 ? (1 - u) / .15 : 1); });
    for (int i = 0; i < 9; ++i)
        noise(b, .35 + i * .26, .06, .35 + i * .03, 5000, true);
    add(b, {.5, 2.0, path({{0, 300 * p}, {.25, 400 * p}, {.5, 330 * p}, {.75, 440 * p}, {1, 360 * p}}), .2, Timbre::Robo, .2, .4, 5,
            .03, [](double u) { return std::min(1.0, u * 2); }});
}

void whoosh(Buf& b, double p)
{
    // Yaklaşıp uzaklaşan rüzgâr: kabarıp sönen gürültü, içinde hafif bir ıslık
    noise(b, 0, 1.1, .6, 900 * p, false, [](double u) { return std::pow(std::sin(kPi * u), 1.5); });
    noise(b, .1, .9, .2, 3500, true, [](double u) { return std::sin(kPi * u); });
    add(b, {.15, .8, path({{0, 700 * p}, {.5, 1100 * p}, {1, 600 * p}}), .06, Timbre::Pure, .2, .3});
}

void crunch(Buf& b, double p)
{
    for (int i = 0; i < 3; ++i) {
        const double t = i * rnd(.05, .065);
        noise(b, t, .045, .5 - i * .1, 2600 * p, i % 2 == 1, [](double u) { return std::pow(1 - u, 2); });
        add(b, {t, .04, glide(230 * p, 120 * p), .22, Timbre::Buzz, .002, .02});
    }
}

void burp(Buf& b, double p)
{
    // Kalın başlar, baloncuklu titreyerek yükselip alçalır; sonunda küçük, memnun bir "ah"
    const Curve bubbles = [](double u) { return std::sin(kPi * std::pow(u, .6)) * (.35 + .65 * std::abs(std::sin(kPi * 13 * (u + .25 * u * u)))); };
    const Curve tune = path({{0, 105 * p}, {.25, 175 * p}, {.6, 150 * p}, {1, 82 * p}});
    add(b, {0, .62, tune, .5, Timbre::Buzz, .015, .12, 27, .1, bubbles});
    add(b, {0, .62, [tune](double u) { return tune(u) * 2.6; }, .16, Timbre::Robo, .02, .15, 27, .08, bubbles});
    noise(b, 0, .6, .22, 900 * p, false, bubbles);
    add(b, {.74, .22, glide(560 * p, 400 * p), .16, Timbre::Soft, .03, .12});
}

void sniff(Buf& b, double p)
{
    for (int i = 0; i < 2; ++i) {
        noise(b, i * .16, .11, .45, 2300 * p, true, [](double u) { return .25 + .75 * u; });
        add(b, {i * .16, .1, glide(620 * p, 980 * p), .07, Timbre::Pure, .02, .02});
    }
}

void sneeze(Buf& b, double p)
{
    noise(b, 0, .3, .16, 2200 * p, true, [](double u) { return u; }); // içine çeker
    add(b, {0, .3, glide(430 * p, 820 * p), .28, Timbre::Soft, .05, .03});
    noise(b, .4, .3, .75, 4200 * p, true, [](double u) { return std::pow(1 - u, 1.6); }); // hap-şu!
    add(b, {.38, .1, glide(980 * p, 640 * p), .5, Timbre::Robo, .003, .04});
    add(b, {.47, .26, glide(700 * p, 330 * p), .38, Timbre::Soft, .01, .16});
}

struct FxDef {
    const char* name;
    void (*make)(Buf&, double);
    double gain;     // birbirine göre ses düzeyi
    int cooldownMs;  // aynı ses en erken bu kadar sonra tekrar çalar
};

const std::array<FxDef, size_t(Fx::Count)>& defs()
{
    // Sıra Fx enum'u ile aynı olmalı.
    static const std::array<FxDef, size_t(Fx::Count)> d = {{
        {"Konuşma", talk, .5, 250},
        {"Kahkaha", laugh, .8, 1200},
        {"Kıkırdama", giggle, .65, 500},
        {"Ağlama", cry, .65, 4000},
        {"Şaşırma", oh, .65, 1500},
        {"Baş dönmesi", dizzy, .55, 3000},
        {"Homurtu", grumble, .7, 2500},
        {"Sevgi", aww, .65, 2500},
        {"Esneme", yawn, .55, 8000},
        {"Cıvıltı", chirp, .55, 3000},
        {"Merak", hmm, .6, 3000},
        {"İç çekme", sigh, .5, 5000},
        {"Selam", hi, .55, 1500},
        {"Zıplama", boing, .35, 250},
        {"İniş", bop, .35, 200},
        {"Sert iniş", bonk, .55, 800},
        {"Claude bekliyor", alert, .75, 800},
        {"Claude bitirdi", done, .75, 800},
        {"Israr", nag, .7, 1000},
        {"Horlama", snore, .35, 3000},
        {"Rüya", twinkle, .35, 3000},
        {"Teşekkürler", tada, .65, 1500},
        {"Vııı", whee, .55, 1500},
        {"Vuruş", kick, .45, 120},
        {"Gol", goal, .6, 3000},
        {"Çiçek koparma", pop, .45, 150},
        {"Çiçek açma", sprout, .3, 250},
        {"Yudum", slurp, .45, 2000},
        {"Dalga", waves, .22, 5000},
        {"Martı", gull, .3, 8000},
        {"Tribün", roar, .6, 3000},
        {"Rüzgâr", whoosh, .4, 1500},
        {"Kıtırtı", crunch, .4, 90},
        {"Geğirme", burp, .7, 1500},
        {"Koklama", sniff, .4, 250},
        {"Hapşırma", sneeze, .6, 1500},
    }};
    return d;
}

const double kMaster[kVolumes] = {.25, .55, .9};

// ---------------------------------------------------------------- karıştırıcı ve çıkış

// QAudioSink'in çektiği akış: çalan sesleri ve mırlamayı toplar, çıkış biçimine yazar.
class Mixer : public QIODevice {
public:
    struct Voice {
        std::vector<float> s;
        size_t pos = 0;
        float gain = 1;
    };

    QAudioFormat fmt;
    std::vector<Voice> voices;
    double master = .55;
    double purrTarget = 0, purrLevel = 0;
    qint64 silentFrames = 0; // art arda kaç örnek boyunca hiçbir şey çalmadı
    std::mutex mtx;          // çıkış başka bir iş parçacığından çekerse diye

    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override { return fmt.bytesForDuration(100000) + QIODevice::bytesAvailable(); }

protected:
    qint64 writeData(const char*, qint64) override { return -1; }
    qint64 readData(char* data, qint64 maxlen) override
    {
        std::lock_guard<std::mutex> lock(mtx);
        const int bpf = fmt.bytesPerFrame(), ch = fmt.channelCount();
        if (bpf <= 0)
            return 0;
        const qint64 frames = maxlen / bpf;
        const double rate = fmt.sampleRate();
        const double kPurr = 1 - std::exp(-1 / (rate * .15));
        const double aNoise = 1 - std::exp(-kTau * 700 / rate);
        for (qint64 i = 0; i < frames; ++i) {
            double v = 0;
            for (Voice& vc : voices)
                if (vc.pos < vc.s.size())
                    v += vc.s[vc.pos++] * vc.gain;
            purrLevel += (purrTarget - purrLevel) * kPurr;
            if (purrLevel > 1e-4) {
                // Mırlama: kalın, harmonikleri bol bir ton saniyede 24 kez "tırıl tırıl" açılıp kapanır,
                // nefes alıp verir gibi yavaşça kabarır. Dizüstü hoparlörde duyulsun diye çok pes değil.
                m_purrT += 1 / rate;
                const double breath = .7 + .3 * std::sin(kTau * .5 * m_purrT);
                double am = .5 + .5 * std::sin(kTau * 24 * m_purrT);
                am *= am;
                m_purrPh += kTau * 105 * (1 + .04 * std::sin(kTau * .5 * m_purrT)) / rate;
                const double tone = wave(Timbre::Robo, m_purrPh, 105, rate * .45);
                v += (tone * .6 + m_noise.next(aNoise, false) * .8) * am * breath * purrLevel * .45;
            }
            v *= master;
            v = v / (1 + std::abs(v) * .6); // yumuşak kırpma: üst üste binen sesler patlamaz
            silentFrames = std::abs(v) > 1e-5 ? 0 : silentFrames + 1;
            char* out = data + i * bpf;
            for (int c = 0; c < ch; ++c)
                writeSample(out + c * fmt.bytesPerSample(), v);
        }
        voices.erase(std::remove_if(voices.begin(), voices.end(), [](const Voice& vc) { return vc.pos >= vc.s.size(); }),
                     voices.end());
        return frames * bpf;
    }

private:
    void writeSample(char* p, double v) const
    {
        switch (fmt.sampleFormat()) {
        case QAudioFormat::UInt8: *reinterpret_cast<quint8*>(p) = quint8(std::lround(128 + v * 127)); break;
        case QAudioFormat::Int16: *reinterpret_cast<qint16*>(p) = qint16(std::lround(v * 32767)); break;
        case QAudioFormat::Int32: *reinterpret_cast<qint32*>(p) = qint32(std::llround(v * 2147483647.0)); break;
        case QAudioFormat::Float: *reinterpret_cast<float*>(p) = float(v); break;
        default: break;
        }
    }

    double m_purrT = 0, m_purrPh = 0;
    Noise m_noise;
};

class Engine : public QObject {
public:
    Engine()
    {
        QSettings s;
        on = s.value(QStringLiteral("sound/on"), true).toBool();
        level = std::clamp(s.value(QStringLiteral("sound/volume"), 1).toInt(), 0, kVolumes - 1);
        mixer.master = kMaster[level];
        mixer.open(QIODevice::ReadOnly);
        clock.start();
        last.fill(-100000);
        // Sessizlik sürerse çıkışı kapatır: ses kartı boşuna meşgul edilmez.
        idle.setInterval(500);
        connect(&idle, &QTimer::timeout, this, [this] {
            bool quiet;
            {
                std::lock_guard<std::mutex> lock(mixer.mtx);
                quiet = mixer.voices.empty() && mixer.purrLevel < 1e-4 && mixer.purrTarget <= 0
                     && mixer.silentFrames > mixer.fmt.sampleRate() * 3;
            }
            if (sink && quiet) {
                sink->stop();
                sink.reset();
                idle.stop();
            }
        });
    }

    // Çıkışı gerekirse açar; her açılışta o anki varsayılan ses aygıtını kullanır.
    bool ensureSink()
    {
        if (sink && sink->state() != QAudio::StoppedState)
            return true;
        sink.reset();
        if (!mixer.isOpen())
            mixer.open(QIODevice::ReadOnly);
        const QAudioDevice dev = QMediaDevices::defaultAudioOutput();
        if (dev.isNull())
            return false;
        QAudioFormat f;
        f.setSampleRate(48000);
        f.setChannelCount(1);
        f.setSampleFormat(QAudioFormat::Int16);
        if (!dev.isFormatSupported(f))
            f = dev.preferredFormat();
        mixer.fmt = f;
        mixer.silentFrames = 0;
        sink = std::make_unique<QAudioSink>(dev, f);
        sink->setBufferSize(f.bytesForDuration(90000));
        sink->start(&mixer);
        idle.start();
        return sink->state() != QAudio::StoppedState;
    }

    Mixer mixer;
    std::unique_ptr<QAudioSink> sink;
    QTimer idle;
    QElapsedTimer clock;
    std::array<qint64, size_t(Fx::Count)> last{};
    bool on = true;
    int level = 1;
};

Engine* g_engine = nullptr;

} // namespace

void init()
{
    if (!g_engine)
        g_engine = new Engine;
}

bool enabled() { return g_engine && g_engine->on; }

void setEnabled(bool on)
{
    if (!g_engine)
        return;
    g_engine->on = on;
    if (!on) {
        std::lock_guard<std::mutex> lock(g_engine->mixer.mtx);
        g_engine->mixer.voices.clear();
        g_engine->mixer.purrTarget = 0;
    }
    QSettings().setValue(QStringLiteral("sound/on"), on);
}

int volume() { return g_engine ? g_engine->level : 1; }

void setVolume(int level)
{
    if (!g_engine)
        return;
    g_engine->level = std::clamp(level, 0, kVolumes - 1);
    std::lock_guard<std::mutex> lock(g_engine->mixer.mtx);
    g_engine->mixer.master = kMaster[g_engine->level];
    QSettings().setValue(QStringLiteral("sound/volume"), g_engine->level);
}

std::vector<float> render(Fx fx, double pitch, int rate)
{
    Buf b(rate);
    defs()[size_t(fx)].make(b, pitch);
    normalize(b, .9);
    return std::move(b.s);
}

bool play(Fx fx, double pitch, double gain)
{
    if (!enabled() || fx == Fx::Count)
        return false;
    Engine& e = *g_engine;
    const FxDef& d = defs()[size_t(fx)];
    const qint64 now = e.clock.elapsed();
    if (now - e.last[size_t(fx)] < d.cooldownMs)
        return false;
    if (!e.ensureSink())
        return false;
    e.last[size_t(fx)] = now;
    Mixer::Voice v;
    v.s = render(fx, pitch, e.mixer.fmt.sampleRate());
    v.gain = float(d.gain * gain);
    std::lock_guard<std::mutex> lock(e.mixer.mtx);
    if (e.mixer.voices.size() >= 6)
        e.mixer.voices.erase(e.mixer.voices.begin()); // en eskisini sustur
    e.mixer.voices.push_back(std::move(v));
    return true;
}

void setPurr(double level)
{
    if (!enabled())
        return;
    Engine& e = *g_engine;
    const double target = clampd(level, 0, 1);
    if (target > 0 && !e.ensureSink())
        return;
    std::lock_guard<std::mutex> lock(e.mixer.mtx);
    e.mixer.purrTarget = target;
}

QString name(Fx fx)
{
    return fx == Fx::Count ? QString() : QString::fromUtf8(defs()[size_t(fx)].name);
}

QString status()
{
    if (!g_engine)
        return QStringLiteral("başlatılmadı");
    const Engine& e = *g_engine;
    const QAudioFormat& f = e.mixer.fmt;
    QString s = QStringLiteral("açık=%1 düzey=%2 aygıt=%3 ").arg(e.on).arg(e.level).arg(QMediaDevices::defaultAudioOutput().description());
    if (!e.sink)
        return s + QStringLiteral("çıkış kapalı");
    return s + QStringLiteral("biçim=%1Hz/%2kanal/%3 durum=%4 hata=%5 çalan=%6")
                   .arg(f.sampleRate()).arg(f.channelCount()).arg(int(f.sampleFormat()))
                   .arg(int(e.sink->state())).arg(int(e.sink->error())).arg(e.mixer.voices.size());
}

bool saveWav(const QString& path, const std::vector<float>& samples, int rate)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    const quint32 dataBytes = quint32(samples.size() * 2);
    auto u32 = [&](quint32 v) { const quint32 le = qToLittleEndian(v); f.write(reinterpret_cast<const char*>(&le), 4); };
    auto u16 = [&](quint16 v) { const quint16 le = qToLittleEndian(v); f.write(reinterpret_cast<const char*>(&le), 2); };
    f.write("RIFF", 4);
    u32(36 + dataBytes);
    f.write("WAVEfmt ", 8);
    u32(16);
    u16(1); // PCM
    u16(1); // mono
    u32(quint32(rate));
    u32(quint32(rate * 2));
    u16(2);
    u16(16);
    f.write("data", 4);
    u32(dataBytes);
    for (float v : samples)
        u16(quint16(qint16(std::lround(clampd(v, -1, 1) * 32767))));
    return true;
}

} // namespace Sound
