#pragma once

#include <QDate>
#include <QString>
#include <functional>
#include <optional>

// Bir dosyanın hangi gün çekildiğini bulur: önce içindeki kayıttan, yoksa adından. Dosyayı açmaz, kendine verilen
// okuyucuyla birkaç küçük parça okur; içeriğe güvenmez (bozuk ya da kötü niyetli dosya en çok "bilmiyorum" dedirtir).
namespace Photo {

using Read = std::function<qint64(qint64 at, char* to, qint64 count)>; // okunan bayt; hatada <= 0

bool sane(const QDate& day);              // 1980'den eski ve gelecekte olan tarih saat ayarı bozuk demektir
std::optional<QDate> taken(const Read& read, qint64 size); // JPEG, TIFF ve ham türevleri, HEIC/AVIF, PNG, WebP, MP4/MOV
std::optional<QDate> fromName(const QString& name);        // IMG_20260412_…, 2026-04-12, 12.04.2026, Nisan 2026…; iki ayrı tarih varsa boş
bool stamped(const QString& name);        // adı, çeken cihazın ya da gönderen uygulamanın yazdığı tarihi taşıyor: içine bakmaya gerek yok

} // namespace Photo
