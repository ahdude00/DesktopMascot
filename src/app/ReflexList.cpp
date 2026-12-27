#include "Reflexes.h"

// Bütün huylar; menüdeki sıraları da budur. Her huyun dosyası bir makeXxx() verir: burada bir bildirim, aşağıda bir satır.
//   std::unique_ptr<Reflex> makeXxx();
std::unique_ptr<Reflex> makeTyping();

std::vector<std::unique_ptr<Reflex>> allReflexes()
{
    std::vector<std::unique_ptr<Reflex>> all;
    all.push_back(makeTyping());
    return all;
}
