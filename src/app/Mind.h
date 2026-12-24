#pragma once

#include <array>
#include <cstddef>

// Gardi'nin canı ne istiyor? Zamanla değişen ihtiyaçlara (yorgunluk, can sıkıntısı, ilgi), senin ne kadar
// meşgul olduğuna ve az önce ne yaptığına bakıp sıradaki davranışı seçer. Yalnızca karar verir; hareketi
// Brain yaptırır. Pencere ya da saat bilmez, bu yüzden tek başına denenebilir (Gardi.exe --mind-test).
class Mind {
public:
    enum class User {
        Focused, // klavye/fare durmadan işliyor: oynar ama konuşmaz, ses çıkarmaz
        Light,   // ara sıra dokunuyorsun
        Free,    // mola verdin ama buralardasın: sohbet ve davet zamanı
        Away     // başında değilsin
    };
    enum class Act {
        Rest,    // hiçbir şey
        Look,    // etrafa ya da sana bakış
        Stretch, // gerinme, anten sallama
        Yawn,
        Doze,    // olduğu yerde kestirir
        Stroll,
        Hop,     // bir pencereye (ya da aşağı) zıplar
        Hide,    // pencerenin arkasına saklanır
        Peek,    // pencerenin kenarından aşağı bakar
        Wave,
        Joke,
        NightHint, // geç oldu, yatsana
        Invite,  // kovalamacaya davet; sen tıklamadan başlamaz
        Game,
        Sweep,   // biriken karı süpürür
        Count
    };
    struct Context {
        User user = User::Light;
        bool working = false;   // Claude çalışıyor, Gardi de masasının başında
        bool onWindow = false;  // bir pencerenin üstünde duruyor
        bool canHop = false;    // zıplayabileceği bir kenar var
        int hour = 12;
        bool calm = false;      // "Sessiz" dedin: yerinden kalkmaz
        double snow = 0;        // görev çubuğunda biriken kar, 0..1
    };

    // Son girdiden beri geçen süreden (saniye) ne kadar meşgul olduğunu çıkarır. Tek bir fare hareketi seni
    // meşgul, kısa bir duraksama da boşta saydırmaz.
    void observe(double idle, double awayAfter, double dt);
    User user() const { return m_user; }

    void tick(double dt, const Context& c, bool sleeping);
    Act choose(const Context& c);
    double pause(const Context& c) const; // bir sonraki karara kadar saniye

    void interacted();                  // Gardi'yle ilgilendin
    void played(double sec);            // sec saniye oynadı
    void setSpeed(double k) { m_speed = k; } // hızlı test modu: ihtiyaçlar k kat hızlı değişir

    double fatigue() const { return m_fatigue; }
    double boredom() const { return m_boredom; }
    double social() const { return m_social; }
    static const char* name(Act a);

private:
    double score(Act a, const Context& c) const;

    double m_fatigue = .15, m_boredom = .3, m_social = .3; // 0 yok .. 1 çok
    double m_effort = 0;  // son saniyelerdeki klavye/fare yoğunluğu, 0..1
    double m_speed = 1, m_t = 0;
    User m_user = User::Light;
    std::array<double, std::size_t(Act::Count)> m_last = filled(); // her davranışı en son ne zaman yaptı

    static std::array<double, std::size_t(Act::Count)> filled()
    {
        std::array<double, std::size_t(Act::Count)> a{};
        a.fill(-1e9);
        return a;
    }
};
