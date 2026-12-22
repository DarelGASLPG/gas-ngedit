// Tema GAS NGEDIT: abu-abu arang dan amethyst. Satu-satunya tempat warna aplikasi ditentukan.
#ifndef GASSTYLE_H
#define GASSTYLE_H

#include <QApplication>
#include <QFont>
#include <QList>
#include <QSettings>
#include <QColor>
#include <QPalette>
#include <QString>

namespace GasStyle {

// Warna dasar (urut dari yang paling gelap ke paling terang).
inline const QColor kGap{"#000000"};       // celah hitam antar panel, seperti editor video modern
inline const QColor kWindow{"#1c1c1f"};    // latar jendela dan panel
inline const QColor kBase{"#242427"};      // daftar, kolom isian, area track
inline const QColor kAlternate{"#29292d"}; // baris selang-seling
inline const QColor kHeader{"#2a292e"};    // judul panel dan toolbar
inline const QColor kRaised{"#323237"};    // tombol dan kolom isian
inline const QColor kBorder{"#3b3b42"};    // garis tipis
inline const QColor kText{"#ececf1"};
inline const QColor kMuted{"#8e8e98"};
// Warna aksen bisa dipilih pengguna (Pengaturan > Tampilan). Bawaannya amethyst.
struct AccentSet
{
    const char *key;
    const char *name;
    const char *light;
    const char *deep;
    const char *soft;
};
inline const QList<AccentSet> &accents()
{
    static const QList<AccentSet> list{{"amethyst", "Amethyst", "#9966cc", "#7e4fb3", "#3a2f4d"},
                                       {"blue", "Blue", "#5b8def", "#3f6fd1", "#26344f"},
                                       {"green", "Green", "#4fb286", "#3a9470", "#25382f"},
                                       {"pink", "Pink", "#d86aa5", "#b85088", "#472d3d"},
                                       {"orange", "Orange", "#e08a4a", "#c26f32", "#463325"}};
    return list;
}
inline const AccentSet &currentAccent()
{
    const QString key = QSettings().value("gas/accent", "amethyst").toString();
    for (const auto &a : accents()) {
        if (key == QLatin1String(a.key))
            return a;
    }
    return accents().first();
}
inline QColor accentLight() { return QColor(currentAccent().light); }
inline QColor accentDeep() { return QColor(currentAccent().deep); }
inline QColor accentSoft() { return QColor(currentAccent().soft); }
// Dipakai kode lama dan pustaka warna. Nilai bawaan; yang berlaku adalah accentLight().
inline const QColor kAccent{"#9966cc"};
inline const QColor kAccentDeep{"#7e4fb3"};
inline const QColor kAccentSoft{"#3a2f4d"};

// Warna klip per track di timeline (keluarga amethyst); track ke-n memakai warna ke-(n % jumlah).
inline const QStringList kTrackColors{"#7a52a8", "#5f63b5", "#9a5aa6", "#4f7db0",
                                      "#b0587f", "#6b4e9a"};
inline const QString kAudioColor{"#4a4a78"};

inline QString baseStyleSheet()
{
    return QStringLiteral(R"(
QMainWindow::separator { background: #000000; width: 6px; height: 6px; }
QMainWindow::separator:hover { background: #9966cc; }
QDialog, QMessageBox, QWizard { background: #1c1c1f; }
QToolTip { background: #323237; color: #ececf1; border: 1px solid #3b3b42; padding: 4px 6px; }

QPushButton { background: #323237; border: 1px solid #3b3b42; border-radius: 6px; padding: 6px 16px; min-height: 18px; }
QPushButton:hover { background: #3c3c42; border-color: #4a4a52; }
QPushButton:pressed { background: #2a292e; }
QPushButton:disabled { color: #62626b; background: #28282c; border-color: #323237; }
QPushButton:default, QPushButton[accent="true"] { background: #7e4fb3; border-color: #7e4fb3; color: #ffffff; }
QPushButton:default:hover, QPushButton[accent="true"]:hover { background: #9966cc; border-color: #9966cc; }
QPushButton[danger="true"] { background: #6e2f3c; border-color: #6e2f3c; color: #ffffff; }
QPushButton[danger="true"]:hover { background: #8a3a4a; }

QToolBar { background: #1c1c1f; border: 0; padding: 3px; spacing: 4px; }
QToolButton { background: transparent; border: 0; border-radius: 6px; padding: 4px; }
QToolButton:hover { background: #323237; }
QToolButton:pressed, QToolButton:checked { background: #3a2f4d; }
QToolButton::menu-indicator { image: none; }

QDockWidget { titlebar-close-icon: none; }
QDockWidget::title { background: #2a292e; padding: 7px 10px; border: 0; }

QTabWidget::pane { border: 0; background: #1c1c1f; }
QTabBar { background: transparent; }
QTabBar::tab { background: transparent; color: #8e8e98; padding: 7px 14px; border: 0; border-bottom: 2px solid transparent; }
QTabBar::tab:hover { color: #ececf1; }
QTabBar::tab:selected { color: #ffffff; border-bottom: 2px solid #9966cc; }

QLineEdit, QPlainTextEdit, QTextEdit, QSpinBox, QDoubleSpinBox, QComboBox, QDateTimeEdit {
    background: #323237; border: 1px solid #3b3b42; border-radius: 6px; padding: 3px 6px;
    selection-background-color: #9966cc; selection-color: #ffffff; }
QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus, QPlainTextEdit:focus { border-color: #9966cc; }
QLineEdit:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled, QComboBox:disabled { color: #62626b; background: #28282c; }
QComboBox { padding-right: 22px; min-height: 20px; }
QComboBox::drop-down { border: 0; width: 20px; }
QComboBox QAbstractItemView { background: #242427; border: 1px solid #3b3b42; selection-background-color: #9966cc; outline: 0; }
QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { width: 14px; border: 0; background: transparent; }

QListView, QTreeView, QTableView, QListWidget, QTreeWidget, QTableWidget { background: #242427; alternate-background-color: #29292d;
    border: 1px solid #323237; border-radius: 6px; outline: 0; }
QListView::item:selected, QTreeView::item:selected, QTableView::item:selected { background: #3a2f4d; color: #ffffff; }
QListView::item:hover, QTreeView::item:hover { background: #2f2f35; }
QHeaderView::section { background: #2a292e; color: #8e8e98; border: 0; padding: 4px 8px; }

QMenu { background: #26262a; border: 1px solid #3b3b42; border-radius: 8px; padding: 6px; }
QMenu::item { padding: 6px 26px 6px 22px; border-radius: 5px; }
QMenu::item:selected { background: #9966cc; color: #ffffff; }
QMenu::item:disabled { color: #62626b; }
QMenu::separator { height: 1px; background: #3b3b42; margin: 5px 8px; }
QMenuBar { background: #1c1c1f; }
QMenuBar::item:selected { background: #323237; border-radius: 5px; }

QSlider::groove:horizontal { height: 3px; background: #3b3b42; border-radius: 1px; }
QSlider::sub-page:horizontal { background: #9966cc; border-radius: 1px; }
QSlider::handle:horizontal { background: #ffffff; width: 12px; height: 12px; margin: -5px 0; border-radius: 6px; }
QSlider::handle:horizontal:hover { background: #e3d3f5; }

QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 0; }
QScrollBar::handle:vertical, QScrollBar::handle:horizontal { background: #3f3f46; border-radius: 4px; min-height: 28px; min-width: 28px; }
QScrollBar::handle:vertical:hover, QScrollBar::handle:horizontal:hover { background: #5a4a75; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

QProgressBar { background: #323237; border: 0; border-radius: 4px; text-align: center; color: #ececf1; min-height: 8px; }
QProgressBar::chunk { background: #9966cc; border-radius: 4px; }

QCheckBox::indicator, QRadioButton::indicator { width: 15px; height: 15px; }
QCheckBox::indicator { border: 1px solid #4a4a52; border-radius: 4px; background: #323237; }
QCheckBox::indicator:checked { background: #9966cc; border-color: #9966cc; }
QRadioButton::indicator { border: 1px solid #4a4a52; border-radius: 8px; background: #323237; }
QRadioButton::indicator:checked { background: #9966cc; border-color: #9966cc; }
QGroupBox { border: 1px solid #323237; border-radius: 8px; margin-top: 12px; padding-top: 10px; }
QGroupBox::title { subcontrol-origin: margin; left: 10px; color: #8e8e98; }
QStatusBar { background: #1c1c1f; }
)");
}

inline QString styleSheet()
{
    QString css = baseStyleSheet();
    css.replace("#9966cc", accentLight().name());
    css.replace("#7e4fb3", accentDeep().name());
    css.replace("#3a2f4d", accentSoft().name());
    return css;
}

// Ganti warna aksen bawaan pada potongan stylesheet dengan aksen pilihan pengguna.
inline QString tint(QString css)
{
    css.replace("#9966cc", accentLight().name());
    css.replace("#7e4fb3", accentDeep().name());
    css.replace("#3a2f4d", accentSoft().name());
    css.replace("#2d2140", accentSoft().name());
    css.replace("#b98aef", accentLight().lighter(120).name());
    return css;
}

inline QPalette palette()
{
    QPalette p;
    for (auto role : {QPalette::Window, QPalette::Button})
        p.setColor(role, role == QPalette::Button ? kRaised : kWindow);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText})
        p.setColor(role, kText);
    p.setColor(QPalette::Base, kBase);
    p.setColor(QPalette::AlternateBase, kAlternate);
    p.setColor(QPalette::ToolTipBase, kRaised);
    p.setColor(QPalette::Highlight, accentLight());
    p.setColor(QPalette::HighlightedText, QColor("#ffffff"));
    p.setColor(QPalette::Link, accentLight());
    p.setColor(QPalette::PlaceholderText, kMuted);
    p.setColor(QPalette::Mid, kBorder);
    p.setColor(QPalette::Dark, kGap);
    p.setColor(QPalette::Shadow, kGap);
    for (auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, QColor("#62626b"));
    return p;
}

// Skala teks/antarmuka dalam persen (90..140). Ukuran huruf dasar diingat sekali.
inline int fontScale()
{
    return qBound(90, QSettings().value("gas/fontScale", 100).toInt(), 140);
}
inline void apply()
{
    static double baseSize = 0;
    if (baseSize <= 0)
        baseSize = QApplication::font().pointSizeF() > 0 ? QApplication::font().pointSizeF() : 9.0;
    QFont f = QApplication::font();
    f.setPointSizeF(baseSize * fontScale() / 100.0);
    QApplication::setFont(f);
    QApplication::setPalette(palette());
    qApp->setStyleSheet(styleSheet());
}

} // namespace GasStyle

#endif // GASSTYLE_H
