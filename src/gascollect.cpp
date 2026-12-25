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

#include "gascollect.h"

#include "gastr.h"
#include "docks/timelinedock.h"
#include "mainwindow.h"
#include "models/multitrackmodel.h"
#include "mltcontroller.h"
#include "shotcut_mlt_properties.h"

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTemporaryFile>
#include <QUrl>

namespace Gas {

namespace {

QString xmlUnescape(QString s)
{
    s.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    s.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    s.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    s.replace(QStringLiteral("&apos;"), QStringLiteral("'"));
    s.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return s;
}

QString xmlEscape(QString s)
{
    s.replace(QStringLiteral("&"), QStringLiteral("&amp;"));
    s.replace(QStringLiteral("<"), QStringLiteral("&lt;"));
    s.replace(QStringLiteral(">"), QStringLiteral("&gt;"));
    s.replace(QStringLiteral("\""), QStringLiteral("&quot;"));
    return s;
}

// Mengembalikan path kanonik jika `value` adalah berkas yang ada (path absolut), jika bukan string kosong.
QString existingFile(const QString &value)
{
    if (value.isEmpty() || value.size() > 1024 || value.contains('\n') || value.contains('<'))
        return {};
    const QFileInfo info(QDir::fromNativeSeparators(value));
    if (!info.isAbsolute() || !info.isFile())
        return {};
    return info.canonicalFilePath();
}

QString safeName(QString name)
{
    static const QRegularExpression bad(QStringLiteral("[\\\\/:*?\"<>|]"));
    name.replace(bad, QStringLiteral("_"));
    name = name.trimmed();
    return name.isEmpty() ? QStringLiteral("Proyek") : name;
}

// Salin satu berkas per potongan supaya dialog progres tetap bergerak dan bisa dibatalkan.
bool copyChunked(const QString &from,
                 const QString &to,
                 QProgressDialog &progress,
                 qint64 &doneKb,
                 bool &cancelled)
{
    QFile in(from);
    if (!in.open(QIODevice::ReadOnly))
        return false;
    QFile out(to);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    QByteArray buffer(4 * 1024 * 1024, Qt::Uninitialized);
    qint64 pending = 0;
    while (!in.atEnd()) {
        const qint64 n = in.read(buffer.data(), buffer.size());
        if (n < 0)
            return false;
        if (out.write(buffer.constData(), n) != n)
            return false;
        pending += n;
        if (pending >= 1024 * 1024) {
            doneKb += pending / 1024;
            pending %= 1024;
            progress.setValue(int(qMin<qint64>(doneKb, progress.maximum())));
            QCoreApplication::processEvents();
            if (progress.wasCanceled()) {
                cancelled = true;
                return false;
            }
        }
    }
    doneKb += pending / 1024;
    out.close();
    return true;
}

} // namespace

QStringList resolveLibraryPaths(const QStringList &paths, const QString &projectFile)
{
    if (projectFile.isEmpty())
        return paths;
    const QDir base(QFileInfo(projectFile).absolutePath());
    QStringList result;
    for (const QString &path : paths) {
        const QString clean = QDir::fromNativeSeparators(path);
        result << (QFileInfo(clean).isRelative() ? QDir::cleanPath(base.filePath(clean)) : path);
    }
    return result;
}

void collectProject(QWidget *parent)
{
    if (MAIN.timelineDock()->model()->rowCount() == 0) {
        QMessageBox::information(parent,
                                 T("Collect project"),
                                 T("The project is empty. Add media to the timeline first."));
        return;
    }

    // 1. Simpan salinan XML dengan path absolut ke berkas sementara.
    QTemporaryFile temp(QDir::temp().filePath(QStringLiteral("gasngedit-collect-XXXXXX.mlt")));
    if (!temp.open()) {
        QMessageBox::warning(parent, T("Collect project"), T("Could not create a temporary file."));
        return;
    }
    const QString tempPath = temp.fileName();
    temp.close();
    if (!MAIN.saveXML(tempPath, false)) {
        QMessageBox::warning(parent, T("Collect project"), T("Could not read the project."));
        return;
    }
    QFile xmlFile(tempPath);
    if (!xmlFile.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(parent, T("Collect project"), T("Could not read the project."));
        return;
    }
    QString xml = QString::fromUtf8(xmlFile.readAll());
    xmlFile.close();

    // 2. Kumpulkan semua berkas yang dipakai: properti proyek + isi pustaka.
    static const QRegularExpression propertyRe(
        QStringLiteral("<property name=\"([^\"]*)\">([^<]*)</property>"));
    static const QString libraryName = QStringLiteral(kGasLibraryProperty);
    QStringList files; // kanonik, unik, urutan kemunculan
    QHash<QString, bool> seen;
    auto addFile = [&](const QString &canonical) {
        if (!canonical.isEmpty() && !seen.contains(canonical)) {
            seen.insert(canonical, true);
            files << canonical;
        }
    };
    int skippedSequences = 0;
    for (auto it = propertyRe.globalMatch(xml); it.hasNext();) {
        const auto m = it.next();
        const QString name = m.captured(1);
        const QString value = xmlUnescape(m.captured(2));
        if (name == libraryName) {
            for (const QString &line : value.split('\n', Qt::SkipEmptyParts))
                addFile(existingFile(line));
        } else if (name == QStringLiteral("resource") && value.contains(QRegularExpression(QStringLiteral("%0?\\d*d")))
                   && QFileInfo(QDir::fromNativeSeparators(value)).isAbsolute()) {
            ++skippedSequences; // urutan gambar: tidak disalin
        } else {
            addFile(existingFile(value));
        }
    }
    if (files.isEmpty()) {
        QMessageBox::information(parent,
                                 T("Collect project"),
                                 T("This project has no media files to collect."));
        return;
    }
    qint64 totalBytes = 0;
    for (const QString &f : files)
        totalBytes += QFileInfo(f).size();

    // 3. Pilih folder tujuan dan periksa ruang disk.
    const QString startDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString parentDir = QFileDialog::getExistingDirectory(parent,
                                                                T("Choose where to put the collected project"),
                                                                startDir);
    if (parentDir.isEmpty())
        return;
    const QString baseName = safeName(QFileInfo(MAIN.fileName()).completeBaseName().isEmpty()
                                          ? T("Untitled")
                                          : QFileInfo(MAIN.fileName()).completeBaseName());
    QString folderName = baseName + QStringLiteral(" - ") + T("collected");
    QDir parentQDir(parentDir);
    for (int n = 2; parentQDir.exists(folderName); ++n)
        folderName = baseName + QStringLiteral(" - ") + T("collected") + QStringLiteral(" (%1)").arg(n);
    const QString destDir = parentQDir.filePath(folderName);

    const QLocale loc;
    const qint64 free = QStorageInfo(parentDir).bytesAvailable();
    if (free >= 0 && free < totalBytes + 64LL * 1024 * 1024) {
        QMessageBox::warning(parent,
                             T("Collect project"),
                             T("Not enough free disk space.\nNeeded: %1\nFree: %2")
                                 .arg(loc.formattedDataSize(totalBytes + 64LL * 1024 * 1024), loc.formattedDataSize(free)));
        return;
    }
    const auto answer = QMessageBox::question(
        parent,
        T("Collect project"),
        T("Copy %1 files (%2) to this folder?\n\n%3")
            .arg(files.size())
            .arg(loc.formattedDataSize(totalBytes))
            .arg(QDir::toNativeSeparators(destDir)),
        QMessageBox::Ok | QMessageBox::Cancel,
        QMessageBox::Ok);
    if (answer != QMessageBox::Ok)
        return;

    // 4. Salin berkas dengan progres dan tombol batal.
    const QString mediaDir = QDir(destDir).filePath(QStringLiteral("media"));
    if (!QDir().mkpath(mediaDir)) {
        QMessageBox::warning(parent, T("Collect project"), T("Could not create the destination folder."));
        return;
    }
    QProgressDialog progress(T("Copying files..."), T("Cancel"), 0, int(qMax<qint64>(1, totalBytes / 1024)), parent);
    progress.setWindowTitle(T("Collect project"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setValue(0);

    QHash<QString, QString> mapping; // kanonik -> "media/nama"
    QHash<QString, bool> usedNames;
    qint64 doneKb = 0;
    bool cancelled = false;
    bool failed = false;
    QString failedFile;
    for (const QString &source : files) {
        const QFileInfo info(source);
        QString name = info.fileName();
        for (int n = 2; usedNames.contains(name.toLower()); ++n)
            name = info.completeBaseName() + QStringLiteral(" (%1)").arg(n)
                   + (info.suffix().isEmpty() ? QString() : QStringLiteral(".") + info.suffix());
        usedNames.insert(name.toLower(), true);
        progress.setLabelText(T("Copying files...") + QStringLiteral("\n") + info.fileName());
        if (!copyChunked(source, QDir(mediaDir).filePath(name), progress, doneKb, cancelled)) {
            failed = !cancelled;
            failedFile = source;
            break;
        }
        mapping.insert(source, QStringLiteral("media/") + name);
    }
    progress.close();
    if (cancelled || failed) {
        QDir(destDir).removeRecursively();
        if (failed)
            QMessageBox::warning(parent,
                                 T("Collect project"),
                                 T("Could not copy this file. The folder was removed.\n%1")
                                     .arg(QDir::toNativeSeparators(failedFile)));
        else
            MAIN.showStatusMessage(T("Collecting was cancelled."));
        return;
    }

    // 5. Tulis ulang path menjadi relatif.
    QString out;
    out.reserve(xml.size());
    int last = 0;
    for (auto it = propertyRe.globalMatch(xml); it.hasNext();) {
        const auto m = it.next();
        const QString name = m.captured(1);
        const QString value = xmlUnescape(m.captured(2));
        QString replaced;
        if (name == libraryName) {
            QStringList lines;
            for (const QString &line : value.split('\n', Qt::SkipEmptyParts)) {
                const QString key = existingFile(line);
                lines << (mapping.contains(key) ? mapping.value(key) : line);
            }
            replaced = lines.join('\n');
        } else {
            const QString key = existingFile(value);
            if (!key.isEmpty() && mapping.contains(key))
                replaced = mapping.value(key);
        }
        if (replaced.isEmpty())
            continue;
        out += xml.mid(last, m.capturedStart() - last);
        out += QStringLiteral("<property name=\"") + name + QStringLiteral("\">") + xmlEscape(replaced)
               + QStringLiteral("</property>");
        last = m.capturedEnd();
    }
    out += xml.mid(last);
    // Tanpa atribut root, MLT membaca path relatif terhadap folder berkas proyek.
    static const QRegularExpression rootRe(QStringLiteral("(<mlt[^>]*?)\\s+root=\"[^\"]*\""));
    out.replace(rootRe, QStringLiteral("\\1"));

    const QString projectPath = QDir(destDir).filePath(baseName + QStringLiteral(".mlt"));
    QSaveFile save(projectPath);
    if (!save.open(QIODevice::WriteOnly) || save.write(out.toUtf8()) < 0 || !save.commit()) {
        QMessageBox::warning(parent, T("Collect project"), T("Could not write the project file."));
        return;
    }

    // 6. Selesai.
    QString text = T("Collected %1 files (%2).\nYou can move this folder to another computer and open the project there.\n\n%3")
                       .arg(files.size())
                       .arg(loc.formattedDataSize(totalBytes))
                       .arg(QDir::toNativeSeparators(destDir));
    if (skippedSequences > 0)
        text += QStringLiteral("\n\n")
                + T("%1 image sequences were not copied and still point to their original folder.")
                      .arg(skippedSequences);
    QMessageBox box(QMessageBox::Information, T("Collect project"), text, QMessageBox::Ok, parent);
    auto openButton = box.addButton(T("Open folder"), QMessageBox::ActionRole);
    box.exec();
    if (box.clickedButton() == static_cast<QAbstractButton *>(openButton))
        QDesktopServices::openUrl(QUrl::fromLocalFile(destDir));
}

} // namespace Gas
