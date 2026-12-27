#pragma once

#include "DeskSys.h"

#include <QDate>
#include <QDateTime>
#include <optional>

// Gece görünümünün kararları. Windows'un ayarını yalnızca bir kez, akşam koyuya çevirir; sabah yalnızca kendi
// değiştirdiğini geri alır. Ne değiştirdiği, değiştirmeden önce diske yazılır: Gardi kapansa da unutulmaz.
class Night {
public:
    using Theme = DeskSys::Theme;
    enum class Do { None, Darken, Restore };

    static bool isNight(const QTime& t) { return t.hour() >= 22 || t.hour() < 7; }

    Night() { load(); }
    void forgetSeen() { m_seen.reset(); } // bakılmayan sürede olan değişiklik "az önce" sayılmasın

    // Şimdiki değere bakıp ne yapılacağını söyler. Değer bizden bağımsız değiştiyse (sen, Windows ya da başka bir
    // program) o gün karışmaz; gün sabah 7'de başlar.
    Do look(const QDateTime& now, const Theme& t);

    Theme darken(const Theme& t); // kaydeder; yazılacak değeri döner, kaydedemezse boş Theme
    std::optional<Theme> restore(const Theme& t) const; // geri yazılacak değer; benim değiştirdiğim kalmadıysa yok
    void applied(const Theme& t) { m_seen = t; }        // yazdık: bizim değişikliğimiz
    void forget();                                      // geri alındı
    void skip(const QDateTime& now) { m_off = dayOf(now); } // olmadı: bugün yeniden deneme

    bool mine() const { return m_kept.has_value(); }

    static bool giveBack(); // hemen, bekleyerek; kaldırma programı için

private:
    struct Kept {
        Theme old, mine;
    };
    void load();
    static QDate dayOf(const QDateTime& now) { return now.addSecs(-7 * 3600).date(); }

    std::optional<Kept> m_kept;
    std::optional<Theme> m_seen;
    QDate m_off; // o gün karışılmaz
};
