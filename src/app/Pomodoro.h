#pragma once

// 25 dakika çalışma, 5 dakika mola. Süre yalnızca sen bilgisayar başındayken işler; beş dakika uzak kaldıysan
// molanı zaten vermişsindir ve sayaç baştan başlar. Ne söyleneceğine Brain karar verir.
class Pomodoro {
public:
    static constexpr double kWork = 25 * 60, kBreak = 5 * 60;
    enum class Event { None, BreakDue, BreakOver };

    // idle: son girdiden beri geçen süre. hold: şu an söylenemez (ör. tam ekran); hatırlatma sonraya kalır.
    Event tick(double dt, double idle, bool hold)
    {
        dt *= m_speed;
        if (m_onBreak) {
            m_t = m_t > dt ? m_t - dt : 0;
            // Mola bitince başında değilsen dönüşünü bekler
            if (m_t > 0 || hold || idle > 60)
                return Event::None;
            m_onBreak = false;
            m_t = 0;
            return Event::BreakOver;
        }
        if (idle >= kBreak)
            m_t = 0;
        else if (idle < 120)
            m_t += dt;
        if (m_t < kWork || hold || idle > 60)
            return Event::None;
        startBreak();
        return Event::BreakDue;
    }
    void startBreak()
    {
        m_onBreak = true;
        m_t = kBreak;
    }
    void restart()
    {
        m_onBreak = false;
        m_t = 0;
    }
    void setSpeed(double k) { m_speed = k; } // hızlı test modu

    bool onBreak() const { return m_onBreak; }
    double left() const { return m_onBreak ? m_t : m_t < kWork ? kWork - m_t : 0; } // bu bölümün kalan süresi, sn

private:
    bool m_onBreak = false;
    double m_t = 0; // çalışırken geçen, molada kalan süre
    double m_speed = 1;
};
