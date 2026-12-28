#include "ClaudeSetup.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <cstring>
#include <memory>
#include <vector>

namespace {

// Metindeki yeri bilinen bir JSON değeri
struct Node {
    enum Type { Object, Array, String, Other } type = Other;
    qsizetype start = 0, end = 0; // [start, end)
    struct Member {
        QString key;
        qsizetype at; // anahtarın (dizide değerin) başladığı yer
        std::unique_ptr<Node> value;
    };
    std::vector<Member> items;
    QString text; // String ise

    const Node* find(const char* key) const
    {
        for (const Member& m : items)
            if (m.key == QLatin1String(key))
                return m.value.get();
        return nullptr;
    }
};

class Parser {
public:
    explicit Parser(const QByteArray& s) : m_s(s) {}
    std::unique_ptr<Node> parse()
    {
        if (m_s.startsWith("\xEF\xBB\xBF"))
            m_i = 3;
        std::unique_ptr<Node> root = value(0);
        space();
        return m_ok && m_i == m_s.size() ? std::move(root) : nullptr;
    }

private:
    void space()
    {
        while (m_i < m_s.size() && (m_s[m_i] == ' ' || m_s[m_i] == '\t' || m_s[m_i] == '\n' || m_s[m_i] == '\r'))
            ++m_i;
    }
    char peek()
    {
        space();
        return m_i < m_s.size() ? m_s[m_i] : '\0';
    }
    std::unique_ptr<Node> fail()
    {
        m_ok = false;
        return nullptr;
    }
    QString string()
    {
        const qsizetype from = m_i++;
        while (m_i < m_s.size() && m_s[m_i] != '"')
            m_i += m_s[m_i] == '\\' ? 2 : 1;
        if (m_i >= m_s.size()) {
            m_ok = false;
            return {};
        }
        ++m_i;
        return QJsonDocument::fromJson("[" + m_s.mid(from, m_i - from) + "]").array().at(0).toString();
    }
    std::unique_ptr<Node> value(int depth)
    {
        const char c = peek();
        if (depth > 60 || !c)
            return fail();
        auto n = std::make_unique<Node>();
        n->start = m_i;
        if (c == '"') {
            n->type = Node::String;
            n->text = string();
        } else if (c == '{' || c == '[') {
            const char close = c == '{' ? '}' : ']';
            n->type = c == '{' ? Node::Object : Node::Array;
            ++m_i;
            if (peek() == close) {
                ++m_i;
            } else {
                while (m_ok) {
                    Node::Member m;
                    peek();
                    m.at = m_i;
                    if (c == '{') {
                        if (peek() != '"')
                            return fail();
                        m.key = string();
                        if (!m_ok || peek() != ':')
                            return fail();
                        ++m_i;
                    }
                    m.value = value(depth + 1);
                    if (!m_ok)
                        return nullptr;
                    n->items.push_back(std::move(m));
                    const char next = peek();
                    ++m_i;
                    if (next == close)
                        break;
                    if (next != ',')
                        return fail();
                }
            }
        } else {
            while (m_i < m_s.size() && !std::strchr(" \t\r\n,]}", m_s[m_i]))
                ++m_i;
            if (m_i == n->start)
                return fail();
        }
        n->end = m_i;
        return m_ok ? std::move(n) : nullptr;
    }

    const QByteArray& m_s;
    qsizetype m_i = 0;
    bool m_ok = true;
};

std::unique_ptr<Node> understand(const QByteArray& json)
{
    // Katı ayrıştırıcı da onaylamalı: yorumlu ya da bozuk dosyaya dokunulmaz
    QByteArray plain = json;
    if (plain.startsWith("\xEF\xBB\xBF"))
        plain.remove(0, 3);
    if (!QJsonDocument::fromJson(plain).isObject())
        return nullptr;
    return Parser(json).parse();
}

struct Hook {
    const char *event, *matcher, *arg;
    int timeout;
};
constexpr Hook kHooks[] = {{"Stop", nullptr, "stop", 0},          {"Notification", nullptr, "notify", 0}, {"UserPromptSubmit", nullptr, "prompt", 0},
                           {"PreToolUse", "AskUserQuestion", "question", 0}, {"PostToolUse", nullptr, "resume", 0},  {"PostToolUseFailure", nullptr, "fail", 0},
                           {"StopFailure", nullptr, "error", 0},   {"SessionEnd", nullptr, "end", 0},      {"PermissionRequest", nullptr, "ask", 600}};

QString normal(const QString& path) { return QDir::cleanPath(QDir::fromNativeSeparators(path)).toLower(); }

// Bu hook Gardi'nin mi? exe: gösterdiği program
bool ours(const Node& hook, QString* exe = nullptr)
{
    const Node* c = hook.find("command");
    if (!c || c->type != Node::String || !c->text.contains(QLatin1String("gardi-notify"), Qt::CaseInsensitive))
        return false;
    if (exe) {
        const qsizetype end = c->text.indexOf(QLatin1String("gardi-notify"), 0, Qt::CaseInsensitive) + 12;
        *exe = c->text.left(end);
        exe->remove(QLatin1Char('"'));
        *exe += QStringLiteral(".exe");
    }
    return true;
}

template <typename F>
void eachHook(const Node& root, F visit) // visit(olay, grup dizisi, grubun sırası, hook dizisi, hook'un sırası)
{
    const Node* hooks = root.find("hooks");
    if (!hooks || hooks->type != Node::Object)
        return;
    for (const Node::Member& event : hooks->items)
        for (size_t g = 0; g < event.value->items.size(); ++g)
            if (const Node* list = event.value->items[g].value->find("hooks"); list && list->type == Node::Array)
                for (size_t h = 0; h < list->items.size(); ++h)
                    if (!visit(event, *event.value, g, *list, h))
                        return;
}

QByteArray quoted(const QString& s)
{
    const QByteArray a = QJsonDocument(QJsonArray{s}).toJson(QJsonDocument::Compact);
    return a.mid(1, a.size() - 2);
}

struct Style {
    QByteArray eol = "\n", step = "  ";
};
Style styleOf(const QByteArray& json, const Node& root)
{
    Style s;
    if (json.contains("\r\n"))
        s.eol = "\r\n";
    if (!root.items.empty()) { // ilk anahtarın girintisi
        const qsizetype at = root.items[0].at, line = json.lastIndexOf('\n', at);
        if (line >= 0 && at > line + 1 && json.mid(line + 1, at - line - 1).trimmed().isEmpty())
            s.step = json.mid(line + 1, at - line - 1);
    }
    return s;
}

// Nesnenin ya da dizinin sonuna bir öğe koyar; depth: öğenin girinti derinliği
void append(QByteArray& json, const Node& box, const QByteArray& item, const Style& s, int depth)
{
    const QByteArray pad = s.eol + s.step.repeated(depth);
    if (box.items.empty()) {
        json.replace(box.start + 1, box.end - box.start - 2, pad + item + s.eol + s.step.repeated(depth - 1));
        return;
    }
    json.insert(box.items.back().value->end, "," + pad + item);
}

// i. öğeyi, bitişiğindeki virgülle birlikte çıkarır
void cut(QByteArray& json, const Node& box, size_t i)
{
    if (box.items.size() == 1)
        json.remove(box.start + 1, box.end - box.start - 2);
    else if (i == 0)
        json.remove(box.items[0].at, box.items[1].at - box.items[0].at);
    else
        json.remove(box.items[i - 1].value->end, box.items[i].value->end - box.items[i - 1].value->end);
}

bool readAll(const QString& path, QByteArray* out)
{
    QFile f(path);
    if (!f.exists()) {
        out->clear();
        return true;
    }
    if (f.size() > (1 << 22) || !f.open(QIODevice::ReadOnly))
        return false;
    *out = f.readAll();
    return f.error() == QFile::NoError;
}

// Dosyanın Gardi'den önceki hâlini saklar. Var olan yedeğin üstüne yazılmaz: içerik ondan farklıysa yanına tarihlisi konur.
// İçinde Gardi'nin satırları olan dosya özgün hâl değildir; onun için ancak hiç yedek yoksa alınır.
bool backUp(const QByteArray& before)
{
    QString path = ClaudeSetup::backupPath();
    if (QFile::exists(path)) {
        QByteArray old;
        if (before.contains("gardi-notify") || (readAll(path, &old) && old == before))
            return true;
        const QString dated = path + QDateTime::currentDateTime().toString(QStringLiteral("'-'yyyyMMdd-HHmmss"));
        path = dated;
        for (int n = 2; QFile::exists(path); ++n)
            path = dated + QStringLiteral("-%1").arg(n);
    }
    QSaveFile copy(path);
    return copy.open(QIODevice::WriteOnly) && copy.write(before) == before.size() && copy.commit();
}

ClaudeSetup::Result save(const QByteArray& before, const QByteArray& after)
{
    using R = ClaudeSetup::Result;
    if (after == before)
        return R::Nothing;
    // Yazmadan önce son bir kez denetlenir
    if (!understand(after))
        return R::Failed;
    const QString path = ClaudeSetup::settingsPath();
    QDir().mkpath(QFileInfo(path).path());
    if (!before.isEmpty() && !backUp(before))
        return R::Failed;
    QByteArray now;
    if (!readAll(path, &now) || now != before)
        return R::Failed; // bu arada başkası değiştirdi
    QSaveFile f(path); // önce yanına yazılır, sonra tek hamlede yerine geçer
    if (!f.open(QIODevice::WriteOnly) || f.write(after) != after.size() || !f.commit())
        return R::Failed;
    return R::Done;
}

} // namespace

namespace ClaudeSetup {

QString folder()
{
    const QString custom = qEnvironmentVariable("CLAUDE_CONFIG_DIR");
    return custom.isEmpty() ? QDir::homePath() + QStringLiteral("/.claude") : custom;
}
QString settingsPath() { return folder() + QStringLiteral("/settings.json"); }
QString backupPath() { return folder() + QStringLiteral("/settings.json.gardi-yedek"); }
bool installed() { return QFileInfo(folder()).isDir(); }

bool connected()
{
    QByteArray json;
    return readAll(settingsPath(), &json) && json.contains("gardi-notify");
}

bool stale()
{
    QByteArray json;
    if (!readAll(settingsPath(), &json))
        return false;
    const std::unique_ptr<Node> root = understand(json);
    if (!root)
        return false;
    bool gone = false;
    eachHook(*root, [&](const Node::Member&, const Node&, size_t, const Node& list, size_t h) {
        QString exe;
        if (ours(*list.items[h].value, &exe))
            gone = !QFileInfo::exists(exe);
        return !gone;
    });
    return gone;
}

bool remove(QByteArray& json, const QString& onlyExe)
{
    for (int guard = 0; guard < 200; ++guard) { // her silmeden sonra yerler değişir, yeniden okunur
        const std::unique_ptr<Node> root = understand(json);
        if (!root)
            return false;
        bool again = false;
        eachHook(*root, [&](const Node::Member& event, const Node& groups, size_t g, const Node& list, size_t h) {
            QString exe;
            if (!ours(*list.items[h].value, &exe) || (!onlyExe.isEmpty() && normal(exe) != normal(onlyExe)))
                return true;
            again = true;
            const Node& all = *root->find("hooks");
            // İçinde yalnızca bizimki varsa grubu, olayı, gerekirse bütün bölümü de götürür
            if (list.items.size() > 1) {
                cut(json, list, h);
            } else if (groups.items.size() > 1) {
                cut(json, groups, g);
            } else if (all.items.size() > 1) {
                for (size_t i = 0; i < all.items.size(); ++i)
                    if (all.items[i].at == event.at) {
                        cut(json, all, i);
                        break;
                    }
            } else {
                for (size_t i = 0; i < root->items.size(); ++i)
                    if (root->items[i].value.get() == &all) {
                        cut(json, *root, i);
                        break;
                    }
            }
            return false;
        });
        if (!again)
            return true;
    }
    return false;
}

bool add(QByteArray& json, const QString& notifyExe)
{
    if (json.trimmed().isEmpty())
        json = "{}\n";
    if (!remove(json, {})) // eski yolu gösterenler kalmasın, iki kez de eklenmesin
        return false;
    const QByteArray exe = quoted(QDir::fromNativeSeparators(notifyExe));
    for (const Hook& k : kHooks) {
        std::unique_ptr<Node> root = understand(json);
        if (!root)
            return false;
        const Style s = styleOf(json, *root);
        const Node* hooks = root->find("hooks");
        if (!hooks) {
            append(json, *root, "\"hooks\": {}", s, 1);
            root = understand(json);
            hooks = root ? root->find("hooks") : nullptr;
        }
        if (!hooks || hooks->type != Node::Object)
            return false;
        QByteArray group = "{ ";
        if (k.matcher)
            group += "\"matcher\": \"" + QByteArray(k.matcher) + "\", ";
        group += "\"hooks\": [{ \"type\": \"command\", \"command\": " + exe + ", \"args\": [\"" + k.arg + "\"]";
        if (k.timeout)
            group += ", \"timeout\": " + QByteArray::number(k.timeout);
        group += " }] }";
        if (const Node* event = hooks->find(k.event)) {
            if (event->type != Node::Array)
                return false;
            append(json, *event, group, s, 3);
        } else {
            append(json, *hooks, "\"" + QByteArray(k.event) + "\": [" + group + "]", s, 2);
        }
    }
    return understand(json) != nullptr;
}

Result connect(const QString& notifyExe)
{
    QByteArray before;
    if (!readAll(settingsPath(), &before))
        return Result::Unreadable;
    QByteArray after = before;
    return add(after, notifyExe) ? save(before, after) : Result::Unreadable;
}

Result disconnect(const QString& onlyExe)
{
    QByteArray before;
    if (!readAll(settingsPath(), &before))
        return Result::Unreadable;
    if (!before.contains("gardi-notify"))
        return Result::Nothing;
    QByteArray after = before;
    return remove(after, onlyExe) ? save(before, after) : Result::Unreadable;
}

} // namespace ClaudeSetup
