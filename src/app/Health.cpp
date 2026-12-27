#include "Health.h"
#include "Util.h"

#include <QStringList>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace Health {

namespace {
constexpr double kNap = 45;       // iki okumanın arası bundan uzunsa bilgisayar uyumuştur
constexpr double kPlugSure = 2.5; // gevşek kablo: durum bu kadar saniye aynı kalmalı
constexpr double kLowSure = 10;   // pil göstergesi uyanınca birkaç saniye saçmalayabilir
} // namespace

// ---------------------------------------------------------------- pil

void PowerSense::feed(const Battery& b, double t)
{
    if (!b.ok || !b.present) { // okunamadı: bildiğini korur ama sayaçları ilerletmez
        m_t = t;
        m_rawT = m_lowT = 0;
        return;
    }
    const bool first = m_t < 0, napped = !first && (t - m_t > kNap || t < m_t);
    const double gap = first || napped ? 0 : t - m_t;
    m_t = t;
    if (b.percent > 0 && b.percent <= 100) // çalışan bilgisayarda %0 da "bilinmiyor" demektir
        m_percent = b.percent;
    const bool known = b.percent > 0 && b.percent <= 100;

    m_rawT = !first && !napped && b.plugged == m_raw ? m_rawT + gap : 0;
    m_raw = b.plugged;
    if (m_rawT >= kPlugSure && m_plugged != b.plugged) {
        if (b.plugged && m_plugged) // ilk okuma değil, gerçekten takıldı
            m_fedAt = t;
        m_plugged = b.plugged;
    }

    m_low = m_percent > 0 && m_percent <= (m_low ? 23 : 20);
    m_lowT = known && m_low && !b.plugged && m_plugged == false && !napped ? m_lowT + gap : 0;
    if (known && m_percent >= 35)
        m_warned = 0;
    else if (known && m_percent >= 25 && m_warned == 10)
        m_warned = 20;

    const bool full = m_plugged == true && b.plugged && m_percent >= (m_fullT > 0 ? 95 : 98);
    m_fullT = full ? m_fullT + std::max(gap, .001) : 0;
}

PowerSense::News PowerSense::news() const
{
    if (m_lowT >= kLowSure && m_percent <= 10 && m_warned != 10)
        return News::Starving;
    if (m_lowT >= kLowSure && m_percent <= 20 && !m_warned)
        return News::Hungry;
    if (m_plugged == true && m_raw && m_fedAt >= 0 && m_t - m_fedAt < 90 && m_percent > 0 && m_percent < 95
        && (m_ateAt < 0 || m_t - m_ateAt > (m_percent <= 25 ? 15 * 60 : 3600)))
        return News::Fed;
    if (m_fullT >= 3600)
        return News::Full;
    return News::None;
}

void PowerSense::told(News n)
{
    if (n == News::Hungry)
        m_warned = 20;
    else if (n == News::Starving)
        m_warned = 10;
    else if (n == News::Fed)
        m_ateAt = m_t, m_fedAt = -1;
    else if (n == News::Full)
        m_fullT = .001;
}

double PowerSense::hunger() const
{
    if (m_plugged != false || !m_low)
        return 0;
    return m_percent <= 10 ? 1 : .5 + .045 * (20 - std::min(m_percent, 20));
}

// ---------------------------------------------------------------- işlemci ve bellek

void LoadSense::feed(const Load& l, double t)
{
    const double gap = t - m_t;
    const std::optional<Load> old = std::exchange(m_last, l.ok ? std::optional<Load>(l) : std::nullopt);
    const bool usable = l.ok && old && m_t >= 0 && gap > .2 && gap <= kNap && l.total > old->total;
    m_t = t;
    if (!usable) { // ilk okuma, uyku ya da okunamadı: yoğunluğu bilmiyoruz, baştan sayar
        const std::optional<Load> base = m_last;
        clear();
        m_last = base;
        m_t = t;
        return;
    }
    const double total = l.total - old->total, idle = clampd(l.idle - old->idle, 0, total);
    const double own = clampd(l.own - old->own, 0, total - idle);
    m_busy = (total - idle - own) / total;
    m_cores = total / gap;
    m_memorySize = l.memorySize;
    if (!l.front.isEmpty())
        m_front.insert(l.front, t);

    m_busyT = m_busy * m_cores >= .88 ? m_busyT + gap : 0;
    if (m_busy >= .9) {
        m_cpuT += gap;
        m_coolT = 0;
    } else if (m_why == Why::Cpu) {
        m_coolT = m_busy < .75 ? m_coolT + gap : 0;
        if (m_coolT >= 20)
            m_cpuT = 0;
        else
            m_cpuT += m_coolT > 0 ? 0 : gap;
    } else {
        m_cpuT = m_busy < .75 ? 0 : std::max(0.0, m_cpuT - gap);
    }
    m_memT = l.memory >= (m_why == Why::Memory ? 90 : 95) ? m_memT + gap : 0;
    m_why = m_cpuT >= 60 ? Why::Cpu : m_memT >= 60 ? Why::Memory : Why::None;

    if (!wantsFront())
        m_front.clear();
    if (wantsPrograms() <= 0) {
        m_list.clear();
        m_used.clear();
        m_full.clear();
        m_listT = -1;
    }
}

double LoadSense::hotFor() const { return m_why == Why::Cpu ? m_cpuT : m_why == Why::Memory ? m_memT : 0; }
double LoadSense::sweat() const { return m_why == Why::None ? 0 : .55 + .45 * clampd((hotFor() - 60) / 120, 0, 1); }
double LoadSense::every() const { return m_cpuT > 0 || m_memT > 0 || m_why != Why::None ? 5 : 10; }
double LoadSense::wantsPrograms() const { return m_why != Why::None && hotFor() >= 120 ? 30 : m_busyT >= 300 ? 120 : 0; }

void LoadSense::programs(QVector<Program> list, double t)
{
    const double span = t - m_listT;
    const auto key = [](const Program& p) { return p.born ^ (quint64(p.pid) << 40); };
    m_used.clear();
    if (m_listT >= 0 && span > 5 && span < 400) {
        m_span = span;
        QHash<quint64, double> before, full;
        for (const Program& p : std::as_const(m_list))
            before.insert(key(p), p.cpu);
        for (Program p : std::as_const(list)) {
            const auto was = before.constFind(key(p));
            p.cpu = was == before.constEnd() ? std::min(p.cpu, span * m_cores) : p.cpu - *was; // arada başlamış
            // Boşa dönen program tam bir çekirdek harcar; daha çoğu iş yapıyordur
            if (was != before.constEnd() && p.cpu > .9 * span && p.cpu < 1.15 * span)
                full.insert(key(p), m_full.value(key(p)) + span);
            m_used.append(p);
        }
        m_full = std::move(full);
    } else {
        m_full.clear();
    }
    m_list = std::move(list);
    m_listT = t;
}

bool LoadSense::inFront(const QString& name, double within) const
{
    const auto at = m_front.constFind(name);
    return at != m_front.constEnd() && m_t - *at < within;
}

std::optional<Program> LoadSense::culprit() const
{
    if (m_why == Why::None || m_used.isEmpty() || hotFor() < 180)
        return std::nullopt;
    const bool cpu = m_why == Why::Cpu;
    const auto weight = [cpu](const Program& p) { return cpu ? p.cpu : double(p.memory); };
    QHash<QString, double> sums; // Chrome onlarca süreçtir
    for (const Program& p : m_used)
        sums[p.name] += weight(p);
    QString top;
    double most = 0;
    for (auto i = sums.constBegin(); i != sums.constEnd(); ++i)
        if (i.value() > most) {
            most = i.value();
            top = i.key();
        }
    // Bakılamayan süreçler de olabilir: ancak yükün çoğu tek programdaysa konuşulur
    const double whole = cpu ? m_span * m_cores : double(m_memorySize);
    if (whole <= 0 || most < whole * (cpu ? .5 : .3) || known(top) || inFront(top, 300))
        return std::nullopt;
    const Program* best = nullptr;
    for (const Program& p : m_used)
        if (p.name == top && (!best || weight(p) > weight(*best)))
            best = &p;
    return *best;
}

std::optional<Program> LoadSense::stuck() const
{
    for (const Program& p : m_used)
        if (m_full.value(p.born ^ (quint64(p.pid) << 40)) >= 600 && !known(p.name) && !inFront(p.name, 900))
            return p;
    return std::nullopt;
}

bool LoadSense::known(const QString& name)
{
    static const QStringList exact{
        // Windows'un kendisi
        QStringLiteral("system"), QStringLiteral("registry"), QStringLiteral("memory compression"), QStringLiteral("svchost.exe"), QStringLiteral("dwm.exe"),
        QStringLiteral("csrss.exe"), QStringLiteral("explorer.exe"), QStringLiteral("msmpeng.exe"), QStringLiteral("searchindexer.exe"),
        QStringLiteral("searchhost.exe"), QStringLiteral("tiworker.exe"), QStringLiteral("trustedinstaller.exe"), QStringLiteral("wuauclt.exe"),
        QStringLiteral("taskmgr.exe"), QStringLiteral("dllhost.exe"), QStringLiteral("runtimebroker.exe"), QStringLiteral("applicationframehost.exe"),
        QStringLiteral("audiodg.exe"), QStringLiteral("wmiprvse.exe"), QStringLiteral("msiexec.exe"), QStringLiteral("compattelrunner.exe"),
        // Derleyiciler, betikler
        QStringLiteral("cl.exe"), QStringLiteral("link.exe"), QStringLiteral("lib.exe"), QStringLiteral("devenv.exe"), QStringLiteral("msbuild.exe"),
        QStringLiteral("vbcscompiler.exe"), QStringLiteral("csc.exe"), QStringLiteral("dotnet.exe"), QStringLiteral("rustc.exe"), QStringLiteral("cargo.exe"),
        QStringLiteral("go.exe"), QStringLiteral("compile.exe"), QStringLiteral("gcc.exe"), QStringLiteral("g++.exe"), QStringLiteral("cc1.exe"),
        QStringLiteral("cc1plus.exe"), QStringLiteral("ld.exe"), QStringLiteral("lto1.exe"), QStringLiteral("ninja.exe"), QStringLiteral("cmake.exe"),
        QStringLiteral("make.exe"), QStringLiteral("java.exe"), QStringLiteral("javaw.exe"), QStringLiteral("node.exe"), QStringLiteral("bun.exe"),
        QStringLiteral("deno.exe"), QStringLiteral("claude.exe"), QStringLiteral("git.exe"), QStringLiteral("cmd.exe"), QStringLiteral("bash.exe"),
        QStringLiteral("powershell.exe"), QStringLiteral("pwsh.exe"), QStringLiteral("matlab.exe"), QStringLiteral("r.exe"), QStringLiteral("rsession.exe"),
        QStringLiteral("julia.exe"), QStringLiteral("unity.exe"), QStringLiteral("unrealeditor.exe"), QStringLiteral("shadercompileworker.exe"),
        // Video, resim, ses, üç boyut
        QStringLiteral("obs64.exe"), QStringLiteral("obs32.exe"), QStringLiteral("afterfx.exe"), QStringLiteral("aerender.exe"), QStringLiteral("resolve.exe"),
        QStringLiteral("vlc.exe"), QStringLiteral("blender.exe"), QStringLiteral("cinema 4d.exe"), QStringLiteral("3dsmax.exe"), QStringLiteral("maya.exe"),
        QStringLiteral("photoshop.exe"), QStringLiteral("lightroom.exe"), QStringLiteral("capcut.exe"), QStringLiteral("shotcut.exe"), QStringLiteral("kdenlive.exe"),
        QStringLiteral("audacity.exe"), QStringLiteral("mkvtoolnix-gui.exe"), QStringLiteral("mkvmerge.exe"), QStringLiteral("x264.exe"), QStringLiteral("x265.exe"),
        // Arşiv, sanal makine
        QStringLiteral("7z.exe"), QStringLiteral("7zg.exe"), QStringLiteral("7zfm.exe"), QStringLiteral("winrar.exe"), QStringLiteral("rar.exe"),
        QStringLiteral("vmmem"), QStringLiteral("vmmemwsl"), QStringLiteral("vmwp.exe"), QStringLiteral("vmware-vmx.exe"),
        // Oyunlar çoğunlukla öndedir ya da klasöründen bilinir; kendi başına duranlar
        QStringLiteral("minecraft.windows.exe"), QStringLiteral("gta5.exe"), QStringLiteral("league of legends.exe"), QStringLiteral("cs2.exe"),
    };
    static const QStringList parts{QStringLiteral("gardi"), QStringLiteral("clang"), QStringLiteral("python"), QStringLiteral("ffmpeg"), QStringLiteral("handbrake"),
                                   QStringLiteral("adobe premiere"), QStringLiteral("media encoder"), QStringLiteral("vegas"), QStringLiteral("virtualbox"),
                                   QStringLiteral("vboxheadless"), QStringLiteral("qemu"), QStringLiteral("docker"), QStringLiteral("-win64-shipping"),
                                   QStringLiteral("setup"), QStringLiteral("install"), QStringLiteral("render")};
    return name.isEmpty() || exact.contains(name)
        || std::any_of(parts.begin(), parts.end(), [&name](const QString& p) { return name.contains(p); });
}

QString LoadSense::friendly(const QString& name, const QString& title)
{
    static const QHash<QString, QString> names{
        {QStringLiteral("chrome.exe"), QStringLiteral("Chrome")}, {QStringLiteral("msedge.exe"), QStringLiteral("Edge")},
        {QStringLiteral("msedgewebview2.exe"), QStringLiteral("Edge")}, {QStringLiteral("firefox.exe"), QStringLiteral("Firefox")},
        {QStringLiteral("opera.exe"), QStringLiteral("Opera")}, {QStringLiteral("brave.exe"), QStringLiteral("Brave")},
        {QStringLiteral("winword.exe"), QStringLiteral("Word")}, {QStringLiteral("excel.exe"), QStringLiteral("Excel")},
        {QStringLiteral("powerpnt.exe"), QStringLiteral("PowerPoint")}, {QStringLiteral("outlook.exe"), QStringLiteral("Outlook")},
        {QStringLiteral("olk.exe"), QStringLiteral("Outlook")}, {QStringLiteral("onenote.exe"), QStringLiteral("OneNote")},
        {QStringLiteral("ms-teams.exe"), QStringLiteral("Teams")}, {QStringLiteral("teams.exe"), QStringLiteral("Teams")},
        {QStringLiteral("onedrive.exe"), QStringLiteral("OneDrive")}, {QStringLiteral("googledrivefs.exe"), QStringLiteral("Google Drive")},
        {QStringLiteral("dropbox.exe"), QStringLiteral("Dropbox")}, {QStringLiteral("spotify.exe"), QStringLiteral("Spotify")},
        {QStringLiteral("discord.exe"), QStringLiteral("Discord")}, {QStringLiteral("slack.exe"), QStringLiteral("Slack")},
        {QStringLiteral("zoom.exe"), QStringLiteral("Zoom")}, {QStringLiteral("whatsapp.exe"), QStringLiteral("WhatsApp")},
        {QStringLiteral("telegram.exe"), QStringLiteral("Telegram")}, {QStringLiteral("steam.exe"), QStringLiteral("Steam")},
        {QStringLiteral("steamwebhelper.exe"), QStringLiteral("Steam")}, {QStringLiteral("epicgameslauncher.exe"), QStringLiteral("Epic Games")},
        {QStringLiteral("code.exe"), QStringLiteral("VS Code")}, {QStringLiteral("acrobat.exe"), QStringLiteral("Acrobat")},
        {QStringLiteral("acrord32.exe"), QStringLiteral("Acrobat")}, {QStringLiteral("splwow64.exe"), QStringLiteral("Yazıcı")},
        {QStringLiteral("spoolsv.exe"), QStringLiteral("Yazıcı")},
    };
    if (const auto i = names.constFind(name); i != names.constEnd())
        return *i;
    QString s = title.simplified();
    if (s.isEmpty())
        s = name.endsWith(QLatin1String(".exe")) ? name.chopped(4) : name;
    return s.size() > 24 ? s.left(23).trimmed() + QChar(0x2026) : s;
}

// ---------------------------------------------------------------- internet

void NetSense::feed(const Net& n, double t)
{
    double gap = t - m_t;
    if (!n.ok || m_t < 0 || gap < 0 || gap > kNap) { // ilk okuma, uyku ya da bilinmiyor: önce yeniden interneti görmeli
        const bool gone = m_gone;
        clear();
        m_gone = gone && n.ok; // koptuğunu söylemişti; geldiyse aşağıda anlaşılır
        m_t = t;
        if (n.ok) {
            m_last = n;
            m_adapters = n.adapters;
        }
        return;
    }
    const std::optional<Net> old = std::exchange(m_last, n);
    m_t = t;
    // İki okumanın arasında ne zaman değiştiği bilinmez: süre ilk görüldüğü andan başlar
    const double rate = old && n.received >= old->received ? double(n.received - old->received) / gap : 0;
    if (!old || old->internet != n.internet)
        gap = 0;
    if (n.internet) {
        m_onT += gap;
        m_offT = m_noLinkT = m_stillT = 0;
        m_adapters = n.adapters;
        if (m_onT >= 60)
            m_had = true;
        if (m_onT >= 4)
            m_gone = false;
        return;
    }
    m_onT = 0;
    m_offT += std::max(gap, .001);
    m_noLinkT = n.link ? 0 : m_noLinkT + std::max(gap, .001);
    // Bağlantı duruyor ama Windows "internet yok" diyor: modem de olabilir, bir güvenlik duvarının ya da VPN'in Windows'u
    // yanıltması da. Bağdaştırıcılar değiştiyse ya da hâlâ bir şeyler geliyorsa ikincisidir.
    m_stillT = n.link && n.adapters == m_adapters && rate < 3000 ? m_stillT + gap : 0;
    if (m_had && (m_noLinkT >= 12 || m_stillT >= 60)) {
        m_gone = true;
        m_had = false; // sonrakinden önce yine bir dakika çalışmış olmalı
    }
}

} // namespace Health
