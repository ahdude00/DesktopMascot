#include "Night.h"

#include <QSettings>
#include <QStringList>

namespace {
const QString kKept = QStringLiteral("gece/degistirdim"); // "eski uygulama, eski sistem, benim uygulama, benim sistem"
const QString kOff = QStringLiteral("gece/karisma");

// Bir değer hâlâ benim yazdığımsa eskisi, değilse dokunma
int back(int now, int old, int mine) { return old >= 0 && old != mine && now == mine ? old : -1; }
} // namespace

void Night::load()
{
    const QSettings s;
    const QStringList v = s.value(kKept).toString().split(QLatin1Char(' '));
    m_kept.reset();
    if (v.size() == 4)
        m_kept = Kept{{v[0].toInt(), v[1].toInt()}, {v[2].toInt(), v[3].toInt()}};
    m_off = QDate::fromString(s.value(kOff).toString(), Qt::ISODate);
}

Night::Do Night::look(const QDateTime& now, const Theme& t)
{
    const bool changed = m_seen && *m_seen != t, away = !m_seen && m_kept && m_kept->mine != t; // gözümüzün önünde, biz yokken
    if (changed || away) {
        m_off = dayOf(now);
        QSettings().setValue(kOff, m_off.toString(Qt::ISODate));
    }
    m_seen = t;
    if (m_kept && (changed || !restore(t))) // artık onun seçimi
        forget();
    const bool night = isNight(now.time());
    if (m_kept)
        return night ? Do::None : Do::Restore;
    return night && t.apps >= 0 && (t.apps == 1 || t.system == 1) && m_off != dayOf(now) ? Do::Darken : Do::None;
}

Night::Theme Night::darken(const Theme& t)
{
    const Theme dark{t.apps < 0 ? -1 : 0, t.system < 0 ? -1 : 0};
    QSettings s;
    s.setValue(kKept, QStringLiteral("%1 %2 %3 %4").arg(t.apps).arg(t.system).arg(dark.apps).arg(dark.system));
    s.sync();
    if (s.status() != QSettings::NoError)
        return {};
    m_kept = Kept{t, dark};
    return dark;
}

std::optional<Night::Theme> Night::restore(const Theme& t) const
{
    if (!m_kept)
        return std::nullopt;
    const Theme out{back(t.apps, m_kept->old.apps, m_kept->mine.apps), back(t.system, m_kept->old.system, m_kept->mine.system)};
    return out == Theme{} ? std::nullopt : std::optional<Theme>(out);
}

void Night::forget()
{
    if (!m_kept)
        return;
    m_kept.reset();
    QSettings s;
    s.remove(kKept);
    s.sync();
}

bool Night::giveBack()
{
    Night n;
    const std::optional<Theme> old = n.restore(DeskSys::theme());
    if (old && !DeskSys::setTheme(*old))
        return false; // kayıt kalır, sonra yeniden denenir
    n.forget();
    return true;
}
