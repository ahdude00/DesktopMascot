#pragma once

#include "Reflex.h"
#include "Ring.h"

#include <QStringList>
#include <vector>

class Brain;
class QMenu;

// Huyların yöneticisi; Brain'in bir parçasıdır (dostu olarak onun balonunu, halkasını, oyununu kullanır). İzinleri ve
// ayarı saklar, ortak konuşma bütçesini tutar, "şu an uygun mu" kararını verir. Sahnede aynı anda tek huy olur.
class Reflexes {
public:
    using Answer = ReflexCtx::Answer;
    static constexpr int kDaily = 6;        // günde en çok bu kadar kendiliğinden söz ya da soru
    static constexpr int kGap = 20 * 60;    // iki söz arası, saniye
    static constexpr int kAsks = 3;         // yanıtsız kalan izin sorusu en çok

    explicit Reflexes(Brain& brain); // ReflexList.cpp'dekileri ekler
    ReflexCtx& add(std::unique_ptr<Reflex> r);
    void tick(double dt);

    bool isOn(const ReflexCtx& c) const { return c.m_on; }
    void setOn(ReflexCtx& c, bool on); // menüden; açmak izin vermektir
    void simulate(ReflexCtx& c);       // uygun olur olmaz
    void fillMenu(QMenu& m);           // "Kendiliğinden yaptıkları"; gösterilecek bir şey yoksa boş kalır
    void fillTrials(QMenu& m);
    QList<Ring::Item> ringItems(); // huyların halkaya koydukları ("Eski yerine")
    QList<Reflex::Action> front(); // sağ tık menüsünün başına koydukları ("Bir klasörü düzenle…")

    std::optional<Mood> mood() const { return m_mood; }
    bool hushed() const;
    void liftHush();
    void sayInPlay(const QString& text, int ms); // huyun oyunu konuştu
    void playEnded(bool whole);
    void characterChanged();

    static QString selfTest(); // her huyun tek satırlık özeti

    std::function<QDateTime()> clock = [] { return QDateTime::currentDateTime(); }; // test günü buradan ilerletir

private:
    friend class ReflexCtx;
    struct Question {
        ReflexCtx* who;
        std::function<void(Answer)> then;
        int ring, said, serial; // hangi halka, hangi söz
        double age = 0;
    };

    bool calm() const;                        // araya girmeyi yasaklayan bir şey yok
    bool clear(const ReflexCtx& c) const;     // calm + sahne boş ya da onun
    bool active(const ReflexCtx& c) const { return c.m_on || &c == m_trial; }
    bool holds(const ReflexCtx& c) const { return m_stage == &c && m_t <= m_stageUntil; }
    void take(ReflexCtx& c);

    bool mayAct(ReflexCtx& c);
    bool offer(ReflexCtx& c, const QString& text, int ms, bool again = false);
    bool urgent(ReflexCtx& c, const QString& text, int ms);
    bool ask(ReflexCtx& c, const QString& question, const QString& yes, const QString& no, std::function<void(Answer)> then, bool now = false);
    bool play(ReflexCtx& c, const std::function<std::unique_ptr<Playground::Activity>(Playground*)>& make, std::function<void(bool)> after);

    void askPermission(ReflexCtx& c);
    void watchQuestion(double dt);
    void answer(Answer a);
    void updateTrial();
    void updatePlay(double dt);
    void applyLooks();
    void rest(ReflexCtx& c); // giydirdiğini, sessizliğini geri alır
    void save(const ReflexCtx& c) const;

    void rollDay();
    bool affordable();
    void spend(bool counts);

    Brain& m_brain;
    std::vector<std::unique_ptr<ReflexCtx>> m_all;
    double m_t = 0;

    ReflexCtx* m_stage = nullptr; // sahnedeki
    double m_stageUntil = 0;
    bool m_paid = false;          // sahnedeki bu gösteri için bütçeden ödedi; kapanış sözü ayrıca sayılmaz

    std::optional<Question> m_question;
    int m_questions = 0;
    ReflexCtx* m_player = nullptr;
    std::function<void(bool)> m_after;
    double m_cutT = 0;
    ReflexCtx *m_trial = nullptr, *m_trialNext = nullptr;
    double m_trialUntil = 0;
    std::optional<Mood> m_mood;

    QString m_day;
    int m_count = 0;
    QStringList m_said; // bugün söylenenlerin özetleri
    QDateTime m_last;
};

std::vector<std::unique_ptr<Reflex>> allReflexes(); // ReflexList.cpp
