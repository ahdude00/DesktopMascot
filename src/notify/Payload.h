#pragma once

#include <cstddef>
#include <string>

// Hook JSON'undan yalnızca Gardi'nin kullandığı alanları ayıklar. PostToolUse gibi olaylarda araç çıktısı
// (ör. okunan bir görsel) megabaytlarca olabilir; hepsini boruya yazmak hem yavaş hem gereksiz.
namespace Payload {

constexpr std::size_t kMaxValue = 16 * 1024; // bundan uzun alanlar atlanır

inline bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

// i, açılış tırnağında; dönüş kapanış tırnağından sonrası. Metin yarım kalmışsa npos.
inline std::size_t skipString(const std::string& s, std::size_t i)
{
    for (++i; i < s.size(); ++i) {
        if (s[i] == '\\')
            ++i;
        else if (s[i] == '"')
            return i + 1;
    }
    return std::string::npos;
}

inline std::size_t skipValue(const std::string& s, std::size_t i)
{
    if (i >= s.size())
        return std::string::npos;
    if (s[i] == '"')
        return skipString(s, i);
    if (s[i] != '{' && s[i] != '[') { // sayı, true, false, null
        while (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ']')
            ++i;
        return i < s.size() ? i : std::string::npos;
    }
    int depth = 0;
    while (i < s.size()) {
        const char c = s[i];
        if (c == '"') {
            i = skipString(s, i);
            if (i == std::string::npos)
                return i;
            continue;
        }
        ++i;
        if (c == '{' || c == '[')
            ++depth;
        else if ((c == '}' || c == ']') && --depth == 0)
            return i;
    }
    return std::string::npos;
}

// Tek satırlık küçük bir JSON nesnesi döndürür; girdi nesne değilse "null". Girdi yarıda kesilmişse
// o noktaya kadar okunan alanlar korunur.
inline std::string compact(const std::string& s)
{
    std::size_t i = 0;
    while (i < s.size() && isSpace(s[i]))
        ++i;
    if (i >= s.size() || s[i] != '{')
        return "null";
    ++i;
    std::string out = "{";
    for (;;) {
        while (i < s.size() && (isSpace(s[i]) || s[i] == ','))
            ++i;
        if (i >= s.size() || s[i] != '"')
            break;
        const std::size_t keyEnd = skipString(s, i);
        if (keyEnd == std::string::npos)
            break;
        const std::string key = s.substr(i, keyEnd - i); // tırnaklarıyla
        i = keyEnd;
        while (i < s.size() && isSpace(s[i]))
            ++i;
        if (i >= s.size() || s[i] != ':')
            break;
        ++i;
        while (i < s.size() && isSpace(s[i]))
            ++i;
        const std::size_t end = skipValue(s, i);
        if (end == std::string::npos)
            break;
        const bool wanted = key == "\"session_id\"" || key == "\"cwd\"" || key == "\"message\"" || key == "\"notification_type\"";
        if (wanted && s[i] == '"' && end - i <= kMaxValue) {
            if (out.size() > 1)
                out += ',';
            out += key;
            out += ':';
            out.append(s, i, end - i);
        }
        i = end;
    }
    out += '}';
    // Tek satır olmalı: JSON içindeki satır sonları zaten kaçışlıdır, ham olanlar boşluk olur.
    for (char& c : out) {
        if (c == '\n' || c == '\r')
            c = ' ';
    }
    return out;
}

} // namespace Payload
