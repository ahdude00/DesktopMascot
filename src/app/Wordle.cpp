#include "Wordle.h"
#include "Util.h"

#include <QHash>
#include <QSettings>
#include <QStringList>
#include <algorithm>

namespace Wordle {
namespace {

// Türkçe metinlerde harf sıklığı (%)
const QHash<QChar, double>& frequencies()
{
    static const QHash<QChar, double> f = [] {
        const QString letters = QStringLiteral("aeinrlıkdmyutsboüşzghğçvcöpfj");
        const double pct[] = {11.92, 8.91, 8.60, 7.49, 6.95, 5.92, 5.11, 4.68, 4.70, 3.75, 3.34, 3.24, 3.01, 3.01, 2.84,
                              2.48,  1.97, 1.78, 1.50, 1.25, 1.21, 1.13, 1.15, 0.96, 0.96, 0.78, 0.89, 0.44, 0.03};
        QHash<QChar, double> h;
        for (int i = 0; i < letters.size(); ++i)
            h.insert(letters.at(i), pct[i]);
        return h;
    }();
    return f;
}

bool isVowel(QChar c) { return QStringLiteral("aeıioöuü").contains(c); }

// Harfleri birbirinden farklı, sözlükte olan kelimeler. Yanlışlıkla eklenen tekrarlı ya da
// yanlış uzunluktaki kelimeler words() içinde elenir.
QString rawList(int length)
{
    switch (length) {
    case 5:
        return QStringLiteral(
            "kalem sarık elmas kiraz nakil liman ilmek direk kadın kenar emlak deniz yemin sinek serin karne metin "
            "demir yarın talim selam kader delik telaş lider ikram sakin tekin nadir kumar dinar rakım merak kalın "
            "yalın salon limon karın tarım sınav örnek akrep ekran lanet terim resim dolma siren keman marul simge "
            "ırmak nikel sirke esnaf likör");
    case 6:
        return QStringLiteral(
            "kartel kanser mantık kardeş melodi tarçın salkım kalite derman kadife metrik yemlik minder telsiz "
            "terlik milyar dinamo karton termal sinema reklam kerpiç adliye kamyon mektup mevsim yetkin dirsek "
            "kalbur yalnız teslim minare terazi market mendil inatçı platin sincap orkide nergis kumral dalgıç "
            "korsan yorgan kervan dalgın kimyon kandil");
    case 7:
        return QStringLiteral(
            "sendika seramik derslik emlakçı madenci meraklı sertlik tarihçe maskeli kitapçı bilardo trilyon "
            "karides domates mineral kristal nakliye realist melodik kalpsiz palmiye kalibre realizm manikür "
            "kartopu pelikan nilüfer begonya yasemin ıhlamur senaryo daktilo telgraf klarnet kemancı fasulye "
            "ıstakoz kasiyer");
    case 8:
        return QStringLiteral(
            "endüstri kamyonet milyoner kalsiyum sendikal sinemacı reklamcı mezarlık kimyager terminal tarihsel "
            "tirbuşon kurabiye demirbaş romantik solungaç flamingo mühendis kıymetli silahşor demokrat diplomat "
            "festival minyatür");
    }
    return {};
}

double score(const QString& w)
{
    double s = 0;
    for (QChar c : w)
        s += frequencies().value(c);
    // Ünlüleri dengeli olan kelime hem yerleri hem harfleri daha iyi eler
    const int v = int(std::count_if(w.begin(), w.end(), isVowel));
    const int ideal = w.size() <= 5 ? 2 : 3;
    return s - 3.0 * std::abs(v - ideal);
}

struct Entry {
    QString word;
    double score;
};

const QList<Entry>& words(int length)
{
    static QHash<int, QList<Entry>> cache;
    auto it = cache.find(length);
    if (it != cache.end())
        return it.value();
    QList<Entry> list;
    for (const QString& w : rawList(length).split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        if (w.size() != length)
            continue;
        bool unique = true;
        for (QChar c : w)
            unique = unique && w.count(c) == 1;
        if (unique)
            list.append({w, score(w)});
    }
    std::sort(list.begin(), list.end(), [](const Entry& a, const Entry& b) { return a.score > b.score; });
    return cache.insert(length, list).value();
}

int overlap(const QString& a, const QString& b)
{
    int n = 0;
    for (QChar c : a)
        n += b.contains(c);
    return n;
}

// Skora göre ağırlıklı, rastgele seçim
QString weightedPick(const QList<Entry>& pool)
{
    double total = 0;
    for (const Entry& e : pool)
        total += e.score * e.score;
    double r = rnd01() * total;
    for (const Entry& e : pool) {
        r -= e.score * e.score;
        if (r <= 0)
            return e.word;
    }
    return pool.last().word;
}

} // namespace

QString upper(const QString& word)
{
    QString out;
    for (QChar c : word)
        out += c == QLatin1Char('i') ? QChar(0x130) : c.toUpper(); // ı → I zaten doğru
    return out;
}

Tip suggest(int length)
{
    const QList<Entry>& all = words(length);
    Tip tip{};
    if (all.isEmpty())
        return tip;

    QSettings s;
    const QString key = QStringLiteral("wordle/recent%1").arg(length);
    QStringList recent = s.value(key).toStringList();
    const qsizetype memory = all.size() * 2 / 3; // listenin üçte ikisi dolmadan tekrar yok

    // Çoğunlukla en güçlü %60'tan; arada bir de "cesur" seçim, sondaki nadir harflilerden
    tip.wild = rnd01() < 0.15;
    const qsizetype strong = std::max<qsizetype>(6, all.size() * 6 / 10);
    QList<Entry> pool;
    for (qsizetype i = 0; i < all.size(); ++i)
        if ((tip.wild ? i >= strong : i < strong) && !recent.contains(all[i].word))
            pool.append(all[i]);
    if (pool.isEmpty()) { // hepsi yakın zamanda kullanıldıysa en eskiyi serbest bırak
        for (const Entry& e : all)
            if (!recent.mid(recent.size() / 2).contains(e.word))
                pool.append(e);
        tip.wild = false;
    }
    tip.word = weightedPick(pool.isEmpty() ? all : pool);

    // İkinci hamle: ilkiyle en az ortak harfi olanlar (azsa bir fazlası da) arasından, güçlülerden rastgele
    int best = length;
    for (const Entry& e : all)
        if (e.word != tip.word)
            best = std::min(best, overlap(tip.word, e.word));
    QList<Entry> seconds;
    for (int limit = best; seconds.size() < 4 && limit <= best + 1; ++limit) {
        seconds.clear();
        for (const Entry& e : all)
            if (e.word != tip.word && overlap(tip.word, e.word) <= limit)
                seconds.append(e);
    }
    if (!seconds.isEmpty()) {
        tip.second = seconds.at(int(rnd01() * std::min<qsizetype>(5, seconds.size())) % seconds.size()).word;
        tip.shared = overlap(tip.word, tip.second);
    }

    for (QChar c : tip.word)
        tip.coverage += frequencies().value(c);
    tip.vowels = int(std::count_if(tip.word.begin(), tip.word.end(), isVowel));

    recent.append(tip.word);
    while (recent.size() > memory)
        recent.removeFirst();
    s.setValue(key, recent);
    return tip;
}

} // namespace Wordle
