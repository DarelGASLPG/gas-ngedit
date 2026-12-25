// Panel Pustaka (tab kategori) dan Detail ala editor video modern.

// Klip terpilih di timeline, atau klip di bawah garis putar.
std::unique_ptr<Mlt::Producer> MainWindow::gasClip()
{
    if (m_timelineDock->selection().isEmpty())
        m_timelineDock->selectClipUnderPlayhead();
    const auto selected = m_timelineDock->selection();
    if (!selected.isEmpty()) {
        auto info = m_timelineDock->model()->getClipInfo(selected.first().y(), selected.first().x());
        if (info && info->producer && info->producer->is_valid() && !info->producer->is_blank())
            return std::make_unique<Mlt::Producer>(info->producer);
    }
    showStatusMessage("Pilih dulu satu klip di timeline");
    return nullptr;
}

// Pasang atau ubah filter bertanda `tag` pada klip terpilih. Selalu lewat undo stack,
// sehingga Ctrl+Z mengembalikan keadaan sebelumnya (termasuk menghapus filter yang baru dibuat).
void MainWindow::gasFilter(const char *tag,
                           const char *service,
                           const QList<QPair<QByteArray, QString>> &values)
{
    if (m_timelineDock->selection().isEmpty())
        m_timelineDock->selectClipUnderPlayhead();
    const Gas::ClipRef ref = Gas::selectedClip();
    if (!ref.isValid()) {
        showStatusMessage(tr("Select a clip on the timeline first"));
        return;
    }
    Mlt::Filter probe(MLT.profile(), service);
    if (!probe.is_valid()) {
        showStatusMessage(tr("This effect is not available"));
        return;
    }
    QStringList names;
    Gas::Props after;
    for (const auto &v : values) {
        names << QString::fromUtf8(v.first);
        after << qMakePair(QString::fromUtf8(v.first), v.second);
    }
    if (after.isEmpty()) {
        names << "gas:on";
        after << qMakePair(QString("gas:on"), QString("1"));
    }
    const Gas::Props before = Gas::readFilter(ref, QString::fromUtf8(tag), names);
    Gas::push(new Gas::FilterCommand(ref, QString::fromUtf8(tag), QString::fromUtf8(service),
                                     before, after, tr("Apply effect")));
}


#include "gastr.h"

// Teks dimasukkan sebagai KLIP baru di track video atas (seperti CapCut), bukan filter
// pada klip yang dipilih. Isinya klip transparan dengan filter teks dinamis.
void MainWindow::gasInsertText(const QList<QPair<QByteArray, QString>> &values, const QString &caption)
{
    auto &profile = MLT.profile();
    Mlt::Producer producer(profile, "color:");
    Mlt::Filter filter(profile, "dynamictext");
    if (!producer.is_valid() || !filter.is_valid()) {
        showStatusMessage(tr("This effect is not available"));
        return;
    }
    producer.set("resource", "#00000000");
    producer.set("mlt_image_format", "rgba");
    MLT.setDurationFromDefault(&producer);
    producer.set(kShotcutCaptionProperty, caption.toUtf8().constData());
    producer.set(kShotcutDetailProperty, caption.toUtf8().constData());
    filter.set("shotcut:filter", "dynamicText");
    for (const auto &v : values)
        filter.set(v.first.constData(), v.second.toUtf8().constData());
    producer.attach(filter);
    if (m_timelineDock->model()->trackList().isEmpty())
        m_timelineDock->addVideoTrack();
    const int track = m_timelineDock->addTrackIfNeeded(VideoTrackType);
    m_timelineDock->overwrite(track, -1, MLT.XML(&producer), false);
    m_timelineDock->selectClipUnderPlayhead();
    showStatusMessage(T("Text added"));
}

#include "gastr.h"
#include <QCryptographicHash>
#include <QSet>
#include <QLineEdit>
#include <QListWidget>
#include <QButtonGroup>
#include <QContextMenuEvent>
#include <QMenu>
#include <QKeyEvent>
#include <QEnterEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QMimeData>

// Kartu dengan pratinjau animasi: bergerak saat kursor di atasnya (transisi, gaya caption).
class GasPreviewCard : public QWidget
{
public:
    std::function<void()> onClick;
    std::function<void(const QPoint &)> onContext;
    std::function<void(QPainter &, const QRect &, double)> paintFn;

    GasPreviewCard(const QString &label, QWidget *parent = nullptr)
        : QWidget(parent)
        , m_label(label)
    {
        setFixedSize(112, 98);
        setCursor(Qt::PointingHandCursor);
        m_timer.setInterval(40);
        QObject::connect(&m_timer, &QTimer::timeout, this, [this]() {
            m_t += 0.045;
            if (m_t > 1.5)
                m_t = 0;
            update();
        });
    }

protected:
    void enterEvent(QEnterEvent *) override
    {
        m_hover = true;
        m_t = 0;
        m_timer.start();
        update();
    }
    void leaveEvent(QEvent *) override
    {
        m_hover = false;
        m_timer.stop();
        m_t = 1.0;
        update();
    }
    void contextMenuEvent(QContextMenuEvent *e) override
    {
        if (onContext)
            onContext(e->globalPos());
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton && rect().contains(e->position().toPoint()) && onClick)
            onClick();
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(m_hover ? QColor("#2f2640") : QColor("#232328"));
        p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 9, 9);
        const QRect box(6, 6, width() - 12, 60);
        p.save();
        QPainterPath clip;
        clip.addRoundedRect(box, 6, 6);
        p.setClipPath(clip);
        if (paintFn)
            paintFn(p, box, qMin(1.0, m_t));
        p.restore();
        p.setPen(m_hover ? QColor("#c9a3ff") : QColor("#d8d8de"));
        QFont f = font();
        f.setPixelSize(11);
        p.setFont(f);
        p.drawText(QRect(2, 68, width() - 4, 28), Qt::AlignCenter | Qt::TextWordWrap, m_label);
    }

private:
    QString m_label;
    QTimer m_timer;
    double m_t = 1.0;
    bool m_hover = false;
};


// ---- Pratinjau kartu efek/filter: gambar contoh + efek sederhana (sapuan saat disorot, seperti CapCut).
static QHash<QString, QString> &gasCardIds()
{
    static QHash<QString, QString> ids;
    return ids;
}

static QImage gasSampleImage()
{
    static QImage image;
    if (!image.isNull())
        return image;
    image = QImage(100, 60, QImage::Format_RGB32);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient sky(0, 0, 0, 60);
    sky.setColorAt(0, QColor("#4f86c6"));
    sky.setColorAt(0.65, QColor("#f4c58a"));
    sky.setColorAt(1, QColor("#f7e1b5"));
    p.fillRect(image.rect(), sky);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#fff3c4"));
    p.drawEllipse(QPointF(72, 22), 9, 9);
    p.setBrush(QColor("#3f7d57"));
    p.drawEllipse(QPointF(25, 66), 48, 30);
    p.setBrush(QColor("#2b5a40"));
    p.drawEllipse(QPointF(80, 70), 44, 28);
    p.setBrush(QColor("#c0392b"));
    p.drawRect(QRectF(40, 38, 14, 10));
    p.setBrush(QColor("#7a2a20"));
    p.drawPolygon(QPolygonF({QPointF(38, 38), QPointF(47, 30), QPointF(56, 38)}));
    return image;
}

static inline int gasClamp(int v)
{
    return qBound(0, v, 255);
}

template<typename F>
static QImage gasMapPixels(const QImage &src, F fn)
{
    QImage out = src.convertToFormat(QImage::Format_RGB32);
    for (int y = 0; y < out.height(); ++y) {
        auto line = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < out.width(); ++x) {
            int r = qRed(line[x]), g = qGreen(line[x]), b = qBlue(line[x]);
            fn(x, y, r, g, b);
            line[x] = qRgb(gasClamp(r), gasClamp(g), gasClamp(b));
        }
    }
    return out;
}

static QImage gasBlurred(const QImage &src, int divisor)
{
    return src.scaled(src.width() / divisor, src.height() / divisor, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
        .scaled(src.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

static QImage gasApplyEffect(const QString &id, const QImage &src, bool *known)
{
    *known = true;
    const int w = src.width(), h = src.height();
    auto vignette = [&](int x, int y) {
        const double dx = (x - w / 2.0) / (w / 2.0), dy = (y - h / 2.0) / (h / 2.0);
        return qBound(0.25, 1.15 - 0.55 * (dx * dx + dy * dy), 1.0);
    };
    if (id == "Black and white")
        return gasMapPixels(src, [](int, int, int &r, int &g, int &b) { r = g = b = qGray(r, g, b); });
    if (id == "Sepia")
        return gasMapPixels(src, [](int, int, int &r, int &g, int &b) {
            const int nr = r * 0.393 + g * 0.769 + b * 0.189, ng = r * 0.349 + g * 0.686 + b * 0.168,
                      nb = r * 0.272 + g * 0.534 + b * 0.131;
            r = nr; g = ng; b = nb;
        });
    if (id == "Bright" || id == "Brighter")
        return gasMapPixels(src, [](int, int, int &r, int &g, int &b) { r *= 1.25; g *= 1.25; b *= 1.25; });
    if (id == "Dark" || id == "Darker")
        return gasMapPixels(src, [](int, int, int &r, int &g, int &b) { r *= 0.7; g *= 0.7; b *= 0.7; });
    if (id == "Warm")
        return gasMapPixels(src, [](int, int, int &r, int &g, int &b) { r = r * 1.12 + 8; b = b * 0.85; });
    if (id == "Cool")
        return gasMapPixels(src, [](int, int, int &r, int &g, int &b) { b = b * 1.15 + 8; r = r * 0.85; });
    if (id == "Faded")
        return gasMapPixels(src, [](int, int, int &r, int &g, int &b) {
            const int gray = qGray(r, g, b);
            r = (r * 7 + gray * 3) / 10 * 0.8 + 38; g = (g * 7 + gray * 3) / 10 * 0.8 + 38; b = (b * 7 + gray * 3) / 10 * 0.8 + 38;
        });
    if (id == "Contrast +")
        return gasMapPixels(src, [](int, int, int &r, int &g, int &b) {
            r = (r - 128) * 1.4 + 128; g = (g - 128) * 1.4 + 128; b = (b - 128) * 1.4 + 128;
        });
    if (id == "Blur")
        return gasBlurred(src, 6);
    if (id == "Mirror")
        return gasMapPixels(src, [&src, w](int x, int y, int &r, int &g, int &b) {
            if (x >= w / 2) {
                const QRgb c = src.pixel(w - 1 - x, y);
                r = qRed(c); g = qGreen(c); b = qBlue(c);
            }
        });
    if (id == "Invert colors")
        return gasMapPixels(src, [](int, int, int &r, int &g, int &b) { r = 255 - r; g = 255 - g; b = 255 - b; });
    if (id == "Charcoal")
        return gasMapPixels(src, [&src, w](int x, int y, int &r, int &g, int &b) {
            const int a = qGray(src.pixel(x, y));
            const int c = qGray(src.pixel(qMin(x + 1, w - 1), qMin(y + 1, src.height() - 1)));
            const int v = 255 - qMin(255, qAbs(a - c) * 7);
            r = g = b = v;
        });
    if (id == "Vignette")
        return gasMapPixels(src, [&](int x, int y, int &r, int &g, int &b) {
            const double k = vignette(x, y);
            r *= k; g *= k; b *= k;
        });
    if (id == "Glow") {
        const QImage blur = gasBlurred(src, 5);
        return gasMapPixels(src, [&blur](int x, int y, int &r, int &g, int &b) {
            const QRgb c = blur.pixel(x, y);
            r += qRed(c) * 0.55; g += qGreen(c) * 0.55; b += qBlue(c) * 0.55;
        });
    }
    if (id == "Sharpen") {
        const QImage blur = gasBlurred(src, 3);
        return gasMapPixels(src, [&blur](int x, int y, int &r, int &g, int &b) {
            const QRgb c = blur.pixel(x, y);
            r += (r - qRed(c)) * 2; g += (g - qGreen(c)) * 2; b += (b - qBlue(c)) * 2;
        });
    }
    if (id == "Pixelate")
        return src.scaled(w / 9, h / 9, Qt::IgnoreAspectRatio, Qt::FastTransformation)
            .scaled(src.size(), Qt::IgnoreAspectRatio, Qt::FastTransformation);
    if (id == "Old film" || id == "Grain") {
        quint32 seed = 12345;
        const bool film = id == "Old film";
        return gasMapPixels(src, [&](int x, int y, int &r, int &g, int &b) {
            seed = seed * 1664525u + 1013904223u;
            const int noise = int((seed >> 24) % 61) - 30;
            if (film) {
                const double k = vignette(x, y);
                const int nr = (r * 0.393 + g * 0.769 + b * 0.189) * k, ng = (r * 0.349 + g * 0.686 + b * 0.168) * k,
                          nb = (r * 0.272 + g * 0.534 + b * 0.131) * k;
                r = nr; g = ng; b = nb;
            }
            r += noise; g += noise; b += noise;
        });
    }
    *known = false;
    return src;
}

static QString gasGlyphFor(const QString &id)
{
    static const QHash<QString, QString> glyphs = {
        {"Audio fade in", "\xe2\x97\xa2"}, {"Cut silence", "\xe2\x9c\x82"}, {"Detect beats", "\xe2\x99\xab"},
        {"Reverb", "\xe2\x97\x8e"}, {"Noise reduction", "\xe2\x89\x8b"}, {"Normalize", "\xe2\x96\x81\xe2\x96\x83\xe2\x96\x85"},
        {"Voiceover", "\xe2\x97\x89"}, {"Speed curve", "\xe2\x88\xbf"}};
    return QString::fromUtf8(glyphs.value(id).toUtf8());
}

// Kuas pratinjau untuk kartu bernama id: efek visual disapu dari kiri ke kanan; selain itu glif di atas gradasi.
static std::function<void(QPainter &, const QRect &, double)> gasCardPainter(const QString &id)
{
    bool known = false;
    QImage after = gasApplyEffect(id, gasSampleImage(), &known);
    if (known) {
        const QImage before = gasSampleImage();
        return [before, after](QPainter &p, const QRect &box, double t) {
            p.drawImage(box, before);
            const int cut = int(box.width() * qBound(0.0, t, 1.0));
            p.save();
            p.setClipRect(QRect(box.left(), box.top(), cut, box.height()));
            p.drawImage(box, after);
            p.restore();
            if (t < 1.0) {
                p.setPen(QPen(QColor(255, 255, 255, 200), 2));
                p.drawLine(box.left() + cut, box.top(), box.left() + cut, box.bottom());
            }
        };
    }
    const QString glyph = gasGlyphFor(id);
    return [glyph, id](QPainter &p, const QRect &box, double t) {
        QLinearGradient bg(box.topLeft(), box.bottomRight());
        bg.setColorAt(0, QColor("#4a4458"));
        bg.setColorAt(1, QColor("#2a2335"));
        p.fillRect(box, bg);
        QFont f = p.font();
        const bool emoji = glyph.isEmpty() && id.size() <= 4;
        f.setPixelSize(emoji ? 34 : 26);
        p.setFont(f);
        p.setPen(QColor("#d6b8ff"));
        const QString text = !glyph.isEmpty() ? glyph : (id.size() <= 4 ? id : id.left(1).toUpper());
        p.drawText(box.translated(0, int(-3 * t)), Qt::AlignCenter, text);
    };
}

// Gaya teks di timeline: pratinjau "Aa" dan properti filter teks (qtext).
struct GasTextStyle
{
    const char *name;
    const char *fg;
    const char *bg;
    const char *outlineColor;
    int outline;
    int weight;
    int size;
    const char *geometry;
    const char *halign;
    const char *family;
};

static void gasPaintSample(QPainter &p, const QRect &box, const GasTextStyle &style, double t)
{
    QLinearGradient bg(box.topLeft(), box.bottomRight());
    bg.setColorAt(0, QColor("#4a4458"));
    bg.setColorAt(1, QColor("#1e1c26"));
    p.fillRect(box, bg);
    QFont f(style.family);
    f.setPixelSize(int(18 + style.size / 8));
    f.setWeight(QFont::Weight(qMin(style.weight, 900)));
    const QString sample = "Aa";
    QFontMetrics fm(f);
    const QPointF pos(box.center().x() - fm.horizontalAdvance(sample) / 2.0, box.center().y() + fm.ascent() / 2.0 - 2);
    if (QColor(style.bg).alpha() > 0)
        p.fillRect(QRectF(pos.x() - 8, pos.y() - fm.ascent() - 2, fm.horizontalAdvance(sample) + 16, fm.height() + 2),
                   QColor(style.bg));
    QPainterPath path;
    path.addText(pos, f, sample);
    p.setOpacity(0.4 + 0.6 * qMin(1.0, t * 1.4));
    if (style.outline > 0) {
        p.setPen(QPen(QColor(style.outlineColor), qMin(5, style.outline) * 0.9, Qt::SolidLine, Qt::RoundCap,
                      Qt::RoundJoin));
        p.drawPath(path);
    }
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(style.fg));
    p.drawPath(path);
}

struct GasCaptionStyle
{
    const char *name;
    const char *fg;
    const char *bg;
    const char *outlineColor;
    int outline;
    int weight;
    double scale;
    const char *geometry;
    const char *valign;
};

// ---- Favorit dan "terakhir dipakai" (disimpan di pengaturan)
static QStringList gasFavorites()
{
    return QSettings().value("gas/favorites").toStringList();
}
static void gasToggleFavorite(const QString &key)
{
    QStringList list = gasFavorites();
    if (list.contains(key))
        list.removeAll(key);
    else
        list.prepend(key);
    QSettings().setValue("gas/favorites", list);
}
static QStringList gasRecents()
{
    return QSettings().value("gas/recent").toStringList();
}
static void gasPushRecent(const QString &key)
{
    QStringList list = gasRecents();
    list.removeAll(key);
    list.prepend(key);
    while (list.size() > 10)
        list.removeLast();
    QSettings().setValue("gas/recent", list);
}

// ---- Pencarian cepat (Ctrl+K)
struct GasPaletteEntry
{
    QString title;
    QString detail;
    QString shortcut;
    int rank = 2; // 0 favorit, 1 terakhir dipakai, 2 lainnya
    std::function<void()> run;
};

class GasPalette : public QDialog
{
public:
    GasPalette(const QList<GasPaletteEntry> &entries, QWidget *parent)
        : QDialog(parent, Qt::Popup | Qt::FramelessWindowHint)
        , m_entries(entries)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setMinimumWidth(560);
        setStyleSheet("GasPalette, QDialog { background:#1f1f25; border:1px solid #3d3452; border-radius:12px; }"
                      "QLineEdit { background:#2a2a31; border:1px solid #3a3347; border-radius:8px;"
                      " padding:9px 12px; font-size:14px; color:#f0f0f5; }"
                      "QLineEdit:focus { border-color:#8b5cf6; }"
                      "QListWidget { background:transparent; border:none; outline:0; }"
                      "QListWidget::item { border-radius:7px; padding:0; }"
                      "QListWidget::item:selected { background:#33294a; }"
                      "QListWidget::item:hover { background:#2a2535; }");
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(12, 12, 12, 12);
        layout->setSpacing(8);
        m_edit = new QLineEdit(this);
        m_edit->setPlaceholderText(T("Type a feature, effect or setting..."));
        m_list = new QListWidget(this);
        m_list->setMinimumHeight(320);
        layout->addWidget(m_edit);
        layout->addWidget(m_list, 1);
        m_edit->installEventFilter(this);
        QObject::connect(m_edit, &QLineEdit::textChanged, this, [this]() { refill(); });
        QObject::connect(m_edit, &QLineEdit::returnPressed, this, [this]() { runCurrent(); });
        QObject::connect(m_list, &QListWidget::itemClicked, this, [this]() { runCurrent(); });
        refill();
        m_edit->setFocus();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_edit && event->type() == QEvent::KeyPress) {
            const int key = static_cast<QKeyEvent *>(event)->key();
            if (key == Qt::Key_Down || key == Qt::Key_Up) {
                const int count = m_list->count();
                if (count > 0) {
                    int row = m_list->currentRow() + (key == Qt::Key_Down ? 1 : -1);
                    row = qBound(0, row, count - 1);
                    m_list->setCurrentRow(row);
                }
                return true;
            }
        }
        return QDialog::eventFilter(watched, event);
    }

private:
    void refill()
    {
        const QStringList tokens = m_edit->text().simplified().toLower().split(' ', Qt::SkipEmptyParts);
        struct Hit
        {
            int score;
            int index;
        };
        QList<Hit> hits;
        for (int i = 0; i < m_entries.size(); ++i) {
            const auto &entry = m_entries[i];
            const QString hay = (entry.title + ' ' + entry.detail).toLower();
            bool all = true;
            int score = entry.rank * 10;
            for (const auto &token : tokens) {
                const int pos = hay.indexOf(token);
                if (pos < 0) {
                    all = false;
                    break;
                }
                if (entry.title.toLower().startsWith(token))
                    score -= 5;
                else if (pos > 0)
                    score += 2;
            }
            if (all)
                hits.append({score, i});
        }
        std::stable_sort(hits.begin(), hits.end(), [this](const Hit &a, const Hit &b) {
            if (a.score != b.score)
                return a.score < b.score;
            return m_entries[a.index].title.localeAwareCompare(m_entries[b.index].title) < 0;
        });
        m_list->clear();
        m_shown.clear();
        for (int n = 0; n < hits.size() && n < 60; ++n) {
            const auto &entry = m_entries[hits[n].index];
            auto row = new QWidget;
            auto rowLayout = new QHBoxLayout(row);
            rowLayout->setContentsMargins(10, 6, 10, 6);
            const QString star = entry.rank == 0 ? QString::fromUtf8("\xe2\x98\x85 ") : QString();
            auto title = new QLabel(QString("%1<span style='color:#f0f0f5;'>%2</span> "
                                            "<span style='color:#8e8e98;'>%3</span>")
                                        .arg(star.isEmpty() ? QString() : "<span style='color:#c9a3ff;'>" + star + "</span>",
                                             entry.title.toHtmlEscaped(),
                                             entry.detail.toHtmlEscaped()),
                                    row);
            title->setTextFormat(Qt::RichText);
            rowLayout->addWidget(title, 1);
            if (!entry.shortcut.isEmpty()) {
                auto keys = new QLabel(entry.shortcut, row);
                keys->setStyleSheet("color:#9a9aa6; background:#2a2a31; border-radius:4px; padding:1px 6px;");
                rowLayout->addWidget(keys);
            }
            auto item = new QListWidgetItem(m_list);
            item->setSizeHint(QSize(0, 34));
            m_list->setItemWidget(item, row);
            m_shown.append(hits[n].index);
        }
        if (m_list->count() > 0)
            m_list->setCurrentRow(0);
    }
    void runCurrent()
    {
        const int row = m_list->currentRow();
        if (row < 0 || row >= m_shown.size())
            return;
        const auto run = m_entries[m_shown[row]].run;
        close();
        if (run)
            QTimer::singleShot(0, qApp, run);
    }

    QList<GasPaletteEntry> m_entries;
    QList<int> m_shown;
    QLineEdit *m_edit = nullptr;
    QListWidget *m_list = nullptr;
};

void MainWindow::showGasPalette()
{
    const QStringList favorites = gasFavorites();
    const QStringList recents = gasRecents();
    QList<GasPaletteEntry> entries;
    QSet<QString> seen;
    for (const auto &command : gasCommands) {
        GasPaletteEntry entry;
        entry.title = command.label;
        entry.detail = QCoreApplication::translate("Gas", command.section.toUtf8().constData());
        entry.rank = favorites.contains(command.key) ? 0 : (recents.contains(command.key) ? 1 : 2);
        entry.run = command.run;
        entries.append(entry);
        seen.insert(command.label.toLower());
    }
    for (QAction *action : findChildren<QAction *>()) {
        if (action->isSeparator() || action->menu() || !action->isEnabled())
            continue;
        QString text = action->text();
        text.remove('&');
        if (text.endsWith("...") || text.endsWith(QChar(0x2026)))
            text.chop(text.endsWith("...") ? 3 : 1);
        text = text.simplified();
        if (text.isEmpty() || text.size() > 60 || seen.contains(text.toLower()))
            continue;
        seen.insert(text.toLower());
        GasPaletteEntry entry;
        entry.title = text;
        entry.detail = T("Action");
        entry.shortcut = action->shortcut().toString(QKeySequence::NativeText);
        entry.run = [action]() { action->trigger(); };
        entries.append(entry);
    }
    auto palette = new GasPalette(entries, this);
    palette->adjustSize();
    const QPoint center = mapToGlobal(QPoint(width() / 2, 110));
    palette->move(center.x() - palette->width() / 2, center.y());
    palette->show();
}


// ---- Riwayat versi: snapshot proyek berkala di folder data aplikasi.
static QString gasVersionsDir(const QString &projectFile)
{
    const QString key = projectFile.isEmpty() ? QStringLiteral("untitled") : projectFile;
    const QString id = QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Md5).toHex().left(12));
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/versions/" + id;
}

void MainWindow::doVersionSnapshot()
{
    QMutexLocker locker(&m_autosaveMutex);
    const QString dir = gasVersionsDir(m_currentFile);
    QDir().mkpath(dir);
    const QString path = dir + "/" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + ".mlt";
    if (!saveXML(path, false /* without relative paths */)) {
        LOG_ERROR() << "failed to write version snapshot" << path;
        return;
    }
    QDir d(dir);
    QStringList files = d.entryList({"*.mlt"}, QDir::Files, QDir::Name);
    while (files.size() > 25)
        QFile::remove(d.filePath(files.takeFirst()));
}

void MainWindow::showGasVersions()
{
    const QString dirPath = gasVersionsDir(m_currentFile);
    QDialog dialog(this);
    dialog.setWindowTitle(T("Version history"));
    dialog.setMinimumSize(460, 380);
    auto layout = new QVBoxLayout(&dialog);
    auto info = new QLabel(T("Snapshots of this project are saved automatically while you edit. "
                             "Opening one loads it as a separate copy; your current project is not changed."),
                           &dialog);
    info->setWordWrap(true);
    info->setStyleSheet("color:#8e8e98;");
    layout->addWidget(info);
    auto list = new QListWidget(&dialog);
    layout->addWidget(list, 1);
    auto fill = [list, dirPath]() {
        list->clear();
        QDir d(dirPath);
        const QStringList files = d.entryList({"*.mlt"}, QDir::Files, QDir::Name | QDir::Reversed);
        for (const auto &name : files) {
            const QDateTime time = QDateTime::fromString(QFileInfo(name).completeBaseName(), "yyyyMMdd-HHmmss");
            const double kb = QFileInfo(d.filePath(name)).size() / 1024.0;
            auto item = new QListWidgetItem(QString("%1    %2 KB")
                                                .arg(QLocale().toString(time, QLocale::LongFormat))
                                                .arg(kb, 0, 'f', 0),
                                            list);
            item->setData(Qt::UserRole, d.filePath(name));
        }
    };
    fill();
    if (list->count() == 0) {
        auto none = new QLabel(T("No versions yet. The first snapshot is saved after you start editing."), &dialog);
        none->setStyleSheet("color:#8e8e98;");
        layout->addWidget(none);
    }
    auto buttons = new QHBoxLayout;
    auto openButton = new QPushButton(T("Open this version"), &dialog);
    auto clearButton = new QPushButton(T("Delete all versions"), &dialog);
    auto closeButton = new QPushButton(T("Close"), &dialog);
    buttons->addWidget(clearButton);
    buttons->addStretch(1);
    buttons->addWidget(openButton);
    buttons->addWidget(closeButton);
    layout->addLayout(buttons);
    QString chosen;
    connect(openButton, &QPushButton::clicked, &dialog, [&]() {
        if (auto item = list->currentItem()) {
            chosen = item->data(Qt::UserRole).toString();
            dialog.accept();
        }
    });
    connect(list, &QListWidget::itemDoubleClicked, openButton, &QPushButton::click);
    connect(clearButton, &QPushButton::clicked, &dialog, [&]() {
        if (QMessageBox::question(&dialog, T("Version history"), T("Delete all saved versions of this project?"))
            == QMessageBox::Yes) {
            QDir(dirPath).removeRecursively();
            fill();
        }
    });
    connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::reject);
    if (dialog.exec() == QDialog::Accepted && !chosen.isEmpty())
        open(chosen);
}

// Media list whose items can be dragged onto the timeline as plain file URLs.
static bool gasIsAudioFile(const QString &file)
{
    static const QSet<QString> kAudio = {"mp3", "wav", "m4a", "aac", "ogg", "oga", "flac", "opus", "wma", "aiff", "aif", "mka", "amr"};
    return kAudio.contains(QFileInfo(file).suffix().toLower());
}

// Gambar khusus untuk media audio: gradien amethyst, not musik, dan batang gelombang.
static QPixmap gasAudioThumb(int w, int h)
{
    QPixmap pix(w, h);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient bg(0, 0, w, h);
    bg.setColorAt(0, QColor("#4b3480"));
    bg.setColorAt(1, QColor("#1b1630"));
    p.fillRect(pix.rect(), bg);
    static const double bars[] = {0.25, 0.5, 0.8, 0.45, 0.95, 0.6, 0.35, 0.7, 0.4, 0.85, 0.5, 0.3, 0.6, 0.2};
    const int n = int(sizeof(bars) / sizeof(bars[0]));
    const double bw = double(w) / (n * 2 + 1);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 38));
    for (int i = 0; i < n; ++i) {
        const double bh = h * 0.62 * bars[i];
        p.drawRoundedRect(QRectF(bw * (1 + i * 2), (h - bh) / 2, bw, bh), bw / 2, bw / 2);
    }
    QFont f;
    f.setPixelSize(int(h * 0.5));
    f.setBold(true);
    p.setFont(f);
    p.setPen(QColor("#e9dcff"));
    p.drawText(pix.rect(), Qt::AlignCenter, QStringLiteral("\u266B"));
    return pix;
}

class GasMediaList : public QListWidget
{
public:
    // Seret berkas dari Explorer langsung ke pustaka (tanpa tombol Impor).
    std::function<void(const QStringList &)> onFilesDropped;
    explicit GasMediaList(QWidget *parent = nullptr)
        : QListWidget(parent)
    {
        setAcceptDrops(true);
        viewport()->setAcceptDrops(true);
    }
    // Geser kursor di atas thumbnail untuk menelusuri isi media (seperti skimming di CapCut).
    std::function<void(QListWidgetItem *, double)> onHover;
    std::function<void(QListWidgetItem *)> onHoverEnd;

protected:
    static QStringList localFiles(const QMimeData *mime)
    {
        QStringList files;
        for (const QUrl &url : mime->urls()) {
            if (!url.isLocalFile())
                continue;
            const QFileInfo info(url.toLocalFile());
            if (info.isFile())
                files << info.absoluteFilePath();
            else if (info.isDir())
                for (const auto &entry : QDir(info.absoluteFilePath()).entryInfoList(QDir::Files, QDir::Name))
                    files << entry.absoluteFilePath();
        }
        return files;
    }
    void dragEnterEvent(QDragEnterEvent *e) override
    {
        if (e->source() != this && e->mimeData()->hasUrls())
            e->acceptProposedAction();
        else
            e->ignore();
    }
    void dragMoveEvent(QDragMoveEvent *e) override
    {
        if (e->source() != this && e->mimeData()->hasUrls())
            e->acceptProposedAction();
        else
            e->ignore();
    }
    void dropEvent(QDropEvent *e) override
    {
        if (e->source() == this || !onFilesDropped) {
            e->ignore();
            return;
        }
        const auto files = localFiles(e->mimeData());
        if (files.isEmpty()) {
            e->ignore();
            return;
        }
        e->acceptProposedAction();
        onFilesDropped(files);
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        QListWidget::mouseMoveEvent(e);
        if (e->buttons() != Qt::NoButton)
            return;
        auto item = itemAt(e->position().toPoint());
        if (item != m_hovered) {
            if (m_hovered && onHoverEnd)
                onHoverEnd(m_hovered);
            m_hovered = item;
        }
        if (item && onHover) {
            const QRect r = visualItemRect(item);
            onHover(item, qBound(0.0, (e->position().x() - r.left()) / qMax(1, r.width()), 1.0));
        }
    }
    void leaveEvent(QEvent *e) override
    {
        QListWidget::leaveEvent(e);
        if (m_hovered && onHoverEnd)
            onHoverEnd(m_hovered);
        m_hovered = nullptr;
    }
    QMimeData *mimeData(const QList<QListWidgetItem *> &items) const override
    {
        QList<QUrl> urls;
        for (auto item : items) {
            const QString file = item->data(Qt::UserRole).toString();
            if (!file.isEmpty())
                urls << QUrl::fromLocalFile(file);
        }
        if (urls.isEmpty())
            return nullptr;
        auto data = new QMimeData;
        data->setUrls(urls);
        return data;
    }

private:
    QListWidgetItem *m_hovered = nullptr;
};

void MainWindow::setupGasPanels()
{
    auto makeDock = [this](const QString &title, const char *name) {
        auto dock = new QDockWidget(title, this);
        dock->setObjectName(name);
        return dock;
    };

    auto library = makeDock(T("Library"), "gasLibraryDock");
    auto tabs = new QTabWidget(library);
    tabs->tabBar()->hide();
    auto container = new QWidget(library);
    auto containerLayout = new QVBoxLayout(container);
    containerLayout->setContentsMargins(0, 0, 0, 0);
    containerLayout->setSpacing(0);
    auto tabBarHolder = new QWidget(container);
    containerLayout->addWidget(tabBarHolder);
    containerLayout->addWidget(tabs, 1);
    library->setWidget(container);
    library->setTitleBarWidget(new QWidget(library));

    auto page = [tabs](const QString &title) {
        auto list = new QListWidget(tabs);
        list->setViewMode(QListView::IconMode);
        list->setGridSize(QSize(122, 108));
        list->setResizeMode(QListView::Adjust);
        list->setMovement(QListView::Static);
        list->setWordWrap(true);
        tabs->addTab(list, title);
        return list;
    };
    // Daftar perintah: dipakai kartu pustaka, pencarian cepat (Ctrl+K), dan tab Favorit.
    gasCommands.clear();
    auto showFavoriteMenu = [this](const QString &key, const QPoint &pos) {
        QMenu menu;
        const bool favorite = gasFavorites().contains(key);
        auto toggle = menu.addAction(favorite ? T("Remove from favorites") : T("Add to favorites"));
        if (menu.exec(pos) == toggle) {
            gasToggleFavorite(key);
            if (gasRefreshFavorites)
                gasRefreshFavorites();
        }
    };
    auto registerCommand = [this](const QString &section, const QString &label, std::function<void()> run) {
        const QString key = section + "|" + label;
        std::function<void()> wrapped = [this, key, run]() {
            run();
            gasPushRecent(key);
            if (gasRefreshFavorites)
                gasRefreshFavorites();
        };
        gasCommands.append({key, section, label, wrapped});
        return std::make_pair(key, wrapped);
    };
    auto card = [tabs, registerCommand, showFavoriteMenu](QListWidget *list, const QString &text, const QString &id,
                                                          std::function<void()> run) {
        const QString section = tabs->tabText(tabs->indexOf(list)).mid(2);
        const auto registered = registerCommand(section, text, run);
        auto previewCard = new GasPreviewCard(text, list);
        previewCard->paintFn = gasCardPainter(id.isEmpty() ? text : id);
        previewCard->onClick = registered.second;
        const QString key = registered.first;
        previewCard->onContext = [key, showFavoriteMenu](const QPoint &pos) { showFavoriteMenu(key, pos); };
        gasCardIds().insert(key, id.isEmpty() ? text : id);
        auto item = new QListWidgetItem(list);
        item->setSizeHint(QSize(118, 104));
        list->setItemWidget(item, previewCard);
        return previewCard;
    };
    auto cardNoId = [card](QListWidget *list, const QString &text, std::function<void()> run) {
        return card(list, text, QString(), run);
    };

    // Media library: thumbnails, remembered between sessions, double-click to add to the timeline.
    auto mediaPage = new QWidget(tabs);
    auto mediaLayout = new QVBoxLayout(mediaPage);
    mediaLayout->setContentsMargins(8, 8, 8, 0);
    mediaLayout->setSpacing(6);
    auto media = new GasMediaList(mediaPage);
    media->setViewMode(QListView::IconMode);
    media->setResizeMode(QListView::Adjust);
    media->setMovement(QListView::Static);
    media->setWordWrap(true);
    media->setDragEnabled(true);
    media->setDragDropMode(QAbstractItemView::DragOnly);
    media->setAcceptDrops(true);
    media->viewport()->setAcceptDrops(true);
    tabs->addTab(mediaPage, "▶ Media");
    media->setGridSize(QSize(118, 96));
    media->setIconSize(QSize(104, 58));
    media->setSpacing(4);
    media->setContextMenuPolicy(Qt::CustomContextMenu);
    media->setSelectionMode(QAbstractItemView::ExtendedSelection);
    media->setToolTip(QString());

    auto importRow = new QHBoxLayout;
    importRow->setSpacing(6);
    auto importButton = new QPushButton(T("＋ Import"), mediaPage);
    importButton->setCursor(Qt::PointingHandCursor);
    importButton->setStyleSheet("QPushButton { background:#8b5cf6; color:#fff; border:none; border-radius:7px;"
                                " padding:6px 14px; font-weight:600; }"
                                "QPushButton:hover { background:#9d75f8; }");
    auto searchBox = new QLineEdit(mediaPage);
    searchBox->setPlaceholderText(T("Search media"));
    searchBox->setClearButtonEnabled(true);
    importRow->addWidget(importButton);
    importRow->addWidget(searchBox, 1);
    mediaLayout->addLayout(importRow);
    mediaLayout->addWidget(media, 1);
    connect(searchBox, &QLineEdit::textChanged, media, [media](const QString &text) {
        for (int r = 0; r < media->count(); ++r) {
            const auto item = media->item(r);
            const QString name = QFileInfo(item->data(Qt::UserRole).toString()).completeBaseName();
            item->setHidden(!text.isEmpty() && !name.contains(text, Qt::CaseInsensitive));
        }
    });
    auto hint = new QLabel(T("Drop videos, photos or audio here, or click Import.\n"
                             "Double-click a media item to put it on the timeline."), media);
    hint->setWordWrap(true);
    hint->setAlignment(Qt::AlignCenter);
    hint->setStyleSheet("color:#8e8e98;");
    hint->setAttribute(Qt::WA_TransparentForMouseEvents);

    auto thumbQueue = std::make_shared<QStringList>();
    auto thumbTimer = new QTimer(media);
    thumbTimer->setInterval(40);
    auto thumbPath = [](const QString &file) {
        const auto key = QCryptographicHash::hash(file.toUtf8(), QCryptographicHash::Md5).toHex();
        return Settings.appDataLocation() + "/libthumbs/" + QString::fromLatin1(key) + ".jpg";
    };
    auto findItem = [media](const QString &file) -> QListWidgetItem * {
        for (int r = 0; r < media->count(); ++r)
            if (media->item(r)->data(Qt::UserRole).toString() == file)
                return media->item(r);
        return nullptr;
    };
    // One thumbnail per tick keeps the interface responsive, even with a long list.
    connect(thumbTimer, &QTimer::timeout, media, [thumbQueue, thumbTimer, thumbPath, findItem]() {
        if (thumbQueue->isEmpty()) {
            thumbTimer->stop();
            return;
        }
        const QString file = thumbQueue->takeFirst();
        auto item = findItem(file);
        if (!item)
            return;
        const bool audioOnly = gasIsAudioFile(file);
        QPixmap pix = audioOnly ? QPixmap() : QPixmap(thumbPath(file));
        QString info;
        if (pix.isNull()) {
            Mlt::Producer p(MLT.profile(), file.toUtf8().constData());
            if (p.is_valid()) {
                const int length = p.get_length();
                const bool still = length > 100000;
                const int frame = still ? 0 : qMin(length - 1, qRound(MLT.profile().fps()));
                if (audioOnly) {
                    pix = gasAudioThumb(208, 116);
                } else {
                    QImage img = MLT.image(p, frame, 208, 116);
                    if (!img.isNull()) {
                        pix = QPixmap::fromImage(img);
                        QDir().mkpath(QFileInfo(thumbPath(file)).absolutePath());
                        pix.save(thumbPath(file), "JPG", 80);
                    }
                }
                if (!still) {
                    const int secs = qRound(length / MLT.profile().fps());
                    info = QStringLiteral("%1:%2").arg(secs / 60).arg(secs % 60, 2, 10, QLatin1Char('0'));
                }
            }
        }
        if (!pix.isNull())
            item->setIcon(QIcon(pix.scaled(208, 116, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        if (!info.isEmpty())
            item->setText(item->data(Qt::UserRole + 1).toString() + "\n" + info);
    });

    // Skimming: bingkai dibuat sesuai posisi kursor, disimpan di memori, dan dibatasi 8 posisi per media.
    media->viewport()->setMouseTracking(true);
    media->setMouseTracking(true);
    struct SkimState
    {
        QString file;
        std::shared_ptr<Mlt::Producer> producer;
        QHash<QString, QPixmap> cache;
        int lastBucket = -1;
        int length = 0;
    };
    auto skim = std::make_shared<SkimState>();
    media->onHover = [skim](QListWidgetItem *item, double fraction) {
        if (!QSettings().value("gas/hoverPreview", true).toBool())
            return;
        const QString file = item->data(Qt::UserRole).toString();
        if (file.isEmpty() || gasIsAudioFile(file))
            return;
        if (skim->file != file) {
            skim->file = file;
            skim->producer.reset();
            skim->lastBucket = -1;
            skim->length = 0;
        }
        const int bucket = qBound(0, int(fraction * 8), 7);
        if (bucket == skim->lastBucket)
            return;
        skim->lastBucket = bucket;
        const QString key = file + "|" + QString::number(bucket);
        if (!skim->cache.contains(key)) {
            if (!skim->producer) {
                skim->producer.reset(new Mlt::Producer(MLT.profile(), file.toUtf8().constData()));
                skim->length = skim->producer->is_valid() ? skim->producer->get_length() : 0;
            }
            if (!skim->producer->is_valid() || skim->length <= 1 || skim->length > 100000)
                return; // foto atau file tak terbaca: tidak ada yang ditelusuri
            const int frame = bucket * (skim->length - 1) / 7;
            const QImage img = MLT.image(*skim->producer, frame, 208, 116);
            if (img.isNull())
                return;
            if (skim->cache.size() > 160)
                skim->cache.clear();
            skim->cache.insert(key, QPixmap::fromImage(img));
        }
        item->setIcon(QIcon(skim->cache.value(key)));
    };
    media->onHoverEnd = [skim, thumbPath](QListWidgetItem *item) {
        const QString file = item->data(Qt::UserRole).toString();
        if (gasIsAudioFile(file))
            return;
        QPixmap pix(thumbPath(file));
        if (!pix.isNull())
            item->setIcon(QIcon(pix.scaled(208, 116, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        skim->lastBucket = -1;
        skim->producer.reset();
    };

    // Pustaka media milik PROYEK: daftarnya disimpan di dalam berkas proyek (lihat MainWindow::gasLibraryChanged).
    auto saveLibrary = [this, media]() {
        QStringList files;
        for (int r = 0; r < media->count(); ++r) {
            const QString file = media->item(r)->data(Qt::UserRole).toString();
            if (!file.isEmpty())
                files << file;
        }
        gasLibraryChanged(files);
    };
    auto updateHint = [media, hint]() {
        hint->setVisible(media->count() == 0);
        hint->setGeometry(16, 60, qMax(40, media->width() - 32), 80);
    };
    auto addMedia = [media, thumbQueue, thumbTimer, findItem, updateHint](const QString &file) {
        if (findItem(file) || !QFileInfo::exists(file))
            return;
        const QString name = QFileInfo(file).completeBaseName();
        auto item = new QListWidgetItem(QFontMetrics(media->font()).elidedText(name, Qt::ElideMiddle, 104), media);
        item->setData(Qt::UserRole, file);
        item->setData(Qt::UserRole + 1, item->text());
        item->setToolTip(QDir::toNativeSeparators(file) + "\nKlik dua kali untuk menambahkan ke timeline");
        item->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
        QPixmap placeholder(104, 58);
        placeholder.fill(QColor("#2a2a30"));
        item->setIcon(QIcon(gasIsAudioFile(file) ? gasAudioThumb(208, 116) : placeholder));
        thumbQueue->append(file);
        if (!thumbTimer->isActive())
            thumbTimer->start();
        updateHint();
    };
    auto addToTimeline = [this](const QString &file) {
        Mlt::Producer p(MLT.profile(), file.toUtf8().constData());
        if (!p.is_valid()) {
            showStatusMessage(tr("Could not open %1").arg(QFileInfo(file).fileName()));
            return;
        }
        if (m_timelineDock->model()->trackList().isEmpty())
            m_timelineDock->addVideoTrack();
        undoStack()->push(new Timeline::AppendCommand(*m_timelineDock->model(), 0, MLT.XML(&p)));
    };
    gasAddToLibrary = [this, addMedia, saveLibrary](const QString &file) {
        addMedia(file);
        saveLibrary();
        showStatusMessage(T("Added to library"));
    };
    media->onFilesDropped = [addMedia, saveLibrary](const QStringList &files) {
        for (const auto &file : files)
            addMedia(file);
        saveLibrary();
    };
    connect(importButton, &QPushButton::clicked, media,
            [this, addMedia, saveLibrary]() {
                const auto files = QFileDialog::getOpenFileNames(this, "Impor", Settings.openPath());
                if (files.isEmpty())
                    return;
                Settings.setOpenPath(QFileInfo(files.first()).path());
                for (const auto &file : files)
                    addMedia(file);
                saveLibrary();
            });
    connect(media, &QListWidget::itemDoubleClicked, media,
            [addToTimeline](QListWidgetItem *item) { addToTimeline(item->data(Qt::UserRole).toString()); });
    connect(media, &QListWidget::customContextMenuRequested, media,
            [media, addToTimeline, saveLibrary, updateHint, this](const QPoint &pos) {
                auto item = media->itemAt(pos);
                if (!item)
                    return;
                QMenu menu(media);
                menu.addAction("Tambahkan ke timeline", [item, addToTimeline]() {
                    addToTimeline(item->data(Qt::UserRole).toString());
                });
                menu.addAction("Hapus dari pustaka", [media, saveLibrary, updateHint]() {
                    qDeleteAll(media->selectedItems());
                    saveLibrary();
                    updateHint();
                });
                menu.exec(media->viewport()->mapToGlobal(pos));
            });
    gasLibraryLoad = [media, thumbQueue, addMedia, updateHint](const QStringList &files) {
        media->clear();
        thumbQueue->clear();
        for (const auto &file : files)
            addMedia(file);
        updateHint();
    };
    {
        // Keep the hint centred whenever the list is resized or shown.
        struct Watcher : QObject
        {
            std::function<void()> fn;
            bool eventFilter(QObject *, QEvent *e) override
            {
                if (e->type() == QEvent::Resize || e->type() == QEvent::Show)
                    fn();
                return false;
            }
        };
        auto watcher = new Watcher;
        watcher->setParent(media);
        watcher->fn = updateHint;
        media->installEventFilter(watcher);
    }
    QTimer::singleShot(0, media, updateHint);
    connect(media->model(), &QAbstractItemModel::rowsRemoved, media, updateHint);

    connect(tabs, &QTabWidget::currentChanged, tabs, [tabs](int) { Gas::fadeIn(tabs->currentWidget()); });
    connect(library, &QDockWidget::visibilityChanged, library, [tabs](bool visible) {
        if (visible)
            Gas::fadeIn(tabs);
    });

    auto audio = page("♪ Audio");
    card(audio, T("Audio fade in"), "Audio fade in", [this]() {
        gasFilter("gasAudioIn", "volume", {{"level", "00:00:00.000=-60;00:00:01.000=0"}});
    });
    card(audio, T("Cut silence"), "Cut silence", [this]() { cutSilenceInSelection(); });
    card(audio, T("Detect beats"), "Detect beats", [this]() { detectBeatsInSelection(); });
    card(audio, T("Reverb"), "Reverb", [this]() { gasFilter("gasReverb", "ladspa.1216", {}); });
    card(audio, T("Noise reduction"), "Noise reduction", [this]() { gasFilter("gasDenoise", "rnnoise", {}); });
    card(audio, T("Normalize"), "Normalize", [this]() { gasFilter("gasNormalize", "dynamic_loudness", {}); });
    card(audio, T("Voiceover"), "Voiceover", [this]() {
        if (auto record = Actions["timelineRecordAudioAction"])
            record->trigger();
    });

    auto addText = [this](const QString &value, const QString &geometry, int size) {
        gasInsertText({{"argument", value},
                   {"geometry", geometry},
                   {"size", QString::number(size)},
                   {"family", "Segoe UI"},
                   {"fgcolour", "#ffffffff"},
                   {"olcolour", "#ff000000"},
                   {"outline", "3"},
                   {"halign", "center"},
                   {"valign", "middle"}}, value);
    };
    const int w = 1920, h = 1080;
    auto rect = [](int y, int height) { return QString("0%/%1%:100%x%2%:100").arg(y).arg(height); };
    Q_UNUSED(w)
    Q_UNUSED(h)
    auto text = page("T Text");
    text->setGridSize(QSize(122, 108));
    static const GasTextStyle kTextStyles[] = {
        {"Title", "#ffffffff", "#00000000", "#ff000000", 4, 800, 120, "0%/35%:100%x18%:100", "center", "Segoe UI"},
        {"Subtitle", "#ffffffff", "#00000000", "#ff000000", 3, 600, 70, "0%/55%:100%x18%:100", "center", "Segoe UI"},
        {"Lower third", "#ffffffff", "#ee6d3fd6", "#00000000", 0, 700, 64, "5%/74%:60%x14%:100", "left", "Segoe UI"},
        {"Neon amethyst", "#ffeadcff", "#00000000", "#ffa66bff", 6, 800, 110, "0%/35%:100%x18%:100", "center", "Segoe UI"},
        {"Bold yellow", "#ffffdc00", "#00000000", "#ff000000", 6, 900, 120, "0%/35%:100%x18%:100", "center", "Segoe UI"},
        {"Black box", "#ffffffff", "#cc000000", "#00000000", 0, 700, 70, "0%/78%:100%x14%:100", "center", "Segoe UI"},
        {"Retro", "#fff7e3b0", "#00000000", "#ff7a3b2e", 5, 900, 110, "0%/35%:100%x18%:100", "center", "Georgia"},
        {"Minimal", "#ffffffff", "#00000000", "#88000000", 1, 400, 60, "0%/80%:100%x12%:100", "center", "Segoe UI"},
    };
    for (const auto &style : kTextStyles) {
        auto previewCard = new GasPreviewCard(QCoreApplication::translate("Gas", style.name), text);
        previewCard->paintFn = [&style](QPainter &p, const QRect &box, double t) { gasPaintSample(p, box, style, t); };
        const auto registered = registerCommand("Text", QCoreApplication::translate("Gas", style.name),
                                                [this, &style]() {
            // Seperti CapCut: langsung masuk ke timeline dengan teks bawaan; ubah teksnya di panel Detail.
            const QString value = T("Default text");
            gasInsertText({{"argument", value},
                       {"geometry", style.geometry},
                       {"size", QString::number(style.size)},
                       {"family", style.family},
                       {"weight", QString::number(style.weight)},
                       {"fgcolour", style.fg},
                       {"bgcolour", style.bg},
                       {"olcolour", style.outlineColor},
                       {"outline", QString::number(style.outline)},
                       {"pad", QString::number(style.bg[1] == '0' && style.bg[2] == '0' ? 0 : 24)},
                       {"halign", style.halign},
                       {"valign", "middle"}}, value);
        });
        previewCard->onClick = registered.second;
        const QString key = registered.first;
        previewCard->onContext = [key, showFavoriteMenu](const QPoint &pos) { showFavoriteMenu(key, pos); };
        auto item = new QListWidgetItem(text);
        item->setSizeHint(QSize(118, 104));
        text->setItemWidget(item, previewCard);
    }

    // Gaya caption (subtitle yang dibakar ke video): pratinjau "Aa" per gaya, klik untuk menerapkan.
    auto captions = page("❝ Captions");
    captions->setGridSize(QSize(122, 108));
    static const GasCaptionStyle kCaptionStyles[] = {
        {"Classic", "#ffffffff", "#00000000", "#ff000000", 3, 700, 1.0, "10%/78%:80%x18%", "bottom"},
        {"Black box", "#ffffffff", "#cc000000", "#00000000", 0, 700, 1.0, "10%/78%:80%x18%", "bottom"},
        {"Bold yellow", "#ffffdc00", "#00000000", "#ff000000", 5, 900, 1.15, "10%/78%:80%x18%", "bottom"},
        {"Amethyst neon", "#ffeadcff", "#00000000", "#ffa66bff", 5, 800, 1.1, "10%/78%:80%x18%", "bottom"},
        {"Minimal", "#ffffffff", "#00000000", "#88000000", 1, 400, 0.85, "10%/82%:80%x14%", "bottom"},
        {"Big center", "#ffffffff", "#00000000", "#ff000000", 6, 900, 1.6, "8%/35%:84%x30%", "middle"},
    };
    auto applyCaption = [this](const GasCaptionStyle &style) {
        Mlt::Producer *multitrack = this->multitrack();
        if (!multitrack || !multitrack->is_valid())
            return;
        QByteArray feedName;
        Mlt::Filter *existing = nullptr;
        for (int i = 0; i < multitrack->filter_count(); ++i) {
            Mlt::Filter *f = multitrack->filter(i);
            if (f && f->is_valid()) {
                const QString service = f->get("mlt_service");
                if (service == "subtitle" && !existing) {
                    existing = f;
                    continue;
                }
                if (service == "subtitle_feed" && feedName.isEmpty() && f->get("feed"))
                    feedName = f->get("feed");
            }
            delete f;
        }
        if (!existing && feedName.isEmpty()) {
            QMessageBox::information(this, T("Captions"),
                                     T("There are no captions yet.\nUse the Auto caption button in the top bar first."));
            return;
        }
        std::unique_ptr<Mlt::Filter> created;
        Mlt::Filter *target = existing;
        if (!target) {
            created.reset(new Mlt::Filter(MLT.profile(), "subtitle"));
            created->set("shotcut:filter", "subtitles");
            created->set("feed", feedName.constData());
            target = created.get();
        }
#if defined(Q_OS_WIN)
        target->set("family", "Segoe UI");
#endif
        target->set("fgcolour", style.fg);
        target->set("bgcolour", style.bg);
        target->set("olcolour", style.outlineColor);
        target->set("outline", style.outline);
        target->set("weight", style.weight);
        target->set("style", "normal");
        target->set("shotcut:usePointSize", 1);
        target->set("size", qRound(MLT.profile().height() / 20.0 * style.scale));
        target->set("geometry", style.geometry);
        target->set("valign", style.valign);
        target->set("halign", "center");
        if (created)
            multitrack->attach(*created);
        delete existing;
        MLT.refreshConsumer();
        setWindowModified(true);
        showStatusMessage(T("Caption style applied"));
    };
    for (const auto &style : kCaptionStyles) {
        auto previewCard = new GasPreviewCard(QCoreApplication::translate("Gas", style.name), captions);
        previewCard->paintFn = [&style](QPainter &p, const QRect &box, double t) {
            QLinearGradient bg(box.topLeft(), box.bottomRight());
            bg.setColorAt(0, QColor("#4a4458"));
            bg.setColorAt(1, QColor("#1e1c26"));
            p.fillRect(box, bg);
            QFont f("Segoe UI");
            f.setPixelSize(int(24 * style.scale * 0.8 + 4));
            f.setWeight(QFont::Weight(qMin(style.weight, 900)));
            const QString sample = "Aa";
            QFontMetrics fm(f);
            const QPointF pos(box.center().x() - fm.horizontalAdvance(sample) / 2.0,
                              box.center().y() + fm.ascent() / 2.0 - 2);
            if (QColor(style.bg).alpha() > 0) {
                p.fillRect(QRectF(pos.x() - 6, pos.y() - fm.ascent(), fm.horizontalAdvance(sample) + 12,
                                  fm.height()), QColor(style.bg));
            }
            QPainterPath path;
            path.addText(pos, f, sample);
            const double reveal = qMin(1.0, t * 1.4);
            p.setOpacity(0.35 + 0.65 * reveal);
            if (style.outline > 0) {
                p.setPen(QPen(QColor(style.outlineColor), qMin(5, style.outline) * 0.9, Qt::SolidLine,
                              Qt::RoundCap, Qt::RoundJoin));
                p.drawPath(path);
            }
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(style.fg));
            p.drawPath(path);
        };
        {
            const auto registered = registerCommand("Captions", QCoreApplication::translate("Gas", style.name),
                                                    [applyCaption, &style]() { applyCaption(style); });
            previewCard->onClick = registered.second;
            const QString key = registered.first;
            previewCard->onContext = [key, showFavoriteMenu](const QPoint &pos) { showFavoriteMenu(key, pos); };
        }
        auto item = new QListWidgetItem(captions);
        item->setSizeHint(QSize(118, 104));
        captions->setItemWidget(item, previewCard);
    }

    auto stickers = page("☺ Stickers");
    for (const auto &emoji : {"😀", "😂", "😍", "🔥", "❤️", "⭐", "👍", "🎉", "💀", "❓"}) {
        const QString e = QString::fromUtf8(emoji);
        cardNoId(stickers, e, [addText, rect, e]() { addText(e, rect(5, 30), 220); });
    }

    auto effects = page("✦ Effects");
    card(effects, T("Blur"), "Blur", [this]() { gasFilter("gasBlur", "box_blur", {{"hradius", "8"}, {"vradius", "8"}}); });
    card(effects, T("Mirror"), "Mirror", [this]() { gasFilter("gasMirror", "mirror", {{"mirror", "flip"}}); });
    card(effects, T("Invert colors"), "Invert colors", [this]() { gasFilter("gasInvert", "invert", {}); });
    card(effects, T("Charcoal"), "Charcoal", [this]() { gasFilter("gasCharcoal", "charcoal", {}); });
    card(effects, T("Vignette"), "Vignette", [this]() {
        gasFilter("gasVignette", "vignette", {{"radius", "0.5"}, {"smooth", "0.8"}, {"opacity", "0"}});
    });
    card(effects, T("Glow"), "Glow", [this]() { gasFilter("gasGlow", "frei0r.glow", {{"0", "0.5"}}); });
    card(effects, T("Sharpen"), "Sharpen", [this]() { gasFilter("gasSharpen", "frei0r.sharpness", {{"0", "0.5"}, {"1", "0.5"}}); });
    card(effects, T("Pixelate"), "Pixelate", [this]() { gasFilter("gasPixelate", "frei0r.pixeliz0r", {{"0", "0.04"}, {"1", "0.04"}}); });
    card(effects, T("Old film"), "Old film", [this]() { gasFilter("gasOldFilm", "oldfilm", {}); });
    card(effects, T("Grain"), "Grain", [this]() { gasFilter("gasGrain", "grain", {{"noise", "40"}}); });

    // Kurva kecepatan: filter Time Remap resmi (kecepatan berubah di sepanjang klip lewat keyframe).
    card(effects, T("Speed curve"), "Speed curve", [this]() {
        if (m_timelineDock->selection().isEmpty())
            m_timelineDock->selectClipUnderPlayhead();
        if (m_timelineDock->selection().isEmpty()) {
            showStatusMessage(tr("Select a clip on the timeline first"));
            return;
        }
        auto meta = m_filterController->metadata(QStringLiteral("timeremap"));
        if (!meta) {
            showStatusMessage(tr("This effect is not available"));
            return;
        }
        m_filtersDock->show();
        m_filtersDock->raise();
        m_filterController->attachedModel()->add(meta);
        showStatusMessage(tr("Add keyframes in the Time Remap panel to speed up or slow down parts of the clip"));
    });

    auto transitions = page("⋈ Transitions");
    transitions->setGridSize(QSize(122, 108));
    {
        static const struct { const char *name; double seconds; } kDissolves[] = {
            {"Dissolve 0.5 s", 0.5}, {"Dissolve 1 s", 1.0}, {"Dissolve 1.5 s", 1.5}, {"Dissolve 2 s", 2.0}};
        for (const auto &d : kDissolves) {
            auto previewCard = new GasPreviewCard(QCoreApplication::translate("Gas", d.name), transitions);
            previewCard->paintFn = [](QPainter &p, const QRect &box, double t) {
                QLinearGradient a(box.topLeft(), box.bottomRight());
                a.setColorAt(0, QColor("#5b6cff"));
                a.setColorAt(1, QColor("#2a2f8f"));
                QLinearGradient b(box.topRight(), box.bottomLeft());
                b.setColorAt(0, QColor("#ff9a5b"));
                b.setColorAt(1, QColor("#8f2a4a"));
                p.fillRect(box, a);
                p.setOpacity(t);
                p.fillRect(box, b);
            };
            const double seconds = d.seconds;
            const auto registered = registerCommand("Transitions", QCoreApplication::translate("Gas", d.name),
                                                    [this, seconds]() {
                const QString error = m_timelineDock->gasAddDissolve(seconds);
                if (!error.isEmpty())
                    QMessageBox::information(this, T("Transitions"), error);
                else
                    showStatusMessage(T("Transition added"));
            });
            previewCard->onClick = registered.second;
            const QString key = registered.first;
            previewCard->onContext = [key, showFavoriteMenu](const QPoint &pos) { showFavoriteMenu(key, pos); };
            auto item = new QListWidgetItem(transitions);
            item->setSizeHint(QSize(118, 104));
            transitions->setItemWidget(item, previewCard);
        }
        transitions->setToolTip(T("Select a clip that touches the one before it, then click a transition."));
    }
    card(transitions, T("Fade in"), "Fade in", [this]() {
        gasFilter("gasFadeIn", "brightness", {{"level", "00:00:00.000=0;00:00:01.000=1"}});
    });

    auto looks = page("◑ Filters");
    card(looks, T("Black and white"), "Black and white", [this]() { gasFilter("gasGrey", "greyscale", {}); });
    card(looks, T("Sepia"), "Sepia", [this]() { gasFilter("gasSepia", "sepia", {}); });
    card(looks, T("Bright"), "Bright", [this]() { gasFilter("gasLight", "brightness", {{"level", "1.25"}}); });
    card(looks, T("Dark"), "Dark", [this]() { gasFilter("gasLight", "brightness", {{"level", "0.75"}}); });

    auto adjust = page("☼ Adjust");
    card(adjust, T("Brighter"), "Brighter", [this]() { gasFilter("gasLight", "brightness", {{"level", "1.2"}}); });
    card(adjust, T("Darker"), "Darker", [this]() { gasFilter("gasLight", "brightness", {{"level", "0.8"}}); });
    card(adjust, T("Warm"), "Warm", [this]() {
        gasFilter("gasTone", "lift_gamma_gain", {{"gain_r", "1.1"}, {"gain_g", "1.0"}, {"gain_b", "0.9"}});
    });
    card(adjust, T("Cool"), "Cool", [this]() {
        gasFilter("gasTone", "lift_gamma_gain", {{"gain_r", "0.9"}, {"gain_g", "1.0"}, {"gain_b", "1.1"}});
    });
    card(adjust, T("Faded"), "Faded", [this]() {
        gasFilter("gasTone", "lift_gamma_gain", {{"lift_r", "0.07"}, {"lift_g", "0.07"}, {"lift_b", "0.07"}});
    });
    card(adjust, T("Contrast +"), "Contrast +", [this]() {
        gasFilter("gasTone", "lift_gamma_gain", {{"lift_r", "-0.04"}, {"lift_g", "-0.04"}, {"lift_b", "-0.04"},
                                                 {"gain_r", "1.18"}, {"gain_g", "1.18"}, {"gain_b", "1.18"}});
    });

    // Tab Favorit: perintah yang ditandai bintang, lalu yang terakhir dipakai.
    auto favoritesPage = page("★ Favorites");
    auto rebuildFavorites = [this, favoritesPage, showFavoriteMenu]() {
        favoritesPage->clear();
        const QStringList favorites = gasFavorites();
        QStringList ordered = favorites;
        for (const auto &key : gasRecents())
            if (!ordered.contains(key))
                ordered.append(key);
        for (const auto &key : ordered) {
            for (const auto &command : gasCommands) {
                if (command.key != key)
                    continue;
                const bool star = favorites.contains(key);
                auto previewCard = new GasPreviewCard((star ? QString::fromUtf8("\xe2\x98\x85 ") : QString()) + command.label,
                                                      favoritesPage);
                previewCard->setToolTip(QCoreApplication::translate("Gas", command.section.toUtf8().constData()));
                previewCard->paintFn = gasCardPainter(gasCardIds().value(key, command.label));
                previewCard->onClick = command.run;
                previewCard->onContext = [key, showFavoriteMenu](const QPoint &pos) { showFavoriteMenu(key, pos); };
                auto item = new QListWidgetItem(favoritesPage);
                item->setSizeHint(QSize(118, 104));
                favoritesPage->setItemWidget(item, previewCard);
                break;
            }
        }
        if (favoritesPage->count() == 0) {
            auto hint = new QLabel(T("Right-click an effect, filter or transition and choose Add to favorites. "
                                     "Items you used recently also appear here."),
                                   favoritesPage);
            hint->setWordWrap(true);
            hint->setStyleSheet("color:#8e8e98;padding:8px;");
            auto item = new QListWidgetItem(favoritesPage);
            item->setSizeHint(QSize(230, 90));
            favoritesPage->setItemWidget(item, hint);
        }
    };
    rebuildFavorites();
    // Dijalankan setelah klik selesai agar tombol yang sedang diklik tidak dihapus saat itu juga.
    gasRefreshFavorites = [favoritesPage, rebuildFavorites]() {
        QTimer::singleShot(0, favoritesPage, rebuildFavorites);
    };

    // Barisan tab berikon di atas pustaka (seperti CapCut): ikon di atas, nama di bawah.
    {
        auto barLayout = new QHBoxLayout(tabBarHolder);
        barLayout->setContentsMargins(6, 6, 6, 4);
        barLayout->setSpacing(2);
        auto group = new QButtonGroup(tabBarHolder);
        group->setExclusive(true);
        for (int i = 0; i < tabs->count(); ++i) {
            const QString title = tabs->tabText(i);
            QString name = QCoreApplication::translate("Gas", title.mid(2).toUtf8().constData());
            if (name == title.mid(2)) { // Inggris: pakai kata lebih pendek agar muat di tab sempit
                static const QHash<QString, QString> shortEn{{"Captions", "Caption"},
                                                             {"Transitions", "Trans."},
                                                             {"Favorites", "Favorite"},
                                                             {"Stickers", "Sticker"}};
                name = shortEn.value(name, name);
            }
            auto button = new QPushButton(tabBarHolder);
            button->setCheckable(true);
            button->setCursor(Qt::PointingHandCursor);
            button->setToolTip(name);
            button->setStyleSheet(
                "QPushButton { background:transparent; border:none; border-radius:8px; }"
                "QPushButton:hover { background:#2a2a30; }"
                "QPushButton:checked { background:#2f2640; }"
                "QLabel { background:transparent; color:#9a9aa6; }"
                "QPushButton:checked QLabel { color:#c9a3ff; }");
            auto inner = new QVBoxLayout(button);
            inner->setContentsMargins(2, 4, 2, 3);
            inner->setSpacing(1);
            auto glyph = new QLabel(title.left(title.indexOf(' ')), button);
            glyph->setAlignment(Qt::AlignCenter);
            glyph->setStyleSheet("font-size:17px;");
            glyph->setAttribute(Qt::WA_TransparentForMouseEvents);
            auto label = new QLabel(name, button);
            label->setAlignment(Qt::AlignCenter);
            label->setStyleSheet("font-size:10px;");
            label->setAttribute(Qt::WA_TransparentForMouseEvents);
            inner->addWidget(glyph);
            inner->addWidget(label);
            button->setMinimumSize(44, 48);
            button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            group->addButton(button, i);
            barLayout->addWidget(button);
            if (i == 0)
                button->setChecked(true);
        }
        connect(group, &QButtonGroup::idClicked, tabs, &QTabWidget::setCurrentIndex);
        connect(tabs, &QTabWidget::currentChanged, group, [group](int index) {
            if (auto b = group->button(index))
                b->setChecked(true);
        });
    }

    // Panel Detail (transform + keyframe, volume per klip, preset animasi): lihat gasinspector.cpp.
    auto detail = makeDock("Detail", "gasDetailDock");

    QTimer::singleShot(100, this, [this, library, detail]() {
        // Dibuat setelah konstruktor MainWindow selesai, karena Inspector memakai MAIN.
        detail->setWidget(new Gas::Inspector(detail));
        // Judul dock ganda dihapus: nama panel sudah ada di tab.
        detail->setTitleBarWidget(new QWidget(detail));
        m_filtersDock->setTitleBarWidget(new QWidget(m_filtersDock));
        applyGasLayout();
        m_playlistDock->hide();
        m_filesDock->hide();
        addDockWidget(Qt::LeftDockWidgetArea, library);
        addDockWidget(Qt::RightDockWidgetArea, detail);
        tabifyDockWidget(m_filtersDock, detail);
        library->show();
        detail->show();
        detail->raise();
        resizeDocks({library, detail}, {width() * 30 / 100, width() * 24 / 100}, Qt::Horizontal);
        GasStyle::themeAllWidgets();
    });
}
