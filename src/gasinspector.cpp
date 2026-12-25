#include "gasinspector.h"

#include "controllers/filtercontroller.h"
#include "docks/timelinedock.h"
#include "gasanim.h"
#include "gasstyle.h"
#include "gastr.h"
#include "mainwindow.h"
#include "mltcontroller.h"
#include "models/multitrackmodel.h"

#include <MltAnimation.h>
#include <MltFilter.h>
#include <MltProducer.h>

#include <QCheckBox>
#include <QColorDialog>
#include <QFontComboBox>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QSlider>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QUndoStack>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>

namespace Gas {

static const char *kTransformTag = "affineSizePosition";
static const char *kVolumeTag = "gasVolume";
static const char *kTextTag = "dynamicText";
static const QStringList kTextNames = {"argument", "family", "size", "weight", "fgcolour", "olcolour",
                                       "outline", "bgcolour", "halign", "geometry"};

// ---------------------------------------------------------------- akses klip dan filter

static std::unique_ptr<Mlt::ClipInfo> infoFor(const ClipRef &ref)
{
    auto dock = MAIN.timelineDock();
    if (!dock || !dock->model() || !ref.isValid())
        return nullptr;
    auto model = dock->model();
    const int index = model->clipIndex(ref.track, ref.start);
    if (index < 0)
        return nullptr;
    auto info = model->getClipInfo(ref.track, index);
    if (!info || !info->producer || info->producer->is_blank())
        return nullptr;
    return info;
}

static std::unique_ptr<Mlt::Filter> findFilter(Mlt::Producer *producer, const QString &tag)
{
    for (int i = 0; i < producer->filter_count(); ++i) {
        std::unique_ptr<Mlt::Filter> f(producer->filter(i));
        if (f && f->is_valid() && tag == QString::fromUtf8(f->get("shotcut:filter")))
            return f;
    }
    return nullptr;
}

ClipRef selectedClip()
{
    ClipRef ref;
    auto dock = MAIN.timelineDock();
    if (!dock || !dock->model())
        return ref;
    const auto selection = dock->selection();
    if (selection.isEmpty())
        return ref;
    const int track = selection.first().y();
    const int clip = selection.first().x();
    auto info = dock->model()->getClipInfo(track, clip);
    if (!info || !info->producer || info->producer->is_blank())
        return ref;
    ref.track = track;
    ref.start = info->start;
    return ref;
}

int clipLength(const ClipRef &ref)
{
    auto info = infoFor(ref);
    return info ? info->frame_count : -1;
}

Props readFilter(const ClipRef &ref, const QString &tag, const QStringList &names)
{
    Props result;
    auto info = infoFor(ref);
    if (!info)
        return result;
    auto filter = findFilter(info->producer, tag);
    if (!filter)
        return result;
    for (const auto &name : names)
        result << qMakePair(name, QString::fromUtf8(filter->get(name.toUtf8().constData())));
    return result;
}

void push(FilterCommand *command)
{
    MAIN.undoStack()->push(command);
    MAIN.setWindowModified(true);
    MLT.refreshConsumer();
}

// ---------------------------------------------------------------- perintah undo

FilterCommand::FilterCommand(const ClipRef &clip,
                             const QString &tag,
                             const QString &service,
                             const Props &before,
                             const Props &after,
                             const QString &text,
                             int mergeId)
    : QUndoCommand(text)
    , m_clip(clip)
    , m_tag(tag)
    , m_service(service)
    , m_before(before)
    , m_after(after)
    , m_mergeId(mergeId)
{}

void FilterCommand::redo()
{
    apply(m_after);
}

void FilterCommand::undo()
{
    apply(m_before);
}

bool FilterCommand::mergeWith(const QUndoCommand *other)
{
    auto o = dynamic_cast<const FilterCommand *>(other);
    if (!o || o->m_mergeId != m_mergeId || m_mergeId < 0 || !(o->m_clip == m_clip) || o->m_tag != m_tag)
        return false;
    m_after = o->m_after;
    return true;
}

// The timeline model is not told about filters the Detail panel attaches, so refresh the
// filter icon and keyframe markers of its clips (batched, to stay light while dragging).
static void scheduleTimelineRefresh()
{
    static QTimer *timer = nullptr;
    if (!timer) {
        timer = new QTimer(qApp);
        timer->setSingleShot(true);
        timer->setInterval(150);
        QObject::connect(timer, &QTimer::timeout, qApp, []() {
            MAIN.timelineDock()->model()->refreshKeyframes();
        });
    }
    timer->start();
}

void FilterCommand::apply(const Props &props)
{
    auto info = infoFor(m_clip);
    if (!info)
        return;
    Mlt::Producer *producer = info->producer;
    auto filter = findFilter(producer, m_tag);
    if (props.isEmpty()) {
        if (filter)
            producer->detach(*filter);
    } else {
        if (!filter) {
            filter.reset(new Mlt::Filter(MLT.profile(), m_service.toUtf8().constData()));
            if (!filter->is_valid())
                return;
            filter->set("shotcut:filter", m_tag.toUtf8().constData());
            filter->set_in_and_out(producer->get_in(), producer->get_out());
            producer->attach(*filter);
        }
        for (const auto &p : props) {
            if (p.second.isEmpty())
                filter->clear(p.first.toUtf8().constData());
            else
                filter->set(p.first.toUtf8().constData(), p.second.toUtf8().constData());
        }
    }
    MLT.refreshConsumer();
    scheduleTimelineRefresh();
}

// ---------------------------------------------------------------- model transform

bool Transform::isAnimated() const
{
    for (int p = 0; p < PropCount; ++p)
        if (!keys[p].isEmpty())
            return true;
    return false;
}

static double ease(int type, double t)
{
    switch (type) {
    case 1:
        return t * t * t;
    case 2:
        return 1 - std::pow(1 - t, 3);
    case 3:
        return t < 0.5 ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3) / 2;
    default:
        return t;
    }
}

double Transform::valueAt(int prop, int frame) const
{
    const auto &k = keys[prop];
    if (k.isEmpty())
        return base[prop];
    auto after = k.lowerBound(frame);
    if (after == k.end()) {
        --after;
        return after->value;
    }
    if (after.key() == frame || after == k.begin())
        return after->value;
    auto before = after;
    --before;
    if (before->ease == 4)
        return before->value;
    const double t = double(frame - before.key()) / double(after.key() - before.key());
    return before->value + (after->value - before->value) * ease(before->ease, t);
}

// Semua frame yang perlu ditulis ke MLT: kunci asli ditambah sampel untuk segmen yang berkurva.
QList<int> Transform::allFrames() const
{
    QSet<int> frames;
    for (int p = 0; p < PropCount; ++p) {
        const auto &k = keys[p];
        for (auto it = k.begin(); it != k.end(); ++it) {
            frames.insert(it.key());
            auto next = it;
            ++next;
            if (next == k.end() || it->ease == 0)
                continue;
            const int a = it.key(), b = next.key();
            if (it->ease == 4) {
                frames.insert(b - 1);
                continue;
            }
            const int n = qBound(2, (b - a) / 2, 16);
            for (int i = 1; i < n; ++i)
                frames.insert(a + (b - a) * i / n);
        }
    }
    QList<int> list = frames.values();
    std::sort(list.begin(), list.end());
    return list;
}

static QString serialize(const Transform &t)
{
    QStringList parts;
    QStringList base;
    for (int p = 0; p < PropCount; ++p)
        base << QString::number(t.base[p], 'f', 3);
    parts << "b=" + base.join(',');
    for (int p = 0; p < PropCount; ++p) {
        if (t.keys[p].isEmpty())
            continue;
        QStringList items;
        for (auto it = t.keys[p].begin(); it != t.keys[p].end(); ++it)
            items << QString("%1:%2:%3").arg(it.key()).arg(it->value, 0, 'f', 3).arg(it->ease);
        parts << QString("%1=%2").arg(p).arg(items.join(','));
    }
    return parts.join(';');
}

static bool deserialize(const QString &text, Transform &t)
{
    t = Transform();
    for (const auto &part : text.split(';', Qt::SkipEmptyParts)) {
        const int eq = part.indexOf('=');
        if (eq < 0)
            return false;
        const QString name = part.left(eq), body = part.mid(eq + 1);
        if (name == "b") {
            const auto v = body.split(',');
            if (v.size() != PropCount)
                return false;
            for (int p = 0; p < PropCount; ++p)
                t.base[p] = v[p].toDouble();
        } else {
            bool ok = false;
            const int p = name.toInt(&ok);
            if (!ok || p < 0 || p >= PropCount)
                return false;
            for (const auto &item : body.split(',', Qt::SkipEmptyParts)) {
                const auto f = item.split(':');
                if (f.size() != 3)
                    return false;
                Key key;
                key.value = f[1].toDouble();
                key.ease = f[2].toInt();
                t.keys[p].insert(f[0].toInt(), key);
            }
        }
    }
    return true;
}

static QString rectString(const Transform &t, int frame, int pw, int ph)
{
    const double s = t.valueAt(Scale, frame) / 100.0;
    const double w = pw * s, h = ph * s;
    const double x = (pw - w) / 2 + pw * t.valueAt(PosX, frame) / 100.0;
    const double y = (ph - h) / 2 + ph * t.valueAt(PosY, frame) / 100.0;
    const double o = t.valueAt(Opacity, frame) / 100.0;
    return QString("%1 %2 %3 %4 %5")
        .arg(x, 0, 'f', 2)
        .arg(y, 0, 'f', 2)
        .arg(w, 0, 'f', 2)
        .arg(h, 0, 'f', 2)
        .arg(o, 0, 'f', 3);
}

static const QStringList kTransformNames{"transition.rect",
                                         "transition.fix_rotate_x",
                                         "transition.fill",
                                         "transition.distort",
                                         "transition.halign",
                                         "transition.valign",
                                         "threads",
                                         "background",
                                         "gas:keys",
                                         "gas:sig"};

static Props transformProps(const Transform &t)
{
    const int pw = MLT.profile().width(), ph = MLT.profile().height();
    QString rect, rot;
    if (!t.isAnimated()) {
        rect = rectString(t, 0, pw, ph);
        rot = QString::number(t.valueAt(Rotate, 0), 'f', 2);
    } else {
        QStringList rects, rots;
        for (int f : t.allFrames()) {
            rects << QString("%1=%2").arg(f).arg(rectString(t, f, pw, ph));
            rots << QString("%1=%2").arg(f).arg(t.valueAt(Rotate, f), 0, 'f', 2);
        }
        rect = rects.join(';');
        rot = rots.join(';');
    }
    Props props;
    props << qMakePair(QString("transition.rect"), rect)
          << qMakePair(QString("transition.fix_rotate_x"), rot)
          << qMakePair(QString("transition.fill"), QString("1"))
          << qMakePair(QString("transition.distort"), QString("0"))
          << qMakePair(QString("transition.halign"), QString("center"))
          << qMakePair(QString("transition.valign"), QString("center"))
          << qMakePair(QString("threads"), QString("0"))
          << qMakePair(QString("background"), QString("color:#00000000"))
          << qMakePair(QString("gas:keys"), serialize(t))
          << qMakePair(QString("gas:sig"), rect + "|" + rot);
    return props;
}

static QString valueOf(const Props &props, const QString &name)
{
    for (const auto &p : props)
        if (p.first == name)
            return p.second;
    return QString();
}

Transform Inspector::readTransform(const ClipRef &ref, int length) const
{
    Transform t;
    auto info = infoFor(ref);
    if (!info)
        return t;
    auto filter = findFilter(info->producer, kTransformTag);
    if (!filter)
        return t;
    const QString rect = QString::fromUtf8(filter->get("transition.rect"));
    const QString rot = QString::fromUtf8(filter->get("transition.fix_rotate_x"));
    const QString keys = QString::fromUtf8(filter->get("gas:keys"));
    const QString sig = QString::fromUtf8(filter->get("gas:sig"));
    if (!keys.isEmpty() && sig == rect + "|" + rot && deserialize(keys, t))
        return t;

    // Filter diubah di luar panel ini (misalnya menyeret di player): bangun ulang dari animasinya.
    t = Transform();
    const int pw = MLT.profile().width(), ph = MLT.profile().height();
    auto convert = [&](int frame, bool asKey) {
        const mlt_rect r = filter->anim_get_rect("transition.rect", frame, length);
        const double rotation = filter->anim_get_double("transition.fix_rotate_x", frame, length);
        double v[PropCount];
        v[Scale] = pw > 0 ? r.w / pw * 100.0 : 100.0;
        v[Rotate] = rotation;
        v[PosX] = pw > 0 ? (r.x - (pw - r.w) / 2) / pw * 100.0 : 0.0;
        v[PosY] = ph > 0 ? (r.y - (ph - r.h) / 2) / ph * 100.0 : 0.0;
        v[Opacity] = r.o * 100.0;
        for (int p = 0; p < PropCount; ++p) {
            if (asKey) {
                Key k;
                k.value = v[p];
                t.keys[p].insert(frame, k);
            } else {
                t.base[p] = v[p];
            }
        }
    };
    Mlt::Animation anim = filter->get_animation("transition.rect");
    if (anim.is_valid() && anim.key_count() > 0) {
        for (int i = 0; i < anim.key_count(); ++i)
            convert(anim.key_get_frame(i), true);
    } else {
        convert(0, false);
    }
    return t;
}

// ---------------------------------------------------------------- widget kurva

class CurveWidget : public QWidget
{
public:
    explicit CurveWidget(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setMinimumSize(220, 140);
    }
    void setEase(int e)
    {
        m_ease = e;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(14, 12, -14, -22);
        p.fillRect(rect(), GasStyle::kBase);
        p.setPen(QPen(GasStyle::kBorder, 1));
        p.drawRect(r);
        p.drawLine(r.bottomLeft(), r.topRight());
        QPainterPath path;
        for (int i = 0; i <= 80; ++i) {
            const double t = i / 80.0;
            const double v = m_ease == 4 ? (t < 1 ? 0.0 : 1.0) : ease(m_ease, t);
            const QPointF pt(r.left() + r.width() * t, r.bottom() - r.height() * v);
            if (i == 0)
                path.moveTo(pt);
            else
                path.lineTo(pt);
        }
        p.setPen(QPen(GasStyle::kAccent, 2.4));
        p.drawPath(path);
        p.setPen(GasStyle::kMuted);
        p.drawText(QRectF(0, height() - 18, width(), 16),
                   Qt::AlignCenter,
                   T("Time \xe2\x86\x92   (steeper line = faster movement)"));
    }

private:
    int m_ease = 0;
};

// ---------------------------------------------------------------- Inspector

static QToolButton *makeButton(const QString &text, const QString &tip, QWidget *parent)
{
    auto b = new QToolButton(parent);
    b->setText(text);
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setMinimumSize(28, 26);
    return b;
}

QString Inspector::propName(int prop) const
{
    switch (prop) {
    case Scale:
        return T("Scale");
    case Rotate:
        return T("Rotate");
    case PosX:
        return T("Position X");
    case PosY:
        return T("Position Y");
    default:
        return T("Opacity");
    }
}

Inspector::Inspector(QWidget *parent)
    : QWidget(parent)
    , m_reloadTimer(new QTimer(this))
{
    m_reloadTimer->setSingleShot(true);
    m_reloadTimer->setInterval(60);
    connect(m_reloadTimer, &QTimer::timeout, this, &Inspector::reload);
    // Mask / chroma key need alpha composited onto the background even on the
    // bottom track; re-evaluate after every undo-stack change (cheap scan).
    connect(MAIN.undoStack(), &QUndoStack::indexChanged, this, []() {
        if (MAIN.isMultitrackValid())
            MAIN.timelineDock()->model()->updateBottomTrackAlpha();
    });

    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_tabs = new QTabWidget(this);
    layout->addWidget(m_tabs);

    auto video = new QWidget;
    auto audio = new QWidget;
    auto color = new QWidget;
    auto animation = new QWidget;
    auto cutout = new QWidget;
    auto speed = new QWidget;
    auto text = new QWidget;
    m_textTab = m_tabs->addTab(text, T("Text"));
    m_tabs->setTabVisible(m_textTab, false);
    m_tabs->addTab(video, T("Video"));
    m_tabs->addTab(color, T("Color"));
    m_tabs->addTab(cutout, T("Cutout"));
    m_tabs->addTab(audio, T("Audio"));
    m_tabs->addTab(speed, T("Speed"));
    m_tabs->addTab(animation, T("Animation"));
    buildTextTab(text);
    buildVideoTab(video);
    buildAudioTab(audio);
    buildAnimationTab(animation);
    buildColorTab(color);
    {
        auto outer = new QVBoxLayout(cutout);
        outer->setContentsMargins(0, 0, 0, 0);
        auto scroll = new QScrollArea(cutout);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto inner = new QWidget;
        auto il = new QVBoxLayout(inner);
        il->setContentsMargins(0, 4, 0, 8);
        il->setSpacing(0);
        auto heading = [inner](const QString &text) {
            auto label = new QLabel(text, inner);
            label->setStyleSheet("font-weight:700;color:#ececf1;padding:8px 12px 0 12px;");
            return label;
        };
        auto chromaBox = new QWidget(inner);
        auto maskBox = new QWidget(inner);
        auto line = new QFrame(inner);
        line->setFrameShape(QFrame::HLine);
        line->setStyleSheet("color:#3b3b42;margin:6px 12px;");
        il->addWidget(heading(T("Chroma key")));
        il->addWidget(chromaBox);
        il->addWidget(line);
        il->addWidget(heading(T("Mask")));
        il->addWidget(maskBox);
        il->addStretch(1);
        scroll->setWidget(inner);
        outer->addWidget(scroll);
        buildChromaTab(chromaBox);
        buildMaskTab(maskBox);
    }
    m_tabs->tabBar()->setUsesScrollButtons(false);
    m_tabs->tabBar()->setStyleSheet("QTabBar::tab { padding: 7px 9px; }");
    buildSpeedTab(speed);
    connect(m_tabs, &QTabWidget::currentChanged, m_tabs, [this](int) { Gas::fadeIn(m_tabs->currentWidget()); });

    auto dock = MAIN.timelineDock();
    connect(dock, &TimelineDock::selectionChanged, this, &Inspector::scheduleReload);
    connect(dock, &TimelineDock::positionChanged, this, [this]() {
        if (!m_busy)
            refreshValues();
    });
    connect(MAIN.filterController(), &FilterController::filterChanged, this, &Inspector::scheduleReload);
    connect(MAIN.undoStack(), &QUndoStack::indexChanged, this, &Inspector::scheduleReload);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this]() { updateCoach(); });
    reload();
}

void Inspector::scheduleReload()
{
    m_reloadTimer->start();
}

int Inspector::frameInClip() const
{
    if (!m_clip.isValid())
        return 0;
    return qBound(0, MAIN.timelineDock()->position() - m_clip.start, qMax(0, m_length - 1));
}

void Inspector::reload()
{
    if (m_previewing) {
        // Ganti klip saat pratinjau animasi: kembalikan klip lama ke keadaan semula.
        const ClipRef now = selectedClip();
        if (!(now == m_clip)) {
            m_previewing = false;
            const Props before = transformProps(m_backup);
            FilterCommand restore(m_clip, kTransformTag, "affine", Props(), before, QString());
            restore.redo();
        } else {
            return;
        }
    }
    m_clip = selectedClip();
    m_length = m_clip.isValid() ? clipLength(m_clip) : 0;
    m_transform = m_clip.isValid() ? readTransform(m_clip, m_length) : Transform();
    const bool enabled = m_clip.isValid();
    m_tabs->setEnabled(enabled);
    m_emptyHint->setVisible(!enabled);
    refreshValues();
    refreshAudio();
    refreshColor();
    refreshChroma();
    refreshMask();
    refreshText();
    updateCoach();
}

// ---- Video

void Inspector::buildVideoTab(QWidget *page)
{
    auto root = new QVBoxLayout(page);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(8);

    m_emptyHint = new QLabel(T("Select a clip on the timeline to edit it here."), page);
    m_emptyHint->setWordWrap(true);
    m_emptyHint->setStyleSheet("color:#8e8e98;");
    root->addWidget(m_emptyHint);

    // Panduan singkat yang hanya muncul sekali (dan bisa dibuka lagi lewat tombol "?").
    m_coach = new QWidget(page);
    m_coach->setStyleSheet(GasStyle::tint("background:#3a2f4d; border-radius:8px;"));
    auto coachLayout = new QVBoxLayout(m_coach);
    m_coachText = new QLabel(m_coach);
    m_coachText->setWordWrap(true);
    m_coachText->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_coachText->setMinimumWidth(0);
    coachLayout->addWidget(m_coachText);
    auto coachButtons = new QHBoxLayout;
    auto skip = new QPushButton(T("Skip"), m_coach);
    m_coachNext = new QPushButton(T("Next"), m_coach);
    m_coachNext->setProperty("accent", true);
    coachButtons->addStretch();
    coachButtons->addWidget(skip);
    coachButtons->addWidget(m_coachNext);
    coachLayout->addLayout(coachButtons);
    root->addWidget(m_coach);
    m_coach->hide();
    connect(skip, &QPushButton::clicked, this, [this]() {
        QSettings().setValue("gas/keyframeGuideDone", true);
        m_coachStep = 0;
        updateCoach();
    });
    connect(m_coachNext, &QPushButton::clicked, this, [this]() {
        if (++m_coachStep > 3) {
            QSettings().setValue("gas/keyframeGuideDone", true);
            m_coachStep = 0;
        }
        updateCoach();
    });

    // Navigasi keyframe untuk properti yang sedang dipilih.
    auto nav = new QHBoxLayout;
    auto title = new QLabel(T("Keyframe"), page);
    title->setStyleSheet("font-weight:600;");
    nav->addWidget(title);
    m_focusLabel = new QLabel(page);
    m_focusLabel->setStyleSheet("color:#8e8e98;");
    m_focusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    nav->addWidget(m_focusLabel, 1);
    m_prevKey = makeButton(QString::fromUtf8("\xe2\x97\x80"), T("Previous keyframe: jump to the previous keyframe of the active property"), page);
    m_addKey = makeButton(QString::fromUtf8("\xe2\x97\x86+"), T("Add keyframe: add a keyframe for the active property at the playhead"), page);
    auto removeKey = makeButton(QString::fromUtf8("\xe2\x97\x86\xe2\x88\x92"), T("Remove keyframe: remove the keyframe at the playhead"), page);
    m_nextKey = makeButton(QString::fromUtf8("\xe2\x96\xb6"), T("Next keyframe: jump to the next keyframe of the active property"), page);
    m_curveButton = makeButton(QString::fromUtf8("\xe2\x88\xbf"), T("Curve: choose how the movement speeds up or slows down after this keyframe"), page);
    m_helpButton = makeButton("?", T("How do keyframes work?"), page);
    for (auto b : {m_prevKey, m_addKey, removeKey, m_nextKey, m_curveButton, m_helpButton})
        nav->addWidget(b);
    // Toolbar keyframe global dihapus: setiap properti punya panah dan berlian sendiri (seperti CapCut).
    for (auto w : {static_cast<QWidget *>(title), static_cast<QWidget *>(m_focusLabel), static_cast<QWidget *>(m_prevKey),
                   static_cast<QWidget *>(m_addKey), static_cast<QWidget *>(removeKey), static_cast<QWidget *>(m_nextKey),
                   static_cast<QWidget *>(m_curveButton), static_cast<QWidget *>(m_helpButton)})
        w->hide();
    connect(m_prevKey, &QToolButton::clicked, this, [this]() { jumpKey(false); });
    connect(m_nextKey, &QToolButton::clicked, this, [this]() { jumpKey(true); });
    connect(m_addKey, &QToolButton::clicked, this, [this]() {
        if (m_clip.isValid() && !m_transform.keys[m_focusProp].contains(frameInClip()))
            toggleKey(m_focusProp);
    });
    connect(removeKey, &QToolButton::clicked, this, [this]() {
        if (m_clip.isValid() && m_transform.keys[m_focusProp].contains(frameInClip()))
            toggleKey(m_focusProp);
    });
    connect(m_curveButton, &QToolButton::clicked, this, [this]() { showCurveDialog(); });
    connect(m_helpButton, &QToolButton::clicked, this, [this]() { showGuide(); });

    auto grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(6);
    struct Range
    {
        double min, max, step;
        const char *suffix;
    };
    const Range ranges[PropCount] = {{1, 500, 1, " %"},
                                     {-360, 360, 1, " \xc2\xb0"},
                                     {-200, 200, 1, " %"},
                                     {-200, 200, 1, " %"},
                                     {0, 100, 1, " %"}};
    for (int p = 0; p < PropCount; ++p) {
        m_propLabel[p] = new QLabel(propName(p), page);
        m_slider[p] = new QSlider(Qt::Horizontal, page);
        m_slider[p]->setRange(int(ranges[p].min), int(ranges[p].max));
        m_spin[p] = new QDoubleSpinBox(page);
        m_spin[p]->setRange(ranges[p].min, ranges[p].max);
        m_spin[p]->setDecimals(1);
        m_spin[p]->setSingleStep(ranges[p].step);
        m_spin[p]->setSuffix(ranges[p].suffix);
        m_spin[p]->setFixedWidth(84);
        m_diamond[p] = makeButton(QString::fromUtf8("\xe2\x97\x87"),
                                  T("Keyframe: click to add or remove a keyframe for this property at the playhead"),
                                  page);
        grid->addWidget(m_propLabel[p], p, 0);
        grid->addWidget(m_slider[p], p, 1);
        grid->addWidget(m_spin[p], p, 2);
        auto prevKey = makeButton(QString::fromUtf8("\xe2\x80\xb9"), T("Previous keyframe"), page);
        auto nextKey = makeButton(QString::fromUtf8("\xe2\x80\xba"), T("Next keyframe"), page);
        m_diamond[p]->setToolTip(T("Keyframe: click to add or remove a keyframe for this property at the playhead"));
        m_diamond[p]->setContextMenuPolicy(Qt::CustomContextMenu);
        grid->addWidget(prevKey, p, 3);
        grid->addWidget(m_diamond[p], p, 4);
        grid->addWidget(nextKey, p, 5);
        connect(prevKey, &QToolButton::clicked, this, [this, p]() { m_focusProp = p; jumpKey(false); });
        connect(nextKey, &QToolButton::clicked, this, [this, p]() { m_focusProp = p; jumpKey(true); });
        connect(m_diamond[p], &QWidget::customContextMenuRequested, this, [this, p](const QPoint &pos) {
            QMenu menu;
            auto curve = menu.addAction(T("Keyframe curve..."));
            curve->setEnabled(m_clip.isValid() && m_transform.keys[p].contains(frameInClip()));
            if (menu.exec(m_diamond[p]->mapToGlobal(pos)) == curve) {
                m_focusProp = p;
                showCurveDialog();
            }
        });

        connect(m_slider[p], &QSlider::valueChanged, this, [this, p](int v) {
            if (m_busy || !m_clip.isValid())
                return;
            m_focusProp = p;
            m_busy = true;
            m_spin[p]->setValue(v);
            m_busy = false;
            Key key;
            const int frame = frameInClip();
            if (!m_transform.keys[p].isEmpty()) {
                key = m_transform.keys[p].value(frame, Key());
                key.value = v;
                m_transform.keys[p].insert(frame, key);
            } else {
                m_transform.base[p] = v;
            }
            commitTransform(T("Change %1").arg(propName(p)), 100 + p);
        });
        connect(m_spin[p], &QDoubleSpinBox::valueChanged, this, [this, p](double v) {
            if (m_busy || !m_clip.isValid())
                return;
            m_focusProp = p;
            const int frame = frameInClip();
            if (!m_transform.keys[p].isEmpty()) {
                Key key = m_transform.keys[p].value(frame, Key());
                key.value = v;
                m_transform.keys[p].insert(frame, key);
            } else {
                m_transform.base[p] = v;
            }
            commitTransform(T("Change %1").arg(propName(p)), 100 + p);
            refreshValues();
        });
        connect(m_diamond[p], &QToolButton::clicked, this, [this, p]() { toggleKey(p); });
    }
    root->addLayout(grid);

    auto reset = new QPushButton(T("Reset"), page);
    reset->setToolTip(T("Return scale, rotation, position and opacity to their defaults and remove keyframes"));
    connect(reset, &QPushButton::clicked, this, [this]() {
        if (!m_clip.isValid())
            return;
        m_transform = Transform();
        commitTransform(T("Reset transform"));
        refreshValues();
    });
    root->addWidget(reset);
    root->addStretch();
}

void Inspector::refreshValues()
{
    const int frame = frameInClip();
    m_busy = true;
    for (int p = 0; p < PropCount; ++p) {
        const double v = m_transform.valueAt(p, frame);
        m_spin[p]->setValue(v);
        m_slider[p]->setValue(int(std::lround(v)));
        const bool animated = !m_transform.keys[p].isEmpty();
        const bool onKey = m_transform.keys[p].contains(frame);
        // Menyala (terisi, latar aksen) bila ada keyframe tepat di posisi garis putar.
        m_diamond[p]->setText(QString::fromUtf8(onKey ? "\xe2\x97\x86" : "\xe2\x97\x87"));
        m_diamond[p]->setStyleSheet(
            onKey ? QString("QToolButton { color:#ffffff; background:%1; border-radius:6px; }")
                        .arg(GasStyle::kAccent.name())
                  : QString("color:%1;").arg(animated ? GasStyle::kAccent.name() : GasStyle::kMuted.name()));
        m_propLabel[p]->setStyleSheet(p == m_focusProp ? "font-weight:600;" : "");
    }
    m_focusLabel->setText(T("Active: %1").arg(propName(m_focusProp)));
    m_busy = false;
}

void Inspector::commitTransform(const QString &text, int mergeId)
{
    if (!m_clip.isValid())
        return;
    const Props before = readFilter(m_clip, kTransformTag, kTransformNames);
    // Nilai bawaan (skala 100%, tanpa putar/geser, opasitas penuh, tanpa keyframe): tidak ada filter sama sekali,
    // jadi klip yang tidak diubah tidak membayar biaya transformasi apa pun.
    bool identity = !m_transform.isAnimated();
    const double defaults[PropCount] = {100, 0, 0, 0, 100};
    for (int i = 0; identity && i < PropCount; ++i)
        identity = std::abs(m_transform.base[i] - defaults[i]) < 0.005;
    const Props after = identity ? Props() : transformProps(m_transform);
    if (before == after)
        return;
    push(new FilterCommand(m_clip, kTransformTag, "affine", before, after, text, mergeId));
}

void Inspector::toggleKey(int prop)
{
    if (!m_clip.isValid())
        return;
    m_focusProp = prop;
    const int frame = frameInClip();
    auto &keys = m_transform.keys[prop];
    if (keys.contains(frame)) {
        const double v = keys.value(frame).value;
        keys.remove(frame);
        if (keys.isEmpty())
            m_transform.base[prop] = v;
    } else {
        Key key;
        key.value = m_transform.valueAt(prop, frame);
        keys.insert(frame, key);
    }
    commitTransform(T("Keyframe %1").arg(propName(prop)));
    refreshValues();
    if (m_coachStep == 0 && !QSettings().value("gas/keyframeGuideDone").toBool()) {
        m_coachStep = 1;
        updateCoach();
    }
}

void Inspector::jumpKey(bool forward)
{
    if (!m_clip.isValid())
        return;
    const auto &keys = m_transform.keys[m_focusProp];
    const int frame = frameInClip();
    int target = -1;
    if (forward) {
        for (auto it = keys.begin(); it != keys.end(); ++it)
            if (it.key() > frame) {
                target = it.key();
                break;
            }
    } else {
        for (auto it = keys.end(); it != keys.begin();) {
            --it;
            if (it.key() < frame) {
                target = it.key();
                break;
            }
        }
    }
    if (target < 0) {
        MAIN.showStatusMessage(T("No more keyframes in that direction for %1").arg(propName(m_focusProp)));
        return;
    }
    MAIN.timelineDock()->setPosition(m_clip.start + target);
}

void Inspector::showCurveDialog()
{
    if (!m_clip.isValid())
        return;
    const int frame = frameInClip();
    auto &keys = m_transform.keys[m_focusProp];
    // Segmen yang dimaksud: kunci pada atau sebelum garis putar yang masih punya kunci sesudahnya.
    int segment = -1;
    for (auto it = keys.begin(); it != keys.end(); ++it) {
        auto next = it;
        ++next;
        if (it.key() <= frame && next != keys.end())
            segment = it.key();
    }
    if (segment < 0) {
        MAIN.showStatusMessage(
            T("Add at least two keyframes for %1, then place the playhead on or after the first one.")
                .arg(propName(m_focusProp)));
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(T("Curve"));
    auto layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(T("Movement after the keyframe of %1").arg(propName(m_focusProp)), &dialog));
    auto combo = new QComboBox(&dialog);
    combo->addItem(T("Linear (constant speed)"), 0);
    combo->addItem(T("Ease In (starts slowly)"), 1);
    combo->addItem(T("Ease Out (ends slowly)"), 2);
    combo->addItem(T("Ease In-Out (slow at both ends)"), 3);
    combo->addItem(T("Hold (jumps at the next keyframe)"), 4);
    combo->setCurrentIndex(qBound(0, keys.value(segment).ease, 4));
    layout->addWidget(combo);
    auto curve = new CurveWidget(&dialog);
    curve->setEase(combo->currentIndex());
    layout->addWidget(curve);
    connect(combo, &QComboBox::currentIndexChanged, curve, [curve](int i) { curve->setEase(i); });
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    Key key = keys.value(segment);
    key.ease = combo->currentIndex();
    keys.insert(segment, key);
    commitTransform(T("Keyframe curve"));
}

void Inspector::showGuide()
{
    m_coachStep = 0;
    QSettings().setValue("gas/keyframeGuideDone", false);
    m_tabs->setCurrentIndex(m_textTab + 1);
    updateCoach();
}

void Inspector::updateCoach()
{
    const bool done = QSettings().value("gas/keyframeGuideDone").toBool();
    const bool show = false && !done && m_clip.isValid() && m_tabs->currentIndex() == 0;
    m_coach->setVisible(show);
    if (!show)
        return;
    const QStringList steps{T("1/4  Select a clip, then click the diamond next to a property, for example Scale, to create the first keyframe."),
                            T("2/4  The diamond fills in when a keyframe exists at the playhead. Click it again to remove it."),
                            T("3/4  Move the playhead to another time and change the value. The next keyframe is created automatically."),
                            T("4/4  Press play to see the animation. Use the arrows to jump between keyframes, or the Animation tab for ready-made presets.")};
    m_coachStep = qBound(0, m_coachStep, 3);
    m_coachText->setText(steps.at(m_coachStep));
    m_coachNext->setText(m_coachStep >= 3 ? T("Done") : T("Next"));
}

// ---- Audio (volume milik klip terpilih, bukan track atau timeline)

void Inspector::buildAudioTab(QWidget *page)
{
    auto root = new QVBoxLayout(page);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(8);
    auto note = new QLabel(T("These settings apply only to the selected clip, not the whole track."), page);
    note->setWordWrap(true);
    note->setStyleSheet("color:#8e8e98;");
    root->addWidget(note);

    auto grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    m_volume = new QSlider(Qt::Horizontal, page);
    m_volume->setRange(-60, 20);
    m_volumeSpin = new QDoubleSpinBox(page);
    m_volumeSpin->setRange(-60, 20);
    m_volumeSpin->setDecimals(1);
    m_volumeSpin->setSuffix(" dB");
    m_volumeSpin->setFixedWidth(90);
    m_mute = new QCheckBox(T("Mute this clip"), page);
    m_fadeIn = new QDoubleSpinBox(page);
    m_fadeOut = new QDoubleSpinBox(page);
    for (auto s : {m_fadeIn, m_fadeOut}) {
        s->setRange(0, 30);
        s->setDecimals(1);
        s->setSingleStep(0.5);
        s->setSuffix(" s");
        s->setFixedWidth(90);
    }
    grid->addWidget(new QLabel(T("Volume"), page), 0, 0);
    grid->addWidget(m_volume, 0, 1);
    grid->addWidget(m_volumeSpin, 0, 2);
    grid->addWidget(m_mute, 1, 1, 1, 2);
    grid->addWidget(new QLabel(T("Fade in"), page), 2, 0);
    grid->addWidget(m_fadeIn, 2, 1, Qt::AlignLeft);
    grid->addWidget(new QLabel(T("Fade out"), page), 3, 0);
    grid->addWidget(m_fadeOut, 3, 1, Qt::AlignLeft);
    root->addLayout(grid);
    root->addStretch();

    connect(m_volume, &QSlider::valueChanged, this, [this](int v) {
        if (m_busy)
            return;
        m_busy = true;
        m_volumeSpin->setValue(v);
        m_busy = false;
        commitVolume(T("Change volume"), 200);
    });
    connect(m_volumeSpin, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (m_busy)
            return;
        m_busy = true;
        m_volume->setValue(int(std::lround(v)));
        m_busy = false;
        commitVolume(T("Change volume"), 200);
    });
    connect(m_mute, &QCheckBox::toggled, this, [this]() {
        if (!m_busy)
            commitVolume(T("Mute clip"), -1);
    });
    connect(m_fadeIn, &QDoubleSpinBox::valueChanged, this, [this]() {
        if (!m_busy)
            commitVolume(T("Fade in"), 201);
    });
    connect(m_fadeOut, &QDoubleSpinBox::valueChanged, this, [this]() {
        if (!m_busy)
            commitVolume(T("Fade out"), 202);
    });
}

static const QStringList kVolumeNames{"level", "gas:vol"};

void Inspector::refreshAudio()
{
    m_busy = true;
    double db = 0, fi = 0, fo = 0;
    bool mute = false;
    if (m_clip.isValid()) {
        const Props p = readFilter(m_clip, kVolumeTag, kVolumeNames);
        const QStringList v = valueOf(p, "gas:vol").split(';');
        if (v.size() == 4) {
            db = v[0].toDouble();
            fi = v[1].toDouble();
            fo = v[2].toDouble();
            mute = v[3] == "1";
        } else if (!p.isEmpty()) {
            // Filter volume dari versi lama: satu angka dB.
            bool ok = false;
            const double legacy = valueOf(p, "level").toDouble(&ok);
            if (ok)
                db = legacy <= -70 ? 0 : legacy, mute = legacy <= -70;
        }
    }
    m_volume->setValue(int(std::lround(db)));
    m_volumeSpin->setValue(db);
    m_fadeIn->setValue(fi);
    m_fadeOut->setValue(fo);
    m_mute->setChecked(mute);
    m_busy = false;
}

void Inspector::commitVolume(const QString &text, int mergeId)
{
    if (!m_clip.isValid())
        return;
    const double db = m_volumeSpin->value();
    const double fi = m_fadeIn->value(), fo = m_fadeOut->value();
    const bool mute = m_mute->isChecked();
    const double fps = MLT.profile().fps();
    const int fin = int(std::lround(fi * fps)), fout = int(std::lround(fo * fps));
    QString level;
    if (mute) {
        level = "-70";
    } else if (fin <= 0 && fout <= 0) {
        level = QString::number(db, 'f', 2);
    } else {
        QStringList k;
        if (fin > 0)
            k << "0=-60" << QString("%1=%2").arg(fin).arg(db, 0, 'f', 2);
        else
            k << QString("0=%1").arg(db, 0, 'f', 2);
        if (fout > 0)
            k << QString("-%1=%2").arg(fout).arg(db, 0, 'f', 2) << "-1=-60";
        level = k.join(';');
    }
    Props after;
    after << qMakePair(QString("level"), level)
          << qMakePair(QString("gas:vol"),
                       QString("%1;%2;%3;%4").arg(db, 0, 'f', 2).arg(fi, 0, 'f', 2).arg(fo, 0, 'f', 2).arg(mute ? 1 : 0));
    const Props before = readFilter(m_clip, kVolumeTag, kVolumeNames);
    // Nilai bawaan (0 dB, tanpa fade, tidak bisu) tidak perlu filter sama sekali.
    if (!mute && fin <= 0 && fout <= 0 && std::abs(db) < 0.005)
        after.clear();
    if (before == after)
        return;
    push(new FilterCommand(m_clip, kVolumeTag, "volume", before, after, text, mergeId));
}


// ---- Teks

static QString argb(const QColor &c)
{
    return c.name(QColor::HexArgb);
}

static void paintColorButton(QPushButton *b, const QColor &c)
{
    b->setStyleSheet(QString("QPushButton { background:%1; border:1px solid #555; border-radius:6px; min-height:22px; }")
                         .arg(c.name(QColor::HexRgb)));
    b->setToolTip(c.name(QColor::HexArgb));
}

void Inspector::buildTextTab(QWidget *page)
{
    auto root = new QVBoxLayout(page);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(8);
    m_textEdit = new QPlainTextEdit(page);
    m_textEdit->setPlaceholderText(T("Type your text"));
    m_textEdit->setMaximumHeight(96);
    root->addWidget(m_textEdit);
    connect(m_textEdit, &QPlainTextEdit::textChanged, this, [this]() {
        if (!m_busy)
            commitText("argument", m_textEdit->toPlainText(), 300);
    });

    auto grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(6);
    int row = 0;
    auto label = [&](const QString &t) {
        auto l = new QLabel(t, page);
        grid->addWidget(l, row, 0);
    };
    label(T("Font"));
    m_textFont = new QFontComboBox(page);
    grid->addWidget(m_textFont, row++, 1, 1, 2);
    connect(m_textFont, &QFontComboBox::currentFontChanged, this, [this](const QFont &f) {
        if (!m_busy)
            commitText("family", f.family(), 301);
    });
    label(T("Size"));
    m_textSize = new QSpinBox(page);
    // dynamictext menyesuaikan huruf dengan kotak teks, jadi ukuran = tinggi kotak (persen tinggi bingkai).
    m_textSize->setRange(4, 90);
    m_textSize->setSuffix("%");
    grid->addWidget(m_textSize, row, 1);
    m_textBold = new QCheckBox(T("Bold"), page);
    grid->addWidget(m_textBold, row++, 2);
    connect(m_textSize, &QSpinBox::valueChanged, this, [this](int v) {
        if (m_busy || !m_clip.isValid())
            return;
        // geometry: "x%/y%:w%xh%:opacity". Ubah tinggi, pertahankan titik tengah vertikal.
        const Props now = readFilter(m_clip, kTextTag, kTextNames);
        static const QRegularExpression re("^\\s*([-\\d.]+)%/([-\\d.]+)%:([-\\d.]+)%x([-\\d.]+)%(:[-\\d.]+)?\\s*$");
        const auto m = re.match(valueOf(now, "geometry"));
        if (!m.hasMatch())
            return;
        const double y = m.captured(2).toDouble(), h = m.captured(4).toDouble();
        const double newY = qBound(0.0, y + h / 2 - v / 2.0, 100.0 - v);
        commitText("geometry",
                   QString("%1%/%2%:%3%x%4%%5")
                       .arg(m.captured(1))
                       .arg(newY, 0, 'f', 1)
                       .arg(m.captured(3))
                       .arg(v)
                       .arg(m.captured(5).isEmpty() ? ":100" : m.captured(5)),
                   302);
    });
    connect(m_textBold, &QCheckBox::toggled, this, [this](bool on) {
        if (!m_busy)
            commitText("weight", on ? "700" : "400", -1);
    });
    label(T("Align"));
    auto alignRow = new QHBoxLayout;
    const char *aligns[3] = {"left", "center", "right"};
    const char *glyph[3] = {"\xe2\x87\xa4", "\xe2\x89\xa1", "\xe2\x87\xa5"};
    for (int i = 0; i < 3; ++i) {
        m_textAlign[i] = new QToolButton(page);
        m_textAlign[i]->setText(QString::fromUtf8(glyph[i]));
        m_textAlign[i]->setCheckable(true);
        m_textAlign[i]->setAutoExclusive(true);
        alignRow->addWidget(m_textAlign[i]);
        connect(m_textAlign[i], &QToolButton::clicked, this, [this, i, aligns]() {
            if (!m_busy)
                commitText("halign", aligns[i], -1);
        });
    }
    alignRow->addStretch(1);
    grid->addLayout(alignRow, row++, 1, 1, 2);

    auto colorRow = [&](const QString &title, QPushButton *&button, const QString &prop, bool alpha) {
        label(title);
        button = new QPushButton(page);
        grid->addWidget(button, row++, 1, 1, 2);
        connect(button, &QPushButton::clicked, this, [this, button, prop, alpha, title]() {
            QColor initial = QColor::fromString(button->toolTip());
            QColor c = QColorDialog::getColor(initial,
                                              this,
                                              title,
                                              alpha ? QColorDialog::ShowAlphaChannel : QColorDialog::ColorDialogOptions());
            if (!c.isValid())
                return;
            paintColorButton(button, c);
            commitText(prop, argb(c), -1);
        });
    };
    colorRow(T("Color"), m_textFg, "fgcolour", true);
    colorRow(T("Outline color"), m_textOl, "olcolour", true);
    label(T("Outline width"));
    m_textOutline = new QSpinBox(page);
    m_textOutline->setRange(0, 30);
    grid->addWidget(m_textOutline, row++, 1);
    connect(m_textOutline, &QSpinBox::valueChanged, this, [this](int v) {
        if (!m_busy)
            commitText("outline", QString::number(v), 303);
    });
    colorRow(T("Background"), m_textBg, "bgcolour", true);
    root->addLayout(grid);
    auto note = new QLabel(T("Move, scale and animate the text in the Video tab."), page);
    note->setWordWrap(true);
    note->setStyleSheet("color:#8e8e98;");
    root->addWidget(note);
    root->addStretch(1);
}

void Inspector::refreshText()
{
    const Props props = m_clip.isValid() ? readFilter(m_clip, kTextTag, kTextNames) : Props();
    const bool isText = !props.isEmpty();
    m_tabs->setTabVisible(m_textTab, isText);
    // Klip teks tidak punya suara dan kecepatan.
    for (int i = 0; i < m_tabs->count(); ++i) {
        const QString title = m_tabs->tabText(i);
        if (title == T("Audio") || title == T("Speed"))
            m_tabs->setTabVisible(i, !isText);
    }
    if (isText && !m_isText)
        m_tabs->setCurrentIndex(m_textTab);
    else if (!isText && m_isText && m_tabs->currentIndex() == m_textTab)
        m_tabs->setCurrentIndex(m_textTab + 1);
    m_isText = isText;
    if (!isText)
        return;
    auto val = [&](const char *n) { return valueOf(props, n); };
    m_busy = true;
    if (m_textEdit->toPlainText() != val("argument"))
        m_textEdit->setPlainText(val("argument"));
    m_textFont->setCurrentFont(QFont(val("family").isEmpty() ? "Segoe UI" : val("family")));
    {
        static const QRegularExpression re("x([-\\d.]+)%");
        const auto m = re.match(val("geometry"));
        m_textSize->setValue(m.hasMatch() ? int(std::lround(m.captured(1).toDouble())) : 18);
    }
    m_textBold->setChecked(val("weight").toInt() >= 600);
    m_textOutline->setValue(val("outline").toInt());
    const QString align = val("halign").isEmpty() ? "center" : val("halign");
    m_textAlign[0]->setChecked(align == "left");
    m_textAlign[1]->setChecked(align == "center");
    m_textAlign[2]->setChecked(align == "right");
    paintColorButton(m_textFg, QColor::fromString(val("fgcolour").isEmpty() ? "#ffffffff" : val("fgcolour")));
    paintColorButton(m_textOl, QColor::fromString(val("olcolour").isEmpty() ? "#ff000000" : val("olcolour")));
    paintColorButton(m_textBg, QColor::fromString(val("bgcolour").isEmpty() ? "#00000000" : val("bgcolour")));
    m_busy = false;
}

void Inspector::commitText(const QString &name, const QString &value, int mergeId)
{
    if (!m_clip.isValid() || !m_isText)
        return;
    const Props before = readFilter(m_clip, kTextTag, kTextNames);
    if (before.isEmpty())
        return;
    Props after = before;
    for (auto &p : after)
        if (p.first == name)
            p.second = value;
    if (before == after)
        return;
    push(new FilterCommand(m_clip, kTextTag, "dynamictext", before, after, T("Edit text"), mergeId));
    if (name == "argument") {
        // Nama klip di timeline mengikuti teksnya.
        if (auto info = infoFor(m_clip)) {
            const QByteArray caption = value.section('\n', 0, 0).left(40).toUtf8();
            info->producer->set("shotcut:caption", caption.constData());
            info->producer->set("shotcut:detail", caption.constData());
        }
        scheduleTimelineRefresh();
    }
}

// ---- Chroma key banyak warna
//
// Setiap warna yang dihapus adalah satu filter frei0r.select0r dengan operasi "Minimum",
// sehingga alpha dari filter-filter itu saling menumpuk (warna mana pun yang cocok jadi transparan).

static const int kChromaMax = 4;
static const char *kChromaTagFmt = "gasChroma%1";

static QString chromaHex(const QColor &c)
{
    return c.name(QColor::HexRgb);
}

static QColor chromaParse(const QString &text)
{
    if (text.size() == 9 && text.startsWith('#')) // MLT: #rrggbbaa
        return QColor(QStringLiteral("#") + text.mid(1, 6));
    return QColor(text);
}

static QIcon chromaSwatch(const QColor &c)
{
    QPixmap pm(18, 18);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QColor("#55555f"));
    p.setBrush(c);
    p.drawRoundedRect(QRectF(1, 1, 16, 16), 4, 4);
    return QIcon(pm);
}

void Inspector::buildChromaTab(QWidget *page)
{
    auto root = new QVBoxLayout(page);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(8);
    auto note = new QLabel(T("Pick the colors to remove, for example the green of a green screen. In the color window, use Pick Screen Color and click the color in the preview. Use this on a clip placed on an upper track."),
                           page);
    note->setWordWrap(true);
    note->setStyleSheet("color:#8e8e98;");
    root->addWidget(note);

    m_chromaTimer = new QTimer(this);
    m_chromaTimer->setSingleShot(true);
    m_chromaTimer->setInterval(220);
    connect(m_chromaTimer, &QTimer::timeout, this, &Inspector::commitChroma);

    m_chromaList = new QListWidget(page);
    m_chromaList->setMaximumHeight(112);
    m_chromaList->setIconSize(QSize(18, 18));
    root->addWidget(m_chromaList);

    auto buttons = new QHBoxLayout;
    m_chromaAdd = new QPushButton(T("+ Add color"), page);
    m_chromaAdd->setProperty("accent", true);
    m_chromaRemove = new QPushButton(T("Remove"), page);
    buttons->addWidget(m_chromaAdd);
    buttons->addWidget(m_chromaRemove);
    root->addLayout(buttons);

    auto slider = [&](const char *label, QSlider *&s, QLabel *&value, int max, int def) {
        auto row = new QHBoxLayout;
        auto name = new QLabel(T(label), page);
        name->setMinimumWidth(92);
        s = new QSlider(Qt::Horizontal, page);
        s->setRange(0, max);
        s->setValue(def);
        value = new QLabel(QString::number(def), page);
        value->setMinimumWidth(36);
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        row->addWidget(name);
        row->addWidget(s, 1);
        row->addWidget(value);
        root->addLayout(row);
    };
    slider("Strength", m_chromaStrength, m_chromaStrengthValue, 100, 20);
    slider("Edge softness", m_chromaSoft, m_chromaSoftValue, 60, 0);
    m_chromaStrength->setToolTip(T("How close a color must be to count as the picked color"));
    m_chromaSoft->setToolTip(T("Fades the edge between kept and removed areas"));
    root->addStretch(1);

    auto onSlider = [this]() {
        m_chromaStrengthValue->setText(QString::number(m_chromaStrength->value()));
        m_chromaSoftValue->setText(QString::number(m_chromaSoft->value()));
        if (!m_busy && !m_chromaColors.isEmpty())
            m_chromaTimer->start();
    };
    connect(m_chromaStrength, &QSlider::valueChanged, this, onSlider);
    connect(m_chromaSoft, &QSlider::valueChanged, this, onSlider);

    auto pick = [this](const QColor &initial) -> QColor {
        QColorDialog dialog(initial.isValid() ? initial : QColor("#00c800"), this);
        dialog.setWindowTitle(T("Color to remove"));
        dialog.setOption(QColorDialog::DontUseNativeDialog, true);
        return dialog.exec() == QDialog::Accepted ? dialog.selectedColor() : QColor();
    };
    connect(m_chromaAdd, &QPushButton::clicked, this, [this, pick]() {
        if (!m_clip.isValid())
            return;
        if (m_chromaColors.size() >= kChromaMax) {
            MAIN.showStatusMessage(T("You can remove up to 4 colors per clip."));
            return;
        }
        const QColor c = pick(QColor());
        if (!c.isValid())
            return;
        m_chromaColors << chromaHex(c);
        commitChroma();
        refreshChroma();
    });
    connect(m_chromaRemove, &QPushButton::clicked, this, [this]() {
        const int row = m_chromaList->currentRow();
        if (row < 0 || row >= m_chromaColors.size())
            return;
        m_chromaColors.removeAt(row);
        commitChroma();
        refreshChroma();
    });
    connect(m_chromaList, &QListWidget::itemDoubleClicked, this, [this, pick](QListWidgetItem *item) {
        const int row = m_chromaList->row(item);
        if (row < 0 || row >= m_chromaColors.size())
            return;
        const QColor c = pick(QColor(m_chromaColors[row]));
        if (!c.isValid())
            return;
        m_chromaColors[row] = chromaHex(c);
        commitChroma();
        refreshChroma();
    });
}

void Inspector::commitChroma()
{
    if (!m_clip.isValid())
        return;
    const QString delta = QString::number(m_chromaStrength->value() / 100.0, 'f', 3);
    const QString slope = QString::number(m_chromaSoft->value() / 100.0, 'f', 3);
    static const QStringList names{"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "threads"};
    struct Change { QString tag; Props before, after; };
    QList<Change> changes;
    for (int i = 0; i < kChromaMax; ++i) {
        const QString tag = QString(kChromaTagFmt).arg(i);
        Props after;
        if (i < m_chromaColors.size())
            after << qMakePair(QString("0"), m_chromaColors[i]) << qMakePair(QString("1"), QString("1"))
                  << qMakePair(QString("2"), delta) << qMakePair(QString("3"), delta)
                  << qMakePair(QString("4"), delta) << qMakePair(QString("5"), slope)
                  << qMakePair(QString("6"), QString("0")) << qMakePair(QString("7"), QString("0.5"))
                  << qMakePair(QString("8"), QString("0.9")) << qMakePair(QString("9"), QString("0.5"))
                  << qMakePair(QString("threads"), QString("0"));
        const Props before = readFilter(m_clip, tag, names);
        if (before != after)
            changes.append({tag, before, after});
    }
    if (changes.isEmpty())
        return;
    auto stack = MAIN.undoStack();
    stack->beginMacro(T("Chroma key"));
    for (const auto &c : changes)
        push(new FilterCommand(m_clip, c.tag, "frei0r.select0r", c.before, c.after, T("Chroma key")));
    stack->endMacro();
}

void Inspector::refreshChroma()
{
    m_busy = true;
    m_chromaColors.clear();
    int strength = 20, soft = 0;
    if (m_clip.isValid()) {
        static const QStringList names{"0", "2", "5"};
        for (int i = 0; i < kChromaMax; ++i) {
            const Props p = readFilter(m_clip, QString(kChromaTagFmt).arg(i), names);
            if (p.size() < 3)
                break;
            const QColor c = chromaParse(p[0].second);
            if (!c.isValid())
                break;
            m_chromaColors << chromaHex(c);
            if (i == 0) {
                strength = qRound(p[1].second.toDouble() * 100.0);
                soft = qRound(p[2].second.toDouble() * 100.0);
            }
        }
    }
    m_chromaList->clear();
    for (const QString &hex : m_chromaColors) {
        auto item = new QListWidgetItem(chromaSwatch(QColor(hex)), hex.toUpper());
        m_chromaList->addItem(item);
    }
    if (m_chromaList->count() > 0)
        m_chromaList->setCurrentRow(m_chromaList->count() - 1);
    m_chromaStrength->setValue(strength);
    m_chromaSoft->setValue(soft);
    m_chromaStrengthValue->setText(QString::number(strength));
    m_chromaSoftValue->setText(QString::number(soft));
    m_chromaRemove->setEnabled(m_chromaList->count() > 0);
    m_chromaAdd->setEnabled(m_clip.isValid());
    m_busy = false;
}

// ---- Masker bentuk
//
// Satu filter frei0r.alphaspot menulis bentuk ke kanal alpha klip. "Minimum" mempertahankan
// transparansi yang sudah ada (stiker, teks); "Subtract" membalik bentuk menjadi lubang.

static const char *kMaskTag = "gasMask";

void Inspector::buildMaskTab(QWidget *page)
{
    auto root = new QVBoxLayout(page);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(8);

    m_maskTimer = new QTimer(this);
    m_maskTimer->setSingleShot(true);
    m_maskTimer->setInterval(120);
    connect(m_maskTimer, &QTimer::timeout, this, &Inspector::commitMask);

    auto shapeRow = new QHBoxLayout;
    auto shapeLabel = new QLabel(T("Shape"), page);
    shapeLabel->setMinimumWidth(92);
    m_maskShape = new QComboBox(page);
    m_maskShape->addItem(T("No mask"));
    m_maskShape->addItem(T("Rectangle"));
    m_maskShape->addItem(T("Ellipse"));
    m_maskShape->addItem(T("Triangle"));
    m_maskShape->addItem(T("Diamond"));
    shapeRow->addWidget(shapeLabel);
    shapeRow->addWidget(m_maskShape, 1);
    root->addLayout(shapeRow);

    struct Def { const char *label; int min, max, value; };
    static const Def defs[6] = {{"Position X", 0, 100, 50}, {"Position Y", 0, 100, 50},
                                {"Width", 1, 200, 50},       {"Height", 1, 200, 50},
                                {"Rotation", -180, 180, 0},  {"Softness", 0, 100, 10}};
    for (int i = 0; i < 6; ++i) {
        auto row = new QHBoxLayout;
        auto name = new QLabel(T(defs[i].label), page);
        name->setMinimumWidth(92);
        m_mask[i] = new QSlider(Qt::Horizontal, page);
        m_mask[i]->setRange(defs[i].min, defs[i].max);
        m_mask[i]->setValue(defs[i].value);
        m_maskValue[i] = new QLabel(QString::number(defs[i].value), page);
        m_maskValue[i]->setMinimumWidth(36);
        m_maskValue[i]->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        row->addWidget(name);
        row->addWidget(m_mask[i], 1);
        row->addWidget(m_maskValue[i]);
        root->addLayout(row);
        connect(m_mask[i], &QSlider::valueChanged, this, [this, i](int v) {
            m_maskValue[i]->setText(QString::number(v));
            if (!m_busy && m_maskShape->currentIndex() > 0)
                m_maskTimer->start();
        });
    }
    m_maskInvert = new QCheckBox(T("Invert mask"), page);
    m_maskInvert->setToolTip(T("Hide the inside of the shape instead of the outside"));
    root->addWidget(m_maskInvert);
    connect(m_maskInvert, &QCheckBox::toggled, this, [this]() {
        if (!m_busy && m_maskShape->currentIndex() > 0)
            m_maskTimer->start();
    });
    connect(m_maskShape, &QComboBox::currentIndexChanged, this, [this](int index) {
        for (auto slider : m_mask)
            slider->setEnabled(index > 0);
        m_maskInvert->setEnabled(index > 0);
        if (!m_busy)
            commitMask();
    });
    for (auto slider : m_mask)
        slider->setEnabled(false);
    m_maskInvert->setEnabled(false);
    root->addStretch(1);
}

void Inspector::commitMask()
{
    if (!m_clip.isValid())
        return;
    static const QStringList names{"0", "1", "2", "3", "4", "5", "6", "9", "threads"};
    auto num = [](double x) { return QString::number(x, 'f', 4); };
    Props after;
    const int shape = m_maskShape->currentIndex();
    if (shape > 0) {
        after << qMakePair(QString("0"), num((shape - 1) / 3.0))
              << qMakePair(QString("1"), num(m_mask[0]->value() / 100.0))
              << qMakePair(QString("2"), num(m_mask[1]->value() / 100.0))
              << qMakePair(QString("3"), num(m_mask[2]->value() / 200.0))
              << qMakePair(QString("4"), num(m_mask[3]->value() / 200.0))
              << qMakePair(QString("5"), num(0.5 + m_mask[4]->value() / 360.0))
              << qMakePair(QString("6"), num(m_mask[5]->value() / 100.0))
              << qMakePair(QString("9"), QString(m_maskInvert->isChecked() ? "1.0000" : "0.5000"))
              << qMakePair(QString("threads"), QString("1"));
    }
    const Props before = readFilter(m_clip, kMaskTag, names);
    if (before == after)
        return;
    push(new FilterCommand(m_clip, kMaskTag, "frei0r.alphaspot", before, after, T("Mask")));
}

void Inspector::refreshMask()
{
    m_busy = true;
    int shape = 0, v[6] = {50, 50, 50, 50, 0, 10};
    bool invert = false;
    if (m_clip.isValid()) {
        static const QStringList names{"0", "1", "2", "3", "4", "5", "6", "9"};
        const Props p = readFilter(m_clip, kMaskTag, names);
        if (p.size() == names.size()) {
            shape = qBound(0, qRound(p[0].second.toDouble() * 3.0), 3) + 1;
            v[0] = qRound(p[1].second.toDouble() * 100.0);
            v[1] = qRound(p[2].second.toDouble() * 100.0);
            v[2] = qRound(p[3].second.toDouble() * 200.0);
            v[3] = qRound(p[4].second.toDouble() * 200.0);
            v[4] = qRound((p[5].second.toDouble() - 0.5) * 360.0);
            v[5] = qRound(p[6].second.toDouble() * 100.0);
            invert = p[7].second.toDouble() > 0.9;
        }
    }
    m_maskShape->setCurrentIndex(shape);
    for (int i = 0; i < 6; ++i) {
        m_mask[i]->setValue(v[i]);
        m_maskValue[i]->setText(QString::number(v[i]));
        m_mask[i]->setEnabled(shape > 0);
    }
    m_maskInvert->setChecked(invert);
    m_maskInvert->setEnabled(shape > 0);
    m_busy = false;
}

// ---- Animasi preset

struct Preset
{
    const char *name;
    bool in;       // true = di awal klip, false = di akhir klip
    int kind;      // 0 fade, 1 zoom, 2 slide, 3 spin
    bool direction; // memakai pilihan arah
};

static const Preset kPresets[] = {
    {"Fade in", true, 0, false},     {"Zoom in", true, 1, false},    {"Slide in", true, 2, true},
    {"Spin in", true, 3, false},     {"Pop in", true, 4, false},     {"Bounce in", true, 5, false},
    {"Swing in", true, 6, false},    {"Fade out", false, 0, false},  {"Zoom out", false, 1, false},
    {"Slide out", false, 2, true},   {"Spin out", false, 3, false},  {"Pop out", false, 4, false},
    {"Bounce out", false, 5, false}, {"Swing out", false, 6, false},
};

void Inspector::buildSpeedTab(QWidget *page)
{
    auto root = new QVBoxLayout(page);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(8);
    auto note = new QLabel(T("Select a video clip, then pick a speed. Below 1x is slow motion, above 1x is faster."), page);
    note->setWordWrap(true);
    note->setStyleSheet("color:#8e8e98;");
    root->addWidget(note);

    // The clip's speed is changed through its Properties panel, which already knows how to
    // keep the clip length, in/out points and filters correct.
    auto findSpin = []() -> QDoubleSpinBox * {
        for (auto spin : MAIN.findChildren<QDoubleSpinBox *>("speedSpinBox")) {
            if (spin->isEnabled())
                return spin;
        }
        return nullptr;
    };
    auto apply = [findSpin](double value) {
        auto spin = findSpin();
        if (!spin) {
            MAIN.showStatusMessage(T("Select a video clip in the timeline first."));
            return;
        }
        spin->setValue(value);
        spin->editingFinished();
    };

    auto grid = new QGridLayout;
    grid->setSpacing(6);
    const double presets[] = {0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0};
    int i = 0;
    for (double v : presets) {
        auto b = new QPushButton(QStringLiteral("%1x").arg(v), page);
        b->setMinimumHeight(34);
        connect(b, &QPushButton::clicked, page, [apply, v]() { apply(v); });
        grid->addWidget(b, i / 4, i % 4);
        ++i;
    }
    root->addLayout(grid);

    auto custom = new QHBoxLayout;
    custom->addWidget(new QLabel(T("Custom speed"), page));
    auto spin = new QDoubleSpinBox(page);
    spin->setRange(0.01, 100.0);
    spin->setDecimals(2);
    spin->setSingleStep(0.25);
    spin->setValue(1.0);
    spin->setSuffix(QStringLiteral("x"));
    custom->addWidget(spin, 1);
    auto go = new QPushButton(T("Apply"), page);
    connect(go, &QPushButton::clicked, page, [apply, spin]() { apply(spin->value()); });
    custom->addWidget(go);
    root->addLayout(custom);
    auto hint = new QLabel(T("The clip gets shorter when faster and longer when slower. Audio pitch follows the speed."), page);
    hint->setWordWrap(true);
    hint->setStyleSheet("color:#8e8e98;");
    root->addWidget(hint);
    root->addStretch(1);
}

// ---- Warna (color grading)
// Lima slider -100..100 per klip. Tiga filter dipakai: brightness, lift_gamma_gain (kontras,
// suhu, tint) dan frei0r.saturat0r. Nilai nol berarti filter dilepas agar klip tetap ringan.
static const char *kColorBrightTag = "gasColorBright";
static const char *kColorLggTag = "gasColorLgg";
static const char *kColorSatTag = "gasColorSat";

void Inspector::buildColorTab(QWidget *page)
{
    auto root = new QVBoxLayout(page);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(10);
    static const char *labels[5] = {"Brightness", "Contrast", "Saturation", "Temperature", "Tint"};
    m_colorTimer = new QTimer(this);
    m_colorTimer->setSingleShot(true);
    m_colorTimer->setInterval(180);
    connect(m_colorTimer, &QTimer::timeout, this, &Inspector::commitColor);
    for (int i = 0; i < 5; ++i) {
        auto row = new QHBoxLayout;
        auto name = new QLabel(T(labels[i]), page);
        name->setMinimumWidth(92);
        m_color[i] = new QSlider(Qt::Horizontal, page);
        m_color[i]->setRange(-100, 100);
        m_color[i]->setValue(0);
        m_colorValue[i] = new QLabel(QStringLiteral("0"), page);
        m_colorValue[i]->setMinimumWidth(36);
        m_colorValue[i]->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        row->addWidget(name);
        row->addWidget(m_color[i], 1);
        row->addWidget(m_colorValue[i]);
        root->addLayout(row);
        connect(m_color[i], &QSlider::valueChanged, this, [this, i](int v) {
            m_colorValue[i]->setText(QString::number(v));
            if (!m_busy)
                m_colorTimer->start(); // satu langkah undo per jeda, bukan per piksel geser
        });
    }
    auto reset = new QPushButton(T("Reset"), page);
    connect(reset, &QPushButton::clicked, this, [this]() {
        m_busy = true;
        for (auto slider : m_color)
            slider->setValue(0);
        m_busy = false;
        for (int i = 0; i < 5; ++i)
            m_colorValue[i]->setText(QStringLiteral("0"));
        commitColor();
    });
    root->addWidget(reset);
    root->addStretch(1);
}

void Inspector::refreshColor()
{
    m_busy = true;
    int v[5] = {0, 0, 0, 0, 0};
    if (m_clip.isValid()) {
        const Props b = readFilter(m_clip, kColorBrightTag, {"level"});
        if (!b.isEmpty())
            v[0] = qRound((b.first().second.toDouble() - 1.0) * 100.0);
        const Props l = readFilter(m_clip, kColorLggTag, {"gas:color"});
        if (!l.isEmpty()) {
            const QStringList parts = l.first().second.split(';');
            if (parts.size() == 3) {
                v[1] = parts[0].toInt();
                v[3] = parts[1].toInt();
                v[4] = parts[2].toInt();
            }
        }
        const Props sa = readFilter(m_clip, kColorSatTag, {"0"});
        if (!sa.isEmpty())
            v[2] = qRound((sa.first().second.toDouble() / 0.125 - 1.0) * 100.0);
    }
    for (int i = 0; i < 5; ++i) {
        m_color[i]->setValue(qBound(-100, v[i], 100));
        m_colorValue[i]->setText(QString::number(m_color[i]->value()));
    }
    m_busy = false;
}

void Inspector::commitColor()
{
    if (!m_clip.isValid())
        return;
    const double bright = m_color[0]->value(), contrast = m_color[1]->value() / 100.0;
    const double sat = m_color[2]->value(), temp = m_color[3]->value() / 100.0, tint = m_color[4]->value() / 100.0;
    auto num = [](double x) { return QString::number(x, 'f', 4); };

    Props bAfter, lAfter, sAfter;
    if (bright != 0)
        bAfter << qMakePair(QString("level"), num(1.0 + bright / 100.0));
    if (contrast != 0 || temp != 0 || tint != 0) {
        const double g = 1.0 + 0.5 * contrast, lift = -0.25 * contrast;
        lAfter << qMakePair(QString("gain_r"), num(g * (1.0 + 0.25 * temp)))
               << qMakePair(QString("gain_g"), num(g * (1.0 - 0.2 * tint)))
               << qMakePair(QString("gain_b"), num(g * (1.0 - 0.25 * temp)))
               << qMakePair(QString("lift_r"), num(lift)) << qMakePair(QString("lift_g"), num(lift))
               << qMakePair(QString("lift_b"), num(lift))
               << qMakePair(QString("gas:color"),
                            QString("%1;%2;%3").arg(m_color[1]->value()).arg(m_color[3]->value()).arg(m_color[4]->value()));
    }
    if (sat != 0)
        sAfter << qMakePair(QString("0"), num(0.125 * (1.0 + sat / 100.0)));

    const Props bBefore = readFilter(m_clip, kColorBrightTag, {"level"});
    const Props lBefore = readFilter(m_clip, kColorLggTag,
                                     {"gain_r", "gain_g", "gain_b", "lift_r", "lift_g", "lift_b", "gas:color"});
    const Props sBefore = readFilter(m_clip, kColorSatTag, {"0"});
    if (bBefore == bAfter && lBefore == lAfter && sBefore == sAfter)
        return;
    auto stack = MAIN.undoStack();
    stack->beginMacro(T("Adjust color"));
    if (bBefore != bAfter)
        push(new FilterCommand(m_clip, kColorBrightTag, "brightness", bBefore, bAfter, T("Adjust color")));
    if (lBefore != lAfter)
        push(new FilterCommand(m_clip, kColorLggTag, "lift_gamma_gain", lBefore, lAfter, T("Adjust color")));
    if (sBefore != sAfter)
        push(new FilterCommand(m_clip, kColorSatTag, "frei0r.saturat0r", sBefore, sAfter, T("Adjust color")));
    stack->endMacro();
}

void Inspector::buildAnimationTab(QWidget *page)
{
    auto root = new QVBoxLayout(page);
    root->setContentsMargins(12, 10, 12, 10);
    root->setSpacing(8);
    auto note = new QLabel(T("Pick a preset, adjust it, preview it, then apply. You can still edit the keyframes afterwards."), page);
    note->setWordWrap(true);
    note->setStyleSheet("color:#8e8e98;");
    root->addWidget(note);

    m_presets = new QListWidget(page);
    m_presets->setMaximumHeight(170);
    for (const auto &p : kPresets)
        m_presets->addItem(T(p.name));
    m_presets->setCurrentRow(0);
    root->addWidget(m_presets);

    auto grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    m_presetDuration = new QDoubleSpinBox(page);
    m_presetDuration->setRange(0.1, 10);
    m_presetDuration->setSingleStep(0.1);
    m_presetDuration->setValue(1.0);
    m_presetDuration->setSuffix(" s");
    m_presetDuration->setToolTip(T("How long the animation lasts"));
    m_presetIntensity = new QSlider(Qt::Horizontal, page);
    m_presetIntensity->setRange(10, 100);
    m_presetIntensity->setValue(100);
    m_presetIntensity->setToolTip(T("How strong the effect is"));
    m_presetDirection = new QComboBox(page);
    m_presetDirection->addItem(T("From left"), 0);
    m_presetDirection->addItem(T("From right"), 1);
    m_presetDirection->addItem(T("From top"), 2);
    m_presetDirection->addItem(T("From bottom"), 3);
    m_presetEase = new QComboBox(page);
    m_presetEase->addItem(T("Linear"), 0);
    m_presetEase->addItem(T("Ease In"), 1);
    m_presetEase->addItem(T("Ease Out"), 2);
    m_presetEase->addItem(T("Ease In-Out"), 3);
    m_presetEase->setCurrentIndex(3);
    m_presetEase->setToolTip(T("Ease In: starts slowly. Ease Out: ends slowly."));
    grid->addWidget(new QLabel(T("Duration"), page), 0, 0);
    grid->addWidget(m_presetDuration, 0, 1, Qt::AlignLeft);
    grid->addWidget(new QLabel(T("Intensity"), page), 1, 0);
    grid->addWidget(m_presetIntensity, 1, 1);
    grid->addWidget(new QLabel(T("Direction"), page), 2, 0);
    grid->addWidget(m_presetDirection, 2, 1);
    grid->addWidget(new QLabel(T("Easing"), page), 3, 0);
    grid->addWidget(m_presetEase, 3, 1);
    root->addLayout(grid);

    auto buttons = new QHBoxLayout;
    m_presetPreview = new QPushButton(T("Preview"), page);
    m_presetApply = new QPushButton(T("Apply"), page);
    m_presetApply->setProperty("accent", true);
    m_presetCancel = new QPushButton(T("Cancel"), page);
    buttons->addWidget(m_presetPreview);
    buttons->addWidget(m_presetApply);
    buttons->addWidget(m_presetCancel);
    root->addLayout(buttons);
    root->addStretch();
    m_presetApply->setEnabled(false);
    m_presetCancel->setEnabled(false);

    auto updateDirection = [this]() {
        const int row = m_presets->currentRow();
        m_presetDirection->setEnabled(row >= 0 && kPresets[row].direction);
    };
    connect(m_presets, &QListWidget::currentRowChanged, this, updateDirection);
    updateDirection();
    connect(m_presetPreview, &QPushButton::clicked, this, [this]() { applyPreset(true); });
    connect(m_presetApply, &QPushButton::clicked, this, [this]() { applyPreset(false); });
    connect(m_presetCancel, &QPushButton::clicked, this, [this]() {
        if (!m_previewing)
            return;
        m_previewing = false;
        const Props before = transformProps(m_backup);
        FilterCommand restore(m_clip, kTransformTag, "affine", Props(), before, QString());
        restore.redo();
        m_transform = m_backup;
        m_presetApply->setEnabled(false);
        m_presetCancel->setEnabled(false);
        refreshValues();
    });
}

void Inspector::applyPreset(bool preview)
{
    if (!m_clip.isValid() || m_presets->currentRow() < 0)
        return;
    const Preset &preset = kPresets[m_presets->currentRow()];
    const double fps = MLT.profile().fps();
    const int duration = qMax(2, int(std::lround(m_presetDuration->value() * fps)));
    const int length = qMax(m_length, 2);
    const double amount = m_presetIntensity->value() / 100.0;
    const int easing = m_presetEase->currentData().toInt();
    const int dir = m_presetDirection->currentData().toInt();

    if (!preview && m_previewing) {
        // Terapkan: hasil pratinjau dijadikan satu langkah undo dari keadaan semula.
        const Props before = transformProps(m_backup);
        const Props after = transformProps(m_transform);
        FilterCommand restore(m_clip, kTransformTag, "affine", Props(), before, QString());
        restore.redo();
        m_previewing = false;
        push(new FilterCommand(m_clip,
                               kTransformTag,
                               "affine",
                               before,
                               after,
                               T("Apply animation preset")));
        m_presetApply->setEnabled(false);
        m_presetCancel->setEnabled(false);
        return;
    }

    Transform t = m_previewing ? m_backup : m_transform;
    if (!m_previewing)
        m_backup = m_transform;
    auto rest = [&](int p) {
        return t.keys[p].isEmpty() ? t.base[p] : t.keys[p].last().value;
    };
    // Frame awal dan akhir animasi: di awal klip untuk "masuk", di akhir untuk "keluar".
    const int a = preset.in ? 0 : qMax(0, length - 1 - duration);
    const int b = preset.in ? qMin(duration, length - 1) : length - 1;
    auto setKeys = [&](int p, double from, double to) {
        Key k0, k1;
        k0.ease = easing;
        k0.value = preset.in ? from : to;
        k1.value = preset.in ? to : from;
        t.keys[p].clear();
        t.keys[p].insert(a, k0);
        t.keys[p].insert(b, k1);
    };
    // Jalur multi-titik (overshoot): titik (pecahan 0..1, nilai) ditulis untuk versi "masuk";
    // versi "keluar" memakai jalur yang sama dibalik waktunya.
    auto setPath = [&](int p, const QVector<QPair<double, double>> &pts) {
        t.keys[p].clear();
        for (const auto &pt : pts) {
            Key k;
            k.ease = easing;
            k.value = pt.second;
            const double f = preset.in ? pt.first : 1.0 - pt.first;
            t.keys[p].insert(a + int(std::lround(f * (b - a))), k);
        }
    };
    switch (preset.kind) {
    case 4: // pop: membesar melewati ukuran asli lalu mengendap
        setPath(Scale, {{0.0, rest(Scale) * (1 - 0.95 * amount)}, {0.65, rest(Scale) * (1 + 0.15 * amount)}, {1.0, rest(Scale)}});
        setPath(Opacity, {{0.0, rest(Opacity) * (1 - amount)}, {0.4, rest(Opacity)}, {1.0, rest(Opacity)}});
        break;
    case 5: // bounce: jatuh dari atas, memantul sedikit
        setPath(PosY, {{0.0, rest(PosY) - 100.0 * amount}, {0.6, rest(PosY) + 7.0 * amount}, {0.8, rest(PosY) - 2.5 * amount}, {1.0, rest(PosY)}});
        setPath(Opacity, {{0.0, rest(Opacity) * (1 - amount)}, {0.3, rest(Opacity)}, {1.0, rest(Opacity)}});
        break;
    case 6: // swing: berayun melewati sudut akhir
        setPath(Rotate, {{0.0, rest(Rotate) - 35.0 * amount}, {0.6, rest(Rotate) + 12.0 * amount}, {0.85, rest(Rotate) - 4.0 * amount}, {1.0, rest(Rotate)}});
        setPath(Opacity, {{0.0, rest(Opacity) * (1 - amount)}, {0.35, rest(Opacity)}, {1.0, rest(Opacity)}});
        break;
    case 0:
        setKeys(Opacity, rest(Opacity) * (1 - amount), rest(Opacity));
        break;
    case 1:
        setKeys(Scale, rest(Scale) * (1 - 0.8 * amount), rest(Scale));
        setKeys(Opacity, rest(Opacity) * (1 - 0.6 * amount), rest(Opacity));
        break;
    case 2: {
        const int prop = dir < 2 ? PosX : PosY;
        const double sign = (dir == 0 || dir == 2) ? -1 : 1;
        setKeys(prop, rest(prop) + sign * 100.0 * amount, rest(prop));
        break;
    }
    default:
        setKeys(Rotate, rest(Rotate) - 180.0 * amount, rest(Rotate));
        setKeys(Opacity, rest(Opacity) * (1 - amount), rest(Opacity));
        break;
    }
    // Properti yang tidak disentuh preset tetap statis pada nilai dasarnya.
    for (int p = 0; p < PropCount; ++p)
        if (t.keys[p].isEmpty())
            t.base[p] = rest(p);

    m_transform = t;
    FilterCommand write(m_clip, kTransformTag, "affine", Props(), transformProps(t), QString());
    write.redo();
    m_previewing = true;
    m_presetApply->setEnabled(true);
    m_presetCancel->setEnabled(true);
    refreshValues();
    MLT.refreshConsumer();

    // Putar bagian animasinya saja.
    const int from = m_clip.start + qMax(0, a - (preset.in ? 0 : 10));
    MAIN.timelineDock()->setPosition(from);
    MLT.play();
    QTimer::singleShot(int((duration + 20) / fps * 1000), this, []() { MLT.pause(); });
}

} // namespace Gas
