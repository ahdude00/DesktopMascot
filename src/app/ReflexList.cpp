#include "Reflexes.h"

// Bütün huylar; menüdeki sıraları da budur. Her huyun dosyası bir makeXxx() verir: burada bir bildirim, aşağıda bir satır.
//   std::unique_ptr<Reflex> makeXxx();
std::unique_ptr<Reflex> makeFiles();
std::unique_ptr<Reflex> makeArrived();
std::unique_ptr<Reflex> makeDisk();

std::vector<std::unique_ptr<Reflex>> allReflexes()
{
    std::vector<std::unique_ptr<Reflex>> all;
    // all.push_back(makeXxx());
    all.push_back(makeFiles());
    all.push_back(makeArrived());
    all.push_back(makeDisk());
    return all;
}
