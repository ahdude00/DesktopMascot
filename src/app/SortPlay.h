#pragma once

#include "Play.h"

#include <memory>

// Klasör düzenlemenin gösterileri; yalnızca gösterirler, dosyaya dokunmazlar.

// Önündeki klasöre eğilip karıştırır; *enough true olunca bırakır
std::unique_ptr<Playground::Activity> makeRummage(Playground* pg, std::shared_ptr<bool> enough);
// Gardi klasörden fışkıran kâğıtları etiketli dolaba atar, porsuk içine dalıp savurarak yığınlara ayırır (7-9 saniye)
std::unique_ptr<Playground::Activity> makeSorting(Playground* pg);
