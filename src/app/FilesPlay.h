#pragma once

#include "Play.h"

#include <QString>
#include <functional>
#include <memory>

// Dosya huylarının oyunları; yalnızca gösterirler, dosyaya dokunmazlar.

// Gardi yere saçılan kâğıtları toplayıp dolaba kaldırır, porsuk çukur kazıp gömer (7-8 saniye)
std::unique_ptr<Playground::Activity> makeFiling(Playground* pg);
// Yeni inen dosyayı havada tutup bakar; kâğıda tıklanırsa clicked bir kez çağrılır
std::unique_ptr<Playground::Activity> makeCatch(Playground* pg, const QString& file, std::function<void()> clicked);
