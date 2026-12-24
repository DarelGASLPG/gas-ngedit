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

#include "gasexportdialog.h"

#include "gasstyle.h"
#include "gastr.h"
#include "docks/timelinedock.h"
#include "jobs/abstractjob.h"
#include "models/multitrackmodel.h"
#include "mainwindow.h"
#include "mltcontroller.h"
#include "settings.h"

#include <QCheckBox>
#include <QCryptographicHash>
#include <QComboBox>
#include <QDesktopServices>
#include <QDockWidget>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QCloseEvent>

#include <cmath>

namespace Gas {

static QPointer<ProgressDialog> s_progress;

static QString formatTime(qint64 ms)
{
    const int s = int(ms / 1000);
    return QStringLiteral("%1:%2:%3")
        .arg(s / 3600, 2, 10, QLatin1Char('0'))
        .arg((s / 60) % 60, 2, 10, QLatin1Char('0'))
        .arg(s % 60, 2, 10, QLatin1Char('0'));
}

static QString formatSize(qint64 bytes)
{
    const double mb = bytes / 1048576.0;
    if (mb >= 1024)
        return QStringLiteral("%1 GB").arg(mb / 1024.0, 0, 'f', 2);
    return QStringLiteral("%1 MB").arg(mb, 0, 'f', mb < 10 ? 1 : 0);
}

void showToast(const QString &text, bool isError)
{
    QWidget *host = &MAIN;
    auto label = new QLabel(text, host);
    label->setWordWrap(true);
    label->setMaximumWidth(360);
    label->setStyleSheet(QStringLiteral("QLabel{background:%1;color:#fff;border-radius:8px;"
                                        "padding:10px 14px;border:1px solid #3b3b42;}")
                             .arg(isError ? QStringLiteral("#8a2f3d") : GasStyle::accentDeep().name()));
    label->adjustSize();
    label->move(host->width() - label->width() - 20, 60);
    label->show();
    label->raise();
    QTimer::singleShot(isError ? 5000 : 3200, label, &QObject::deleteLater);
}

// ---------------------------------------------------------------------------
// Export form
// ---------------------------------------------------------------------------

ExportDialog::ExportDialog(QWidget *parent)
    : QDialog(parent)
{
    QTimer::singleShot(0, this, [this]() { GasStyle::themeWidgetTree(this); });
    setWindowTitle(T("Export"));
    setModal(true);
    setMinimumWidth(520);

    auto root = new QVBoxLayout(this);
    root->setSpacing(12);

    // --- File ---
    auto fileBox = new QGroupBox(T("File"), this);
    auto fileForm = new QFormLayout(fileBox);
    m_name = new QLineEdit(fileBox);
    m_name->setToolTip(T("Name of the exported file"));
    m_folder = new QLineEdit(fileBox);
    m_folder->setToolTip(T("Folder where the video will be saved"));
    auto browse = new QPushButton(T("Browse"), fileBox);
    browse->setToolTip(T("Choose a folder"));
    auto folderRow = new QHBoxLayout;
    folderRow->addWidget(m_folder, 1);
    folderRow->addWidget(browse);
    m_format = new QComboBox(fileBox);
    m_format->addItem(T("MP4 (H.264) - most compatible"), "mp4");
    m_format->addItem(T("MP4 (H.265) - smaller file"), "h265");
    m_format->addItem(T("WebM (VP9)"), "webm");
    m_format->addItem(T("MP3 (audio only)"), "mp3");
    m_format->setToolTip(T("File format and codec"));
    fileForm->addRow(T("Name"), m_name);
    fileForm->addRow(T("Folder"), folderRow);
    fileForm->addRow(T("Format"), m_format);
    root->addWidget(fileBox);

    // --- Video ---
    auto videoBox = new QGroupBox(T("Video"), this);
    auto videoForm = new QFormLayout(videoBox);
    m_resolution = new QComboBox(videoBox);
    m_resolution->setToolTip(T("Output resolution. Higher is sharper but slower and larger."));
    const struct
    {
        const char *label;
        int height;
    } res[] = {{"360p", 360},
               {"480p", 480},
               {"720p (HD)", 720},
               {"1080p (Full HD)", 1080},
               {"1440p (2K)", 1440},
               {"2160p (4K)", 2160}};
    for (auto &r : res)
        m_resolution->addItem(QString::fromLatin1(r.label), r.height);
    m_resolution->addItem(T("Same as project"), 0);
    m_resolution->addItem(T("Custom"), -1);
    auto sizeRow = new QHBoxLayout;
    m_width = new QSpinBox(videoBox);
    m_width->setRange(64, 7680);
    m_width->setSingleStep(2);
    m_height = new QSpinBox(videoBox);
    m_height->setRange(64, 4320);
    m_height->setSingleStep(2);
    m_lock = new QCheckBox(T("Lock aspect ratio"), videoBox);
    m_lock->setChecked(true);
    sizeRow->addWidget(m_width);
    sizeRow->addWidget(new QLabel(QStringLiteral("×"), videoBox));
    sizeRow->addWidget(m_height);
    sizeRow->addWidget(m_lock);
    sizeRow->addStretch(1);
    // Preset platform. Bentuk proyek HANYA diubah bila rasio aspeknya memang berbeda,
    // dan frame rate proyek tidak pernah diganti diam-diam: mengganti fps proyek
    // mengubah durasi klip. Fps target dipakai sebagai pengaturan ekspor saja.
    auto platform = new QComboBox(videoBox);
    platform->setToolTip(T("Pick where the video will be posted. This sets the shape, frame rate and quality."));
    platform->addItem(T("Keep current shape"), QString());
    // Data: bentuk ; tinggi keluaran (0 = ikut proyek) ; fps ; mutu (0/1/2) ; audio kbps.
    platform->addItem(T("TikTok / Reels / Shorts (9:16)"), QStringLiteral("9:16;0;30;2;128"));
    platform->addItem(T("YouTube 1080p (16:9)"), QStringLiteral("16:9;1080;30;0;192"));
    platform->addItem(T("YouTube 1080p 60 fps (16:9)"), QStringLiteral("16:9;1080;60;2;192"));
    platform->addItem(T("Instagram post (1:1)"), QStringLiteral("1:1;1080;30;0;128"));
    platform->addItem(T("WhatsApp / Telegram (small file)"), QStringLiteral(";720;30;1;128"));
    videoForm->addRow(T("Platform"), platform);
    connect(platform, &QComboBox::activated, this, [this, platform](int i) {
        const QStringList parts = platform->itemData(i).toString().split(';');
        if (parts.size() < 5)
            return;
        if (!parts[0].isEmpty() && !adaptProjectShape(parts[0]))
            return;
        // Tinggi keluaran: ikut proyek bila 0 atau bila bentuk tegak (tinggi tidak ada di daftar).
        const int wantedHeight = parts[1].toInt();
        int res = m_resolution->findData(wantedHeight);
        if (wantedHeight == 0 || res < 0)
            res = m_resolution->findData(0);
        if (res >= 0)
            m_resolution->setCurrentIndex(res);
        onResolutionChanged();
        if (const int fps = m_fps->findData(parts[2].toInt()); fps >= 0)
            m_fps->setCurrentIndex(fps);
        if (const int quality = m_bitrate->findData(parts[3].toInt()); quality >= 0)
            m_bitrate->setCurrentIndex(quality);
        if (const int audio = m_audio->findData(parts[4].toInt()); audio >= 0)
            m_audio->setCurrentIndex(audio);
    });
    videoForm->addRow(T("Resolution"), m_resolution);
    videoForm->addRow(QString(), sizeRow);

    m_fps = new QComboBox(videoBox);
    m_fps->setToolTip(T("Frames per second"));
    for (int f : {24, 25, 30, 50, 60})
        m_fps->addItem(QStringLiteral("%1 fps").arg(f), f);
    m_fps->addItem(T("Same as project"), 0);
    m_fps->addItem(T("Custom"), -1);
    m_customFps = new QDoubleSpinBox(videoBox);
    m_customFps->setRange(1, 120);
    m_customFps->setDecimals(2);
    m_customFps->setValue(30);
    m_customFps->setSuffix(T(" fps"));
    auto fpsRow = new QHBoxLayout;
    fpsRow->addWidget(m_fps, 1);
    fpsRow->addWidget(m_customFps);
    m_fpsWarning = new QLabel(videoBox);
    m_fpsWarning->setStyleSheet("color:#e0a040;");
    m_fpsWarning->setWordWrap(true);
    videoForm->addRow(T("Frame rate"), fpsRow);
    videoForm->addRow(QString(), m_fpsWarning);

    m_bitrate = new QComboBox(videoBox);
    m_bitrate->addItem(T("Recommended"), 0);
    m_bitrate->addItem(T("Low (smaller file)"), 1);
    m_bitrate->addItem(T("High (better quality)"), 2);
    m_bitrate->addItem(T("Custom"), 3);
    m_bitrate->setToolTip(T("Higher bitrate means better quality and a larger file."));
    m_customBitrate = new QSpinBox(videoBox);
    m_customBitrate->setRange(100, 200000);
    m_customBitrate->setSingleStep(500);
    m_customBitrate->setSuffix(T(" kbps"));
    auto brRow = new QHBoxLayout;
    brRow->addWidget(m_bitrate, 1);
    brRow->addWidget(m_customBitrate);
    m_bitrateWarning = new QLabel(videoBox);
    m_bitrateWarning->setStyleSheet("color:#e0a040;");
    m_bitrateWarning->setWordWrap(true);
    videoForm->addRow(T("Bitrate"), brRow);
    videoForm->addRow(QString(), m_bitrateWarning);
    root->addWidget(videoBox);

    // --- Audio / advanced ---
    auto advBox = new QGroupBox(T("Audio and performance"), this);
    auto advForm = new QFormLayout(advBox);
    m_audio = new QComboBox(advBox);
    for (int k : {128, 192, 256, 320})
        m_audio->addItem(QStringLiteral("%1 kbps").arg(k), k);
    m_audio->setCurrentIndex(1);
    m_speed = new QComboBox(advBox);
    m_speed->addItem(T("Fast export (slightly larger file)"), 0);
    m_speed->addItem(T("Balanced"), 1);
    m_speed->addItem(T("High quality (slower)"), 2);
    m_speed->setCurrentIndex(1);
    m_speed->setToolTip(T("Fast export saves time on slower computers."));
    m_hardware = new QCheckBox(T("Use hardware encoding (GPU)"), advBox);
    m_hardware->setToolTip(T("Faster on supported graphics cards. Falls back to software."));
    m_parallel = new QCheckBox(T("Use multiple CPU cores"), advBox);
    m_parallel->setChecked(true);
    advForm->addRow(T("Export speed"), m_speed);
    advForm->addRow(T("Audio bitrate"), m_audio);
    advForm->addRow(m_hardware);
    advForm->addRow(m_parallel);
    root->addWidget(advBox);

    m_estimate = new QLabel(this);
    m_estimate->setStyleSheet("color:#8e8e98;");
    m_error = new QLabel(this);
    m_error->setStyleSheet("color:#ff6b7a;");
    m_error->setWordWrap(true);
    m_error->hide();
    root->addWidget(m_estimate);
    root->addWidget(m_error);

    auto buttons = new QHBoxLayout;
    auto reset = new QPushButton(T("Reset to default"), this);
    auto cancel = new QPushButton(T("Cancel"), this);
    m_start = new QPushButton(T("Start export"), this);
    m_start->setDefault(true);
    m_start->setStyleSheet(GasStyle::tint("QPushButton{background:#7e4fb3;color:#fff;font-weight:600;"
                           "padding:6px 18px;border-radius:6px;}"
                           "QPushButton:hover{background:#9966cc;}"));
    buttons->addWidget(reset);
    buttons->addStretch(1);
    buttons->addWidget(cancel);
    buttons->addWidget(m_start);
    root->addLayout(buttons);

    connect(browse, &QPushButton::clicked, this, &ExportDialog::browse);
    connect(reset, &QPushButton::clicked, this, &ExportDialog::resetDefaults);
    connect(cancel, &QPushButton::clicked, this, &ExportDialog::reject);
    connect(m_start, &QPushButton::clicked, this, &ExportDialog::tryAccept);
    connect(m_resolution, &QComboBox::currentIndexChanged, this, &ExportDialog::onResolutionChanged);
    connect(m_fps, &QComboBox::currentIndexChanged, this, &ExportDialog::onFpsChanged);
    connect(m_customFps, &QDoubleSpinBox::valueChanged, this, &ExportDialog::onFpsChanged);
    connect(m_bitrate, &QComboBox::currentIndexChanged, this, &ExportDialog::onBitrateChanged);
    connect(m_customBitrate, &QSpinBox::valueChanged, this, &ExportDialog::onBitrateChanged);
    connect(m_format, &QComboBox::currentIndexChanged, this, &ExportDialog::onFormatChanged);
    connect(m_audio, &QComboBox::currentIndexChanged, this, &ExportDialog::updateEstimate);
    connect(m_name, &QLineEdit::textChanged, this, [this] { m_error->hide(); });
    connect(m_width, &QSpinBox::valueChanged, this, [this](int w) {
        if (m_updating)
            return;
        if (m_lock->isChecked() && MLT.profile().height() > 0) {
            m_updating = true;
            int h = qRound(w * double(MLT.profile().height()) / MLT.profile().width());
            m_height->setValue(h + (h % 2));
            m_updating = false;
        }
        updateEstimate();
    });
    connect(m_height, &QSpinBox::valueChanged, this, [this](int h) {
        if (m_updating)
            return;
        if (m_lock->isChecked() && MLT.profile().width() > 0) {
            m_updating = true;
            int w = qRound(h * double(MLT.profile().width()) / MLT.profile().height());
            m_width->setValue(w + (w % 2));
            m_updating = false;
        }
        updateEstimate();
    });

    applyDefaults();
    loadProjectSettings();
}

void ExportDialog::applyDefaults()
{
    m_updating = true;
    QString base = QFileInfo(MAIN.fileName()).completeBaseName();
    if (base.isEmpty())
        base = QStringLiteral("GASNGEDIT");
    m_name->setText(base);
    QString dir = Settings.encodePath();
    if (dir.isEmpty() || !QDir(dir).exists())
        dir = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    m_folder->setText(QDir::toNativeSeparators(dir));
    QSettings prefs;
    m_format->setCurrentIndex(qMax(0, m_format->findData(prefs.value("gas/exp/format", "mp4"))));
    // Automatic: 1080p when the project is at least that large, otherwise the project size.
    const int wantedHeight = prefs.value("gas/exp/height", -2).toInt();
    int idx = m_resolution->findData(0);
    if (wantedHeight == -2) {
        if (MLT.profile().height() >= 1080)
            idx = m_resolution->findData(1080);
    } else if (m_resolution->findData(wantedHeight) >= 0) {
        idx = m_resolution->findData(wantedHeight);
    }
    m_resolution->setCurrentIndex(idx);
    m_fps->setCurrentIndex(qMax(0, m_fps->findData(prefs.value("gas/exp/fps", 0).toInt())));
    m_bitrate->setCurrentIndex(0);
    m_audio->setCurrentIndex(1);
    {
        const int i = m_speed->findData(prefs.value("gas/exp/speed", 1));
        if (i >= 0)
            m_speed->setCurrentIndex(i);
    }
    m_hardware->setChecked(prefs.value("gas/exp/hw", false).toBool()
                           && EncodeDock::gasHardwareAvailable());
    m_hardware->setEnabled(EncodeDock::gasHardwareAvailable());
    if (!m_hardware->isEnabled())
        m_hardware->setToolTip(T("No hardware encoder was detected on this computer."));
    m_parallel->setChecked(true);
    m_updating = false;
    onResolutionChanged();
    onFpsChanged();
    onBitrateChanged();
    onFormatChanged();
}


static QString projectKey()
{
    const QString file = MAIN.fileName();
    return QStringLiteral("gas/exp/proj/")
           + QString::fromLatin1(QCryptographicHash::hash(file.toUtf8(), QCryptographicHash::Md5)
                                     .toHex());
}

void ExportDialog::saveProjectSettings() const
{
    QVariantMap m;
    m["format"] = m_format->currentData();
    m["resolution"] = m_resolution->currentData();
    m["width"] = m_width->value();
    m["height"] = m_height->value();
    m["fps"] = m_fps->currentData();
    m["customFps"] = m_customFps->value();
    m["bitrate"] = m_bitrate->currentData();
    m["customBitrate"] = m_customBitrate->value();
    m["audio"] = m_audio->currentData();
    m["speed"] = m_speed->currentData();
    m["hardware"] = m_hardware->isChecked();
    m["parallel"] = m_parallel->isChecked();
    m["folder"] = m_folder->text();
    QSettings().setValue(projectKey(), m);
}

void ExportDialog::loadProjectSettings()
{
    const QVariantMap m = QSettings().value(projectKey()).toMap();
    if (m.isEmpty())
        return;
    auto pick = [](QComboBox *box, const QVariant &data) {
        const int i = box->findData(data);
        if (i >= 0)
            box->setCurrentIndex(i);
    };
    m_updating = true;
    pick(m_format, m["format"]);
    pick(m_resolution, m["resolution"]);
    pick(m_fps, m["fps"]);
    pick(m_bitrate, m["bitrate"]);
    pick(m_audio, m["audio"]);
    pick(m_speed, m["speed"]);
    m_customFps->setValue(m["customFps"].toDouble());
    m_customBitrate->setValue(m["customBitrate"].toInt());
    m_hardware->setChecked(m["hardware"].toBool() && EncodeDock::gasHardwareAvailable());
    m_parallel->setChecked(m["parallel"].toBool());
    const QString folder = m["folder"].toString();
    if (!folder.isEmpty() && QDir(folder).exists())
        m_folder->setText(folder);
    m_updating = false;
    onResolutionChanged();
    onFpsChanged();
    onFormatChanged();
    if (m_resolution->currentData().toInt() == -1) {
        m_updating = true;
        m_width->setValue(m["width"].toInt());
        m_height->setValue(m["height"].toInt());
        m_updating = false;
    }
    onBitrateChanged();
    updateEstimate();
}

// Sesuaikan bentuk proyek ("16:9", "9:16", "1:1") tanpa mengubah frame rate proyek.
// Mengembalikan false bila pengguna membatalkan.
bool ExportDialog::adaptProjectShape(const QString &shape)
{
    const auto parts = shape.split(':');
    if (parts.size() != 2 || parts[1].toInt() <= 0)
        return true;
    const double target = parts[0].toDouble() / parts[1].toDouble();
    const double current = MLT.profile().dar();
    if (qAbs(target - current) < 0.02)
        return true; // bentuknya sudah sama: cukup atur ukuran ekspor
    const double fps = MLT.profile().fps();
    QString name;
    bool exactFps = true;
    if (shape == QLatin1String("16:9")) {
        struct P { double fps; const char *suffix; };
        static const P list[] = {{23.976, "2398"}, {24, "24"}, {25, "25"}, {29.97, "2997"}, {30, "30"},
                                 {50, "50"}, {59.94, "5994"}, {60, "60"}};
        const char *best = "30";
        double bestDiff = 1e9;
        for (const auto &p : list) {
            if (qAbs(p.fps - fps) < bestDiff) {
                bestDiff = qAbs(p.fps - fps);
                best = p.suffix;
            }
        }
        exactFps = bestDiff < 0.05;
        name = QStringLiteral("atsc_1080p_") + QLatin1String(best);
    } else {
        // Profil tegak dan persegi hanya ada untuk 30 dan 60 fps.
        const bool sixty = fps > 45;
        const double want = sixty ? 60.0 : 30.0;
        exactFps = qAbs(fps - want) < 0.1 || qAbs(fps - (sixty ? 59.94 : 29.97)) < 0.1;
        name = (shape == QLatin1String("9:16") ? QStringLiteral("vertical_hd_") : QStringLiteral("square_1080p_"))
               + (sixty ? QStringLiteral("60") : QStringLiteral("30"));
    }
    const bool hasContent = MLT.producer() && MLT.producer()->is_valid() && MLT.producer()->get_length() > 1;
    if (!exactFps && hasContent) {
        const auto answer = QMessageBox::warning(
            this,
            T("Change video shape"),
            T("This shape needs a different project frame rate (%1 fps now). Changing it can make your clips shorter or longer. Continue?")
                .arg(fps, 0, 'f', 2),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No);
        if (answer != QMessageBox::Yes)
            return false;
    }
    MAIN.setProfile(name);
    return true;
}

void ExportDialog::resetDefaults()
{
    applyDefaults();
    showToast(T("Settings reset to default"));
}

void ExportDialog::projectSize(int height, int &w, int &h) const
{
    const int pw = MLT.profile().width();
    const int ph = MLT.profile().height();
    if (height <= 0 || ph <= 0) {
        w = pw;
        h = ph;
        return;
    }
    h = height;
    w = qRound(double(height) * pw / ph);
    w += w % 2;
    h += h % 2;
}

int ExportDialog::resolutionHeight() const
{
    return m_resolution->currentData().toInt();
}

void ExportDialog::onResolutionChanged()
{
    const int data = m_resolution->currentData().toInt();
    const bool custom = (data == -1);
    m_width->setEnabled(custom);
    m_height->setEnabled(custom);
    m_lock->setEnabled(custom);
    if (!custom) {
        int w, h;
        projectSize(data, w, h);
        m_updating = true;
        m_width->setValue(w);
        m_height->setValue(h);
        m_updating = false;
    }
    updateEstimate();
}

void ExportDialog::onFpsChanged()
{
    const int data = m_fps->currentData().toInt();
    m_customFps->setEnabled(data == -1);
    const double fps = (data == 0) ? MLT.profile().fps() : (data == -1 ? m_customFps->value() : data);
    if (fps > MLT.profile().fps() + 0.01) {
        m_fpsWarning->setText(
            T("The project is %1 fps. A higher value only duplicates frames and makes the file larger.")
                .arg(MLT.profile().fps(), 0, 'f', 2));
    } else {
        m_fpsWarning->clear();
    }
    m_fpsWarning->setVisible(!m_fpsWarning->text().isEmpty());
    updateEstimate();
}

int ExportDialog::recommendedKbps() const
{
    const double fps = (m_fps->currentData().toInt() == 0)
                           ? MLT.profile().fps()
                           : (m_fps->currentData().toInt() == -1 ? m_customFps->value()
                                                                 : m_fps->currentData().toInt());
    double kbps = m_width->value() * double(m_height->value()) * fps * 0.07 / 1000.0;
    if (m_format->currentData().toString() == "h265" || m_format->currentData().toString() == "webm")
        kbps *= 0.65;
    return qBound(500, int(std::lround(kbps / 100.0) * 100), 100000);
}

int ExportDialog::videoKbps() const
{
    switch (m_bitrate->currentData().toInt()) {
    case 1:
        return qMax(300, int(recommendedKbps() * 0.55));
    case 2:
        return int(recommendedKbps() * 1.6);
    case 3:
        return m_customBitrate->value();
    default:
        return recommendedKbps();
    }
}

void ExportDialog::onBitrateChanged()
{
    const bool custom = m_bitrate->currentData().toInt() == 3;
    m_customBitrate->setEnabled(custom);
    if (!custom) {
        m_customBitrate->blockSignals(true);
        m_customBitrate->setValue(videoKbps());
        m_customBitrate->blockSignals(false);
    }
    m_bitrateWarning->clear();
    if (custom) {
        const int rec = recommendedKbps();
        if (m_customBitrate->value() < rec / 3)
            m_bitrateWarning->setText(T("This bitrate is very low and the video may look blocky."));
        else if (m_customBitrate->value() > rec * 4)
            m_bitrateWarning->setText(T("This bitrate is very high. The file will be very large."));
    }
    m_bitrateWarning->setVisible(!m_bitrateWarning->text().isEmpty());
    updateEstimate();
}

void ExportDialog::onFormatChanged()
{
    const bool audioOnly = m_format->currentData().toString() == "mp3";
    m_resolution->setEnabled(!audioOnly);
    m_fps->setEnabled(!audioOnly);
    m_bitrate->setEnabled(!audioOnly);
    m_hardware->setEnabled(!audioOnly && EncodeDock::gasHardwareAvailable());
    onResolutionChanged();
    onFpsChanged();
    onBitrateChanged();
}

double ExportDialog::durationSeconds() const
{
    auto mt = MAIN.multitrack();
    if (!mt || MLT.profile().fps() <= 0)
        return 0;
    return mt->get_playtime() / MLT.profile().fps();
}

qint64 ExportDialog::estimatedBytes() const
{
    const bool audioOnly = m_format->currentData().toString() == "mp3";
    const double kbps = (audioOnly ? 0 : videoKbps()) + m_audio->currentData().toInt();
    return qint64(kbps * 1000.0 / 8.0 * durationSeconds());
}

void ExportDialog::updateEstimate()
{
    if (m_updating || !m_estimate)
        return;
    m_estimate->setText(
        T("Estimated size: about %1  •  Duration: %2")
            .arg(formatSize(estimatedBytes()), formatTime(qint64(durationSeconds() * 1000))));
}

QString ExportDialog::extension() const
{
    const QString f = m_format->currentData().toString();
    return f == "webm" ? "webm" : (f == "mp3" ? "mp3" : "mp4");
}

QString ExportDialog::fullPath() const
{
    return QDir(m_folder->text().trimmed()).filePath(m_name->text().trimmed() + "." + extension());
}

bool ExportDialog::validateName(QString &error) const
{
    const QString n = m_name->text().trimmed();
    if (n.isEmpty()) {
        error = T("Please enter a file name.");
        return false;
    }
    static const QString bad = QStringLiteral("\\/:*?\"<>|");
    for (auto c : n) {
        if (bad.contains(c)) {
            error = T("The file name cannot contain any of these characters: %1").arg(bad);
            return false;
        }
    }
    if (n.endsWith('.') || n.endsWith(' ')) {
        error = T("The file name cannot end with a dot or a space.");
        return false;
    }
    if (n.length() > 180) {
        error = T("The file name is too long.");
        return false;
    }
    return true;
}

void ExportDialog::setError(const QString &text)
{
    m_error->setText(text);
    m_error->setVisible(!text.isEmpty());
}

void ExportDialog::browse()
{
    const QString dir = QFileDialog::getExistingDirectory(this,
                                                          T("Choose a folder"),
                                                          m_folder->text(),
                                                          QFileDialog::ShowDirsOnly);
    if (!dir.isEmpty())
        m_folder->setText(QDir::toNativeSeparators(dir));
}

EncodeDock::GasExportOptions ExportDialog::options() const
{
    EncodeDock::GasExportOptions o;
    o.format = m_format->currentData().toString();
    o.width = m_width->value();
    o.height = m_height->value();
    const int f = m_fps->currentData().toInt();
    o.fps = f == 0 ? MLT.profile().fps() : (f == -1 ? m_customFps->value() : f);
    o.videoKbps = videoKbps();
    o.audioKbps = m_audio->currentData().toInt();
    o.hardware = m_hardware->isChecked();
    o.parallel = m_parallel->isChecked();
    o.speed = m_speed->currentData().toInt();
    return o;
}

void ExportDialog::reject()
{
    QDialog::reject();
}

void ExportDialog::tryAccept()
{
    QString error;
    if (!validateName(error)) {
        setError(error);
        m_name->setFocus();
        return;
    }
    if (durationSeconds() <= 0) {
        setError(T("The timeline is empty. Add a clip before exporting."));
        return;
    }
    if (m_width->value() < 64 || m_height->value() < 64) {
        setError(T("Resolution is too small."));
        return;
    }

    // Folder must exist (or be creatable) and be writable.
    const QString folder = m_folder->text().trimmed();
    QDir dir(folder);
    if (folder.isEmpty() || (!dir.exists() && !dir.mkpath("."))) {
        setError(T("The folder does not exist and could not be created."));
        return;
    }
    if (!QFileInfo(folder).isWritable()) {
        setError(T("You do not have permission to save in this folder. Choose another folder."));
        return;
    }

    // Hardware encoding requested but not available.
    if (m_hardware->isChecked() && !EncodeDock::gasHardwareAvailable()) {
        QMessageBox box(QMessageBox::Warning,
                        T("Hardware encoding unavailable"),
                        T("Hardware encoding is not available on this computer."),
                        QMessageBox::NoButton,
                        this);
        auto sw = box.addButton(T("Use software encoding"), QMessageBox::AcceptRole);
        box.addButton(T("Cancel"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() != sw)
            return;
        m_hardware->setChecked(false);
    }

    // File already exists.
    QString path = fullPath();
    if (QFileInfo::exists(path)) {
        QMessageBox box(QMessageBox::Question,
                        T("File already exists"),
                        T("A file named \"%1\" already exists in this folder.")
                            .arg(QFileInfo(path).fileName()),
                        QMessageBox::NoButton,
                        this);
        auto replace = box.addButton(T("Replace"), QMessageBox::DestructiveRole);
        auto rename = box.addButton(T("Rename"), QMessageBox::AcceptRole);
        box.addButton(T("Cancel"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() == rename) {
            const QString base = m_name->text().trimmed();
            for (int i = 1; i < 1000; ++i) {
                const QString candidate = QStringLiteral("%1 (%2)").arg(base).arg(i);
                if (!QFileInfo::exists(
                        QDir(folder).filePath(candidate + "." + extension()))) {
                    m_name->setText(candidate);
                    break;
                }
            }
            m_name->setFocus();
            m_name->selectAll();
            return;
        } else if (box.clickedButton() != replace) {
            return;
        }
        auto sure = QMessageBox::warning(this,
                                         T("Replace file"),
                                         T("The existing file will be permanently replaced. Continue?"),
                                         QMessageBox::Yes | QMessageBox::No,
                                         QMessageBox::No);
        if (sure != QMessageBox::Yes)
            return;
    }

    // Free disk space.
    const qint64 needed = estimatedBytes();
    const qint64 available = QStorageInfo(folder).bytesAvailable();
    if (available >= 0 && available < needed * 12 / 10 + 50 * 1024 * 1024) {
        QMessageBox box(QMessageBox::Critical,
                        T("Not enough storage"),
                        T("The export needs about %1 but only %2 is free in this folder.")
                            .arg(formatSize(needed), formatSize(available)),
                        QMessageBox::NoButton,
                        this);
        auto change = box.addButton(T("Change location"), QMessageBox::AcceptRole);
        box.addButton(T("Back"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() == change)
            browse();
        return;
    }

    // Isi timeline: kosong, atau semua track disembunyikan/dibisukan.
    {
        auto model = MAIN.timelineDock()->model();
        int clips = 0, visibleVideo = 0, audible = 0;
        for (int i = 0; i < model->trackList().size(); ++i) {
            const auto &track = model->trackList()[i];
            const QModelIndex idx = model->index(i);
            const bool hidden = model->data(idx, MultitrackModel::IsHiddenRole).toBool();
            const bool muted = model->data(idx, MultitrackModel::IsMuteRole).toBool();
            int count = 0;
            for (int clip = 0; clip < model->rowCount(idx); ++clip) {
                auto info = model->getClipInfo(i, clip);
                if (info && info->producer && !info->producer->is_blank())
                    ++count;
            }
            clips += count;
            if (track.type == VideoTrackType && !hidden)
                visibleVideo += count;
            if (!muted)
                audible += count;
        }
        if (clips == 0) {
            QMessageBox::warning(this,
                                 T("Nothing to export"),
                                 T("The timeline is empty. Add clips to the timeline before exporting."));
            return;
        }
        if (visibleVideo == 0 && audible == 0) {
            QMessageBox box(QMessageBox::Warning,
                            T("Nothing to export"),
                            T("All tracks are hidden or muted, so the exported video would be empty."),
                            QMessageBox::NoButton,
                            this);
            auto go = box.addButton(T("Export anyway"), QMessageBox::AcceptRole);
            box.addButton(T("Cancel"), QMessageBox::RejectRole);
            box.exec();
            if (box.clickedButton() != go)
                return;
        }
    }

    // Missing media.
    if (MAIN.encodeDock() && MAIN.encodeDock()->gasMissingFiles()) {
        QMessageBox box(QMessageBox::Warning,
                        T("Missing media"),
                        T("Some media files used in this project cannot be found. They will be "
                          "blank in the exported video."),
                        QMessageBox::NoButton,
                        this);
        auto go = box.addButton(T("Export anyway"), QMessageBox::AcceptRole);
        box.addButton(T("Cancel"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() != go)
            return;
    }

    // Start confirmation.
    QSettings s;
    if (!s.value("gas/exportConfirmOff", false).toBool()) {
        QMessageBox box(QMessageBox::Question,
                        T("Start export"),
                        T("Export \"%1\"?\nEstimated size: about %2.")
                            .arg(QFileInfo(path).fileName(), formatSize(needed)),
                        QMessageBox::Yes | QMessageBox::No,
                        this);
        auto cb = new QCheckBox(T("Don't show this again"), &box);
        box.setCheckBox(cb);
        if (box.exec() != QMessageBox::Yes)
            return;
        if (cb->isChecked())
            s.setValue("gas/exportConfirmOff", true);
    }

    Settings.setEncodePath(folder);
    saveProjectSettings();
    m_target = path;
    accept();
}

// ---------------------------------------------------------------------------
// Progress window
// ---------------------------------------------------------------------------

ProgressDialog::ProgressDialog(AbstractJob *job,
                               const QString &target,
                               const EncodeDock::GasExportOptions &options,
                               QWidget *parent)
    : QDialog(parent)
    , m_job(job)
    , m_target(target)
    , m_options(options)
{
    setWindowTitle(T("Exporting"));
    setModal(false);
    setMinimumWidth(460);
    auto l = new QVBoxLayout(this);
    l->setSpacing(10);
    auto title = new QLabel(QFileInfo(target).fileName(), this);
    title->setStyleSheet("font-size:15px;font-weight:600;");
    m_bar = new QProgressBar(this);
    m_bar->setRange(0, 100);
    m_bar->setTextVisible(false);
    m_percent = new QLabel("0%", this);
    m_percent->setStyleSheet(GasStyle::tint("font-size:22px;font-weight:700;color:#b98aef;"));
    m_elapsed = new QLabel(this);
    m_eta = new QLabel(this);
    m_info = new QLabel(this);
    m_info->setStyleSheet("color:#8e8e98;");
    m_status = new QLabel(T("Preparing…"), this);
    l->addWidget(title);
    l->addWidget(m_percent);
    l->addWidget(m_bar);
    l->addWidget(m_status);
    l->addWidget(m_elapsed);
    l->addWidget(m_eta);
    l->addWidget(m_info);
    auto row = new QHBoxLayout;
    m_minimize = new QPushButton(T("Minimize"), this);
    m_minimize->setToolTip(T("Keep exporting in the background"));
    m_cancel = new QPushButton(T("Cancel export"), this);
    row->addStretch(1);
    row->addWidget(m_minimize);
    row->addWidget(m_cancel);
    l->addLayout(row);

    if (options.format == "mp3") {
        m_info->setText(T("Audio only • %1 kbps").arg(options.audioKbps));
    } else {
        m_info->setText(T("%1×%2 • %3 fps")
                            .arg(options.width)
                            .arg(options.height)
                            .arg(options.fps, 0, 'f', 2));
    }

    connect(m_minimize, &QPushButton::clicked, this, [this] {
        hide();
        showToast(T("Export continues in the background."));
    });
    connect(m_cancel, &QPushButton::clicked, this, &ProgressDialog::cancelExport);
    if (m_job) {
        connect(m_job, &AbstractJob::progressUpdated, this, &ProgressDialog::onProgress);
        connect(m_job, &AbstractJob::finished, this, &ProgressDialog::onFinished);
    }
    m_timer.start();
    m_tick = new QTimer(this);
    connect(m_tick, &QTimer::timeout, this, &ProgressDialog::tick);
    m_tick->start(500);
    tick();
}

void ProgressDialog::tick()
{
    m_elapsed->setText(T("Elapsed: %1").arg(formatTime(m_timer.elapsed())));
    if (m_job && m_lastPercent > 0) {
        m_eta->setText(T("Remaining: %1").arg(m_job->estimateRemaining(m_lastPercent).toString()));
    } else {
        m_eta->setText(T("Remaining: calculating…"));
    }
}

void ProgressDialog::onProgress(QStandardItem *, int percent)
{
    m_lastPercent = percent;
    m_bar->setValue(percent);
    m_percent->setText(QStringLiteral("%1%").arg(percent));
    m_status->setText(percent < 100 ? T("Rendering video…") : T("Finishing…"));
}

QString ProgressDialog::failureReason(QString &details) const
{
    const QString log = m_job ? m_job->log() : QString();
    const QStringList lines = log.split('\n');
    details = lines.mid(qMax(0, lines.size() - 30)).join('\n');
    const QString lower = log.toLower();
    if (lower.contains("no space left") || lower.contains("not enough space"))
        return T("The disk is full. Free up some space and try again.");
    if (lower.contains("permission denied") || lower.contains("access is denied"))
        return T("GAS NGEDIT is not allowed to write to this location. Choose another folder.");
    if (lower.contains("no such file") || lower.contains("could not open"))
        return T("A media file could not be found or opened.");
    if (lower.contains("encoder") && (lower.contains("not found") || lower.contains("unknown")))
        return T("The selected encoder is not available. Try software encoding or another format.");
    return T("The export stopped because of an unexpected error.");
}

void ProgressDialog::onFinished(AbstractJob *, bool success, QString)
{
    m_running = false;
    m_tick->stop();
    if (m_canceled) {
        deleteLater();
        return;
    }
    hide();
    if (success && QFileInfo::exists(m_target))
        showCompleted();
    else
        showFailed();
    deleteLater();
}

void ProgressDialog::showCompleted()
{
    QMessageBox box(QMessageBox::Information,
                    T("Export complete"),
                    T("Your video was exported to:\n%1").arg(QDir::toNativeSeparators(m_target)),
                    QMessageBox::NoButton,
                    &MAIN);
    auto openFile = box.addButton(T("Open file"), QMessageBox::AcceptRole);
    auto openFolder = box.addButton(T("Open folder"), QMessageBox::ActionRole);
    auto again = box.addButton(T("Export again"), QMessageBox::ActionRole);
    box.addButton(T("Back to editor"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() == openFile)
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_target));
    else if (box.clickedButton() == openFolder)
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_target).absolutePath()));
    else if (box.clickedButton() == again)
        QTimer::singleShot(0, [] { showExport(); });
}

void ProgressDialog::showFailed()
{
    QString details;
    const QString reason = failureReason(details);
    QMessageBox box(QMessageBox::Critical,
                    T("Export failed"),
                    reason,
                    QMessageBox::NoButton,
                    &MAIN);
    box.setDetailedText(details);
    auto retry = box.addButton(T("Try again"), QMessageBox::AcceptRole);
    auto settings = box.addButton(T("Back to export settings"), QMessageBox::ActionRole);
    box.addButton(T("Back to editor"), QMessageBox::RejectRole);
    box.exec();
    QFile::remove(m_target); // Remove the partial file.
    if (box.clickedButton() == retry || box.clickedButton() == settings)
        QTimer::singleShot(0, [] { showExport(); });
}

bool ProgressDialog::confirmCancel()
{
    return QMessageBox::question(this,
                                 T("Cancel export"),
                                 T("Stop exporting? The unfinished file will be deleted."),
                                 QMessageBox::Yes | QMessageBox::No,
                                 QMessageBox::No)
           == QMessageBox::Yes;
}

void ProgressDialog::cancelExport()
{
    if (!m_running || !confirmCancel())
        return;
    m_canceled = true;
    m_running = false;
    if (m_job)
        m_job->stop();
    QTimer::singleShot(1500, [target = m_target] { QFile::remove(target); });
    hide();
    showToast(T("Export canceled."));
}

void ProgressDialog::reject()
{
    close();
}

void ProgressDialog::closeEvent(QCloseEvent *event)
{
    if (!m_running) {
        event->accept();
        return;
    }
    QMessageBox box(QMessageBox::Question,
                    T("Export in progress"),
                    T("An export is still running. What do you want to do?"),
                    QMessageBox::NoButton,
                    this);
    auto keep = box.addButton(T("Keep exporting in background"), QMessageBox::AcceptRole);
    auto cancel = box.addButton(T("Cancel export"), QMessageBox::DestructiveRole);
    box.addButton(T("Go back"), QMessageBox::RejectRole);
    box.exec();
    event->ignore();
    if (box.clickedButton() == keep) {
        hide();
        showToast(T("Export continues in the background."));
    } else if (box.clickedButton() == cancel) {
        m_canceled = true;
        m_running = false;
        if (m_job)
            m_job->stop();
        QTimer::singleShot(1500, [target = m_target] { QFile::remove(target); });
        hide();
        showToast(T("Export canceled."));
    }
}

// ---------------------------------------------------------------------------
// Entry points
// ---------------------------------------------------------------------------

bool isExporting()
{
    return s_progress && s_progress->isRunning();
}

void showExport()
{
    if (isExporting()) {
        s_progress->show();
        s_progress->raise();
        s_progress->activateWindow();
        return;
    }
    if (!MLT.producer() || !MAIN.multitrack() || MAIN.multitrack()->get_playtime() <= 0) {
        QMessageBox::information(&MAIN,
                                 T("Export"),
                                 T("The timeline is empty. Add a clip before exporting."));
        return;
    }
    ExportDialog dialog(&MAIN);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const auto options = dialog.options();
    auto job = MAIN.encodeDock()->gasExport(dialog.target(), options);
    if (!job) {
        QMessageBox::critical(&MAIN,
                              T("Export failed"),
                              T("The export could not be started."));
        return;
    }
    s_progress = new ProgressDialog(job, dialog.target(), options, &MAIN);
    s_progress->show();
    // The job queue panel is not needed; progress is shown in our own window.
    auto hideJobs = []() {
        for (auto dock : MAIN.findChildren<QDockWidget *>()) {
            if (QByteArray(dock->metaObject()->className()) == "JobsDock")
                dock->hide();
        }
    };
    QTimer::singleShot(0, &MAIN, hideJobs);
    QTimer::singleShot(800, &MAIN, hideJobs);
}

} // namespace Gas
