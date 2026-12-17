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

    // Panel Detail: ukuran, rotasi, posisi. Bekerja di tab Project.
    auto detail = makeDock("Detail", "gasDetailDock");
    auto box = new QWidget(detail);
    auto form = new QFormLayout(box);
    auto slider = [box, form](const QString &label, int min, int max, int value) {
        auto spin = new QSpinBox(box);
        auto bar = new QSlider(Qt::Horizontal, box);
        spin->setRange(min, max);
        bar->setRange(min, max);
        spin->setValue(value);
        bar->setValue(value);
        QObject::connect(bar, &QSlider::valueChanged, spin, &QSpinBox::setValue);
        QObject::connect(spin, &QSpinBox::valueChanged, bar, &QSlider::setValue);
        auto row = new QHBoxLayout;
        row->addWidget(bar);
        row->addWidget(spin);
        form->addRow(label, row);
        return spin;
    };
    auto scale = slider("Ukuran %", 10, 400, 100);
    auto rotation = slider("Rotasi °", -180, 180, 0);
    auto x = slider("Posisi X %", -100, 100, 0);
    auto y = slider("Posisi Y %", -100, 100, 0);
    auto apply = [this, scale, rotation, x, y]() {
        const double s = scale->value() / 100.0;
        const int pw = MLT.profile().width(), ph = MLT.profile().height();
        const auto rect = QString("%1 %2 %3 %4 1")
                              .arg((pw - pw * s) / 2 + pw * x->value() / 100.0)
                              .arg((ph - ph * s) / 2 + ph * y->value() / 100.0)
                              .arg(pw * s)
                              .arg(ph * s);
        gasFilter("affineSizePosition",
                  "affine",
                  {{"transition.rect", rect},
                   {"transition.fix_rotate_x", QString::number(rotation->value())},
                   {"transition.fill", "1"},
                   {"transition.distort", "0"},
                   {"transition.halign", "center"},
                   {"transition.valign", "middle"},
                   {"transition.threads", "0"},
                   {"background", "color:#00000000"}});
    };
    for (auto spin : {scale, rotation, x, y})
        connect(spin, &QSpinBox::valueChanged, this, apply);
    auto reset = new QPushButton("Atur ulang", box);
    connect(reset, &QPushButton::clicked, this, [scale, rotation, x, y]() {
        scale->setValue(100);
        rotation->setValue(0);
        x->setValue(0);
        y->setValue(0);
    });
    form->addRow(reset);
    detail->setWidget(box);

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
