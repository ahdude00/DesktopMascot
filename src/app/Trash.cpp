#include "Drives.h"

#include <algorithm>

namespace Trash {

Sum sum(const QVector<Drives::Bin>& all)
{
    Sum s;
    for (const Drives::Bin& b : all) {
        s.bytes += b.bytes;
        s.items += b.items;
    }
    return s;
}

bool covers(const Drives::Bin& asked, const Drives::Bin& now)
{
    return now.drive == asked.drive && now.bytes <= asked.bytes && now.items <= asked.items && asked.names.contains(now.names);
}

Emptied empty(const QVector<Drives::Bin>& asked, const std::function<void()>& started)
{
    Emptied out;
    // Önce hepsine bakılır: biri değiştiyse hiçbirine dokunulmaz
    for (const Drives::Bin& a : asked) {
        const std::optional<Drives::Bin> now = Drives::bin(a.drive);
        if (!now)
            return out;
        if (!covers(a, *now)) {
            out.how = Emptied::How::Changed;
            return out;
        }
    }
    bool begun = false, any = false;
    for (const Drives::Bin& a : asked) {
        const std::optional<Drives::Bin> before = Drives::bin(a.drive); // öncekini boşaltmak dakikalar sürmüş olabilir
        if (!before || !covers(a, *before)) {
            out.left = true;
            continue;
        }
        if (before->items <= 0) // kendin boşaltmışsın
            continue;
        any = true;
        if (!begun && started)
            started();
        begun = true;
        Drives::emptyBin(a.drive); // dönen değere değil, ne kaldığına bakılır
        const std::optional<Drives::Bin> after = Drives::bin(a.drive);
        if (!after) {
            out.left = true;
            continue;
        }
        const Sum gone{std::max<qint64>(0, before->bytes - after->bytes), std::max<qint64>(0, before->items - after->items)};
        out.freed.bytes += gone.bytes;
        out.freed.items += gone.items;
        out.left |= after->items > 0;
    }
    if (out.freed.items > 0)
        out.how = Emptied::How::Yes;
    else if (!any && !out.left)
        out.how = Emptied::How::Already;
    return out;
}

} // namespace Trash
