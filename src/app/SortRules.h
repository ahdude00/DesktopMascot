#pragma once

#include "Sorting.h"

#include <optional>

// Klasör düzenlemenin kuralları: neresi düzenlenir, hangi dosya oynatılabilir, hangileri birbirine aittir.
// Hepsi "emin değilse dokunma" yönünde yanılır.
namespace SortRules {

Sorting::Refusal place(const QString& dir);   // ev, sürücü kökü, sistem ve program yerleri, başka disk. dir: canonicalFilePath
Sorting::Refusal nature(const QString& dir, const QVector<FileSys::Entry>& all, bool above = true); // proje ya da program; above: üstündekilere de bak
bool harmless(const QString& folder);         // tek düzeyli, Windows'ta sorun çıkarmayacak bir klasör adı

QString fold(const QString& s);               // karşılaştırmak için: küçük harf, Türkçe harfler sade. Uzunluk değişmez
QString kindOf(const QString& name);          // Tidy::folderOf + elle verilen klasörde çıkabilecek birkaç tür daha
bool ordinary(const QString& name);           // kendi başına duran, taşınınca bir şey bozulmayan dosya
bool sidecar(const QString& name);            // yanındaki aynı adlı dosyayı anlatan küçük dosya (.aae, .xmp, .srt…)
bool picture(const QString& name);
bool camera(const QString& name);             // adını telefon ya da makine vermiş
bool copyName(const QString& name);           // "a (1).pdf", "a - Kopya.pdf"

struct Root {
    QString key;          // aynı olanlar birbirine aittir
    QString title;        // insanın yazdığı hâli
    bool version = false; // adında açık bir sürüm işareti vardı: v2, son, taslak…
};
std::optional<Root> rootOf(const QString& name); // sürüm, kopya, tarih ve numara ekleri soyulmuş ad; genel bir adsa boş

} // namespace SortRules
