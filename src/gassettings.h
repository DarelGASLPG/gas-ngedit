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

#ifndef GASSETTINGS_H
#define GASSETTINGS_H

#include <QDialog>
#include <QImage>
#include <QList>

class QAction;
class QListWidget;
class QStackedWidget;

namespace Gas {

class SettingsDialog : public QDialog
{
    Q_OBJECT
public:
    SettingsDialog(const QList<QAction *> &previewActions,
                   const QList<QAction *> &languageActions,
                   QAction *shortcutsAction,
                   QWidget *parent = nullptr);

private:
    QWidget *generalPage();
    QWidget *appearancePage();
    QWidget *exportDefaultsPage();
    QWidget *performancePage();
    QWidget *cachePage();
    QWidget *audioPage();
    QWidget *editingPage();
    QWidget *foldersPage();
    QWidget *previewPage();
    QWidget *timelinePage();
    QWidget *shortcutsPage();
    QWidget *proxyPage();
    QWidget *advancedPage();
    void addPage(const QString &title, QWidget *page);

    QList<QAction *> m_previewActions;
    QList<QAction *> m_languageActions;
    QAction *m_shortcutsAction;
    QListWidget *m_categories;
    QStackedWidget *m_pages;
};

QString projectThumbnailPath(const QString &project);
void saveProjectThumbnail(const QImage &frame, const QString &project);

// Layar awal: halaman penuh di dalam jendela utama (bukan jendela terpisah).
class StartScreen : public QWidget
{
    Q_OBJECT
public:
    explicit StartScreen(QWidget *parent = nullptr);
    static bool shouldShow();
    void accept();
    // Menempel tepat di atas area klien jendela utama.
    void syncGeometry();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

signals:
    void closed();
    void newProject();
    void newProjectWithProfile(const QString &profile);
    void openFile();
    void openRecent(const QString &path);
    void openSettings();
};

} // namespace Gas

#endif // GASSETTINGS_H
