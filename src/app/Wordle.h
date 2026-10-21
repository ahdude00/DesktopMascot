#pragma once

#include <QString>

// Türkçe Wordle için açılış kelimesi önerileri (5–8 harf).
namespace Wordle {

struct Tip {
    QString word;     // önerilen ilk kelime (küçük harf)
    QString second;   // ilkiyle ortak harfi olmayan (ya da en az olan) ikinci hamle
    int shared;       // iki kelimenin ortak harf sayısı
    double coverage;  // kelimenin harflerinin Türkçe metindeki toplam sıklığı, %
    int vowels;
    bool wild;        // "cesur" öneri: istatistiğin dışından, nadir harfli
};

// Son önerilenleri hatırlar (QSettings), aynı kelimeyi kısa sürede tekrar vermez.
Tip suggest(int length);

// Türkçe büyük harf: i → İ, ı → I
QString upper(const QString& word);

} // namespace Wordle
