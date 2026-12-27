#pragma once

#include "Play.h"

#include <memory>

// Pil, sıcak ve internet huylarının oyunları. Huy ile oyun küçük bir kutuyu paylaşır; ikisi de önce yıkılabilir.

// Fişten elektrik yer. fed: 0..1, ne kadar doyduğu
std::unique_ptr<Playground::Activity> makeFeast(Playground* pg, std::shared_ptr<double> fed);

// Sıcaktan bunalınca serinler: Gardi yelpazelenir, porsuk vantilatörün önüne serilir
std::unique_ptr<Playground::Activity> makeCooling(Playground* pg);

struct Repair {
    bool back = false;    // huy yazar: internet geldi; sahne açıkken de değişebilir
    bool cheered = false; // oyun yazar: buna sevindi
};
// Kopan internet kablosunu ısırıp onarmaya çalışır; internet baştan gelmişse yalnızca sevinir
std::unique_ptr<Playground::Activity> makeMending(Playground* pg, std::shared_ptr<Repair> repair);
