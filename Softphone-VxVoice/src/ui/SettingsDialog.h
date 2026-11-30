#ifndef SETTINGSDIALOG_H
#define SETTINGSDIALOG_H

#include <QDialog>
#include <QTabWidget>
#include <QCheckBox>
#include <QComboBox>
#include <QSlider>
#include <QListWidget>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QPlainTextEdit>
#include <QProcess>
#include <QTimer>
#include <QBuffer>
#include <QByteArray>
#include "SettingsManager.h"

#ifdef HAVE_QT_MULTIMEDIA
class QMediaDevices;
class QAudioSource;
class QMediaPlayer;
class QAudioOutput;
#endif

class SettingsDialog : public QDialog {
    Q_OBJECT

public:
    explicit SettingsDialog(QWidget *parent = nullptr);
    ~SettingsDialog() override;

private slots:
    void onBrowseRecordingPath();
    void onOpenRecordingFolder();
    void onSaveClicked();
    void onToggleRingtonePreview();
    void onTestAudio();
    void onTestVoice();
    void onMoveCodecUp();
    void onMoveCodecDown();
    void onCheckGitUpdates();
    void onApplyGitUpdate();
    void onClearSipLogs();
    void onCopySipLogs();
    void onSaveSipLogs();
    void onSipLogReceived(const QString &line, int level);
    void onFilterSipLogs(const QString &filterText);
    void onShowChangelog();
    void onAddProfile();
    void onEditProfile();
    void onCopyProfile();
    void onDeleteProfile();

private:
    void setupUi();
    QWidget* createGeneralTab();
    QWidget* createSipProfileTab();
    QWidget* createAudioTab();
    QWidget* createCodecsTab();
    QWidget* createRecordingTab();
    QWidget* createSipLogTab();
    QWidget* createAboutTab();

    void loadSettings();
    void saveSettings();
    void refreshAudioDeviceLists();
    void refreshProfilesTable();

    QTabWidget *m_tabs{nullptr};

    // Aba Perfil SIP
    QTableWidget *m_profilesTable{nullptr};
    QPushButton *m_btnProfileAdd{nullptr};
    QPushButton *m_btnProfileEdit{nullptr};
    QPushButton *m_btnProfileCopy{nullptr};
    QPushButton *m_btnProfileDelete{nullptr};
    QList<SipProfileConfig> m_profiles;

    // Aba Sobre & Atualização
    QLabel *m_lblAboutTitle{nullptr};
    QLabel *m_lblCurrentVersion{nullptr};
    QLabel *m_lblGitVersion{nullptr};
    QLabel *m_lblUpdateStatus{nullptr};
    QPushButton *m_btnCheckUpdates{nullptr};
    QPushButton *m_btnApplyUpdate{nullptr};
    QPushButton *m_btnShowChangelog{nullptr};

    // Aba Geral
    QCheckBox *m_chkStartWithSystem{nullptr};
    QWidget *m_autostartSubOptions{nullptr};
    QCheckBox *m_chkStartMinimized{nullptr};
    QCheckBox *m_chkMinimizeToTrayOnClose{nullptr};
    QComboBox *m_comboRegistrationStatus{nullptr};
    QComboBox *m_comboRingtone{nullptr};
    QPushButton *m_btnPlayRingtone{nullptr};
    QComboBox *m_comboTheme{nullptr};

    // Aba Áudio e Voz
    QComboBox *m_comboInputDevice{nullptr};
    QComboBox *m_comboOutputDevice{nullptr};
    QPushButton *m_btnRefreshDevices{nullptr};
    QSlider *m_sliderInputVolume{nullptr};
    QSlider *m_sliderOutputVolume{nullptr};
    QLabel *m_lblInputVolVal{nullptr};
    QLabel *m_lblOutputVolVal{nullptr};
    QCheckBox *m_chkEchoCancellation{nullptr};
    QCheckBox *m_chkAutoGainControl{nullptr};
    QCheckBox *m_chkVoiceActivityDetection{nullptr};
    QPushButton *m_btnTestVoice{nullptr};
    QPushButton *m_btnTestAudio{nullptr};
    QLabel *m_lblAudioTestStatus{nullptr};
    QProcess *m_voiceRecProcess{nullptr};
    QProcess *m_voicePlayProcess{nullptr};
    QTimer *m_voiceCountdownTimer{nullptr};
    int m_voiceCountdownSec{0};
#ifdef HAVE_QT_MULTIMEDIA
    QMediaDevices *m_mediaDevices{nullptr};
    QAudioSource *m_audioTestSource{nullptr};
    QMediaPlayer *m_audioTestPlayer{nullptr};
    QAudioOutput *m_audioTestOutput{nullptr};
    QBuffer *m_audioTestBuffer{nullptr};
    QByteArray m_audioTestPcmData;
    int m_audioTestSampleRate{48000};
    int m_audioTestChannels{1};
    bool m_audioTestIsFloat{false};
#endif

    // Aba Codecs
    QListWidget *m_codecsListWidget{nullptr};
    QPushButton *m_btnCodecMoveUp{nullptr};
    QPushButton *m_btnCodecMoveDown{nullptr};

    // Aba Gravação
    QLineEdit *m_recordingPathEdit{nullptr};
    QPushButton *m_btnBrowseRecordPath{nullptr};
    QPushButton *m_btnOpenRecordFolder{nullptr};
    QComboBox *m_comboRecordFormat{nullptr};
    QCheckBox *m_chkAutoRecord{nullptr};

    // Aba Log SIP
    QPlainTextEdit *m_txtSipLogs{nullptr};
    QCheckBox *m_chkAutoScrollSipLogs{nullptr};
    QLineEdit *m_txtLogFilter{nullptr};

    QPushButton *m_btnSave{nullptr};
    QPushButton *m_btnCancel{nullptr};

    bool m_isPreviewPlaying{false};
};

#endif // SETTINGSDIALOG_H
