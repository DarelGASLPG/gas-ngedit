// Fitur tambahan GAS NGEDIT (disertakan dari mainwindow.cpp).

// Ganti klip (atau tambah di akhir bila clip < 0) dengan potongan; satu langkah undo utuh.
class GasCutCommand : public QUndoCommand
{
public:
    GasCutCommand(MultitrackModel &model, int track, int clip, int position, const QString &xml)
        : QUndoCommand(QCoreApplication::translate("MainWindow", "Cut Silence"))
        , m_model(model)
        , m_track(track)
        , m_clip(clip)
        , m_position(position)
        , m_xml(xml)
    {}
    void redo() override
    {
        m_helper.reset(new UndoHelper(m_model));
        m_helper->setHints(UndoHelper::RestoreTracks);
        m_helper->recordBeforeState();
        Mlt::Producer producer(MLT.profile(), "xml-string", m_xml.toUtf8().constData());
        if (producer.is_valid() && producer.type() == mlt_service_playlist_type) {
            int position = m_position;
            if (m_clip >= 0) {
                m_model.removeClip(m_track, m_clip, false);
            } else {
                std::unique_ptr<Mlt::Producer> track(
                    m_model.tractor()->track(m_model.trackList()[m_track].mlt_index));
                position = m_model.rowCount(m_model.index(m_track)) ? track->get_playtime() : 0;
            }
            Mlt::Playlist playlist(producer);
            for (int i = playlist.count() - 1; i >= 0; --i) {
                std::unique_ptr<Mlt::ClipInfo> info(playlist.clip_info(i));
                Mlt::Producer piece(info->producer);
                piece.set_in_and_out(info->frame_in, info->frame_out);
                m_model.insertClip(m_track, piece, position, false, false, i == 0);
            }
        }
        m_helper->recordAfterState();
    }
    void undo() override { m_helper->undoChanges(); }

private:
    MultitrackModel &m_model;
    int m_track, m_clip, m_position;
    QString m_xml;
    std::unique_ptr<UndoHelper> m_helper;
};

// Cari bagian bisu pada rentang frame [in, out] lalu kirim XML potongan yang bersuara.
void MainWindow::findSilence(Mlt::Producer source,
                             int in,
                             int out,
                             std::function<void(const QString &)> done)
{
    const auto file = QString::fromUtf8(source.get("resource"));
    const double fps = MLT.profile().fps();
    const double total = (out - in + 1) / fps;
    const QDir appDir(qApp->applicationDirPath());
    QString ffmpeg = appDir.filePath("ffmpeg");
    if (!QFileInfo::exists(ffmpeg) && !QFileInfo::exists(ffmpeg + ".exe"))
        ffmpeg = "ffmpeg";
    bool ok = false;
    const int strength = QInputDialog::getInt(this,
                                              tr("Cut Silence"),
                                              tr("Strength (1 = gentle, 10 = no silence left)"),
                                              QSettings().value("silence/strength", 5).toInt(),
                                              1,
                                              10,
                                              1,
                                              &ok);
    if (!ok)
        return;
    QSettings().setValue("silence/strength", strength);
    auto process = new QProcess(this);
    showStatusMessage(tr("Looking for silence..."));
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            showStatusMessage(tr("FFmpeg failed to start"));
            process->deleteLater();
        }
    });
    connect(process,
            &QProcess::finished,
            this,
            [this, process, source, in, out, fps, total, done, strength](int code) mutable {
                process->deleteLater();
                const auto log = QString::fromUtf8(process->readAllStandardError());
                if (code != 0) {
                    showStatusMessage(tr("This file has no readable audio"));
                    return;
                }
                const double pad = 0.35 - strength * 0.03; // sisakan sedikit agar kata tidak terpotong
                Mlt::Playlist playlist(MLT.profile());
                bool removed = false;
                auto keep = [&](double from, double to) {
                    const int a = in + qRound(from * fps);
                    const int b = qMin(in + qRound(to * fps) - 1, out);
                    if (b - a >= 2)
                        playlist.append(source, a, b);
                };
                double start = 0.0;
                QRegularExpression marks("silence_(start|end): (-?[\\d.]+)");
                for (auto it = marks.globalMatch(log); it.hasNext();) {
                    const auto m = it.next();
                    const double t = m.captured(2).toDouble();
                    if (m.captured(1) == "start") {
                        removed = true;
                        if (t - start > 0.05)
                            keep(start, t + pad);
                        start = total; // diganti saat silence_end ditemukan
                    } else {
                        start = qMax(0.0, t - pad);
                    }
                }
                if (total - start > 0.2)
                    keep(start, total);
                if (!removed)
                    showStatusMessage(tr("No silence found"));
                else if (!playlist.count())
                    showStatusMessage(tr("The whole file is silent"));
                else {
                    done(MLT.XML(&playlist));
                    showStatusMessage(tr("Silence removed"));
                }
            });
    process->start(ffmpeg,
                   {"-nostdin", "-hide_banner", "-nostats",
                    "-ss", QString::number(in / fps, 'f', 3),
                    "-t", QString::number(total, 'f', 3),
                    "-i", file, "-vn", "-af", QString("silencedetect=noise=%1dB:d=%2")
                        .arg(-45 + strength * 2.5)
                        .arg(1.5 - strength * 0.13),
                    "-f", "null", "-"});
}

// Tombol bilah atas: pilih berkas, potongannya ditambahkan ke timeline.
void MainWindow::autoCutSilence()
{
    const auto file = QFileDialog::getOpenFileName(this, tr("Auto Cut Silence"), Settings.openPath());
    if (file.isEmpty())
        return;
    Mlt::Producer source(MLT.profile(), file.toUtf8().constData());
    if (!source.is_valid())
        return;
    findSilence(source, 0, source.get_length() - 1, [this](const QString &xml) {
        if (m_timelineDock->model()->trackList().isEmpty())
            m_timelineDock->addVideoTrack();
        undoStack()->push(new GasCutCommand(*m_timelineDock->model(), 0, -1, 0, xml));
        m_timelineDock->show();
    });
}

// Klik kanan klip: ganti klip itu dengan potongan yang bersuara (sekali undo).
void MainWindow::cutSilenceInSelection()
{
    // Pakai klip terpilih; bila tidak ada, klip di bawah garis putar.
    const auto selected = m_timelineDock->selection();
    const int track = selected.isEmpty() ? m_timelineDock->currentTrack() : selected.first().y();
    if (track < 0 || track >= m_timelineDock->model()->trackList().size())
        return;
    const int clip = selected.isEmpty() ? m_timelineDock->model()->clipIndex(track,
                                                                             m_timelineDock->position())
                                        : selected.first().x();
    auto info = m_timelineDock->model()->getClipInfo(track, clip);
    const QString service = info && info->producer
                                ? QString::fromLatin1(info->producer->get("mlt_service"))
                                : QString();
    if (!service.startsWith("avformat")) {
        showStatusMessage(tr("Select a normal video or audio clip"));
        return;
    }
    const int position = info->start;
    const QString before = QString::fromUtf8(info->producer->get("resource"));
    const int in = info->frame_in;
    const int out = info->frame_out;
    findSilence(Mlt::Producer(info->producer), in, out, [=, this](const QString &xml) {
        // Batalkan bila timeline berubah selama analisis.
        auto now = m_timelineDock->model()->getClipInfo(track, clip);
        if (!now || !now->producer || now->start != position || now->frame_in != in
            || now->frame_out != out
            || QString::fromUtf8(now->producer->get("resource")) != before)
            return;
        m_timelineDock->setSelection();
        auto model = m_timelineDock->model();
        undoStack()->push(new GasCutCommand(*model, track, clip, position, xml));
    });
}

void MainWindow::removeEmptyTracks()
{
    auto stack = undoStack();
    if (!stack->count() || stack->index() != stack->count())
        return;
    // A track the user just added stays, even though it is still empty.
    const auto last = stack->command(stack->count() - 1);
    if (dynamic_cast<const Timeline::AddTrackCommand *>(last))
        return;
    for (int c = 0; c < last->childCount(); ++c) {
        if (dynamic_cast<const Timeline::AddTrackCommand *>(last->child(c)))
            return;
    }
    auto model = m_timelineDock->model();
    for (int i = 0; i < model->trackList().size(); ++i) {
        const auto &track = model->trackList()[i];
        bool used = false;
        for (int clip = 0; clip < model->rowCount(model->index(i)); ++clip) {
            auto info = model->getClipInfo(i, clip);
            used = used || (info && info->producer && !info->producer->is_blank());
        }
        if (used)
            continue;
        int videos = 0;
        for (const auto &other : model->trackList())
            videos += other.type == VideoTrackType;
        if (track.type == VideoTrackType && videos < 2)
            continue;
        stack->push(new Gas::AutoRemoveTrackCommand(*model, i));
        return; // trek berikutnya ditangani pada sinyal selanjutnya
    }
}

// Ukuran, posisi, dan rotasi: tambahkan filter lalu atur dengan gagang di pratinjau.
void MainWindow::addTransform()
{
    addClipFilter("affineSizePosition", false);
}

void MainWindow::addClipFilter(const QString &id, bool audioAllowed)
{
    static bool pending = false;
    if (pending)
        return;
    pending = true;
    // Ukuran/rotasi hanya untuk video: bila trek aktif audio, pindah ke trek video pertama.
    const auto &tracks = m_timelineDock->model()->trackList();
    const int current = m_timelineDock->currentTrack();
    if (!audioAllowed && current >= 0 && current < tracks.size() && tracks[current].type == AudioTrackType)
        m_timelineDock->setCurrentTrack(0);
    m_timelineDock->selectClipUnderPlayhead();
    m_filtersDock->show();
    m_filtersDock->raise();
    QTimer::singleShot(300, this, [this, id]() {
        auto meta = m_filterController->metadata(id);
        pending = false;
        if (!meta || !MLT.producer())
            return;
        auto model = m_filterController->attachedModel();
        for (int i = 0; i < model->rowCount(); ++i) {
            if (model->getMetadata(i) == meta) {
                m_filterController->setCurrentFilter(i);
                return;
            }
        }
        model->add(meta);
    });
}

// Discord Rich Presence lewat pipa lokal Discord. Butuh Application ID milik pengguna.
void MainWindow::startDiscord()
{
    auto socket = new QLocalSocket(this);
    auto retry = new QTimer(this);
    const qint64 since = QDateTime::currentSecsSinceEpoch();
    auto send = [socket](qint32 op, const QJsonObject &body) {
        const auto json = QJsonDocument(body).toJson(QJsonDocument::Compact);
        QByteArray frame(8, 0);
        qToLittleEndian<qint32>(op, frame.data());
        qToLittleEndian<qint32>(json.size(), frame.data() + 4);
        socket->write(frame + json);
    };
    connect(socket, &QLocalSocket::connected, this, [send]() {
        send(0, {{"v", 1}, {"client_id", QSettings().value("discord/clientId").toString()}});
    });
    auto sent = std::make_shared<bool>(false);
    connect(socket, &QLocalSocket::readyRead, this, [socket, send, since, sent]() {
        socket->readAll();
        if (*sent)
            return;
        *sent = true;
        QJsonObject activity{{"details", "Sedang mengedit video"},
                             {"timestamps", QJsonObject{{"start", since}}}};
        send(1,
             {{"cmd", "SET_ACTIVITY"},
              {"nonce", "gas-ngedit"},
              {"args",
               QJsonObject{{"pid", QCoreApplication::applicationPid()}, {"activity", activity}}}});
    });
    connect(retry, &QTimer::timeout, this, [socket, sent]() {
        if (socket->state() == QLocalSocket::UnconnectedState
            && !QSettings().value("discord/clientId").toString().isEmpty()) {
            *sent = false;
            socket->connectToServer("discord-ipc-0");
        }
    });
    retry->start(5000);
}

// Deteksi ketukan musik pada klip terpilih: ffmpeg mengurai audio, lalu puncak energi dijadikan marker.
void MainWindow::detectBeatsInSelection()
{
    const auto selected = m_timelineDock->selection();
    const int track = selected.isEmpty() ? m_timelineDock->currentTrack() : selected.first().y();
    if (track < 0 || track >= m_timelineDock->model()->trackList().size())
        return;
    const int clip = selected.isEmpty() ? m_timelineDock->model()->clipIndex(track,
                                                                             m_timelineDock->position())
                                        : selected.first().x();
    auto info = m_timelineDock->model()->getClipInfo(track, clip);
    const QString service = info && info->producer
                                ? QString::fromLatin1(info->producer->get("mlt_service"))
                                : QString();
    if (!service.startsWith("avformat")) {
        showStatusMessage(tr("Select a normal video or audio clip"));
        return;
    }
    bool ok = false;
    const int sensitivity = QInputDialog::getInt(this,
                                                 tr("Detect Beats"),
                                                 tr("Sensitivity (1 = only strong beats, 10 = many beats)"),
                                                 QSettings().value("beats/sensitivity", 5).toInt(),
                                                 1,
                                                 10,
                                                 1,
                                                 &ok);
    if (!ok)
        return;
    QSettings().setValue("beats/sensitivity", sensitivity);
    const QString file = QString::fromUtf8(info->producer->get("resource"));
    const double fps = MLT.profile().fps();
    const int in = info->frame_in;
    const int out = info->frame_out;
    const int start = info->start;
    const QDir appDir(qApp->applicationDirPath());
    QString ffmpeg = appDir.filePath("ffmpeg");
    if (!QFileInfo::exists(ffmpeg) && !QFileInfo::exists(ffmpeg + ".exe"))
        ffmpeg = "ffmpeg";
    auto process = new QProcess(this);
    showStatusMessage(tr("Looking for beats..."));
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            showStatusMessage(tr("FFmpeg failed to start"));
            process->deleteLater();
        }
    });
    connect(process,
            &QProcess::finished,
            this,
            [this, process, track, clip, start, in, out, fps, sensitivity](int code) {
                process->deleteLater();
                const QByteArray raw = process->readAllStandardOutput();
                if (code != 0 || raw.size() < 4000) {
                    showStatusMessage(tr("This file has no readable audio"));
                    return;
                }
                // Berubah selama analisis? Batalkan.
                auto now = m_timelineDock->model()->getClipInfo(track, clip);
                if (!now || now->start != start || now->frame_in != in || now->frame_out != out)
                    return;
                const auto beats = Gas::findBeats(reinterpret_cast<const short *>(raw.constData()),
                                                  raw.size() / 2,
                                                  11025,
                                                  sensitivity);
                if (beats.size() < 2) {
                    showStatusMessage(tr("No clear beat found"));
                    return;
                }
                auto markers = m_timelineDock->markersModel();
                undoStack()->beginMacro(tr("Detect Beats"));
                int n = 0;
                for (double t : beats) {
                    Markers::Marker marker;
                    marker.text = QString::number(++n);
                    marker.color = (n - 1) % 4 == 0 ? QColor("#c9a3ff") : QColor("#8b5cf6");
                    marker.start = start + qRound(t * fps);
                    marker.end = marker.start;
                    if (markers->markerIndexForPosition(marker.start) < 0)
                        markers->append(marker);
                }
                undoStack()->endMacro();
                QList<double> gaps;
                for (int i = 1; i < beats.size(); ++i)
                    gaps << beats[i] - beats[i - 1];
                std::sort(gaps.begin(), gaps.end());
                const double bpm = 60.0 / gaps[gaps.size() / 2];
                showStatusMessage(tr("%1 beats marked, about %2 BPM").arg(beats.size()).arg(qRound(bpm)));
            });
    process->start(ffmpeg,
                   {"-nostdin", "-hide_banner", "-nostats", "-loglevel", "error",
                    "-ss", QString::number(in / fps, 'f', 3),
                    "-t", QString::number((out - in + 1) / fps, 'f', 3),
                    "-i", file, "-vn", "-ac", "1", "-ar", "11025",
                    "-af", "lowpass=f=500", "-f", "s16le", "-"});
}
