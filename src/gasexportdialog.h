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

#ifndef GASEXPORTDIALOG_H
#define GASEXPORTDIALOG_H

#include "docks/encodedock.h"

#include <QDialog>
#include <QElapsedTimer>
#include <QPointer>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QDoubleSpinBox;
class QTimer;
class AbstractJob;

namespace Gas {

// Small notification shown at the top right of the main window.
void showToast(const QString &text, bool isError = false);

class ExportDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ExportDialog(QWidget *parent = nullptr);

    QString target() const { return m_target; }
    EncodeDock::GasExportOptions options() const;

protected:
    void reject() override;

private slots:
    void onResolutionChanged();
    void onFpsChanged();
    void onBitrateChanged();
    void onFormatChanged();
    void updateEstimate();
    void resetDefaults();
    bool adaptProjectShape(const QString &shape);
    void browse();
    void tryAccept();

private:
    int resolutionHeight() const;
    void projectSize(int height, int &w, int &h) const;
    int recommendedKbps() const;
    int videoKbps() const;
    double durationSeconds() const;
    qint64 estimatedBytes() const;
    QString extension() const;
    QString fullPath() const;
    bool validateName(QString &error) const;
    void setError(const QString &text);
    void applyDefaults();
    void saveProjectSettings() const;
    void loadProjectSettings();

    QLineEdit *m_name;
    QLineEdit *m_folder;
    QComboBox *m_format;
    QComboBox *m_resolution;
    QSpinBox *m_width;
    QSpinBox *m_height;
    QCheckBox *m_lock;
    QComboBox *m_fps;
    QDoubleSpinBox *m_customFps;
    QLabel *m_fpsWarning;
    QComboBox *m_bitrate;
    QSpinBox *m_customBitrate;
    QLabel *m_bitrateWarning;
    QComboBox *m_audio;
    QComboBox *m_speed;
    QCheckBox *m_hardware;
    QCheckBox *m_parallel;
    QLabel *m_estimate;
    QLabel *m_error;
    QPushButton *m_start;
    QString m_target;
    bool m_updating{false};
};

class ProgressDialog : public QDialog
{
    Q_OBJECT
public:
    ProgressDialog(AbstractJob *job,
                   const QString &target,
                   const EncodeDock::GasExportOptions &options,
                   QWidget *parent = nullptr);
    bool isRunning() const { return m_running; }

protected:
    void closeEvent(QCloseEvent *event) override;
    void reject() override;

private slots:
    void onProgress(QStandardItem *item, int percent);
    void onFinished(AbstractJob *job, bool success, QString failureTime);
    void tick();
    void cancelExport();

private:
    bool confirmCancel();
    void showCompleted();
    void showFailed();
    QString failureReason(QString &details) const;

    QPointer<AbstractJob> m_job;
    QString m_target;
    EncodeDock::GasExportOptions m_options;
    QProgressBar *m_bar;
    QLabel *m_percent;
    QLabel *m_elapsed;
    QLabel *m_eta;
    QLabel *m_info;
    QLabel *m_status;
    QPushButton *m_minimize;
    QPushButton *m_cancel;
    QElapsedTimer m_timer;
    QTimer *m_tick;
    int m_lastPercent{0};
    bool m_running{true};
    bool m_canceled{false};
};

// Entry point used by the top bar Export button: opens the export form, or
// brings the progress window forward when an export is already running.
void showExport();
bool isExporting();

} // namespace Gas

#endif // GASEXPORTDIALOG_H
