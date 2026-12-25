// Panel Detail GAS NGEDIT: Video (transform + keyframe), Audio (volume per klip), Animasi (preset).
#ifndef GASINSPECTOR_H
#define GASINSPECTOR_H

#include <QList>
#include <QMap>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QUndoCommand>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QPushButton;
class QSlider;
class QTabWidget;
class QPlainTextEdit;
class QFontComboBox;
class QSpinBox;
class QTimer;
class QToolButton;

namespace Gas {

// Klip di timeline dikenali lewat track dan posisi awalnya, bukan indeks yang bisa bergeser.
struct ClipRef
{
    int track = -1;
    int start = -1;
    bool isValid() const { return track >= 0 && start >= 0; }
    bool operator==(const ClipRef &o) const { return track == o.track && start == o.start; }
};

typedef QList<QPair<QString, QString>> Props;

// Satu langkah undo untuk satu filter (bertanda `tag`) pada satu klip.
// `after` kosong berarti filter dihapus. Perubahan beruntun pada properti yang sama digabung.
class FilterCommand : public QUndoCommand
{
public:
    FilterCommand(const ClipRef &clip,
                  const QString &tag,
                  const QString &service,
                  const Props &before,
                  const Props &after,
                  const QString &text,
                  int mergeId = -1);
    void redo() override;
    void undo() override;
    int id() const override { return m_mergeId; }
    bool mergeWith(const QUndoCommand *other) override;

private:
    void apply(const Props &props);
    ClipRef m_clip;
    QString m_tag, m_service;
    Props m_before, m_after;
    int m_mergeId;
};

// Nilai properti filter bertanda `tag` pada klip. Kosong bila filternya belum ada.
Props readFilter(const ClipRef &clip, const QString &tag, const QStringList &names);
// Klip yang sedang dipilih di timeline (atau yang ada di bawah garis putar).
ClipRef selectedClip();
// Lompat/tandai: mengembalikan panjang klip dalam frame, atau -1.
int clipLength(const ClipRef &clip);
// Menjalankan perintah lewat undo stack dan menyegarkan pratinjau.
void push(FilterCommand *command);

// Satu kunci animasi sebuah properti.
struct Key
{
    double value = 0;
    int ease = 0; // kurva menuju kunci berikutnya: 0 linear, 1 masuk, 2 keluar, 3 masuk-keluar, 4 tahan
};

enum Prop { Scale = 0, Rotate, PosX, PosY, Opacity, PropCount };

// Model data transform: nilai dasar + kunci per properti.
struct Transform
{
    double base[PropCount] = {100, 0, 0, 0, 100};
    QMap<int, Key> keys[PropCount];
    bool isAnimated() const;
    double valueAt(int prop, int frame) const;
    QList<int> allFrames() const;
};

class Inspector : public QWidget
{
    Q_OBJECT
public:
    explicit Inspector(QWidget *parent = nullptr);

private slots:
    void reload();
    void scheduleReload();

private:
    // Video
    void buildVideoTab(QWidget *page);
    void buildAudioTab(QWidget *page);
    void buildAnimationTab(QWidget *page);
    void buildSpeedTab(QWidget *page);
    void buildColorTab(QWidget *page);
    void commitColor();
    void refreshColor();
    void buildChromaTab(QWidget *page);
    void commitChroma();
    void refreshChroma();
    void buildMaskTab(QWidget *page);
    void commitMask();
    void refreshMask();
    void commitTransform(const QString &text, int mergeId = -1);
    Transform readTransform(const ClipRef &clip, int length) const;
    void refreshValues();
    void toggleKey(int prop);
    void jumpKey(bool forward);
    void showCurveDialog();
    void showGuide();
    void applyPreset(bool preview);
    void updateCoach();
    int frameInClip() const;
    QString propName(int prop) const;

    // Audio
    void commitVolume(const QString &text, int mergeId);
    void refreshAudio();

    // Teks (klip teks dynamictext)
    void buildTextTab(QWidget *page);
    void refreshText();
    void commitText(const QString &name, const QString &value, int mergeId);
    QPlainTextEdit *m_textEdit = nullptr;
    QFontComboBox *m_textFont = nullptr;
    QSpinBox *m_textSize = nullptr, *m_textOutline = nullptr;
    QCheckBox *m_textBold = nullptr, *m_textBgOn = nullptr;
    QPushButton *m_textFg = nullptr, *m_textOl = nullptr, *m_textBg = nullptr;
    QToolButton *m_textAlign[3] = {};
    int m_textTab = -1;
    bool m_isText = false;

    QTabWidget *m_tabs;
    ClipRef m_clip;
    int m_length = 0;
    Transform m_transform;
    bool m_busy = false;
    int m_focusProp = Scale;
    QTimer *m_reloadTimer;

    QDoubleSpinBox *m_spin[PropCount];
    QSlider *m_slider[PropCount];
    QToolButton *m_diamond[PropCount];
    QLabel *m_propLabel[PropCount];
    QLabel *m_focusLabel;
    QToolButton *m_prevKey, *m_nextKey, *m_addKey, *m_curveButton, *m_helpButton;
    QLabel *m_emptyHint;
    QWidget *m_coach;
    QLabel *m_coachText;
    QPushButton *m_coachNext;
    int m_coachStep = 0;

    // Warna (color grading): kecerahan, kontras, saturasi, suhu, tint
    QSlider *m_color[5] = {};
    QLabel *m_colorValue[5] = {};
    QTimer *m_colorTimer = nullptr;
    // Chroma key banyak warna
    QListWidget *m_chromaList = nullptr;
    QSlider *m_chromaStrength = nullptr;
    QSlider *m_chromaSoft = nullptr;
    QLabel *m_chromaStrengthValue = nullptr;
    QLabel *m_chromaSoftValue = nullptr;
    QPushButton *m_chromaAdd = nullptr;
    QPushButton *m_chromaRemove = nullptr;
    QTimer *m_chromaTimer = nullptr;
    QStringList m_chromaColors;
    // Masker bentuk
    QComboBox *m_maskShape = nullptr;
    QSlider *m_mask[6] = {};
    QLabel *m_maskValue[6] = {};
    QCheckBox *m_maskInvert = nullptr;
    QTimer *m_maskTimer = nullptr;

    QSlider *m_volume;
    QDoubleSpinBox *m_volumeSpin, *m_fadeIn, *m_fadeOut;
    QCheckBox *m_mute;

    QListWidget *m_presets;
    QDoubleSpinBox *m_presetDuration;
    QSlider *m_presetIntensity;
    QComboBox *m_presetDirection, *m_presetEase;
    QPushButton *m_presetPreview, *m_presetApply, *m_presetCancel;
    bool m_previewing = false;
    Transform m_backup;
};

} // namespace Gas

#endif // GASINSPECTOR_H
