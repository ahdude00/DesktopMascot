#include "SortRules.h"

#include "Tidy.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>

using FileSys::Entry;
using Sorting::Refusal;

namespace {

QSet<QString> words(const char* list)
{
    const QStringList all = QString::fromUtf8(list).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    return QSet<QString>(all.begin(), all.end());
}

QString suffixOf(const QString& name)
{
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    return dot > 0 ? SortRules::fold(name.mid(dot + 1)) : QString();
}

QString join(const QString& dir, const QString& name) { return dir.endsWith(QLatin1Char('/')) ? dir + name : dir + QLatin1Char('/') + name; }
QString parentOf(const QString& dir) { return QFileInfo(dir).path(); }
bool same(const QString& a, const QString& b) { return !a.isEmpty() && a.compare(b, Qt::CaseInsensitive) == 0; }
bool inside(const QString& in, const QString& out) // in, out'un kendisi ya da altında
{
    return !out.isEmpty() && (in + QLatin1Char('/')).startsWith(out + QLatin1Char('/'), Qt::CaseInsensitive);
}

QString homeDir() { return QFileInfo(QDir::homePath()).canonicalFilePath(); }

// İçinde her şeyin durduğu, tek bir dosyaya bakıp "proje" denemeyecek yerler
bool common(const QString& dir)
{
    using P = QStandardPaths;
    if (QDir(dir).isRoot())
        return true;
    for (P::StandardLocation l : {P::HomeLocation, P::DesktopLocation, P::DocumentsLocation, P::DownloadLocation, P::PicturesLocation, P::MoviesLocation, P::MusicLocation})
        if (same(dir, QFileInfo(P::writableLocation(l)).canonicalFilePath()))
            return true;
    for (const char* cloud : {"OneDrive", "OneDriveConsumer", "OneDriveCommercial"})
        if (const QString s = qEnvironmentVariable(cloud); !s.isEmpty() && same(dir, QFileInfo(s).canonicalFilePath()))
            return true;
    return false;
}

// Klasördeki izler. 2: tek başına yeter. 1: genel bir yerde (Masaüstü, İndirilenler…) tek başına yetmez, oraya inmiş olabilir.
int projectSigns(const QVector<Entry>& all)
{
    static const QSet<QString> dirs2 = words(".git .svn .hg node_modules projectsettings venv .venv"), dirs1 = words(".idea .vscode .vs"),
                               files2 = words(".git pyvenv.cfg project.godot"),
                               files1 = words("cmakelists.txt package.json cargo.toml go.mod pom.xml build.gradle build.gradle.kts settings.gradle settings.gradle.kts "
                                              "pyproject.toml setup.py requirements.txt pipfile makefile composer.json gemfile dockerfile docker-compose.yml "
                                              "tsconfig.json platformio.ini .gitignore .editorconfig index.html index.htm index.php"),
                               // Yanındaki dosyaları adıyla arayan kurgu, müzik, çizim ve fotoğraf projeleri de
                               ends2 = words("sln slnx vcxproj csproj vbproj fsproj uproject xcodeproj xcworkspace yyp "
                                             "prproj aep veg kdenlive mlt drp flp als rpp cpr aup sesx indd lrcat itl"),
                               ends1 = words("iml pro ino code-workspace blend c4d max sldasm ipt iam rvt qgz qgs mxd aprx shp");
    int signs = 0;
    for (const Entry& e : all) {
        const QString name = SortRules::fold(e.name), end = suffixOf(e.name);
        signs += (e.dir ? dirs2 : files2).contains(name) || ends2.contains(end) ? 2 : (e.dir ? dirs1 : files1).contains(name) || (!e.dir && ends1.contains(end));
    }
    return signs;
}

// Kaynak kodu, yanındaki veri dosyalarını adıyla arar
bool coding(const QVector<Entry>& all, bool general)
{
    static const QSet<QString> code = words("py pyw ipynb js mjs ts jsx tsx vue java kt c cc cpp cxx h hpp cs go rs rb php swift m r jl lua pl sql sh ps1 bat cmd vb css scss tex bib gd dart asm f90");
    int files = 0, found = 0;
    for (const Entry& e : all) {
        files += !e.dir && !e.hidden;
        found += !e.dir && code.contains(suffixOf(e.name));
    }
    return found && found * (general ? 4 : 10) >= files;
}

bool program(const QVector<Entry>& all, bool general, bool above)
{
    static const QRegularExpression unins(QStringLiteral("^unins(?:\\d{3}|tall(?:er)?)\\.exe$"));
    static const QSet<QString> library = words("dll ocx sys pyd drv"), parts = words("asar pak dat bin jar ini cfg config manifest");
    int exe = 0, lib = 0, part = 0;
    for (const Entry& e : all) {
        const QString name = SortRules::fold(e.name), end = suffixOf(e.name);
        if (e.dir)
            continue;
        if (name.contains(unins))
            return true;
        exe += end == QLatin1String("exe") && Tidy::folderOf(e.name).isEmpty();
        lib += library.contains(end);
        part += parts.contains(end) && !e.hidden; // desktop.ini
    }
    if (general)
        return exe && lib >= 3;
    return (exe && lib) || (!above && (lib >= 2 || (exe && part)));
}

// ---------------------------------------------------------------- adlar

// Ekin önündeki ayraçlar; "P" yerine geçer
QRegularExpression tail(QString pattern) { return QRegularExpression(pattern.replace(QLatin1Char('P'), QLatin1String("[\\s_\\-.,+]"))); }

} // namespace

namespace SortRules {

QString fold(const QString& s)
{
    QString out = s;
    for (QChar& c : out) {
        if (c.unicode() == 0x130 || c.unicode() == 0x131) { // İ ı
            c = QLatin1Char('i');
            continue;
        }
        c = c.toLower();
        switch (c.unicode()) {
        case 0xE7: c = QLatin1Char('c'); break;
        case 0x11F: c = QLatin1Char('g'); break;
        case 0xF6: c = QLatin1Char('o'); break;
        case 0x15F: c = QLatin1Char('s'); break;
        case 0xFC: case 0xFB: c = QLatin1Char('u'); break;
        case 0xE2: c = QLatin1Char('a'); break;
        case 0xEE: c = QLatin1Char('i'); break;
        default: break;
        }
    }
    return out;
}

Refusal place(const QString& dir)
{
    if (dir.isEmpty() || !QFileInfo(dir).isDir())
        return Refusal::Missing;
    if (dir.startsWith(QLatin1String("//")))
        return Refusal::Drive;
    const QString home = homeDir();
    if (QDir(dir).isRoot() || home.isEmpty() || inside(home, dir) || (!QDir(parentOf(home)).isRoot() && same(parentOf(dir), parentOf(home)))) // başkasının evi de
        return Refusal::Place;
    for (const char* system : {"SystemRoot", "ProgramFiles", "ProgramFiles(x86)", "ProgramW6432", "ProgramData", "APPDATA", "LOCALAPPDATA"})
        if (const QString s = QDir::cleanPath(QDir::fromNativeSeparators(qEnvironmentVariable(system))); !s.isEmpty() && s != QLatin1String(".") && (inside(dir, s) || inside(s, dir)))
            return Refusal::Place;
    static const QSet<QString> closed = words("appdata programdata windowsapps $recycle.bin steamapps steamlibrary node_modules windows.old");
    const QStringList parts = dir.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& p : parts) {
        const QString name = fold(p);
        if (closed.contains(name) || name.startsWith(QLatin1Char('.')) || name.startsWith(QLatin1String("program files")) || name == QLatin1String("system volume information")
            || name == QLatin1String("my games") || name == QLatin1String("saved games"))
            return Refusal::Place;
    }
    if (parts.size() > 1 && parts[0].endsWith(QLatin1Char(':')) && fold(parts[1]) == QLatin1String("windows"))
        return Refusal::Place;
    for (QString up = dir; !QDir(up).isRoot(); up = parentOf(up)) // gizli bir klasörün içi başkasının işidir
        if (const auto e = FileSys::look(up); !e || e->hidden || (e->link && !e->synced))
            return e || up != dir ? Refusal::Place : Refusal::Missing;
    return FileSys::usable(dir, true) ? Refusal::None : Refusal::Drive;
}

Refusal nature(const QString& dir, const QVector<Entry>& all, bool above)
{
    const bool general = common(dir);
    if (projectSigns(all) + int(general && coding(all, general)) >= (general ? 2 : 1) || (!general && coding(all, general)))
        return Refusal::Project;
    if (program(all, general, false))
        return Refusal::Program;
    if (!above)
        return Refusal::None;
    const QString home = homeDir();
    for (QString up = parentOf(dir); !same(up, home); up = parentOf(up)) {
        if (common(up)) { // sürücünün kökü, Masaüstü, Belgeler…: yalnızca sürüm denetimi her şeyi kapsar
            for (const char* vcs : {".git", ".svn", ".hg"})
                if (FileSys::look(join(up, QLatin1String(vcs))))
                    return Refusal::Project;
        } else {
            const auto there = FileSys::list(up);
            if (!there)
                return Refusal::Place; // üstünde ne olduğu görülemiyor
            if (projectSigns(*there))
                return Refusal::Project;
            if (program(*there, false, true))
                return Refusal::Program;
        }
        if (QDir(up).isRoot())
            break;
    }
    return Refusal::None;
}

bool harmless(const QString& s)
{
    static const QRegularExpression device(QStringLiteral("^(?:con|prn|aux|nul|clock\\$|conin\\$|conout\\$|(?:com|lpt)[0-9\u00B9\u00B2\u00B3])(?:\\s*\\.|\\s*$)"),
                                           QRegularExpression::CaseInsensitiveOption);
    return !s.isEmpty() && s.size() <= 80 && s == s.trimmed() && !Tidy::oddName(s) && !s.contains(device)
        && std::none_of(s.begin(), s.end(), [](QChar c) {
               return c.unicode() < 0x20 || c.category() == QChar::Other_Control || c.category() == QChar::Other_Format || QStringLiteral("<>:\"/\\|?*").contains(c);
           });
}

QString kindOf(const QString& name)
{
    if (const QString f = Tidy::folderOf(name); !f.isEmpty())
        return f;
    static const QHash<QString, QString> more = [] {
        QHash<QString, QString> m;
        const auto add = [&m](const char* like, const char* list) { // like: aynı klasöre giden bir tür
            for (const QString& s : words(list))
                m.insert(s, Tidy::folderOf(QLatin1String("a.") + QLatin1String(like)));
        };
        add("jpg", "cr2 cr3 nef arw dng orf rw2 raf jxl");
        add("pdf", "udf eyp docm dotx pptm odg xps xlsb mobi azw3 djvu");
        add("mp4", "3gp mts m2ts flv vob");
        add("mp3", "amr aiff aif");
        return m;
    }();
    return name.lastIndexOf(QLatin1Char('.')) > 0 ? more.value(suffixOf(name)) : QString();
}

bool ordinary(const QString& name)
{
    // Programların kendi dosyaları (.db, .dat, .pst, .ini), kısayollar, web sayfaları ve tanımadıklarımız dışarıda kalır
    static const QSet<QString> more = words("psd ai cdr eps xcf sketch fig dwg dxf stl step skp csv tsv xml md log srt vtt lrc eml msg ics vcf torrent iso apk ttf otf woff2 gpx kml kmz gcode 3mf");
    return !kindOf(name).isEmpty() || more.contains(suffixOf(name));
}

bool sidecar(const QString& name)
{
    static const QSet<QString> all = words("aae xmp thm pp3 dop json xml srt sub idx ass ssa vtt lrc nfo sha1 sha256 sha512 md5 sig asc");
    return all.contains(suffixOf(name));
}

bool picture(const QString& name) { return kindOf(name) == Tidy::folderOf(QStringLiteral("a.jpg")) && !QStringList{QStringLiteral("svg"), QStringLiteral("ico")}.contains(suffixOf(name)); }

bool camera(const QString& name)
{
    static const QRegularExpression all(QStringLiteral(
        "^(?:_?(?:img|dsc|dscn|dscf|dscp|dcim|pxl|mvimg|vid|mov|mvi|wa|pano|p|c|gopr|gx|gh|gp|dji|mg|sam|hpim|cimg|imag|burst|aud|ptt|stk|csc|nor|psx)[ _\\-]?e?\\d"
        "|(?:fb.?img|snapchat|telegram|signal|instagram|received|inbound|fullsizerender|whatsapp|screen ?shot|screen.?record|ekran (?:goruntu|alinti|kayd)|photo.?\\d|image.?\\d|\\d{3}_\\d{4}))"));
    return fold(name).contains(all);
}

bool copyName(const QString& name)
{
    static const QRegularExpression mark(QStringLiteral("\\(\\d{1,3}\\)$|(?:^|[\\s_\\-.(])(?:kopya(?:si)?|copy)(?: ?\\(?\\d{1,3}\\)?)?\\)?$|^(?:copy of|kopya) "));
    return fold(name.left(name.lastIndexOf(QLatin1Char('.')))).trimmed().contains(mark);
}

std::optional<Root> rootOf(const QString& name)
{
    if (camera(name))
        return std::nullopt;
    const QString all = name.left(name.lastIndexOf(QLatin1Char('.'))).normalized(QString::NormalizationForm_C);
    QString s = fold(all);
    struct Peel {
        QRegularExpression what;
        bool version;
    };
    static const QString kMonths = QStringLiteral("ocak|subat|mart|nisan|mayis|haziran|temmuz|agustos|eylul|ekim|kasim|aralik");
    static const QVector<Peel> peels{
        {tail(QStringLiteral("P*\\(\\d{1,3}\\)$")), false},
        {tail(QStringLiteral("(?:^|P+)[(\\[]?(?:kopya(?:si)?|copy|yedek|backup|orijinal|original)\\d{0,2}[)\\]]?$")), false},
        {tail(QStringLiteral("(?:^|P+)[(\\[]?(?:son ?son|son|final|nihai|yeni|eski|guncel|guncellenmis|guncelleme|duzeltilmis|duzeltme|duzenlenmis|revize|revizyon|revised|taslak|draft|"
                             "imzali|imzasiz|imzalanmis|onayli|onaylanmis|edited|edit|new|old|latest|last|signed)\\d{0,2}[)\\]]?$")), true},
        {tail(QStringLiteral("(?:^|P+)[(\\[]?(?:v|ver|versiyon|version|surum|rev|revizyon)P?\\d{1,3}(?:[._]\\d{1,3}){0,2}[)\\]]?$")), true},
        {tail(QStringLiteral("(?<=[a-z]{4})v\\d{1,2}$")), true},
        {tail(QStringLiteral("(?:^|P+)[(\\[]?(?:\\d{4}P\\d{1,2}(?:P\\d{1,2})?|\\d{1,2}P\\d{1,2}P\\d{2,4}|(?:") + kMonths + QStringLiteral(")(?:P*\\d{4})?)[)\\]]?$")), false},
        {tail(QStringLiteral("(?:^|P+)[(\\[]?(?:no ?)?\\d{1,16}[)\\]]?$")), false},
        {tail(QStringLiteral("(?<=[a-z]{3})\\d{1,4}$")), false},
        {tail(QStringLiteral("(?:P*[\\p{So}\\p{Sk}\\x{200D}\\x{FE0F}])+$")), false}, // emoji
        {tail(QStringLiteral("P+$")), false},
    };
    Root out;
    for (bool more = true; more;) {
        more = false;
        for (const Peel& p : peels) {
            const auto m = p.what.match(s);
            if (!m.hasMatch() || !m.capturedLength())
                continue;
            if (!m.capturedStart()) // adın tamamı ekten ibaret: "son.docx", "2026.pdf"
                return std::nullopt;
            s.truncate(m.capturedStart());
            out.version = out.version || p.version;
            more = true;
            break;
        }
    }
    static const QRegularExpression gaps(QStringLiteral("[\\s_\\-.,+]+")), notLetter(QStringLiteral("[^\\p{L}]"));
    out.key = QString(s).replace(gaps, QStringLiteral(" ")).trimmed();
    const qsizetype letters = QString(out.key).remove(notLetter).size();
    static const QRegularExpression general(QStringLiteral(
        "^(?:foto|fotograf|fotolar|photo|photos|resim|resimler|gorsel|image|images|picture|video|videolar|film|ses|ses kaydi|kayit|recording|audio|scan|scanned|tarama|taranan|taranmis|"
        "belge|belgeler|document|documents|doc|dosya|file|files|indir|indirme|indirilen|download|downloads|adsiz(?: .*)?|untitled(?: .*)?|isimsiz|unnamed|unknown|"
        "yeni (?:metin|microsoft|sikistirilmis|zengin).*|new (?:text|microsoft|rich|compressed).*|metin belgesi|microsoft .* belgesi|deneme|test|"
        "setup|install|installer|kurulum|capture|snap|snip|export|output|cikti|temp|tmp|data|page|sayfa|slide|slayt|part|parca|bolum|track|clip|klip|img|vid|not|notlar|note|notes)$"));
    // Harfle rakamın iç içe geçtiği uzun parça rastgele bir addır (uuid, özet, indirme kimliği)
    static const QRegularExpression random(QStringLiteral(
        "(?:^| )(?=[a-z0-9]{8,}(?: |$))(?:[a-z]+\\d+[a-z]|\\d+[a-z]+\\d)|^[0-9a-f]{8} [0-9a-f]{3,4}(?: |$)"));
    if ((letters < 3 && out.key != QLatin1String("cv")) || out.key.contains(general) || out.key.contains(random))
        return std::nullopt;
    out.title = all.left(s.size()).replace(QLatin1Char('_'), QLatin1Char(' ')).simplified();
    while (!out.title.isEmpty() && QStringLiteral(" -.,+").contains(out.title.front()))
        out.title.remove(0, 1);
    return harmless(out.title) ? std::optional(out) : std::nullopt;
}

} // namespace SortRules
