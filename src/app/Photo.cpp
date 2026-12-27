#include "Photo.h"

#include "SortRules.h"

#include <QDateTime>
#include <QRegularExpression>
#include <QVector>
#include <algorithm>
#include <cstring>

namespace {

constexpr int kReads = 64;        // en çok bu kadar kez diske gider
constexpr int kWindow = 8 * 1024; // her seferinde okunan
constexpr int kSteps = 256;       // bölüm, kutu, parça: hepsinin üst sınırı

// Sınırları denetleyen okuyucu: dosyanın dışına çıkan ya da bütçeyi aşan her okuma false döner
class Bytes {
public:
    Bytes(const Photo::Read& read, qint64 size) : m_read(read), m_size(size) {}
    qint64 size() const { return m_size; }

    bool get(qint64 at, void* to, qint64 count)
    {
        if (at < 0 || count < 0 || count > kWindow || at > m_size || count > m_size - at)
            return false;
        if (at < m_at || at + count > m_at + m_have) {
            if (++m_reads > kReads)
                return false;
            m_at = at;
            m_have = m_read(at, m_buf, std::min<qint64>(kWindow, m_size - at));
            if (m_have < count) {
                m_have = 0;
                return false;
            }
        }
        std::memcpy(to, m_buf + (at - m_at), size_t(count));
        return true;
    }
    // n baytlık sayı (en çok 8)
    std::optional<quint64> number(qint64 at, int n, bool little = false)
    {
        uchar b[8];
        if (n < 0 || n > 8 || !get(at, b, n))
            return std::nullopt;
        quint64 v = 0;
        for (int i = 0; i < n; ++i)
            v = v << 8 | b[little ? n - 1 - i : i];
        return v;
    }
    bool is(qint64 at, const char* text)
    {
        char b[16];
        const qint64 n = qint64(std::strlen(text));
        return n <= qint64(sizeof b) && get(at, b, n) && !std::memcmp(b, text, size_t(n));
    }

private:
    const Photo::Read& m_read;
    const qint64 m_size;
    char m_buf[kWindow];
    qint64 m_at = 0, m_have = 0;
    int m_reads = 0;
};

using Day = std::optional<QDate>;

Day checked(int y, int m, int d)
{
    const QDate day(y, m, d);
    return Photo::sane(day) ? Day(day) : std::nullopt;
}

// [base, end) arasındaki TIFF: ilk dizin -> EXIF dizini -> çekildiği an. Zinciri izlemez, geri dönmez.
Day tiff(Bytes& f, qint64 base, qint64 end)
{
    const bool little = f.is(base, "II");
    if ((!little && !f.is(base, "MM")) || end > f.size())
        return std::nullopt;
    const auto num = [&](qint64 at, int n) { return at >= 0 && at <= end - base - n ? f.number(base + at, n, little) : std::nullopt; };
    const auto find = [&](qint64 dir, quint64 tag, quint64 type) -> std::optional<qint64> { // kaydın değer alanının yeri
        const auto count = num(dir, 2);
        for (qint64 i = 0; count && i < std::min<qint64>(qint64(*count), kSteps); ++i) {
            const qint64 at = dir + 2 + i * 12;
            const auto t = num(at, 2), k = num(at + 2, 2);
            if (!t || !k)
                break;
            if (*t == tag && *k == type)
                return at + 4;
        }
        return std::nullopt;
    };
    const auto first = num(4, 4);
    const auto link = first ? find(qint64(*first), 0x8769, 4) : std::nullopt;
    const auto exif = link ? num(*link + 4, 4) : std::nullopt;
    if (!exif)
        return std::nullopt;
    for (const quint64 tag : {0x9003, 0x9004}) { // DateTimeOriginal, DateTimeDigitized: "2026:04:12 15:30:12"
        const auto e = find(qint64(*exif), tag, 2);
        const auto count = e ? num(*e, 4) : std::nullopt, at = e ? num(*e + 4, 4) : std::nullopt;
        char s[10];
        if (!count || !at || *count < 10 || qint64(*at) > end - base - 10 || !f.get(base + qint64(*at), s, 10))
            continue;
        const auto digits = [&s](int from, int n) {
            int v = 0;
            for (int i = from; i < from + n; ++i)
                v = v < 0 || s[i] < '0' || s[i] > '9' ? -1 : v * 10 + (s[i] - '0');
            return v;
        };
        if (const Day d = checked(digits(0, 4), digits(5, 2), digits(8, 2)))
            return d;
    }
    return std::nullopt;
}

Day jpeg(Bytes& f)
{
    qint64 at = 2;
    for (int i = 0; i < kSteps; ++i) {
        const auto mark = f.number(at, 2);
        if (mark && *mark == 0xFFFF) { // dolgu
            ++at;
            continue;
        }
        const auto size = f.number(at + 2, 2);
        if (!mark || !size || *mark < 0xFFC0 || *mark == 0xFFDA || *mark == 0xFFD9 || *size < 2) // görüntü başladı
            break;
        if (*mark == 0xFFE1 && *size >= 16 && f.is(at + 4, "Exif"))
            return tiff(f, at + 10, std::min(f.size(), at + 2 + qint64(*size)));
        at += 2 + qint64(*size);
    }
    return std::nullopt;
}

Day png(Bytes& f)
{
    qint64 at = 8;
    for (int i = 0; i < kSteps; ++i) {
        const auto size = f.number(at, 4);
        if (!size || qint64(*size) > f.size() - at - 12)
            break;
        if (f.is(at + 4, "eXIf"))
            return tiff(f, at + 8, at + 8 + qint64(*size));
        at += 12 + qint64(*size);
    }
    return std::nullopt;
}

Day webp(Bytes& f)
{
    qint64 at = 12;
    for (int i = 0; i < kSteps; ++i) {
        const auto size = f.number(at + 4, 4, true);
        if (!size || qint64(*size) > f.size() - at - 8)
            break;
        if (f.is(at, "EXIF")) {
            const qint64 from = at + 8 + (f.is(at + 8, "Exif") ? 6 : 0);
            return tiff(f, from, at + 8 + qint64(*size));
        }
        at += 8 + qint64(*size) + qint64(*size & 1);
    }
    return std::nullopt;
}

struct Box {
    qint64 at = 0, end = 0; // içeriği
};
// [from, to) içindeki `type` kutusu (ISO BMFF)
std::optional<Box> box(Bytes& f, qint64 from, qint64 to, const char* type)
{
    for (int i = 0; i < kSteps && from >= 0 && from <= to - 8; ++i) {
        auto size = f.number(from, 4);
        qint64 head = 8;
        if (size && *size == 1) {
            size = f.number(from + 8, 8);
            head = 16;
        } else if (size && *size == 0) {
            size = quint64(to - from);
        }
        if (!size || *size < quint64(head) || *size > quint64(to - from))
            break;
        if (f.is(from + 4, type))
            return Box{from + head, from + qint64(*size)};
        from += qint64(*size);
    }
    return std::nullopt;
}

Day movie(Bytes& f)
{
    const auto moov = box(f, 0, f.size(), "moov");
    const auto head = moov ? box(f, moov->at, moov->end, "mvhd") : std::nullopt;
    const auto kind = head ? f.number(head->at, 1) : std::nullopt;
    const auto made = kind ? f.number(head->at + 4, *kind == 1 ? 8 : 4) : std::nullopt; // 1904'ten beri saniye, UTC
    if (!made || *made < 2082844800ULL || *made > 2082844800ULL + 0xFFFFFFFFULL)
        return std::nullopt;
    const QDate d = QDateTime::fromSecsSinceEpoch(qint64(*made - 2082844800ULL)).date();
    return Photo::sane(d) ? Day(d) : std::nullopt;
}

// HEIC/AVIF: meta/iinf'te Exif türündeki öğe, yeri meta/iloc'ta
Day heif(Bytes& f)
{
    auto meta = box(f, 0, f.size(), "meta");
    if (!meta)
        return std::nullopt;
    meta->at += 4; // sürüm ve bayraklar
    const auto info = box(f, meta->at, meta->end, "iinf"), place = box(f, meta->at, meta->end, "iloc");
    const auto infoKind = info ? f.number(info->at, 1) : std::nullopt, kind = place ? f.number(place->at, 1) : std::nullopt;
    if (!infoKind || !kind || *kind > 2)
        return std::nullopt;

    std::optional<quint64> id;
    qint64 at = info->at + (*infoKind == 0 ? 6 : 8);
    for (int i = 0; i < 4 * kSteps && at < info->end; ++i) {
        const auto size = f.number(at, 4), v = f.number(at + 8, 1);
        if (!size || !v || *size < 12 || *size > quint64(info->end - at))
            return std::nullopt;
        const int wide = *v == 2 ? 2 : 4;
        if (*v >= 2 && f.is(at + 12 + wide + 2, "Exif")) {
            id = f.number(at + 12, wide);
            break;
        }
        at += qint64(*size);
    }
    const auto sizes = f.number(place->at + 4, 2);
    if (!id || !sizes)
        return std::nullopt;
    const int offset = int(*sizes >> 12 & 15), length = int(*sizes >> 8 & 15), base = int(*sizes >> 4 & 15), index = *kind ? int(*sizes & 15) : 0;
    const int wide = *kind == 2 ? 4 : 2;
    const auto count = f.number(place->at + 6, wide);
    at = place->at + 6 + wide;
    for (quint64 i = 0; count && i < std::min<quint64>(*count, 4 * kSteps) && at < place->end; ++i) {
        const auto item = f.number(at, wide);
        at += wide;
        const auto way = *kind ? f.number(at, 2) : std::optional<quint64>(0);
        at += (*kind ? 2 : 0) + 2; // data_reference_index
        const auto from = f.number(at, base), parts = f.number(at + base, 2);
        at += base + 2;
        if (!item || !way || !from || !parts)
            return std::nullopt;
        if (*item == *id) {
            const auto more = f.number(at + index, offset), size = f.number(at + index + offset, length);
            const quint64 all = quint64(f.size());
            if ((*way & 15) || !*parts || !more || !size || *from > all || *more > all - *from || *size > all - *from - *more || *size < 4)
                return std::nullopt;
            const qint64 begin = qint64(*from + *more), end = begin + qint64(*size);
            const auto skip = f.number(begin, 4); // TIFF başlığına kadar
            return skip && qint64(*skip) < end - begin - 4 ? tiff(f, begin + 4 + qint64(*skip), end) : std::nullopt;
        }
        at += qint64(*parts) * (index + offset + length);
    }
    return std::nullopt;
}

// Addaki tarihler; gün ayın önünde (12.04.2026)
QVector<QDate> datesIn(const QString& name)
{
    static const QRegularExpression all(QStringLiteral(
        "(?<!\\d)(?:((?:19|20)\\d\\d)([-_. ]?)(0[1-9]|1[0-2])\\2(0[1-9]|[12]\\d|3[01])(?=\\d{6}(?!\\d)|\\d{9}(?!\\d)|(?!\\d))"
        "|(0?[1-9]|[12]\\d|3[01])([-_. ])(0?[1-9]|1[0-2])\\6((?:19|20)\\d\\d)(?!\\d))"));
    QVector<QDate> out;
    for (auto it = all.globalMatch(name); it.hasNext();) {
        const auto m = it.next();
        const Day d = m.capturedLength(1) ? checked(m.captured(1).toInt(), m.captured(3).toInt(), m.captured(4).toInt())
                                          : checked(m.captured(8).toInt(), m.captured(7).toInt(), m.captured(5).toInt());
        if (d && !out.contains(*d))
            out << *d;
    }
    return out;
}

} // namespace

namespace Photo {

bool sane(const QDate& day)
{
    return day.isValid() && day > QDate(1980, 1, 1) && day <= QDate::currentDate().addDays(1); // 1.1.1980: tarihi hiç kurulmamış
}

std::optional<QDate> taken(const Read& read, qint64 size)
{
    Bytes f(read, size);
    if (f.is(0, "\xFF\xD8\xFF"))
        return jpeg(f);
    if (f.is(0, "\x89PNG"))
        return png(f);
    if (f.is(0, "RIFF") && f.is(8, "WEBP"))
        return webp(f);
    if (f.is(0, "II*") || f.is(0, "MM") || f.is(0, "IIU") || f.is(0, "IIRO"))
        return tiff(f, 0, size);
    if (f.is(4, "ftyp")) {
        for (const char* still : {"heic", "heix", "hevc", "heim", "heis", "mif1", "msf1", "avif", "avis"})
            if (f.is(8, still))
                return heif(f);
        return movie(f);
    }
    if (f.is(4, "moov") || f.is(4, "mdat") || f.is(4, "wide") || f.is(4, "free")) // eski .mov
        return movie(f);
    return std::nullopt;
}

std::optional<QDate> fromName(const QString& name)
{
    static const QRegularExpression ms(QStringLiteral("^(?:FB_IMG|received|inbound)_?(1[0-9]{12})(?!\\d)"), QRegularExpression::CaseInsensitiveOption);
    if (const auto m = ms.match(name); m.hasMatch()) {
        const QDate d = QDateTime::fromMSecsSinceEpoch(m.captured(1).toLongLong()).date();
        return sane(d) ? Day(d) : std::nullopt;
    }
    QVector<QDate> all = datesIn(name);
    if (all.isEmpty()) { // "Elektrik Faturası Nisan 2026"
        static const QStringList months = QStringLiteral("ocak subat mart nisan mayis haziran temmuz agustos eylul ekim kasim aralik").split(QLatin1Char(' '));
        static const QRegularExpression month(QStringLiteral("(?<![a-z])(%1)[ _\\-.]*((?:19|20)\\d\\d)(?!\\d)").arg(months.join(QLatin1Char('|'))));
        for (auto it = month.globalMatch(SortRules::fold(name)); it.hasNext();) {
            const auto m = it.next();
            if (const Day d = checked(m.captured(2).toInt(), int(months.indexOf(m.captured(1))) + 1, 1); d && !all.contains(*d))
                all << *d;
        }
    }
    return all.size() == 1 ? Day(all.first()) : std::nullopt;
}

bool stamped(const QString& name)
{
    static const QRegularExpression known(QStringLiteral(
        "^(?:(?:IMG|VID|PXL|MVIMG|PANO|BURST|Screenshot|Screen_?Recording|Screenrecorder|Record)?[-_]?20\\d{6}[-_]\\d{6}"
        "|(?:IMG|VID|AUD|PTT|DOC|STK)-20\\d{6}-WA\\d+"
        "|WhatsApp (?:Image|Video|Audio|Ptt|Görsel|Ses) 20\\d\\d-"
        "|(?:Screenshot|Ekran görüntüsü|Ekran Görüntüsü)[ _]20\\d\\d-)"), QRegularExpression::CaseInsensitiveOption);
    return name.contains(known) && fromName(name);
}

} // namespace Photo
