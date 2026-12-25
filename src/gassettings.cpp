/*
 * Copyright (c) 2026 GAS NGEDIT contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "gassettings.h"

#include <QKeyEvent>
#include <QPainter>

#include "autosavefile.h"
#include "gasanim.h"
#include "gasstyle.h"
#include "gastr.h"
#include "mainwindow.h"
#include "settings.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QToolButton>
#include <QFrame>
#include <QScrollArea>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPixmap>
#include <QRegularExpression>
#include <QPushButton>
#include <QSettings>
#include <QSysInfo>
#include <QTextStream>
#include <QCoreApplication>
#include "gasmeter.h"
#include <QCryptographicHash>
#include <QDirIterator>
#include <QImage>
#include <QInputDialog>
#include <QTimer>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QPointer>
#include <QThread>
#include <MltFilter.h>
#include <MltFrame.h>
#include <MltProducer.h>
#include <MltProfile.h>
#include <memory>
#include <QSlider>
#include <QSpinBox>
#include <QStandardPaths>
#include <QUndoStack>
#include <QStackedWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace Gas {

// A line edit with a Browse button that picks a folder.
static QWidget *folderRow(QLineEdit *edit, QWidget *parent)
{
    auto w = new QWidget(parent);
    auto l = new QHBoxLayout(w);
    l->setContentsMargins(0, 0, 0, 0);
    auto button = new QPushButton(T("Browse"), w);
    l->addWidget(edit, 1);
    l->addWidget(button);
    QObject::connect(button, &QPushButton::clicked, w, [edit, w]() {
        const QString dir = QFileDialog::getExistingDirectory(w, T("Choose a folder"), edit->text());
        if (!dir.isEmpty()) {
            edit->setText(QDir::toNativeSeparators(dir));
            edit->editingFinished();
        }
    });
    return w;
}

static QString nativeOrEmpty(const QString &path)
{
    return path.isEmpty() ? QString() : QDir::toNativeSeparators(path);
}

SettingsDialog::SettingsDialog(const QList<QAction *> &previewActions,
                               const QList<QAction *> &languageActions,
                               QAction *shortcutsAction,
                               QWidget *parent)
    : QDialog(parent)
    , m_previewActions(previewActions)
    , m_languageActions(languageActions)
    , m_shortcutsAction(shortcutsAction)
{
    QTimer::singleShot(0, this, [this]() { GasStyle::themeWidgetTree(this); });
    setWindowTitle(T("Settings"));
    resize(860, 640);
    setMinimumSize(660, 480);
    setStyleSheet(GasStyle::tint(
        "QListWidget{background:#18181b;border:0;border-radius:10px;padding:8px;outline:0;}"
        "QListWidget::item{padding:8px 14px;margin:1px 0;border-radius:8px;color:#b9b9c2;}"
        "QListWidget::item:hover{background:#26262b;color:#ececf1;}"
        "QListWidget::item:selected{background:#2d2140;color:#ffffff;border-left:3px solid #9966cc;}"
        "QScrollArea{border:0;background:transparent;}"
        "QCheckBox{spacing:10px;padding:3px 0;}"
        "QComboBox,QLineEdit,QSpinBox{min-height:30px;}"));
    auto outer = new QVBoxLayout(this);
    outer->setContentsMargins(16, 16, 16, 14);
    outer->setSpacing(12);
    auto root = new QHBoxLayout;
    root->setSpacing(18);
    outer->addLayout(root, 1);
    m_categories = new QListWidget(this);
    m_categories->setFixedWidth(210);
    m_categories->setFocusPolicy(Qt::StrongFocus);
    m_pages = new QStackedWidget(this);
    root->addWidget(m_categories);
    root->addWidget(m_pages, 1);
    addPage(T("General"), generalPage());
    addPage(T("Appearance"), appearancePage());
    addPage(T("Folders"), foldersPage());
    addPage(T("Export defaults"), exportDefaultsPage());
    addPage(T("Preview and performance"), previewPage());
    addPage(T("Performance"), performancePage());
    addPage(T("Editing defaults"), editingPage());
    addPage(T("Timeline"), timelinePage());
    addPage(T("Audio"), audioPage());
    addPage(T("Shortcuts"), shortcutsPage());
    addPage(T("Proxy"), proxyPage());
    addPage(T("Cache"), cachePage());
    addPage(T("Advanced"), advancedPage());
    connect(m_categories, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);
    connect(m_categories, &QListWidget::currentRowChanged, m_pages, [this](int) { Gas::fadeIn(m_pages->currentWidget()); });
    m_categories->setCurrentRow(0);
}

void SettingsDialog::addPage(const QString &title, QWidget *page)
{
    auto item = new QListWidgetItem(title, m_categories);
    item->setSizeHint(QSize(0, 42));
    if (auto form = qobject_cast<QFormLayout *>(page->layout())) {
        form->setHorizontalSpacing(22);
        form->setVerticalSpacing(14);
        form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setContentsMargins(0, 8, 0, 0);
    }
    auto holder = new QWidget;
    auto l = new QVBoxLayout(holder);
    l->setContentsMargins(6, 2, 14, 6);
    auto heading = new QLabel(title, holder);
    heading->setStyleSheet("font-size:20px;font-weight:700;");
    l->addWidget(heading);
    auto line = new QFrame(holder);
    line->setFrameShape(QFrame::HLine);
    line->setStyleSheet("color:#3b3b42;");
    l->addWidget(line);
    l->addWidget(page);
    l->addStretch(1);
    auto scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setWidget(holder);
    m_pages->addWidget(scroll);
}

QWidget *SettingsDialog::generalPage()
{
    auto w = new QWidget(this);
    auto f = new QFormLayout(w);
    auto language = new QComboBox(w);
    for (auto action : m_languageActions) {
        if (action->isSeparator() || action->text().isEmpty())
            continue;
        language->addItem(action->text().remove('&'), QVariant::fromValue(action));
        if (action->isChecked())
            language->setCurrentIndex(language->count() - 1);
    }
    connect(language, &QComboBox::activated, w, [language](int i) {
        if (auto action = language->itemData(i).value<QAction *>()) {
            action->trigger();
            QMessageBox::information(language,
                                     T("Language"),
                                     T("Restart GAS NGEDIT to apply the new language."));
        }
    });
    f->addRow(T("Language"), language);
    auto start = new QCheckBox(T("Show the start screen when GAS NGEDIT opens"), w);
    start->setChecked(StartScreen::shouldShow());
    connect(start, &QCheckBox::toggled, w, [](bool on) {
        QSettings().setValue("gas/showStart", on);
    });
    f->addRow(start);
    auto confirm = new QCheckBox(T("Ask for confirmation before starting an export"), w);
    confirm->setChecked(!QSettings().value("gas/exportConfirmOff", false).toBool());
    connect(confirm, &QCheckBox::toggled, w, [](bool on) {
        QSettings().setValue("gas/exportConfirmOff", !on);
    });
    f->addRow(confirm);
    auto tutorial = new QPushButton(T("Show the keyframe tutorial again"), w);
    connect(tutorial, &QPushButton::clicked, w, [] {
        QSettings().setValue("gas/keyframeGuideDone", false);
    });
    f->addRow(tutorial);
    return w;
}

QWidget *SettingsDialog::foldersPage()
{
    auto w = new QWidget(this);
    auto f = new QFormLayout(w);
    auto exportEdit = new QLineEdit(nativeOrEmpty(Settings.encodePath()), w);
    connect(exportEdit, &QLineEdit::editingFinished, w, [exportEdit] {
        Settings.setEncodePath(QDir::fromNativeSeparators(exportEdit->text().trimmed()));
    });
    f->addRow(T("Export folder"), folderRow(exportEdit, w));
    auto projectEdit = new QLineEdit(nativeOrEmpty(Settings.projectsFolder()), w);
    connect(projectEdit, &QLineEdit::editingFinished, w, [projectEdit] {
        Settings.setProjectsFolder(QDir::fromNativeSeparators(projectEdit->text().trimmed()));
    });
    f->addRow(T("Projects folder"), folderRow(projectEdit, w));
    auto backup = new QComboBox(w);
    backup->addItem(T("Never"), 0);
    backup->addItem(T("Every 10 minutes"), 10);
    backup->addItem(T("Every hour"), 60);
    backup->addItem(T("Every day"), 24 * 60);
    const int idx = backup->findData(Settings.backupPeriod());
    backup->setCurrentIndex(idx < 0 ? 3 : idx);
    connect(backup, &QComboBox::activated, w, [backup](int i) {
        Settings.setBackupPeriod(backup->itemData(i).toInt());
    });
    f->addRow(T("Automatic project backup"), backup);
    return w;
}

QWidget *SettingsDialog::previewPage()
{
    auto w = new QWidget(this);
    auto f = new QFormLayout(w);
    auto scale = new QComboBox(w);
    for (auto action : m_previewActions) {
        if (!action->isVisible() && action->text().isEmpty())
            continue;
        scale->addItem(action->text().remove('&'), QVariant::fromValue(action));
        if (action->isChecked())
            scale->setCurrentIndex(scale->count() - 1);
    }
    scale->setToolTip(T("A lower preview resolution plays more smoothly on slower computers. "
                        "It does not change the exported video."));
    connect(scale, &QComboBox::activated, w, [scale](int i) {
        if (auto action = scale->itemData(i).value<QAction *>())
            action->trigger();
    });
    f->addRow(T("Preview resolution"), scale);
    auto realtime = new QCheckBox(T("Drop frames to keep playback in real time"), w);
    realtime->setChecked(Settings.playerRealtime());
    connect(realtime, &QCheckBox::toggled, w, [](bool on) { Settings.setPlayerRealtime(on); });
    f->addRow(realtime);
    auto parallel = new QCheckBox(T("Use multiple CPU cores when exporting"), w);
    parallel->setChecked(Settings.encodeParallelProcessing());
    connect(parallel, &QCheckBox::toggled, w, [](bool on) {
        Settings.setEncodeParallelProcessing(on);
    });
    f->addRow(parallel);
    auto priority = new QComboBox(w);
    priority->addItem(T("Low (keeps the computer responsive)"), "low");
    priority->addItem(T("Normal (faster export)"), "normal");
    priority->setCurrentIndex(Settings.jobPriority() == QThread::LowPriority ? 0 : 1);
    connect(priority, &QComboBox::activated, w, [priority](int i) {
        Settings.setJobPriority(priority->itemData(i).toString());
    });
    f->addRow(T("Export priority"), priority);
    return w;
}

QWidget *SettingsDialog::timelinePage()
{
    auto w = new QWidget(this);
    auto f = new QFormLayout(w);
    auto snap = new QCheckBox(T("Snap clips to each other and to the playhead"), w);
    snap->setChecked(Settings.timelineSnap());
    connect(snap, &QCheckBox::toggled, w, [](bool on) { Settings.setTimelineSnap(on); });
    f->addRow(snap);
    auto ripple = new QCheckBox(T("Ripple: close the gap when deleting a clip"), w);
    ripple->setChecked(Settings.timelineRipple());
    connect(ripple, &QCheckBox::toggled, w, [](bool on) { Settings.setTimelineRipple(on); });
    f->addRow(ripple);
    auto rippleAll = new QCheckBox(T("Ripple affects all tracks"), w);
    rippleAll->setChecked(Settings.timelineRippleAllTracks());
    connect(rippleAll, &QCheckBox::toggled, w, [](bool on) {
        Settings.setTimelineRippleAllTracks(on);
    });
    f->addRow(rippleAll);
    return w;
}

QWidget *SettingsDialog::shortcutsPage()
{
    auto w = new QWidget(this);
    auto l = new QVBoxLayout(w);
    auto text = new QLabel(T("Every action has a keyboard shortcut that you can change. Search "
                             "for an action, click its shortcut and press the new keys. You can "
                             "reset any shortcut to its default."),
                           w);
    text->setWordWrap(true);
    auto open = new QPushButton(T("Edit shortcuts…"), w);
    connect(open, &QPushButton::clicked, w, [this]() {
        if (m_shortcutsAction)
            m_shortcutsAction->trigger();
    });
    l->addWidget(text);
    l->addWidget(open, 0, Qt::AlignLeft);
    return w;
}

QWidget *SettingsDialog::proxyPage()
{
    auto w = new QWidget(this);
    auto f = new QFormLayout(w);
    auto info = new QLabel(T("Proxy files are small copies of large videos that make editing "
                             "smooth on slower computers. The final export always uses the "
                             "original files."),
                           w);
    info->setWordWrap(true);
    f->addRow(info);
    auto enabled = new QCheckBox(T("Use proxy files for editing"), w);
    enabled->setChecked(Settings.proxyEnabled());
    connect(enabled, &QCheckBox::toggled, w, [](bool on) { Settings.setProxyEnabled(on); });
    f->addRow(enabled);
    auto useProject = new QCheckBox(T("Store proxies in the project folder"), w);
    useProject->setChecked(Settings.proxyUseProjectFolder());
    auto folder = new QLineEdit(nativeOrEmpty(Settings.proxyFolder()), w);
    auto row = folderRow(folder, w);
    row->setEnabled(!useProject->isChecked());
    connect(useProject, &QCheckBox::toggled, w, [row](bool on) {
        Settings.setProxyUseProjectFolder(on);
        row->setEnabled(!on);
    });
    connect(folder, &QLineEdit::editingFinished, w, [folder] {
        Settings.setProxyFolder(QDir::fromNativeSeparators(folder->text().trimmed()));
    });
    f->addRow(useProject);
    f->addRow(T("Proxy folder"), row);
    auto hardware = new QCheckBox(T("Use the graphics card to create proxies"), w);
    hardware->setChecked(Settings.proxyUseHardware());
    connect(hardware, &QCheckBox::toggled, w, [](bool on) { Settings.setProxyUseHardware(on); });
    f->addRow(hardware);
    return w;
}

// Collects the log and system info into one text file that is easy to send for support.
static QString createErrorReport()
{
    auto tail = [](const QString &path, int maxLines) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
            return QStringLiteral("(not found)");
        auto lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'));
        if (lines.size() > maxLines)
            lines = lines.mid(lines.size() - maxLines);
        return lines.join(QLatin1Char('\n'));
    };
    QString text;
    QTextStream out(&text);
    out << "GAS NGEDIT error report\n";
    out << "Date: " << QDateTime::currentDateTime().toString(Qt::ISODate) << "\n";
    out << "App version: " << QCoreApplication::applicationVersion() << "\n";
    out << "System: " << QSysInfo::prettyProductName() << " (" << QSysInfo::currentCpuArchitecture()
        << ")\n";
    out << "Qt: " << qVersion() << "   MLT: " << mlt_version_get_string() << "\n";
    out << "Memory used: " << Gas::processMemoryMB() << " MB\n";
    out << "Language: " << Settings.language() << "   Proxy: " << Settings.proxyEnabled()
        << "   Preview scale: " << Settings.playerPreviewScale() << "\n";
    out << "Project: " << (MAIN.fileName().isEmpty() ? QStringLiteral("(untitled)") : MAIN.fileName())
        << "\n\n";
    const QString dir = Settings.appDataLocation();
    out << "===== Current log (last 400 lines) =====\n"
        << tail(dir + "/gasngedit-log.txt", 400) << "\n\n";
    out << "===== Previous session log (last 300 lines) =====\n"
        << tail(dir + "/gasngedit-log.bak", 300) << "\n";
    out.flush();
    QString folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (folder.isEmpty())
        folder = dir;
    const QString name = "GAS NGEDIT laporan error "
                         + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + ".txt";
    // Documents first; if that folder is missing or not writable, use the app data folder.
    for (const QString &candidate : {folder, dir}) {
        QDir().mkpath(candidate);
        const QString path = candidate + "/" + name;
        QFile file(path);
        if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            file.write(text.toUtf8());
            return path;
        }
    }
    return QString();
}

QWidget *SettingsDialog::advancedPage()
{
    auto w = new QWidget(this);
    auto l = new QVBoxLayout(w);
    auto clear = new QPushButton(T("Clear the recent projects list"), w);
    connect(clear, &QPushButton::clicked, w, [] { Settings.setRecent(QStringList()); });
    auto reset = new QPushButton(T("Show all hidden confirmation dialogs again"), w);
    connect(reset, &QPushButton::clicked, w, [] {
        QSettings().setValue("gas/exportConfirmOff", false);
    });
    auto report = new QPushButton(T("Create error report"), w);
    report->setToolTip(T("Saves the log and system info into one file you can send for help."));
    connect(report, &QPushButton::clicked, w, [w] {
        const QString path = createErrorReport();
        if (path.isEmpty()) {
            QMessageBox::warning(w, T("Create error report"), T("Could not write the report file."));
            return;
        }
        QMessageBox box(QMessageBox::Information, T("Create error report"),
                        T("The report was saved here. Send this file when you ask for help:") + "\n\n"
                            + QDir::toNativeSeparators(path),
                        QMessageBox::Ok, w);
        auto open = box.addButton(T("Open folder"), QMessageBox::ActionRole);
        box.exec();
        if (box.clickedButton() == open)
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
    });
    l->addWidget(clear, 0, Qt::AlignLeft);
    l->addWidget(reset, 0, Qt::AlignLeft);
    l->addWidget(report, 0, Qt::AlignLeft);
    l->addStretch(1);
    return w;
}


// ---------------------------------------------------------------------------
// Appearance
// ---------------------------------------------------------------------------

QWidget *SettingsDialog::appearancePage()
{
    auto w = new QWidget(this);
    auto f = new QFormLayout(w);
    auto theme = new QComboBox(w);
    {
        const QString currentTheme = QSettings().value("gas/theme", "dark").toString();
        for (const auto &t : GasStyle::themes()) {
            QPixmap swatch(16, 16);
            swatch.fill(QColor(t.window));
            theme->addItem(QIcon(swatch), T(t.name), QString::fromLatin1(t.key));
            if (currentTheme == QLatin1String(t.key))
                theme->setCurrentIndex(theme->count() - 1);
        }
    }
    theme->setToolTip(T("The overall look: dark, black, graphite, midnight blue or light."));
    connect(theme, &QComboBox::activated, w, [theme](int i) {
        QSettings().setValue("gas/theme", theme->itemData(i).toString());
        GasStyle::apply();
        QMessageBox::information(theme,
                                 T("Theme"),
                                 T("The theme is applied now. A few panels finish updating after you "
                                   "restart GAS NGEDIT."));
    });
    f->addRow(T("Theme"), theme);
    auto accent = new QComboBox(w);
    const QString current = QSettings().value("gas/accent", "amethyst").toString();
    for (const auto &a : GasStyle::accents()) {
        QPixmap swatch(16, 16);
        swatch.fill(QColor(a.light));
        accent->addItem(QIcon(swatch), T(a.name), QString::fromLatin1(a.key));
        if (current == QLatin1String(a.key))
            accent->setCurrentIndex(accent->count() - 1);
    }
    accent->setToolTip(T("The highlight color used for buttons, selections and sliders."));
    connect(accent, &QComboBox::activated, w, [accent](int i) {
        QSettings().setValue("gas/accent", accent->itemData(i).toString());
        GasStyle::apply();
        QMessageBox::information(accent,
                                 T("Accent color"),
                                 T("The color is applied now. The timeline updates after you "
                                   "restart GAS NGEDIT."));
    });
    f->addRow(T("Accent color"), accent);

    auto scaleRow = new QWidget(w);
    auto l = new QHBoxLayout(scaleRow);
    l->setContentsMargins(0, 0, 0, 0);
    auto slider = new QSlider(Qt::Horizontal, scaleRow);
    slider->setRange(90, 140);
    slider->setSingleStep(5);
    slider->setPageStep(5);
    slider->setValue(GasStyle::fontScale());
    auto value = new QLabel(QStringLiteral("%1%").arg(slider->value()), scaleRow);
    value->setMinimumWidth(44);
    l->addWidget(slider, 1);
    l->addWidget(value);
    connect(slider, &QSlider::valueChanged, w, [value](int v) {
        value->setText(QStringLiteral("%1%").arg(v));
    });
    connect(slider, &QSlider::sliderReleased, w, [slider]() {
        QSettings().setValue("gas/fontScale", slider->value());
        GasStyle::apply();
    });
    connect(slider, &QSlider::actionTriggered, w, [slider](int) {
        QTimer::singleShot(0, slider, [slider]() {
            if (!slider->isSliderDown()) {
                QSettings().setValue("gas/fontScale", slider->value());
                GasStyle::apply();
            }
        });
    });
    scaleRow->setToolTip(T("Make text and controls smaller or larger."));
    f->addRow(T("Interface size"), scaleRow);
    auto reset = new QPushButton(T("Reset appearance"), w);
    connect(reset, &QPushButton::clicked, w, [accent, slider, theme]() {
        QSettings().setValue("gas/accent", "amethyst");
        QSettings().setValue("gas/theme", "dark");
        theme->setCurrentIndex(0);
        QSettings().setValue("gas/fontScale", 100);
        accent->setCurrentIndex(0);
        slider->setValue(100);
        GasStyle::apply();
    });
    f->addRow(reset);
    auto animations = new QCheckBox(T("Smooth panel animations"), w);
    animations->setToolTip(T("A short fade when panels and tabs open. Turn off for the lightest feel on slower computers."));
    animations->setChecked(Gas::animationsEnabled());
    connect(animations, &QCheckBox::toggled, w, [](bool on) { QSettings().setValue("gas/animations", on); });
    f->addRow(QString(), animations);
    return w;
}

// ---------------------------------------------------------------------------
// Export defaults
// ---------------------------------------------------------------------------

QWidget *SettingsDialog::exportDefaultsPage()
{
    auto w = new QWidget(this);
    auto f = new QFormLayout(w);
    QSettings s;
    auto info = new QLabel(T("These values are used when you open the Export window. A project "
                             "remembers its own last export settings."),
                           w);
    info->setWordWrap(true);
    f->addRow(info);

    auto format = new QComboBox(w);
    format->addItem(T("MP4 (H.264) - most compatible"), "mp4");
    format->addItem(T("MP4 (H.265) - smaller file"), "h265");
    format->addItem(T("WebM (VP9)"), "webm");
    format->addItem(T("MP3 (audio only)"), "mp3");
    format->setCurrentIndex(qMax(0, format->findData(s.value("gas/exp/format", "mp4"))));
    connect(format, &QComboBox::activated, w, [format](int i) {
        QSettings().setValue("gas/exp/format", format->itemData(i));
    });
    f->addRow(T("Format"), format);

    auto resolution = new QComboBox(w);
    resolution->addItem(T("Automatic (up to 1080p)"), -2);
    resolution->addItem(T("Same as project"), 0);
    for (int h : {360, 480, 720, 1080, 1440, 2160})
        resolution->addItem(QStringLiteral("%1p").arg(h), h);
    resolution->setCurrentIndex(qMax(0, resolution->findData(s.value("gas/exp/height", -2))));
    connect(resolution, &QComboBox::activated, w, [resolution](int i) {
        QSettings().setValue("gas/exp/height", resolution->itemData(i));
    });
    f->addRow(T("Resolution"), resolution);

    auto fps = new QComboBox(w);
    fps->addItem(T("Same as project"), 0);
    for (int v : {24, 25, 30, 50, 60})
        fps->addItem(QStringLiteral("%1 fps").arg(v), v);
    fps->setCurrentIndex(qMax(0, fps->findData(s.value("gas/exp/fps", 0))));
    connect(fps, &QComboBox::activated, w, [fps](int i) {
        QSettings().setValue("gas/exp/fps", fps->itemData(i));
    });
    f->addRow(T("Frame rate"), fps);

    auto speed = new QComboBox(w);
    speed->addItem(T("Fast export (slightly larger file)"), 0);
    speed->addItem(T("Balanced"), 1);
    speed->addItem(T("High quality (slower)"), 2);
    speed->setCurrentIndex(qMax(0, speed->findData(s.value("gas/exp/speed", 1).toInt())));
    connect(speed, &QComboBox::activated, w, [speed](int i) {
        QSettings().setValue("gas/exp/speed", speed->itemData(i));
    });
    f->addRow(T("Export speed"), speed);

    auto hardware = new QCheckBox(T("Use hardware encoding (GPU)"), w);
    hardware->setChecked(s.value("gas/exp/hw", false).toBool());
    connect(hardware, &QCheckBox::toggled, w, [](bool on) { QSettings().setValue("gas/exp/hw", on); });
    f->addRow(hardware);

    auto forget = new QPushButton(T("Forget the export settings remembered by projects"), w);
    connect(forget, &QPushButton::clicked, w, []() {
        QSettings s;
        s.beginGroup("gas/exp/proj");
        s.remove("");
        s.endGroup();
    });
    f->addRow(forget);
    return w;
}

// ---------------------------------------------------------------------------
// Performance
// ---------------------------------------------------------------------------


// Uji kecepatan: render 1080p dengan efek tanpa membuka file apa pun, lalu hitung frame per detik.
static double gasBenchmarkFps()
{
    Mlt::Profile profile("atsc_1080p_30");
    Mlt::Producer producer(profile, "noise");
    if (!producer.is_valid())
        return 0.0;
    Mlt::Filter blur(profile, "box_blur");
    if (blur.is_valid()) {
        blur.set("hori", 3);
        blur.set("vert", 3);
        producer.attach(blur);
    }
    Mlt::Filter bright(profile, "brightness");
    if (bright.is_valid()) {
        bright.set("level", 1.1);
        producer.attach(bright);
    }
    auto render = [&producer, &profile](int frames) {
        int done = 0;
        for (int i = 0; i < frames; ++i) {
            std::unique_ptr<Mlt::Frame> frame(producer.get_frame());
            if (!frame || !frame->is_valid())
                break;
            auto format = mlt_image_yuv422;
            int w = profile.width();
            int h = profile.height();
            frame->get_image(format, w, h);
            ++done;
        }
        return done;
    };
    render(6); // pemanasan
    QElapsedTimer timer;
    timer.start();
    const int done = render(45);
    const double seconds = timer.nsecsElapsed() / 1e9;
    return (done > 0 && seconds > 0) ? done / seconds : 0.0;
}

QWidget *SettingsDialog::performancePage()
{
    auto w = new QWidget(this);
    auto f = new QFormLayout(w);
    auto info = new QLabel(T("Turn these off or lower them to make the timeline lighter on "
                             "long videos and slower computers."),
                           w);
    info->setWordWrap(true);
    f->addRow(info);
    auto thumbs = new QCheckBox(T("Show thumbnails on timeline clips"), w);
    thumbs->setChecked(Settings.timelineShowThumbnails());
    connect(thumbs, &QCheckBox::toggled, w, [](bool on) { Settings.setTimelineShowThumbnails(on); });
    f->addRow(thumbs);
    auto hover = new QCheckBox(T("Preview media in the library when hovering"), w);
    hover->setToolTip(T("Move the cursor over a media thumbnail to scrub through it. Turn off if the library feels slow."));
    hover->setChecked(QSettings().value("gas/hoverPreview", true).toBool());
    connect(hover, &QCheckBox::toggled, w, [](bool on) { QSettings().setValue("gas/hoverPreview", on); });
    f->addRow(hover);
    auto wave = new QCheckBox(T("Show audio waveforms"), w);
    wave->setChecked(Settings.timelineShowWaveforms());
    connect(wave, &QCheckBox::toggled, w, [](bool on) { Settings.setTimelineShowWaveforms(on); });
    f->addRow(wave);
    auto undo = new QSpinBox(w);
    undo->setRange(5, 1000);
    undo->setSingleStep(5);
    undo->setValue(Settings.undoLimit());
    undo->setToolTip(T("How many steps Undo can go back. A lower number uses less memory."));
    connect(undo, &QSpinBox::editingFinished, w, [undo]() {
        Settings.setUndoLimit(undo->value());
        MAIN.undoStack()->setUndoLimit(Settings.undoLimit());
    });
    f->addRow(T("Undo history limit"), undo);

    // Uji kecepatan komputer dan saran kualitas preview.
    auto sep = new QFrame(w);
    sep->setFrameShape(QFrame::HLine);
    sep->setStyleSheet("color:#3b3b42;");
    f->addRow(sep);
    auto testTitle = new QLabel(T("Speed test"), w);
    testTitle->setStyleSheet("font-weight:700;");
    f->addRow(testTitle);
    auto testInfo = new QLabel(T("Measures how fast this computer renders effects and suggests a preview quality "
                                 "that plays smoothly. It takes a few seconds."),
                               w);
    testInfo->setWordWrap(true);
    f->addRow(testInfo);
    auto testButton = new QPushButton(T("Test this computer"), w);
    auto testResult = new QLabel(w);
    testResult->setWordWrap(true);
    auto applyButton = new QPushButton(w);
    applyButton->hide();
    f->addRow(testButton);
    f->addRow(testResult);
    f->addRow(applyButton);
    connect(testButton, &QPushButton::clicked, w, [w, testButton, testResult, applyButton]() {
        testButton->setEnabled(false);
        applyButton->hide();
        testResult->setText(T("Testing..."));
        QPointer<QWidget> guard(w);
        auto thread = QThread::create([guard, testButton = QPointer<QPushButton>(testButton),
                                       testResult = QPointer<QLabel>(testResult),
                                       applyButton = QPointer<QPushButton>(applyButton)]() {
            const double fps = gasBenchmarkFps();
            QMetaObject::invokeMethod(
                qApp,
                [guard, testButton, testResult, applyButton, fps]() {
                    if (!guard || !testButton || !testResult || !applyButton)
                        return;
                    testButton->setEnabled(true);
                    int scale = 360;
                    QString name = QStringLiteral("360p");
                    if (fps >= 50) {
                        scale = 0;
                        name = T("Full resolution");
                    } else if (fps >= 28) {
                        scale = 720;
                        name = QStringLiteral("720p");
                    } else if (fps >= 18) {
                        scale = 540;
                        name = QStringLiteral("540p");
                    }
                    testResult->setText(T("Result: %1 frames per second with effects at 1080p, %2 CPU threads.")
                                            .arg(fps, 0, 'f', 0)
                                            .arg(QThread::idealThreadCount())
                                        + "\n" + T("Suggested preview quality: %1").arg(name));
                    applyButton->setText(T("Apply suggestion"));
                    applyButton->setEnabled(true);
                    applyButton->disconnect();
                    QObject::connect(applyButton, &QPushButton::clicked, applyButton, [scale, applyButton]() {
                        MAIN.gasApplyPreviewScale(scale);
                        applyButton->setText(T("Applied"));
                        applyButton->setEnabled(false);
                    });
                    applyButton->show();
                },
                Qt::QueuedConnection);
        });
        QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        thread->start();
    });
    return w;
}

// ---------------------------------------------------------------------------
// Cache and temporary files
// ---------------------------------------------------------------------------

struct CacheDir
{
    QString label;
    QString path;
    QString filter; // only files whose name starts with this are removed (temp folder)
};

static QList<CacheDir> cacheDirs()
{
    QList<CacheDir> list;
    list << CacheDir{T("Thumbnails"), QDir(Settings.appDataLocation()).filePath("thumbnails"), {}};
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (!cache.isEmpty())
        list << CacheDir{T("Interface cache"), QDir(cache).filePath("qmlcache"), {}};
    list << CacheDir{T("Temporary files"), QDir::tempPath(), QStringLiteral("shotcut-")};
    return list;
}

static qint64 dirSize(const CacheDir &d)
{
    qint64 total = 0;
    QDirIterator it(d.path,
                    d.filter.isEmpty() ? QStringList() : QStringList{d.filter + "*"},
                    QDir::Files | QDir::NoDotAndDotDot,
                    d.filter.isEmpty() ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

static qint64 clearDir(const CacheDir &d)
{
    qint64 freed = 0;
    QDirIterator it(d.path,
                    d.filter.isEmpty() ? QStringList() : QStringList{d.filter + "*"},
                    QDir::Files | QDir::NoDotAndDotDot,
                    d.filter.isEmpty() ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
    while (it.hasNext()) {
        it.next();
        const qint64 size = it.fileInfo().size();
        if (QFile::remove(it.filePath()))
            freed += size;
    }
    return freed;
}

static QString megabytes(qint64 bytes)
{
    const double mb = bytes / 1048576.0;
    return mb >= 1024 ? QStringLiteral("%1 GB").arg(mb / 1024.0, 0, 'f', 2)
                      : QStringLiteral("%1 MB").arg(mb, 0, 'f', mb < 10 ? 1 : 0);
}

QWidget *SettingsDialog::cachePage()
{
    auto w = new QWidget(this);
    auto l = new QVBoxLayout(w);
    auto info = new QLabel(T("Cache files are rebuilt automatically when needed. Clearing them "
                             "frees disk space and never touches your projects or media. "
                             "Proxy files are managed in the Proxy page."),
                           w);
    info->setWordWrap(true);
    l->addWidget(info);
    auto sizes = new QList<QLabel *>;
    const auto dirs = cacheDirs();
    for (const auto &d : dirs) {
        auto title = new QLabel(d.label, w);
        title->setStyleSheet("font-weight:600;");
        auto path = new QLabel(QDir::toNativeSeparators(d.path), w);
        path->setStyleSheet("color:#8e8e98;");
        path->setWordWrap(true);
        path->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto row = new QHBoxLayout;
        auto size = new QLabel(w);
        sizes->append(size);
        auto open = new QPushButton(T("Open folder"), w);
        connect(open, &QPushButton::clicked, w, [d]() {
            QDir().mkpath(d.path);
            QDesktopServices::openUrl(QUrl::fromLocalFile(d.path));
        });
        row->addWidget(size);
        row->addStretch(1);
        row->addWidget(open);
        l->addSpacing(6);
        l->addWidget(title);
        l->addWidget(path);
        l->addLayout(row);
    }
    auto refresh = [dirs, sizes]() {
        for (int i = 0; i < dirs.size(); ++i)
            (*sizes)[i]->setText(megabytes(dirSize(dirs[i])));
    };
    refresh();
    auto clear = new QPushButton(T("Clear cache"), w);
    clear->setStyleSheet(GasStyle::tint("QPushButton{background:#7e4fb3;color:#fff;font-weight:600;"
                                        "padding:6px 18px;border-radius:6px;}"
                                        "QPushButton:hover{background:#9966cc;}"));
    connect(clear, &QPushButton::clicked, w, [dirs, refresh, clear]() {
        if (QMessageBox::question(clear,
                                  T("Clear cache"),
                                  T("Delete all cache and temporary files listed here?"),
                                  QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No)
            != QMessageBox::Yes)
            return;
        qint64 freed = 0;
        for (const auto &d : dirs)
            freed += clearDir(d);
        refresh();
        QMessageBox::information(clear,
                                 T("Clear cache"),
                                 T("Freed %1.").arg(megabytes(freed)));
    });
    l->addWidget(clear, 0, Qt::AlignLeft);
    auto note = new QLabel(T("The temporary folder is chosen by Windows. To move it, change the "
                             "TEMP environment variable."),
                           w);
    note->setWordWrap(true);
    note->setStyleSheet("color:#8e8e98;");
    l->addWidget(note);
    return w;
}

// ---------------------------------------------------------------------------
// Audio
// ---------------------------------------------------------------------------

QWidget *SettingsDialog::audioPage()
{
    auto w = new QWidget(this);
    auto f = new QFormLayout(w);
    auto volumeRow = new QWidget(w);
    auto l = new QHBoxLayout(volumeRow);
    l->setContentsMargins(0, 0, 0, 0);
    auto slider = new QSlider(Qt::Horizontal, volumeRow);
    slider->setRange(0, 99);
    slider->setValue(qBound(0, qRound(Settings.playerVolume()), 99));
    auto value = new QLabel(QString::number(slider->value()), volumeRow);
    value->setMinimumWidth(30);
    l->addWidget(slider, 1);
    l->addWidget(value);
    connect(slider, &QSlider::valueChanged, w, [value](int v) {
        value->setText(QString::number(v));
        Settings.setPlayerVolume(v);
    });
    volumeRow->setToolTip(T("Playback volume used when GAS NGEDIT opens. It does not change the "
                            "volume of your clips or the exported video."));
    f->addRow(T("Default volume"), volumeRow);
    auto muted = new QCheckBox(T("Start with the sound muted"), w);
    muted->setChecked(Settings.playerMuted());
    connect(muted, &QCheckBox::toggled, w, [](bool on) { Settings.setPlayerMuted(on); });
    f->addRow(muted);
    auto note = new QLabel(T("GAS NGEDIT plays sound through the default output device of "
                             "your system. To use other speakers or headphones, choose them "
                             "as the default device in your system sound settings, then restart "
                             "GAS NGEDIT."),
                           w);
    note->setWordWrap(true);
    note->setStyleSheet("color:#8e8e98;");
    f->addRow(T("Output device"), note);
#ifdef Q_OS_WIN
    auto open = new QPushButton(T("Open system sound settings"), w);
    connect(open, &QPushButton::clicked, w, []() {
        QDesktopServices::openUrl(QUrl(QStringLiteral("ms-settings:sound")));
    });
    f->addRow(open);
#endif
    return w;
}

// ---------------------------------------------------------------------------
// Editing defaults
// ---------------------------------------------------------------------------

QWidget *SettingsDialog::editingPage()
{
    auto w = new QWidget(this);
    auto f = new QFormLayout(w);
    auto image = new QDoubleSpinBox(w);
    image->setRange(0.5, 60);
    image->setSingleStep(0.5);
    image->setDecimals(1);
    image->setSuffix(T(" seconds"));
    image->setValue(Settings.imageDuration());
    image->setToolTip(T("How long a photo or image stays on screen when you add it."));
    connect(image, &QDoubleSpinBox::editingFinished, w, [image]() {
        Settings.setImageDuration(image->value());
    });
    f->addRow(T("Photo and image duration"), image);

    auto trans = new QCheckBox(T("Create a transition when clips overlap"), w);
    trans->setChecked(Settings.timelineAllowTransitions());
    connect(trans, &QCheckBox::toggled, w, [](bool on) { Settings.setTimelineAllowTransitions(on); });
    f->addRow(trans);
    auto slide = new QDoubleSpinBox(w);
    slide->setRange(0, 10);
    slide->setSingleStep(0.1);
    slide->setDecimals(1);
    slide->setSuffix(T(" seconds"));
    slide->setValue(Settings.slideshowTransitionDuration(0.5));
    slide->setToolTip(T("Length of the transition between photos when making a slideshow."));
    connect(slide, &QDoubleSpinBox::editingFinished, w, [slide]() {
        Settings.setSlideshowTransitionDuration(slide->value());
    });
    f->addRow(T("Slideshow transition"), slide);

    auto height = new QSpinBox(w);
    height->setRange(30, 125);
    height->setSingleStep(5);
    height->setSuffix(T(" px"));
    height->setValue(Settings.timelineTrackHeight());
    height->setToolTip(T("Height of each track in the timeline."));
    connect(height, &QSpinBox::editingFinished, w, [height]() {
        Settings.setTimelineTrackHeight(height->value());
    });
    f->addRow(T("Track height"), height);
    return w;
}

// ---------------------------------------------------------------------------
// Start screen
// ---------------------------------------------------------------------------

QString projectThumbnailPath(const QString &project)
{
    const auto key = QCryptographicHash::hash(QFileInfo(project).absoluteFilePath().toUtf8(),
                                              QCryptographicHash::Md5).toHex();
    return Settings.appDataLocation() + QStringLiteral("/projthumbs/") + QString::fromLatin1(key)
           + QStringLiteral(".jpg");
}

void saveProjectThumbnail(const QImage &frame, const QString &project)
{
    if (frame.isNull() || project.isEmpty())
        return;
    const QImage small = frame.scaled(240, 135, Qt::KeepAspectRatio, Qt::FastTransformation);
    // Skip almost-black frames so a good thumbnail is not replaced by an empty preview.
    const QImage probe = small.scaled(8, 4).convertToFormat(QImage::Format_Grayscale8);
    int sum = 0;
    for (int y = 0; y < probe.height(); ++y)
        for (int x = 0; x < probe.width(); ++x)
            sum += qGray(probe.pixel(x, y));
    if (sum / (probe.width() * probe.height()) < 6)
        return;
    const QString path = projectThumbnailPath(project);
    QDir().mkpath(QFileInfo(path).absolutePath());
    small.save(path, "JPG", 80);
}

bool StartScreen::shouldShow()
{
    return QSettings().value("gas/showStart", true).toBool();
}

void StartScreen::accept()
{
    if (parentWidget())
        parentWidget()->removeEventFilter(this);
    hide();
    deleteLater();
}

void StartScreen::syncGeometry()
{
    if (auto p = parentWidget())
        setGeometry(QRect(p->mapToGlobal(QPoint(0, 0)), p->size()));
}

bool StartScreen::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentWidget()
        && (event->type() == QEvent::Resize || event->type() == QEvent::Move
            || event->type() == QEvent::WindowStateChange))
        syncGeometry();
    return QWidget::eventFilter(watched, event);
}

void StartScreen::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor("#131316"));
}

void StartScreen::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape)
        accept();
    else
        QWidget::keyPressEvent(event);
}

StartScreen::StartScreen(QWidget *parent)
    : QWidget(parent, Qt::Dialog | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
{
    QTimer::singleShot(0, this, [this]() { GasStyle::themeWidgetTree(this); });
    setObjectName(QStringLiteral("gasStartScreen"));
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setFocusPolicy(Qt::StrongFocus);
    if (parent) {
        parent->installEventFilter(this);
        syncGeometry();
    }
    auto outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    // Sisi kiri: panel identitas dan aksi (lebar tetap), sisi kanan: daftar proyek.
    auto leftPanel = new QFrame(this);
    leftPanel->setObjectName(QStringLiteral("gasStartLeft"));
    leftPanel->setFixedWidth(360);
    leftPanel->setStyleSheet(QStringLiteral("#gasStartLeft { background:#1a1a1f; border-right:1px solid #26262c; }"));
    outer->addWidget(leftPanel);
    auto rightPanel = new QWidget(this);
    outer->addWidget(rightPanel, 1);
    auto rightLayout = new QVBoxLayout(rightPanel);
    rightLayout->setContentsMargins(36, 32, 36, 24);

    auto left = new QVBoxLayout(leftPanel);
    left->setContentsMargins(32, 36, 32, 24);
    auto logo = new QLabel(this);
    logo->setPixmap(QPixmap(":/icons/shotcut-logo-320x320.png")
                        .scaled(96, 96, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    auto name = new QLabel(QStringLiteral("GAS NGEDIT"), this);
    name->setStyleSheet("font-size:24px;font-weight:700;");
    auto tagline = new QLabel(T("Edit videos quickly"), this);
    tagline->setStyleSheet("color:#8e8e98;");
    auto create = new QPushButton(T("New project"), this);
    create->setMinimumHeight(52);
    create->setStyleSheet(GasStyle::tint("QPushButton{background:#7e4fb3;color:#fff;font-size:16px;"
                          "font-weight:600;border-radius:8px;}"
                          "QPushButton:hover{background:#9966cc;}"));
    auto templatesLabel = new QLabel(T("Start from a template"), this);
    templatesLabel->setStyleSheet("color:#8e8e98;");
    auto templates = new QHBoxLayout;
    const struct
    {
        const char *title;
        const char *size;
        const char *profile;
    } presets[] = {{"TikTok / Reels", "9:16", "vertical_hd_30"},
                   {"YouTube", "16:9", "atsc_1080p_30"},
                   {"Instagram", "1:1", "square_1080p_30"}};
    for (const auto &p : presets) {
        auto b = new QPushButton(QStringLiteral("%1\n%2").arg(T(p.title), QLatin1String(p.size)), this);
        b->setMinimumHeight(54);
        // The global style sets a small min-height that would override the line above.
        b->setStyleSheet(QStringLiteral("QPushButton { min-height: 46px; padding: 4px 6px; }"));
        b->setToolTip(T("Create a new project with this size"));
        const QString profile = QString::fromLatin1(p.profile);
        connect(b, &QPushButton::clicked, this, [this, profile]() {
            accept();
            emit newProjectWithProfile(profile);
        });
        templates->addWidget(b);
    }
    auto openButton = new QPushButton(T("Open project or file"), this);
    openButton->setMinimumHeight(40);
    auto settings = new QPushButton(T("Settings"), this);
    auto show = new QCheckBox(T("Show this screen at startup"), this);
    show->setChecked(shouldShow());
    connect(show, &QCheckBox::toggled, this, [](bool on) {
        QSettings().setValue("gas/showStart", on);
    });
    left->addWidget(logo);
    left->addWidget(name);
    left->addWidget(tagline);
    left->addSpacing(16);
    left->addWidget(create);
    left->addWidget(templatesLabel);
    left->addLayout(templates);
    left->addWidget(openButton);
    left->addWidget(settings);
    left->addStretch(1);
    left->addWidget(show);

    auto right = rightLayout;
    // Cadangan otomatis dari sesi yang berakhir tiba-tiba (crash atau mati listrik).
    {
        const QDir autosaveDir(AutoSaveFile::path());
        QFileInfoList stale;
        for (const auto &info : autosaveDir.entryInfoList({"*.mlt"}, QDir::Files, QDir::Time)) {
            if (info.size() > 2048 && info.lastModified().daysTo(QDateTime::currentDateTime()) <= 30)
                stale << info;
        }
        if (!stale.isEmpty()) {
            auto banner = new QFrame(this);
            banner->setStyleSheet("QFrame { background:#2f2640; border:1px solid #8b5cf6; border-radius:10px; }"
                                  "QLabel { border:none; background:transparent; }");
            auto bl = new QHBoxLayout(banner);
            bl->setContentsMargins(14, 10, 14, 10);
            auto text = new QLabel(T("An unsaved project from your last session was found (%1).")
                                       .arg(QLocale().toString(stale.first().lastModified(), QLocale::ShortFormat)),
                                   banner);
            text->setWordWrap(true);
            bl->addWidget(text, 1);
            auto recover = new QPushButton(T("Recover"), banner);
            recover->setCursor(Qt::PointingHandCursor);
            auto discard = new QPushButton(T("Discard"), banner);
            discard->setCursor(Qt::PointingHandCursor);
            bl->addWidget(recover);
            bl->addWidget(discard);
            const QString newest = stale.first().absoluteFilePath();
            connect(recover, &QPushButton::clicked, this, [this, newest]() {
                emit openRecent(newest);
                accept();
            });
            connect(discard, &QPushButton::clicked, banner, [stale, banner]() {
                for (const auto &info : stale)
                    QFile::remove(info.absoluteFilePath());
                banner->hide();
            });
            right->addWidget(banner);
        }
    }
    auto heading = new QLabel(T("Recent projects"), this);
    heading->setStyleSheet(QStringLiteral("font-size:20px;font-weight:700;"));
    right->addWidget(heading);
    auto list = new QListWidget(this);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    list->setViewMode(QListView::IconMode);
    list->setResizeMode(QListView::Adjust);
    list->setMovement(QListView::Static);
    list->setWrapping(true);
    list->setWordWrap(true);
    list->setUniformItemSizes(true);
    list->setFrameShape(QFrame::NoFrame);
    list->setSpacing(10);
    list->setIconSize(QSize(208, 117));
    list->setGridSize(QSize(232, 176));
    list->setTextElideMode(Qt::ElideMiddle);
    list->setStyleSheet(QStringLiteral("QListWidget { background:transparent; border:0; }"
                                       "QListWidget::item { border-radius:10px; padding:6px; }"
                                       "QListWidget::item:hover { background:#222228; }"
                                       "QListWidget::item:selected { background:#2d2540; }"));
    for (const auto &path : Settings.recent()) {
        QFileInfo info(path);
        // Daftar "terbaru" bawaan juga berisi file media yang pernah dibuka; layar awal hanya menampilkan proyek.
        const QString ext = info.suffix().toLower();
        if (!info.exists() || (ext != QLatin1String("mlt") && ext != QLatin1String("xml")))
            continue;
        auto item = new QListWidgetItem(QStringLiteral("%1\n%2")
                                            .arg(info.completeBaseName(),
                                                 QLocale().toString(info.lastModified(),
                                                                    QLocale::ShortFormat)),
                                        list);
        item->setData(Qt::UserRole, path);
        item->setToolTip(QDir::toNativeSeparators(path));
        item->setSizeHint(QSize(224, 168));
        QPixmap thumb(projectThumbnailPath(path));
        if (thumb.isNull()) {
            // Proyek tanpa thumbnail: kartu gradasi dengan inisial nama proyek.
            thumb = QPixmap(208, 117);
            QPainter painter(&thumb);
            painter.setRenderHint(QPainter::Antialiasing);
            QLinearGradient gradient(0, 0, 208, 117);
            gradient.setColorAt(0, QColor("#2a2a30"));
            gradient.setColorAt(1, QColor("#3a2d52"));
            painter.fillRect(thumb.rect(), gradient);
            QFont font = painter.font();
            font.setPixelSize(44);
            font.setBold(true);
            painter.setFont(font);
            painter.setPen(QColor(255, 255, 255, 70));
            painter.drawText(thumb.rect(), Qt::AlignCenter,
                             info.completeBaseName().left(1).toUpper());
        }
        item->setIcon(QIcon(thumb));
    }
    if (!list->count()) {
        auto empty = new QLabel(T("No recent projects yet. Create a new project to start."), this);
        empty->setStyleSheet("color:#8e8e98;");
        empty->setWordWrap(true);
        right->addWidget(empty);
    }
    right->addWidget(list, 1);
    list->setVisible(list->count() > 0);
    if (!list->count())
        right->addStretch(1);

    connect(create, &QPushButton::clicked, this, [this] {
        accept();
        emit newProject();
    });
    connect(openButton, &QPushButton::clicked, this, [this] {
        accept();
        emit openFile();
    });
    connect(settings, &QPushButton::clicked, this, &StartScreen::openSettings);
    connect(list, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        const auto path = item->data(Qt::UserRole).toString();
        accept();
        emit openRecent(path);
    });
    connect(list, &QListWidget::customContextMenuRequested, this, [this, list](const QPoint &pos) {
        auto item = list->itemAt(pos);
        if (!item)
            return;
        const auto path = item->data(Qt::UserRole).toString();
        QMenu menu(this);
        menu.addAction(T("Open"), [this, path] {
            accept();
            emit openRecent(path);
        });
        menu.addAction(T("Show in folder"), [path] {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
        });
        menu.addAction(T("Rename"), [this, item, path] {
            QFileInfo info(path);
            bool ok = false;
            const QString name = QInputDialog::getText(this, T("Rename"), T("Project name"),
                                                       QLineEdit::Normal, info.completeBaseName(),
                                                       &ok).trimmed();
            if (!ok || name.isEmpty() || name == info.completeBaseName())
                return;
            if (name.contains(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")))) {
                QMessageBox::warning(this, T("Rename"),
                                     T("The name cannot contain these characters: \\ / : * ? \" < > |"));
                return;
            }
            const QString target = info.absolutePath() + QLatin1Char('/') + name
                                   + QLatin1Char('.') + info.suffix();
            if (QFileInfo::exists(target)) {
                QMessageBox::warning(this, T("Rename"), T("A project with that name already exists."));
                return;
            }
            if (!QFile::rename(path, target)) {
                QMessageBox::warning(this, T("Rename"), T("Could not rename the file."));
                return;
            }
            QFile::rename(projectThumbnailPath(path), projectThumbnailPath(target));
            auto recent = Settings.recent();
            const int i = recent.indexOf(path);
            if (i >= 0)
                recent[i] = target;
            Settings.setRecent(recent);
            item->setData(Qt::UserRole, target);
            item->setToolTip(QDir::toNativeSeparators(target));
            auto text = item->text().split(QLatin1Char('\n'));
            text[0] = name;
            item->setText(text.join(QLatin1Char('\n')));
        });
        menu.addAction(T("Delete project file"), [this, list, item, path] {
            if (QMessageBox::question(this, T("Delete project file"),
                                      T("Move this project file to the trash? Your video files are not touched."))
                != QMessageBox::Yes)
                return;
            if (!QFile::moveToTrash(path)) {
                QMessageBox::warning(this, T("Delete project file"), T("Could not move the file to the trash."));
                return;
            }
            QFile::remove(projectThumbnailPath(path));
            auto recent = Settings.recent();
            recent.removeAll(path);
            Settings.setRecent(recent);
            delete list->takeItem(list->row(item));
        });
        menu.addAction(T("Remove from list"), [item, path] {
            auto recent = Settings.recent();
            recent.removeAll(path);
            Settings.setRecent(recent);
            delete item;
        });
        menu.exec(list->viewport()->mapToGlobal(pos));
    });
}

} // namespace Gas
