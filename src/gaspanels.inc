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

// Ambil filter bertanda `tag` pada klip; buat baru bila belum ada.
void MainWindow::gasFilter(const char *tag,
                           const char *service,
                           const QList<QPair<QByteArray, QString>> &values)
{
    auto clip = gasClip();
    if (!clip)
        return;
    std::unique_ptr<Mlt::Filter> filter;
    for (int i = 0; i < clip->filter_count() && !filter; i++) {
        std::unique_ptr<Mlt::Filter> f(clip->filter(i));
        if (f && qstrcmp(f->get("shotcut:filter"), tag) == 0)
            filter = std::move(f);
    }
    const bool isNew = !filter;
    if (isNew) {
        filter = std::make_unique<Mlt::Filter>(MLT.profile(), service);
        if (!filter->is_valid()) {
            showStatusMessage("Efek ini tidak tersedia");
            return;
        }
        filter->set("shotcut:filter", tag);
    }
    for (const auto &v : values)
        filter->set(v.first.constData(), v.second.toUtf8().constData());
    if (isNew)
        clip->attach(*filter);
    setWindowModified(true);
    MLT.refreshConsumer();
}

void MainWindow::setupGasPanels()
{
    auto makeDock = [this](const QString &title, const char *name) {
        auto dock = new QDockWidget(title, this);
        dock->setObjectName(name);
        return dock;
    };

    auto library = makeDock("Pustaka", "gasLibraryDock");
    auto tabs = new QTabWidget(library);
    library->setWidget(tabs);
    library->setTitleBarWidget(new QWidget(library));

    auto page = [tabs](const QString &title) {
        auto list = new QListWidget(tabs);
        list->setViewMode(QListView::IconMode);
        list->setGridSize(QSize(100, 72));
        list->setResizeMode(QListView::Adjust);
        list->setMovement(QListView::Static);
        list->setWordWrap(true);
        tabs->addTab(list, title);
        return list;
    };
    auto card = [](QListWidget *list, const QString &text, std::function<void()> run) {
        auto button = new QPushButton(text);
        button->setStyleSheet("QPushButton { margin: 4px; padding: 4px; }");
        QObject::connect(button, &QPushButton::clicked, button, run);
        auto item = new QListWidgetItem(list);
        item->setSizeHint(QSize(100, 72));
        list->setItemWidget(item, button);
        return button;
    };

    auto media = page("▶ Media");
    card(media, "＋ Impor", [this, media, card]() {
        const auto files = QFileDialog::getOpenFileNames(this, "Impor", Settings.openPath());
        for (const auto &file : files) {
            card(media, QFileInfo(file).completeBaseName().left(14), [this, file]() {
                Mlt::Producer p(MLT.profile(), file.toUtf8().constData());
                if (!p.is_valid())
                    return;
                if (m_timelineDock->model()->trackList().isEmpty())
                    m_timelineDock->addVideoTrack();
                undoStack()->push(
                    new Timeline::AppendCommand(*m_timelineDock->model(), 0, MLT.XML(&p)));
            })->setToolTip(file + "\nKlik untuk menambahkan ke timeline");
        }
    });

    auto audio = page("♪ Audio");
    card(audio, "Bisukan", [this]() { gasFilter("gasVolume", "volume", {{"level", "-70"}}); });
    card(audio, "Volume normal", [this]() { gasFilter("gasVolume", "volume", {{"level", "0"}}); });
    card(audio, "Volume +6 dB", [this]() { gasFilter("gasVolume", "volume", {{"level", "6"}}); });
    card(audio, "Audio muncul", [this]() {
        gasFilter("gasAudioIn", "volume", {{"level", "00:00:00.000=-60;00:00:01.000=0"}});
    });
    card(audio, "Potong bisu", [this]() { cutSilenceInSelection(); });

    auto addText = [this](const QString &value, const QString &geometry, int size) {
        gasFilter("gasText",
                  "qtext",
                  {{"argument", value},
                   {"geometry", geometry},
                   {"size", QString::number(size)},
                   {"family", "Segoe UI"},
                   {"fgcolour", "#ffffffff"},
                   {"olcolour", "#ff000000"},
                   {"outline", "3"},
                   {"halign", "center"},
                   {"valign", "middle"}});
    };
    const int w = 1920, h = 1080;
    auto rect = [](int y, int height) { return QString("0%/%1%:100%x%2%:100").arg(y).arg(height); };
    Q_UNUSED(w)
    Q_UNUSED(h)
    auto text = page("T Teks");
    const QList<QPair<QString, int>> styles{{"Judul", 35}, {"Subjudul", 55}, {"Keterangan", 78}};
    for (const auto &style : styles) {
        card(text, style.first, [this, addText, rect, style]() {
            bool ok = false;
            const auto value = QInputDialog::getText(this, style.first, "Teks",
                                                     QLineEdit::Normal, style.first, &ok);
            if (ok)
                addText(value, rect(style.second, 18), style.second == 35 ? 120 : 70);
        });
    }

    auto stickers = page("☺ Stiker");
    for (const auto &emoji : {"😀", "😂", "😍", "🔥", "❤️", "⭐", "👍", "🎉", "💀", "❓"}) {
        const QString e = QString::fromUtf8(emoji);
        card(stickers, e, [addText, rect, e]() { addText(e, rect(5, 30), 220); });
    }

    auto effects = page("✦ Efek");
    card(effects, "Kabur", [this]() { gasFilter("gasBlur", "box_blur", {{"hradius", "8"}, {"vradius", "8"}}); });
    card(effects, "Cermin", [this]() { gasFilter("gasMirror", "mirror", {{"mirror", "flip"}}); });
    card(effects, "Balik warna", [this]() { gasFilter("gasInvert", "invert", {}); });
    card(effects, "Arang", [this]() { gasFilter("gasCharcoal", "charcoal", {}); });
    card(effects, "Butiran", [this]() { gasFilter("gasGrain", "grain", {{"noise", "40"}}); });

    auto transitions = page("⋈ Transisi");
    card(transitions, "Muncul perlahan", [this]() {
        gasFilter("gasFadeIn", "brightness", {{"level", "00:00:00.000=0;00:00:01.000=1"}});
    });

    auto looks = page("◑ Filter");
    card(looks, "Hitam putih", [this]() { gasFilter("gasGrey", "greyscale", {}); });
    card(looks, "Sepia", [this]() { gasFilter("gasSepia", "sepia", {}); });
    card(looks, "Terang", [this]() { gasFilter("gasLight", "brightness", {{"level", "1.25"}}); });
    card(looks, "Gelap", [this]() { gasFilter("gasLight", "brightness", {{"level", "0.75"}}); });

    // Inspektur ala editor modern: tab Video/Audio, nilai per klip, keyframe berlian.
    auto detail = makeDock("Detail", "gasDetailDock");
    auto inspector = new QTabWidget(detail);
    auto video = new QWidget(inspector);
    auto form = new QFormLayout(video);
    struct Prop { QSpinBox *spin; QSlider *bar; QToolButton *key; };
    auto state = std::make_shared<QMap<int, QList<double>>>(); // bingkai -> {skala, rotasi, x, y, opasitas}
    auto busy = std::make_shared<bool>(false);
    auto props = std::make_shared<QList<QSpinBox *>>();
    auto row = [=, this](const QString &label, int min, int max, int value, const QString &tip) {
        auto spin = new QSpinBox(video);
        auto bar = new QSlider(Qt::Horizontal, video);
        spin->setRange(min, max);
        bar->setRange(min, max);
        spin->setValue(value);
        bar->setValue(value);
        spin->setToolTip(tip);
        bar->setToolTip(tip);
        connect(bar, &QSlider::valueChanged, spin, &QSpinBox::setValue);
        connect(spin, &QSpinBox::valueChanged, bar, &QSlider::setValue);
        auto line = new QHBoxLayout;
        line->addWidget(bar);
        line->addWidget(spin);
        form->addRow(label, line);
        props->append(spin);
        return spin;
    };
    auto scale = row(tr("Scale"), 10, 400, 100, tr("Size of the clip in percent"));
    auto rotation = row(tr("Rotate"), -180, 180, 0, tr("Rotation in degrees"));
    auto x = row(tr("Position X"), -100, 100, 0, tr("Horizontal position in percent"));
    auto y = row(tr("Position Y"), -100, 100, 0, tr("Vertical position in percent"));
    auto opacity = row(tr("Opacity"), 0, 100, 100, tr("0 = transparent, 100 = solid"));
    auto clipFrame = [this]() -> int {
        const auto sel = m_timelineDock->selection();
        if (sel.isEmpty())
            return -1;
        auto info = m_timelineDock->model()->getClipInfo(sel.first().y(), sel.first().x());
        return info ? m_timelineDock->position() - info->start : -1;
    };
    auto values = [=]() {
        return QList<double>{double(scale->value()), double(rotation->value()), double(x->value()),
                             double(y->value()), double(opacity->value())};
    };
    auto interpolate = [=](int frame) {
        if (state->isEmpty())
            return values();
        auto after = state->lowerBound(frame);
        if (after == state->begin())
            return after.value();
        if (after == state->end())
            return (--after).value();
        auto before = after - 1;
        const double t = double(frame - before.key()) / (after.key() - before.key());
        QList<double> v;
        for (int i = 0; i < 5; ++i)
            v << before.value()[i] + (after.value()[i] - before.value()[i]) * t;
        return v;
    };
    // Tulis ke filter: nilai tetap, atau animasi bila ada keyframe.
    auto write = [=, this]() {
        const int pw = MLT.profile().width(), ph = MLT.profile().height();
        auto rectOf = [&](const QList<double> &v) {
            const double s = v[0] / 100.0;
            return QString("%1 %2 %3 %4 %5")
                .arg((pw - pw * s) / 2 + pw * v[2] / 100.0)
                .arg((ph - ph * s) / 2 + ph * v[3] / 100.0)
                .arg(pw * s)
                .arg(ph * s)
                .arg(v[4] / 100.0);
        };
        QString rect, rot;
        if (state->isEmpty()) {
            rect = rectOf(values());
            rot = QString::number(rotation->value());
        } else {
            for (auto it = state->begin(); it != state->end(); ++it) {
                rect += QString("%1=%2;").arg(it.key()).arg(rectOf(it.value()));
                rot += QString("%1=%2;").arg(it.key()).arg(it.value()[1]);
            }
            rect.chop(1);
            rot.chop(1);
        }
        gasFilter("affineSizePosition", "affine",
                  {{"transition.rect", rect}, {"transition.fix_rotate_x", rot},
                   {"transition.fill", "1"}, {"transition.distort", "0"},
                   {"transition.halign", "center"}, {"transition.valign", "middle"},
                   {"transition.threads", "0"}, {"background", "color:#00000000"}});
    };
    auto keyButton = new QToolButton(video);
    keyButton->setText(QString::fromUtf8("◇"));
    keyButton->setCheckable(true);
    keyButton->setToolTip(tr("Add Keyframe: saves these values at the playhead. Change values at another time to animate."));
    auto prev = new QToolButton(video);
    prev->setText(QString::fromUtf8("◀"));
    prev->setToolTip(tr("Previous Keyframe"));
    auto next = new QToolButton(video);
    next->setText(QString::fromUtf8("▶"));
    next->setToolTip(tr("Next Keyframe"));
    auto keys = new QHBoxLayout;
    keys->addWidget(new QLabel(tr("Keyframe"), video));
    keys->addStretch();
    keys->addWidget(prev);
    keys->addWidget(keyButton);
    keys->addWidget(next);
    form->insertRow(0, keys);
    auto refresh = [=, this]() {
        const int f = clipFrame();
        keyButton->setEnabled(f >= 0);
        *busy = true;
        if (f >= 0 && !state->isEmpty()) {
            const auto v = interpolate(f);
            for (int i = 0; i < 5; ++i)
                props->at(i)->setValue(qRound(v[i]));
        }
        keyButton->setChecked(state->contains(f));
        keyButton->setText(state->contains(f) ? QString::fromUtf8("◆") : QString::fromUtf8("◇"));
        *busy = false;
    };
    for (auto spin : *props)
        connect(spin, &QSpinBox::valueChanged, this, [=]() {
            if (*busy)
                return;
            const int f = clipFrame();
            if (f >= 0 && !state->isEmpty())
                (*state)[f] = values(); // mengubah nilai = otomatis membuat keyframe
            write();
            refresh();
        });
    connect(keyButton, &QToolButton::clicked, this, [=]() {
        const int f = clipFrame();
        if (f < 0)
            return;
        if (state->contains(f)) {
            state->remove(f);
        } else {
            if (state->isEmpty())
                (*state)[0] = values();
            (*state)[f] = values();
        }
        write();
        refresh();
    });
    auto jump = [=, this](bool forward) {
        const int f = clipFrame();
        const auto sel = m_timelineDock->selection();
        if (f < 0 || state->isEmpty())
            return;
        auto info = m_timelineDock->model()->getClipInfo(sel.first().y(), sel.first().x());
        auto it = forward ? state->upperBound(f) : state->lowerBound(f);
        if (forward && it != state->end())
            m_timelineDock->setPosition(info->start + it.key());
        else if (!forward && it != state->begin())
            m_timelineDock->setPosition(info->start + (--it).key());
    };
    connect(prev, &QToolButton::clicked, this, [=]() { jump(false); });
    connect(next, &QToolButton::clicked, this, [=]() { jump(true); });
    auto reset = new QPushButton(tr("Reset"), video);
    connect(reset, &QPushButton::clicked, this, [=]() {
        state->clear();
        *busy = true;
        scale->setValue(100);
        rotation->setValue(0);
        x->setValue(0);
        y->setValue(0);
        opacity->setValue(100);
        *busy = false;
        write();
        refresh();
    });
    form->addRow(reset);
    // Klip baru dipilih: baca keyframe tersimpan dari filternya.
    connect(m_timelineDock, &TimelineDock::selectionChanged, this, [=, this]() {
        state->clear();
        const auto sel = m_timelineDock->selection();
        if (!sel.isEmpty()) {
            auto info = m_timelineDock->model()->getClipInfo(sel.first().y(), sel.first().x());
            if (info && info->producer) {
                for (int i = 0; i < info->producer->filter_count(); ++i) {
                    std::unique_ptr<Mlt::Filter> f(info->producer->filter(i));
                    if (f && qstrcmp(f->get("shotcut:filter"), "affineSizePosition") == 0)
                        for (const auto &part : QString(f->get("transition.rect")).split(';')) {
                            const auto kv = part.split('=');
                            const auto n = (kv.size() == 2 ? kv[1] : part).split(' ');
                            if (kv.size() == 2 && n.size() >= 5) {
                                const double w = n[2].toDouble() / MLT.profile().width();
                                (*state)[kv[0].toInt()] = {w * 100,
                                    QString(f->get("transition.fix_rotate_x")).split(';').value(state->size()).split('=').last().toDouble(),
                                    (n[0].toDouble() - (MLT.profile().width() - n[2].toDouble()) / 2) * 100 / MLT.profile().width(),
                                    (n[1].toDouble() - (MLT.profile().height() - n[3].toDouble()) / 2) * 100 / MLT.profile().height(),
                                    n[4].toDouble() * 100};
                            }
                        }
                }
            }
        }
        refresh();
    });
    connect(m_timelineDock, &TimelineDock::positionChanged, this, [=]() { refresh(); });
    inspector->addTab(video, tr("Video"));

    // Tab Audio: volume per klip (hanya potongan yang dipilih).
    auto audioPage = new QWidget(inspector);
    auto audioForm = new QFormLayout(audioPage);
    auto volume = new QSlider(Qt::Horizontal, audioPage);
    volume->setRange(-60, 12);
    volume->setValue(0);
    volume->setToolTip(tr("Volume of the selected clip only, in dB"));
    auto volumeText = new QLabel("0 dB", audioPage);
    auto volumeRow = new QHBoxLayout;
    volumeRow->addWidget(volume);
    volumeRow->addWidget(volumeText);
    audioForm->addRow(tr("Volume"), volumeRow);
    connect(volume, &QSlider::valueChanged, this, [=, this](int db) {
        volumeText->setText(QString("%1 dB").arg(db));
        gasFilter("gasVolume", "volume", {{"level", QString::number(db)}});
    });
    inspector->addTab(audioPage, tr("Audio"));
    detail->setWidget(inspector);

    QTimer::singleShot(100, this, [this, library, detail]() {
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
    });
}
