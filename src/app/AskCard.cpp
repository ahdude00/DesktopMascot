#include "AskCard.h"
#include "Util.h"

#include <QCursor>
#include <QFontMetricsF>
#include <QJsonDocument>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTextOption>
#include <QWheelEvent>
#include <cmath>

namespace {

constexpr double kW = 380, kPad = 14, kHead = 52, kNote = 18, kButtons = 48, kMaxBody = 230;
constexpr double kArm = .7;           // saniye
constexpr qsizetype kMaxText = 12000; // bundan uzunu terminalde okunsun
constexpr int kPreviewLines = 40;

const QColor kInk(0x17, 0x22, 0x2A), kOutline(0x25, 0x30, 0x3A);

// Görünmeyen ve yazı yönünü değiştiren karakterler komutu olduğundan farklı gösterebilir: kodlarıyla yazılır.
QString visible(const QString& s)
{
    QString out;
    for (const char32_t c : s.toUcs4()) {
        const QChar::Category cat = QChar::category(c);
        const bool hidden = (cat == QChar::Other_Control && c != '\n' && c != '\t') || cat == QChar::Other_Format
                         || cat == QChar::Separator_Line || cat == QChar::Separator_Paragraph || cat == QChar::Other_NotAssigned
                         || cat == QChar::Other_PrivateUse || cat == QChar::Other_Surrogate;
        if (hidden)
            out += QStringLiteral("⟨U+%1⟩").arg(QString::number(uint(c), 16).toUpper().rightJustified(4, QLatin1Char('0')));
        else
            out += QString::fromUcs4(&c, 1);
    }
    return out;
}

QString text(const QJsonObject& o, const char* key) { return o.value(QLatin1String(key)).toString(); }

QString json(const QJsonObject& o)
{
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Indented)).trimmed();
}

QString preview(const QString& s, const QString& prefix)
{
    QStringList lines = s.split(QLatin1Char('\n'));
    const qsizetype more = lines.size() - kPreviewLines;
    if (more > 0)
        lines = lines.mid(0, kPreviewLines);
    for (QString& l : lines)
        l = prefix + (l.size() > 300 ? l.left(300) + QStringLiteral("…") : l);
    if (more > 0)
        lines << QStringLiteral("… %1 satır daha (tamamı terminalde)").arg(more);
    return lines.join(QLatin1Char('\n'));
}

// Bilinen alanlar dışında kalan her şey gövdeye eklenir ki gözden kaçan bir seçenek olmasın.
QString rest(QJsonObject o, std::initializer_list<const char*> shown)
{
    for (const char* k : shown)
        o.remove(QLatin1String(k));
    return o.isEmpty() ? QString() : QStringLiteral("\n\n") + json(o);
}

} // namespace

AskDetail describeAsk(const QString& tool, const QJsonObject& input)
{
    QJsonObject in = input;
    if (in.value(QLatin1String("replace_all")) == QJsonValue(false))
        in.remove(QLatin1String("replace_all")); // varsayılan; kalabalık etmesin
    AskDetail d;
    if ((tool == QLatin1String("Bash") || tool == QLatin1String("PowerShell")) && !text(in, "command").isEmpty()) {
        d.title = QStringLiteral("Komut çalıştırmak istiyor");
        d.body = text(in, "command") + rest(in, {"command", "description", "timeout"});
        d.note = text(in, "description");
    } else if (tool == QLatin1String("Write") && !text(in, "file_path").isEmpty()) {
        d.title = QStringLiteral("Dosya yazmak istiyor");
        d.body = text(in, "file_path") + QStringLiteral("\n\n") + preview(text(in, "content"), {}) + rest(in, {"file_path", "content"});
        d.readAll = false; // önizleme; dosyanın yolu en üstte
    } else if (tool == QLatin1String("Edit") && !text(in, "file_path").isEmpty()) {
        d.title = QStringLiteral("Dosyayı değiştirmek istiyor");
        d.body = text(in, "file_path") + QStringLiteral("\n\n") + preview(text(in, "old_string"), QStringLiteral("- "))
               + QLatin1Char('\n') + preview(text(in, "new_string"), QStringLiteral("+ "))
               + rest(in, {"file_path", "old_string", "new_string"});
        d.readAll = false;
    } else if (tool == QLatin1String("Read") && !text(in, "file_path").isEmpty()) {
        d.title = QStringLiteral("Dosya okumak istiyor");
        d.body = text(in, "file_path") + rest(in, {"file_path", "offset", "limit"});
    } else if (tool == QLatin1String("WebFetch") && !text(in, "url").isEmpty()) {
        d.title = QStringLiteral("Bir web sayfasını açmak istiyor");
        d.body = text(in, "url") + rest(in, {"url"});
    } else {
        d.title = QStringLiteral("%1 aracını kullanmak istiyor").arg(visible(tool).left(60));
        d.body = json(in);
    }
    d.tooLong = d.body.size() > kMaxText;
    d.body = visible(d.body);
    d.note = visible(d.note).simplified();
    return d;
}

AskCard::AskCard()
    : QWidget(nullptr)
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool | Qt::NoDropShadowWindowHint
                   | Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_NoSystemBackground);
    setMouseTracking(true);
    setWindowTitle(QStringLiteral("Gardi izin kartı"));

    QFont mono(QStringLiteral("Consolas"));
    mono.setStyleHint(QFont::Monospace);
    mono.setPixelSize(13);
    m_doc.setDefaultFont(mono);
    m_doc.setDocumentMargin(0);
    QTextOption opt;
    opt.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    m_doc.setDefaultTextOption(opt);
}

void AskCard::present(const QString& project, const AskDetail& d, int waiting)
{
    m_detail = d;
    m_project = visible(project);
    m_waiting = waiting;
    m_scroll = 0;
    m_hover = -1;
    m_doc.setPlainText(d.body);
    m_doc.setTextWidth(kW - 2 * kPad - 22);
    m_bodyH = std::min(kMaxBody, std::ceil(m_doc.size().height()) + 14);
    m_seenEnd = maxScroll() <= 1;
    m_armT = kArm;
    m_placed = false;
    setFixedSize(int(kW), int(kHead + m_bodyH + (d.note.isEmpty() ? 0 : kNote) + kButtons + 8));
    show();
    raise();
    update();
}

void AskCard::setWaiting(int n)
{
    if (n != m_waiting) {
        m_waiting = n;
        update();
    }
}

// Kart, sen okurken ya da düğmeye uzanırken kaçmaz: Gardi belirgin biçimde uzaklaştıysa ve imleç kartta
// değilse yer değiştirir.
void AskCard::place(QPointF feet, double S, const QRect& screen, bool left, bool steady)
{
    if (!isVisible())
        return;
    const double right = feet.x() + 70 * S, leftX = feet.x() - 70 * S - width();
    const double x = (left ? leftX >= screen.left() + 6 : right + width() > screen.right() - 6) ? leftX : right;
    const QPoint want(int(clampd(x, screen.left() + 6, screen.right() - 6 - width())),
                      int(clampd(feet.y() - 150 * S - height(), screen.top() + 6, screen.bottom() - 6 - height())));
    if (m_placed && (!steady || geometry().adjusted(-30, -30, 30, 30).contains(QCursor::pos()) || (want - pos()).manhattanLength() < 90))
        return;
    move(want);
    m_placed = true;
    m_armT = kArm;
    update();
}

void AskCard::tick(double dt)
{
    if (!isVisible() || m_armT <= 0)
        return;
    m_armT -= dt;
    if (m_armT <= 0)
        update();
}

QRectF AskCard::bodyRect() const { return {kPad, kHead, kW - 2 * kPad, m_bodyH}; }

double AskCard::maxScroll() const { return std::max(0.0, m_doc.size().height() + 14 - m_bodyH); }

QRectF AskCard::buttonRect(int i) const
{
    const double w = (kW - 2 * kPad - 16) / 3, y = height() - kButtons + 2;
    return {kPad + i * (w + 8), y, w, 32};
}

void AskCard::scrollBy(double dy)
{
    m_scroll = clampd(m_scroll + dy, 0, maxScroll());
    if (m_scroll >= maxScroll() - 2)
        m_seenEnd = true;
    update();
}

void AskCard::wheelEvent(QWheelEvent* e)
{
    scrollBy(-e->angleDelta().y() / 120.0 * 48);
    e->accept();
}

void AskCard::mouseMoveEvent(QMouseEvent* e)
{
    int h = -1;
    for (int i = 0; i < 3; ++i)
        if (buttonRect(i).contains(e->position()))
            h = i;
    if (h == m_hover)
        return;
    m_hover = h;
    setCursor(h >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
}

void AskCard::leaveEvent(QEvent*)
{
    m_hover = -1;
    update();
}

void AskCard::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton || m_armT > 0)
        return;
    const QPointF p = e->position();
    if (bodyRect().contains(p)) {
        scrollBy(m_bodyH - 30); // tekerlek yoksa tıklayarak ilerler
        return;
    }
    for (int i = 0; i < 3; ++i) {
        if (!buttonRect(i).contains(p))
            continue;
        const Choice c = Choice(i);
        if (c == Choice::Allow && !canAllow()) {
            scrollBy(m_bodyH - 30);
            return;
        }
        if (onChoice)
            onChoice(c);
        return;
    }
}

void AskCard::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(), Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    p.setRenderHint(QPainter::Antialiasing);

    QPainterPath box;
    box.addRoundedRect(QRectF(rect()).adjusted(2, 2, -2, -2), 14, 14);
    p.fillPath(box, Qt::white);
    p.strokePath(box, QPen(kOutline, 2.5));

    auto font = [](int px, QFont::Weight w) {
        QFont f(QStringLiteral("Segoe UI"));
        f.setPixelSize(px);
        f.setWeight(w);
        return f;
    };
    const double inner = kW - 2 * kPad;
    p.setPen(kInk);
    p.setFont(font(15, QFont::DemiBold));
    p.drawText(QRectF(kPad, 9, inner, 20), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetricsF(p.font()).elidedText(QStringLiteral("🔐 ") + m_detail.title, Qt::ElideRight, inner));
    p.setFont(font(12, QFont::Normal));
    p.setPen(QColor(0x5C, 0x6B, 0x78));
    QString sub = m_project.isEmpty() ? QStringLiteral("Claude") : QStringLiteral("Claude · ") + m_project;
    if (m_waiting > 0)
        sub += QStringLiteral("  (arkasında %1 istek daha)").arg(m_waiting);
    p.drawText(QRectF(kPad, 29, inner, 17), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetricsF(p.font()).elidedText(sub, Qt::ElideMiddle, inner));

    // Gövde: isteğin kendisi, eşit aralıklı yazıyla
    const QRectF body = bodyRect();
    QPainterPath bp;
    bp.addRoundedRect(body, 8, 8);
    p.fillPath(bp, QColor(0xF1, 0xF4, 0xF7));
    p.save();
    p.setClipPath(bp);
    p.translate(body.left() + 9, body.top() + 7 - m_scroll);
    m_doc.drawContents(&p, QRectF(0, m_scroll - 7, inner, m_bodyH));
    p.restore();
    if (const double ms = maxScroll(); ms > 1) {
        const double h = std::max(24.0, m_bodyH * m_bodyH / (m_bodyH + ms)), y = body.top() + 3 + (m_bodyH - 6 - h) * m_scroll / ms;
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x9A, 0xA7, 0xB3));
        p.drawRoundedRect(QRectF(body.right() - 7, y, 4, h), 2, 2);
    }
    if (!m_detail.note.isEmpty()) {
        p.setFont(font(11, QFont::Normal));
        p.setPen(QColor(0x7B, 0x89, 0x95));
        p.drawText(QRectF(kPad, body.bottom() + 2, inner, kNote), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetricsF(p.font()).elidedText(QStringLiteral("Claude'un notu: ") + m_detail.note, Qt::ElideRight, inner));
    }

    const bool allow = !m_detail.readAll || m_seenEnd;
    const QString labels[] = {allow ? QStringLiteral("İzin ver") : QStringLiteral("Devamını oku ↓"), QStringLiteral("Reddet"),
                              QStringLiteral("Terminalde")};
    const QColor fills[] = {allow ? QColor(0x2E, 0x9E, 0x5B) : QColor(0xC9, 0xD2, 0xDA), QColor(0xD6, 0x4B, 0x4B), QColor(0xE6, 0xEB, 0xF0)};
    const QColor inks[] = {allow ? QColor(Qt::white) : kInk, Qt::white, kInk};
    p.setFont(font(13, QFont::DemiBold));
    p.setOpacity(m_armT > 0 ? .45 : 1);
    for (int i = 0; i < 3; ++i) {
        const QRectF r = buttonRect(i);
        p.setPen(Qt::NoPen);
        p.setBrush(i == m_hover ? fills[i].darker(110) : fills[i]);
        p.drawRoundedRect(r, 9, 9);
        p.setPen(inks[i]);
        p.drawText(r, Qt::AlignCenter, labels[i]);
    }
}
