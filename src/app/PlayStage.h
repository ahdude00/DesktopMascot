#pragma once

#include "PlayCore.h"

namespace PlayKit {

// Görev çubuğunun üstünde kurulan sahne: Gardi yerine yürür, arkasında ve önünde birer pencere açılır, bitince solar.
// Çizimin (0,0)'ı başladığı yer, birimler robotunkidir; sahne ekranın boş tarafına (m_dir) uzanır.
class Stage : public Playground::Activity {
public:
    using Activity::Activity;

    bool begin() override
    {
        if (pet->mode() != PetWindow::Mode::Ground || pet->puppet() || pet->bedState() != PetWindow::Bed::None)
            return false;
        const QRect a = pet->screenArea();
        const double need = (reach() + kSide) * S;
        if (a.width() < need + kSide * S)
            return false;
        m_G = a.bottom() + 1;
        m_dir = a.right() - fx() > fx() - a.left() ? 1 : -1; // ekranın boş tarafına
        m_x0 = m_dir > 0 ? clampd(fx(), a.left() + kSide * S, a.right() - need) : clampd(fx(), a.left() + need, a.right() - kSide * S);
        const double x1 = m_x0 + m_dir * (reach() + kSide - 20) * S, x2 = m_x0 - m_dir * (kSide - 20) * S;
        for (PropWindow** w : {&m_back, &m_front}) {
            *w = makeWindow();
            (*w)->setArea(QRectF(std::min(x1, x2), m_G - tall() * S, std::abs(x1 - x2), (tall() + 6) * S));
        }
        m_back->paintFn = [this](QPainter& p) { scene(p, false); };
        m_front->paintFn = [this](QPainter& p) { scene(p, true); };
        return true;
    }
    void stop() override
    {
        if (!m_going || m_fade < 1)
            return;
        if (m_wait) // sahne daha açılmadı
            m_fade = 0;
        m_going = false;
        robot().digging = false;
        robot().gape = 0;
    }
    bool done() const override { return m_fade <= 0; }

    void step(double dt) override
    {
        if (pet->mode() == PetWindow::Mode::Drag)
            stop();
        m_t += dt;
        if (m_wait) {
            if (m_going && m_t > 12)
                m_going = false, m_fade = 0;
            else if (m_going && pet->walkOnGround(m_x0)) {
                m_wait = false;
                m_t = 0;
                m_back->want(true);
                m_front->want(true);
                m_front->raise(); // biri arkasında, biri önünde
                opened();
            }
            return;
        }
        if (m_going && act(dt))
            m_going = false;
        if (!m_going) {
            m_fade = std::max(0.0, m_fade - dt / .45);
            pet->setLean(0);
        }
        m_back->update();
        m_front->update();
    }

protected:
    static constexpr double kSide = 130, kTall = 290;

    virtual double reach() const = 0; // sahnenin m_dir yönünde uzandığı yer, birim
    virtual double tall() const { return kTall; } // sahnenin boyu
    virtual void opened() = 0;
    virtual bool act(double dt) = 0;  // bitince true
    virtual void draw(QPainter& p, bool front) const = 0;

    double at() const { return (fx() - m_x0) / S * m_dir; } // yürüdüğü yol, birim

    PropWindow *m_back = nullptr, *m_front = nullptr;
    int m_dir = 1;
    double m_G = 0, m_x0 = 0, m_t = 0, m_fade = 1;

private:
    void scene(QPainter& p, bool front) const
    {
        p.translate(m_x0, m_G);
        p.scale(S, S);
        p.setOpacity(smooth(m_fade));
        draw(p, front);
    }
    bool m_wait = true, m_going = true;
};

} // namespace PlayKit
