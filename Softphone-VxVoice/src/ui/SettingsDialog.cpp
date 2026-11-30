#include "SettingsDialog.h"
#include "ThemeManager.h"
#include "SoundManager.h"
#include "SipManager.h"
#include "UpdateManager.h"
#include "ChangelogDialog.h"
#include "UpdateProgressDialog.h"
#include <QProcess>
#include <QRegularExpression>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QFileDialog>
#include <QMessageBox>
#include <QHeaderView>
#include <QDesktopServices>
#include <QUrl>
#include <QTextEdit>
#include <QDir>
#include <QTimer>
#include <QScrollBar>
#include <QClipboard>
#include <QGuiApplication>
#include <QSpinBox>
#include <QDateTime>
#include <QStandardPaths>
#include <QtEndian>
#include <cstring>

#ifdef HAVE_QT_MULTIMEDIA
#include <QMediaDevices>
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSource>
#include <QMediaPlayer>
#include <QAudioOutput>
#endif

namespace {
bool isHeadsetOrUsbDevice(const QString &desc) {
    return desc.contains("USB", Qt::CaseInsensitive) ||
           desc.contains("Headset", Qt::CaseInsensitive) ||
           desc.contains("Headphone", Qt::CaseInsensitive) ||
           desc.contains("Fone", Qt::CaseInsensitive) ||
           desc.contains("Bluetooth", Qt::CaseInsensitive) ||
           desc.contains("Hands-Free", Qt::CaseInsensitive) ||
           desc.contains("Jabra", Qt::CaseInsensitive) ||
           desc.contains("Plantronics", Qt::CaseInsensitive) ||
           desc.contains("Poly", Qt::CaseInsensitive) ||
           desc.contains("Logitech", Qt::CaseInsensitive) ||
           desc.contains("JBL", Qt::CaseInsensitive);
}

void addUniqueAudioComboItem(QComboBox *combo, const QString &rawName, bool isInput) {
    const QString trimmed = rawName.trimmed();
    if (trimmed.isEmpty()) return;

    for (int i = 0; i < combo->count(); ++i) {
        const QString existingRaw = combo->itemData(i, Qt::UserRole).toString();
        if (existingRaw.compare(trimmed, Qt::CaseInsensitive) == 0) {
            return;
        }
        // Evita duplicar nomes truncados em 31 chars vindos do driver WinMM do PJSIP
        if (trimmed.length() >= 12 && existingRaw.startsWith(trimmed, Qt::CaseInsensitive)) {
            return;
        }
        if (existingRaw.length() >= 12 && trimmed.startsWith(existingRaw, Qt::CaseInsensitive)) {
            return;
        }
    }

    const bool usbOrHeadset = isHeadsetOrUsbDevice(trimmed);
    const QString icon = usbOrHeadset ? "🎧" : (isInput ? "🎙" : "🔊");
    combo->addItem(QString("%1 %2").arg(icon, trimmed), trimmed);
}

int findAudioComboIndex(QComboBox *combo, const QString &savedValue) {
    const QString val = savedValue.trimmed();
    if (val.isEmpty() ||
        val.compare("Padrão do Sistema", Qt::CaseInsensitive) == 0 ||
        val.compare("Dispositivo Padrão", Qt::CaseInsensitive) == 0) {
        return 0;
    }
    int idx = combo->findData(val, Qt::UserRole, Qt::MatchFixedString);
    if (idx >= 0) return idx;
    idx = combo->findText(val, Qt::MatchFixedString);
    if (idx >= 0) return idx;
    for (int i = 1; i < combo->count(); ++i) {
        const QString raw = combo->itemData(i, Qt::UserRole).toString();
        if (raw.contains(val, Qt::CaseInsensitive) || val.contains(raw, Qt::CaseInsensitive)) {
            return i;
        }
    }
    return 0;
}

QByteArray buildWavFileFromPcm16(const QByteArray &pcm16Data, int sampleRate, int channels) {
    const quint32 dataSize = static_cast<quint32>(pcm16Data.size());
    const quint32 byteRate = static_cast<quint32>(sampleRate * channels * 2);
    const quint16 blockAlign = static_cast<quint16>(channels * 2);
    const quint32 chunkSize = 36 + dataSize;

    QByteArray wav;
    wav.reserve(44 + pcm16Data.size());
    wav.append("RIFF", 4);
    quint32 leChunkSize = qToLittleEndian(chunkSize);
    wav.append(reinterpret_cast<const char*>(&leChunkSize), 4);
    wav.append("WAVEfmt ", 8);
    quint32 leSubchunk1 = qToLittleEndian(quint32(16));
    wav.append(reinterpret_cast<const char*>(&leSubchunk1), 4);
    quint16 leAudioFmt = qToLittleEndian(quint16(1)); // PCM
    wav.append(reinterpret_cast<const char*>(&leAudioFmt), 2);
    quint16 leChannels = qToLittleEndian(static_cast<quint16>(channels));
    wav.append(reinterpret_cast<const char*>(&leChannels), 2);
    quint32 leSampleRate = qToLittleEndian(static_cast<quint32>(sampleRate));
    wav.append(reinterpret_cast<const char*>(&leSampleRate), 4);
    quint32 leByteRate = qToLittleEndian(byteRate);
    wav.append(reinterpret_cast<const char*>(&leByteRate), 4);
    quint16 leBlockAlign = qToLittleEndian(blockAlign);
    wav.append(reinterpret_cast<const char*>(&leBlockAlign), 2);
    quint16 leBitsPerSample = qToLittleEndian(quint16(16));
    wav.append(reinterpret_cast<const char*>(&leBitsPerSample), 2);
    wav.append("data", 4);
    quint32 leDataSize = qToLittleEndian(dataSize);
    wav.append(reinterpret_cast<const char*>(&leDataSize), 4);
    wav.append(pcm16Data);
    return wav;
}
} // namespace

SettingsDialog::SettingsDialog(QWidget *parent)
    : QDialog(parent) {
    setWindowTitle("Configurações");
    setWindowIcon(QIcon(":/icons/app_icon.png"));
    resize(520, 580);
    setupUi();
    loadSettings();
}

SettingsDialog::~SettingsDialog() {
#ifdef HAVE_QT_MULTIMEDIA
    if (m_audioTestSource) {
        m_audioTestSource->stop();
    }
    if (m_audioTestPlayer) {
        m_audioTestPlayer->stop();
    }
#endif
    SoundManager::instance().stopPreview();
}

void SettingsDialog::setupUi() {
    auto mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(12, 12, 12, 12);
    mainLayout->setSpacing(10);

    m_tabs = new QTabWidget(this);
    m_tabs->addTab(createGeneralTab(), "⚙ Geral");
    m_tabs->addTab(createSipProfileTab(), "🌐 Perfil SIP");
    m_tabs->addTab(createAudioTab(), "🎙 Áudio e Voz");
    m_tabs->addTab(createCodecsTab(), "🎛 Codecs");
    m_tabs->addTab(createRecordingTab(), "⏺ Gravação");
    m_tabs->addTab(createSipLogTab(), "📋 Log SIP");
    m_tabs->addTab(createAboutTab(), "ℹ Sobre");

    mainLayout->addWidget(m_tabs, 1);

    // Botões Salvar e Cancelar
    auto btnLayout = new QHBoxLayout();
    btnLayout->addStretch();

    m_btnCancel = new QPushButton("Cancelar", this);
    connect(m_btnCancel, &QPushButton::clicked, this, &QDialog::reject);

    m_btnSave = new QPushButton("Salvar Configurações", this);
    m_btnSave->setObjectName("primaryButton");
    connect(m_btnSave, &QPushButton::clicked, this, &SettingsDialog::onSaveClicked);

    btnLayout->addWidget(m_btnCancel);
    btnLayout->addWidget(m_btnSave);
    mainLayout->addLayout(btnLayout);
}

QWidget* SettingsDialog::createGeneralTab() {
    auto widget = new QWidget();
    auto layout = new QVBoxLayout(widget);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    auto formLayout = new QFormLayout();
    formLayout->setSpacing(10);

    m_chkStartWithSystem = new QCheckBox("Iniciar junto com o Sistema Operacional", widget);

    // Container de sub-opções indentadas vinculadas ao checkbox "Iniciar junto com o Sistema Operacional"
    m_autostartSubOptions = new QWidget(widget);
    m_autostartSubOptions->setStyleSheet(
        "QCheckBox:disabled, QLabel:disabled { color: #6E7681; }"
        "QCheckBox::indicator:disabled { background-color: #3A3F47; border: 1px solid #555B64; }"
        "QComboBox:disabled { background-color: #2E3239; color: #6E7681; border: 1px solid #495057; }"
    );
    auto subOptionsLayout = new QVBoxLayout(m_autostartSubOptions);
    subOptionsLayout->setContentsMargins(24, 2, 0, 4);
    subOptionsLayout->setSpacing(8);

    m_chkStartMinimized = new QCheckBox("Iniciar minimizado no System Tray", m_autostartSubOptions);
    m_chkStartMinimized->setToolTip("Quando ativado, inicia minimizado apenas ao ligar o computador junto com o Sistema Operacional.");

    auto regStatusRow = new QHBoxLayout();
    regStatusRow->setSpacing(10);
    auto lblRegStatus = new QLabel("Status de Registro:", m_autostartSubOptions);
    m_comboRegistrationStatus = new QComboBox(m_autostartSubOptions);
    m_comboRegistrationStatus->addItem("🟢 Disponível");
    m_comboRegistrationStatus->addItem("🔴 Não Perturbe");
    m_comboRegistrationStatus->addItem("⚫ Offline");
    regStatusRow->addWidget(lblRegStatus);
    regStatusRow->addWidget(m_comboRegistrationStatus, 1);

    subOptionsLayout->addWidget(m_chkStartMinimized);
    subOptionsLayout->addLayout(regStatusRow);

    m_autostartSubOptions->setEnabled(false);
    connect(m_chkStartWithSystem, &QCheckBox::toggled, this, [this](bool checked) {
        m_autostartSubOptions->setEnabled(checked);
    });

    m_chkMinimizeToTrayOnClose = new QCheckBox("Ao clicar em fechar (X), manter na bandeja do sistema", widget);

    layout->addWidget(m_chkStartWithSystem);
    layout->addWidget(m_autostartSubOptions);
    layout->addWidget(m_chkMinimizeToTrayOnClose);
    layout->addSpacing(8);

    // Ringtone selector
    auto ringtoneLayout = new QHBoxLayout();
    m_comboRingtone = new QComboBox(widget);
    m_comboRingtone->addItems(SoundManager::instance().availableRingtones());

    m_btnPlayRingtone = new QPushButton("▶ Ouvir Toque", widget);
    m_btnPlayRingtone->setCursor(Qt::PointingHandCursor);
    connect(m_btnPlayRingtone, &QPushButton::clicked, this, &SettingsDialog::onToggleRingtonePreview);

    ringtoneLayout->addWidget(m_comboRingtone, 1);
    ringtoneLayout->addWidget(m_btnPlayRingtone);

    // Theme selector com os 9 temas VxVOICE (modernos, Cinnamon + clássicos Windows)
    m_comboTheme = new QComboBox(widget);
    m_comboTheme->addItem("🌑 Dark (Tons de azul escuro)", "Dark");
    m_comboTheme->addItem("☀️ Light (Tons de azul claro)", "Light");
    m_comboTheme->addItem("🌿 Cinnamon Light (Linux Mint)", "CinnamonLight");
    m_comboTheme->addItem("🌲 Cinnamon Dark (Linux Mint)", "CinnamonDark");
    m_comboTheme->addItem("🟣 Purple (Tons de roxo corporativo)", "Purple");
    m_comboTheme->addItem("🔴 Red (Tons de vermelho corporativo)", "Red");
    m_comboTheme->addItem("🖥 Windows 2000 (Clássico)", "Win2000");
    m_comboTheme->addItem("🪟 Windows XP (Luna Blue)", "WinXP");
    m_comboTheme->addItem("💎 Windows 7 (Aero Glass)", "Win7");

    formLayout->addRow("Ringtone de Chamada:", ringtoneLayout);
    formLayout->addRow("Temas VxVOICE:", m_comboTheme);

    layout->addLayout(formLayout);
    layout->addStretch();
    return widget;
}

QWidget* SettingsDialog::createAudioTab() {
    auto widget = new QWidget();
    auto layout = new QVBoxLayout(widget);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);

    auto formLayout = new QFormLayout();
    formLayout->setSpacing(10);

    // Entrada com botão de atualização e detecção automática Hot-Plug
    auto inDevLayout = new QHBoxLayout();
    m_comboInputDevice = new QComboBox(widget);
    m_comboInputDevice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_btnRefreshDevices = new QPushButton("🔄 Atualizar", widget);
    m_btnRefreshDevices->setToolTip("Atualizar lista de dispositivos de áudio e voz conectados ao computador");
    m_btnRefreshDevices->setCursor(Qt::PointingHandCursor);
    connect(m_btnRefreshDevices, &QPushButton::clicked, this, &SettingsDialog::refreshAudioDeviceLists);

    inDevLayout->addWidget(m_comboInputDevice, 1);
    inDevLayout->addWidget(m_btnRefreshDevices);

    m_comboOutputDevice = new QComboBox(widget);
    m_comboOutputDevice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);

#ifdef HAVE_QT_MULTIMEDIA
    m_mediaDevices = new QMediaDevices(this);
    connect(m_mediaDevices, &QMediaDevices::audioInputsChanged, this, &SettingsDialog::refreshAudioDeviceLists);
    connect(m_mediaDevices, &QMediaDevices::audioOutputsChanged, this, &SettingsDialog::refreshAudioDeviceLists);
#endif

    // Volume Microfone
    auto inputVolLayout = new QHBoxLayout();
    m_sliderInputVolume = new QSlider(Qt::Horizontal, widget);
    m_sliderInputVolume->setRange(0, 100);
    m_lblInputVolVal = new QLabel("80%", widget);
    m_lblInputVolVal->setFixedWidth(35);
    connect(m_sliderInputVolume, &QSlider::valueChanged, this, [this](int val) {
        m_lblInputVolVal->setText(QString("%1%").arg(val));
    });
    inputVolLayout->addWidget(m_sliderInputVolume);
    inputVolLayout->addWidget(m_lblInputVolVal);

    // Volume Alto-falante
    auto outputVolLayout = new QHBoxLayout();
    m_sliderOutputVolume = new QSlider(Qt::Horizontal, widget);
    m_sliderOutputVolume->setRange(0, 100);
    m_lblOutputVolVal = new QLabel("85%", widget);
    m_lblOutputVolVal->setFixedWidth(35);
    connect(m_sliderOutputVolume, &QSlider::valueChanged, this, [this](int val) {
        m_lblOutputVolVal->setText(QString("%1%").arg(val));
    });
    outputVolLayout->addWidget(m_sliderOutputVolume);
    outputVolLayout->addWidget(m_lblOutputVolVal);

    formLayout->addRow("Dispositivo de Entrada:", inDevLayout);
    formLayout->addRow("Volume do Microfone:", inputVolLayout);
    formLayout->addRow("Dispositivo de Saída:", m_comboOutputDevice);
    formLayout->addRow("Volume do Alto-falante:", outputVolLayout);

    layout->addLayout(formLayout);

    // Checkboxes dos recursos nativos do PJSIP
    auto dspGroup = new QVBoxLayout();
    m_chkEchoCancellation = new QCheckBox("Habilitar Cancelamento de Eco Acústico (AEC)", widget);
    m_chkAutoGainControl = new QCheckBox("Habilitar Controle Automático de Ganho (AGC)", widget);
    m_chkVoiceActivityDetection = new QCheckBox("Habilitar Supressão de Ruído e Detecção de Voz (VAD)", widget);

    dspGroup->addWidget(m_chkEchoCancellation);
    dspGroup->addWidget(m_chkAutoGainControl);
    dspGroup->addWidget(m_chkVoiceActivityDetection);
    layout->addLayout(dspGroup);

    // Testes de Áudio e Voz (Microfone e Alto-falantes)
    auto testButtonsLayout = new QHBoxLayout();
    testButtonsLayout->setSpacing(8);

    m_btnTestVoice = new QPushButton("🎤 Testar Microfone (Falar e Ouvir)", widget);
    m_btnTestVoice->setCursor(Qt::PointingHandCursor);
    m_btnTestVoice->setToolTip("Grava 3 segundos de sua voz e reproduz de volta para conferir a captação");
    connect(m_btnTestVoice, &QPushButton::clicked, this, &SettingsDialog::onTestVoice);

    m_btnTestAudio = new QPushButton("🔊 Testar Alto-falantes", widget);
    m_btnTestAudio->setCursor(Qt::PointingHandCursor);
    m_btnTestAudio->setToolTip("Toca um áudio nos fones/alto-falantes para conferir a reprodução");
    connect(m_btnTestAudio, &QPushButton::clicked, this, &SettingsDialog::onTestAudio);

    testButtonsLayout->addWidget(m_btnTestVoice, 1);
    testButtonsLayout->addWidget(m_btnTestAudio, 1);
    layout->addLayout(testButtonsLayout);

    m_lblAudioTestStatus = new QLabel("Clique em 'Testar Microfone' para validar sua voz ou 'Testar Alto-falantes' para ouvir um som.", widget);
    m_lblAudioTestStatus->setStyleSheet("color: #7F8C8D; font-size: 11px;");
    m_lblAudioTestStatus->setAlignment(Qt::AlignCenter);
    layout->addWidget(m_lblAudioTestStatus);

    layout->addStretch();
    refreshAudioDeviceLists();
    return widget;
}

void SettingsDialog::refreshAudioDeviceLists() {
    QString currentIn = m_comboInputDevice->currentData(Qt::UserRole).toString();
    if (currentIn.isEmpty()) currentIn = m_comboInputDevice->currentText();
    if (currentIn.isEmpty()) currentIn = SettingsManager::instance().inputDevice();

    QString currentOut = m_comboOutputDevice->currentData(Qt::UserRole).toString();
    if (currentOut.isEmpty()) currentOut = m_comboOutputDevice->currentText();
    if (currentOut.isEmpty()) currentOut = SettingsManager::instance().outputDevice();

    m_comboInputDevice->clear();
    m_comboOutputDevice->clear();

    m_comboInputDevice->addItem("Padrão do Sistema", "Padrão do Sistema");
    m_comboOutputDevice->addItem("Padrão do Sistema", "Padrão do Sistema");

    // 1. Enumeração nativa multiplataforma (WASAPI no Windows / PipeWire-PulseAudio no Linux) via Qt Multimedia
#ifdef HAVE_QT_MULTIMEDIA
    const auto audioInputs = QMediaDevices::audioInputs();
    for (const QAudioDevice &dev : audioInputs) {
        addUniqueAudioComboItem(m_comboInputDevice, dev.description(), true);
    }

    const auto audioOutputs = QMediaDevices::audioOutputs();
    for (const QAudioDevice &dev : audioOutputs) {
        addUniqueAudioComboItem(m_comboOutputDevice, dev.description(), false);
    }
#endif

    // 2. Complemento via motor de áudio do PJSIP (AudDevManager)
    const QStringList pjInputs = SipManager::instance().availableInputDevices(true);
    for (const QString &inName : pjInputs) {
        addUniqueAudioComboItem(m_comboInputDevice, inName, true);
    }

    const QStringList pjOutputs = SipManager::instance().availableOutputDevices(false);
    for (const QString &outName : pjOutputs) {
        addUniqueAudioComboItem(m_comboOutputDevice, outName, false);
    }

#ifdef Q_OS_LINUX
    // 3. Fallback adicional no Linux via PulseAudio/PipeWire CLI e ALSA caso QtMultimedia não esteja presente
    if (m_comboInputDevice->count() <= 1 || m_comboOutputDevice->count() <= 1) {
        auto scanLinuxDevices = [](const QString &type) -> QStringList {
            QStringList list;
            QProcess proc;
            proc.start("pactl", {"list", type});
            if (proc.waitForFinished(1500)) {
                const QString output = QString::fromUtf8(proc.readAllStandardOutput());
                const QStringList blocks = output.split(QRegularExpression("\n(?:Fonte|Source|Destino|Sink) #\\d+"));
                for (const QString &b : blocks) {
                    if (b.trimmed().isEmpty()) continue;
                    QRegularExpression nameRegex(R"raw((?:Nome|Name):\s*(.+))raw");
                    QRegularExpression descRegex(R"raw((?:Descrição|Description):\s*(.+))raw");
                    auto nameMatch = nameRegex.match(b);
                    auto descMatch = descRegex.match(b);
                    const QString name = nameMatch.hasMatch() ? nameMatch.captured(1).trimmed() : "";
                    const QString desc = descMatch.hasMatch() ? descMatch.captured(1).trimmed() : "";
                    if (name.contains(".monitor") || name.isEmpty()) continue;
                    list.append(!desc.isEmpty() ? desc : name);
                }
            }
            return list;
        };

        for (const QString &s : scanLinuxDevices("sources")) {
            addUniqueAudioComboItem(m_comboInputDevice, s, true);
        }
        for (const QString &s : scanLinuxDevices("sinks")) {
            addUniqueAudioComboItem(m_comboOutputDevice, s, false);
        }
    }
#endif

    m_comboInputDevice->setCurrentIndex(findAudioComboIndex(m_comboInputDevice, currentIn));
    m_comboOutputDevice->setCurrentIndex(findAudioComboIndex(m_comboOutputDevice, currentOut));
}

void SettingsDialog::onTestAudio() {
    m_btnTestAudio->setEnabled(false);
    m_lblAudioTestStatus->setText("Tocando sinal de áudio no dispositivo selecionado...");
    m_lblAudioTestStatus->setStyleSheet("color: #3498DB; font-weight: bold; font-size: 11px;");

#ifdef HAVE_QT_MULTIMEDIA
    QAudioDevice selectedOut = QMediaDevices::defaultAudioOutput();
    const QString wantedOut = m_comboOutputDevice->currentData(Qt::UserRole).toString();
    if (!wantedOut.isEmpty() && wantedOut != "Padrão do Sistema") {
        for (const QAudioDevice &dev : QMediaDevices::audioOutputs()) {
            if (dev.description().compare(wantedOut, Qt::CaseInsensitive) == 0) {
                selectedOut = dev;
                break;
            }
        }
    }

    if (!m_audioTestPlayer) {
        m_audioTestPlayer = new QMediaPlayer(this);
        m_audioTestOutput = new QAudioOutput(this);
        m_audioTestPlayer->setAudioOutput(m_audioTestOutput);
    }
    m_audioTestPlayer->stop();
    m_audioTestOutput->setDevice(selectedOut);
    m_audioTestOutput->setVolume(qBound(0, m_sliderOutputVolume->value(), 100) / 100.0f);
    const QString samplePath = SoundManager::instance().ringtoneFilePath(SettingsManager::instance().ringtone());
    m_audioTestPlayer->setSource(QUrl::fromLocalFile(samplePath));
    m_audioTestPlayer->play();

    QTimer::singleShot(2500, this, [this]() {
        if (m_audioTestPlayer) {
            m_audioTestPlayer->stop();
        }
        m_btnTestAudio->setEnabled(true);
        m_lblAudioTestStatus->setText("✓ Teste de alto-falantes concluído!");
        m_lblAudioTestStatus->setStyleSheet("color: #2ECC71; font-weight: bold; font-size: 11px;");
    });
#else
    SoundManager::instance().playPreview("Toque 1");
    QTimer::singleShot(2500, this, [this]() {
        SoundManager::instance().stopPreview();
        m_btnTestAudio->setEnabled(true);
        m_lblAudioTestStatus->setText("✓ Teste de alto-falantes concluído!");
        m_lblAudioTestStatus->setStyleSheet("color: #2ECC71; font-weight: bold; font-size: 11px;");
    });
#endif
}

void SettingsDialog::onTestVoice() {
    if (m_voiceCountdownTimer && m_voiceCountdownTimer->isActive()) {
        m_voiceCountdownTimer->stop();
#ifdef HAVE_QT_MULTIMEDIA
        if (m_audioTestSource) m_audioTestSource->stop();
        if (m_audioTestPlayer) m_audioTestPlayer->stop();
#endif
        if (m_voiceRecProcess) m_voiceRecProcess->kill();
        if (m_voicePlayProcess) m_voicePlayProcess->kill();

        m_btnTestVoice->setText("🎤 Testar Microfone (Falar e Ouvir)");
        m_btnTestVoice->setStyleSheet("");
        m_lblAudioTestStatus->setText("Teste de voz cancelado.");
        m_lblAudioTestStatus->setStyleSheet("color: #7F8C8D; font-size: 11px;");
        return;
    }

    const QString testFile = QDir::tempPath() + "/vxvoice_test_mic.wav";
    QFile::remove(testFile);

#ifdef HAVE_QT_MULTIMEDIA
    QAudioDevice selectedIn = QMediaDevices::defaultAudioInput();
    const QString wantedIn = m_comboInputDevice->currentData(Qt::UserRole).toString();
    if (!wantedIn.isEmpty() && wantedIn != "Padrão do Sistema") {
        for (const QAudioDevice &dev : QMediaDevices::audioInputs()) {
            if (dev.description().compare(wantedIn, Qt::CaseInsensitive) == 0) {
                selectedIn = dev;
                break;
            }
        }
    }

    if (selectedIn.isNull()) {
        m_lblAudioTestStatus->setText("⚠ Nenhum microfone conectado foi encontrado no computador.");
        m_lblAudioTestStatus->setStyleSheet("color: #E74C3C; font-weight: bold; font-size: 11px;");
        return;
    }

    QAudioFormat fmt = selectedIn.preferredFormat();
    QAudioFormat preferredInt16;
    preferredInt16.setSampleRate(fmt.sampleRate() > 0 ? fmt.sampleRate() : 48000);
    preferredInt16.setChannelCount(qBound(1, fmt.channelCount(), 2));
    preferredInt16.setSampleFormat(QAudioFormat::Int16);
    if (selectedIn.isFormatSupported(preferredInt16)) {
        fmt = preferredInt16;
    }

    m_audioTestSampleRate = fmt.sampleRate() > 0 ? fmt.sampleRate() : 48000;
    m_audioTestChannels = qMax(1, fmt.channelCount());
    m_audioTestIsFloat = (fmt.sampleFormat() == QAudioFormat::Float);

    if (m_audioTestSource) {
        m_audioTestSource->stop();
        delete m_audioTestSource;
        m_audioTestSource = nullptr;
    }
    if (m_audioTestBuffer) {
        m_audioTestBuffer->close();
        delete m_audioTestBuffer;
        m_audioTestBuffer = nullptr;
    }

    m_audioTestPcmData.clear();
    m_audioTestBuffer = new QBuffer(&m_audioTestPcmData, this);
    m_audioTestBuffer->open(QIODevice::WriteOnly | QIODevice::Truncate);

    m_audioTestSource = new QAudioSource(selectedIn, fmt, this);
    m_audioTestSource->setVolume(qBound(0, m_sliderInputVolume->value(), 100) / 100.0f);
    m_audioTestSource->start(m_audioTestBuffer);

    m_voiceCountdownSec = 3;
    m_btnTestVoice->setText(QString("⏺ Gravando sua voz... (%1s)").arg(m_voiceCountdownSec));
    m_btnTestVoice->setStyleSheet("background-color: #E74C3C; color: #FFFFFF; font-weight: bold; border-radius: 6px;");
    m_lblAudioTestStatus->setText(QString("Fale agora em '%1'! Gravando 3 segundos...").arg(selectedIn.description()));
    m_lblAudioTestStatus->setStyleSheet("color: #E67E22; font-weight: bold; font-size: 11px;");

    if (!m_voiceCountdownTimer) {
        m_voiceCountdownTimer = new QTimer(this);
    }
    m_voiceCountdownTimer->disconnect();
    connect(m_voiceCountdownTimer, &QTimer::timeout, this, [this, testFile]() {
        m_voiceCountdownSec--;
        if (m_voiceCountdownSec > 0) {
            m_btnTestVoice->setText(QString("⏺ Gravando sua voz... (%1s)").arg(m_voiceCountdownSec));
            return;
        }

        m_voiceCountdownTimer->stop();
        if (m_audioTestSource) {
            m_audioTestSource->stop();
        }
        if (m_audioTestBuffer) {
            m_audioTestBuffer->close();
        }

        QByteArray pcm16;
        if (m_audioTestIsFloat) {
            const int floatCount = m_audioTestPcmData.size() / static_cast<int>(sizeof(float));
            pcm16.resize(floatCount * static_cast<int>(sizeof(qint16)));
            const float *src = reinterpret_cast<const float*>(m_audioTestPcmData.constData());
            qint16 *dst = reinterpret_cast<qint16*>(pcm16.data());
            for (int i = 0; i < floatCount; ++i) {
                float s = qBound(-1.0f, src[i], 1.0f);
                qint16 v = static_cast<qint16>(s * 32767.0f);
                dst[i] = qToLittleEndian(v);
            }
        } else {
            pcm16 = m_audioTestPcmData;
        }

        QFile wavOut(testFile);
        if (wavOut.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            wavOut.write(buildWavFileFromPcm16(pcm16, m_audioTestSampleRate, m_audioTestChannels));
            wavOut.close();
        }

        QAudioDevice selectedOut = QMediaDevices::defaultAudioOutput();
        const QString wantedOut = m_comboOutputDevice->currentData(Qt::UserRole).toString();
        if (!wantedOut.isEmpty() && wantedOut != "Padrão do Sistema") {
            for (const QAudioDevice &dev : QMediaDevices::audioOutputs()) {
                if (dev.description().compare(wantedOut, Qt::CaseInsensitive) == 0) {
                    selectedOut = dev;
                    break;
                }
            }
        }

        m_btnTestVoice->setText("🔊 Reproduzindo sua voz gravada...");
        m_btnTestVoice->setStyleSheet("background-color: #2980B9; color: #FFFFFF; font-weight: bold; border-radius: 6px;");
        m_lblAudioTestStatus->setText("Ouça sua voz gravada nos fones/alto-falantes selecionados.");
        m_lblAudioTestStatus->setStyleSheet("color: #3498DB; font-weight: bold; font-size: 11px;");

        if (!m_audioTestPlayer) {
            m_audioTestPlayer = new QMediaPlayer(this);
            m_audioTestOutput = new QAudioOutput(this);
            m_audioTestPlayer->setAudioOutput(m_audioTestOutput);
        }
        m_audioTestPlayer->disconnect(this);
        connect(m_audioTestPlayer, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState st) {
            if (st == QMediaPlayer::StoppedState) {
                m_btnTestVoice->setText("🎤 Testar Microfone (Falar e Ouvir)");
                m_btnTestVoice->setStyleSheet("");
                m_lblAudioTestStatus->setText("✓ Teste de microfone concluído com sucesso! Sua voz foi captada e reproduzida.");
                m_lblAudioTestStatus->setStyleSheet("color: #2ECC71; font-weight: bold; font-size: 11px;");
            }
        });

        m_audioTestPlayer->stop();
        m_audioTestPlayer->setSource(QUrl());
        m_audioTestOutput->setDevice(selectedOut);
        m_audioTestOutput->setVolume(qBound(0, m_sliderOutputVolume->value(), 100) / 100.0f);
        m_audioTestPlayer->setSource(QUrl::fromLocalFile(testFile));
        m_audioTestPlayer->play();
    });
    m_voiceCountdownTimer->start(1000);
#else
    m_voiceCountdownSec = 3;
    m_btnTestVoice->setText(QString("⏺ Gravando sua voz... (%1s)").arg(m_voiceCountdownSec));
    m_btnTestVoice->setStyleSheet("background-color: #E74C3C; color: #FFFFFF; font-weight: bold; border-radius: 6px;");
    m_lblAudioTestStatus->setText("Fale agora no microfone! Gravando amostra de voz de 3 segundos...");
    m_lblAudioTestStatus->setStyleSheet("color: #E67E22; font-weight: bold; font-size: 11px;");

    if (!m_voiceRecProcess) {
        m_voiceRecProcess = new QProcess(this);
    }
    m_voiceRecProcess->start("pw-record", {"--channels", "1", "--rate", "16000", testFile});
    if (!m_voiceRecProcess->waitForStarted(800)) {
        m_voiceRecProcess->start("arecord", {"-d", "3", "-f", "S16_LE", "-r", "16000", testFile});
    }

    if (!m_voiceCountdownTimer) {
        m_voiceCountdownTimer = new QTimer(this);
    }
    m_voiceCountdownTimer->disconnect();
    connect(m_voiceCountdownTimer, &QTimer::timeout, this, [this, testFile]() {
        m_voiceCountdownSec--;
        if (m_voiceCountdownSec > 0) {
            m_btnTestVoice->setText(QString("⏺ Gravando sua voz... (%1s)").arg(m_voiceCountdownSec));
        } else {
            m_voiceCountdownTimer->stop();
            if (m_voiceRecProcess && m_voiceRecProcess->state() != QProcess::NotRunning) {
                m_voiceRecProcess->terminate();
                m_voiceRecProcess->waitForFinished(1000);
            }
            m_btnTestVoice->setText("🔊 Reproduzindo sua voz gravada...");
            m_btnTestVoice->setStyleSheet("background-color: #2980B9; color: #FFFFFF; font-weight: bold; border-radius: 6px;");
            if (!m_voicePlayProcess) {
                m_voicePlayProcess = new QProcess(this);
            }
            m_voicePlayProcess->disconnect();
            connect(m_voicePlayProcess, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                    this, [this]() {
                m_btnTestVoice->setText("🎤 Testar Microfone (Falar e Ouvir)");
                m_btnTestVoice->setStyleSheet("");
                m_lblAudioTestStatus->setText("✓ Teste de microfone concluído com sucesso!");
                m_lblAudioTestStatus->setStyleSheet("color: #2ECC71; font-weight: bold; font-size: 11px;");
            });
            m_voicePlayProcess->start("pw-play", {testFile});
            if (!m_voicePlayProcess->waitForStarted(800)) {
                m_voicePlayProcess->start("paplay", {testFile});
            }
        }
    });
    m_voiceCountdownTimer->start(1000);
#endif
}

QWidget* SettingsDialog::createCodecsTab() {
    auto widget = new QWidget();
    auto layout = new QVBoxLayout(widget);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(8);

    auto tipLabel = new QLabel("Selecione um codec de voz e utilize os botões <b>Mover para Cima</b> ou <b>Mover para Baixo</b> "
                               "para definir a ordem de prioridade no PJSIP. O primeiro codec habilitado terá a maior preferência nas chamadas.", widget);
    tipLabel->setWordWrap(true);
    tipLabel->setStyleSheet("color: #95A5A6; font-size: 12px;");

    m_codecsListWidget = new QListWidget(widget);
    m_codecsListWidget->setDragDropMode(QAbstractItemView::InternalMove);

    auto btnRow = new QHBoxLayout();
    btnRow->setSpacing(8);

    m_btnCodecMoveUp = new QPushButton("⬆ Mover para Cima", widget);
    m_btnCodecMoveUp->setCursor(Qt::PointingHandCursor);
    m_btnCodecMoveUp->setEnabled(false);
    connect(m_btnCodecMoveUp, &QPushButton::clicked, this, &SettingsDialog::onMoveCodecUp);

    m_btnCodecMoveDown = new QPushButton("⬇ Mover para Baixo", widget);
    m_btnCodecMoveDown->setCursor(Qt::PointingHandCursor);
    m_btnCodecMoveDown->setEnabled(false);
    connect(m_btnCodecMoveDown, &QPushButton::clicked, this, &SettingsDialog::onMoveCodecDown);

    btnRow->addWidget(m_btnCodecMoveUp);
    btnRow->addWidget(m_btnCodecMoveDown);
    btnRow->addStretch();

    connect(m_codecsListWidget, &QListWidget::currentRowChanged, this, [this](int row) {
        int count = m_codecsListWidget->count();
        m_btnCodecMoveUp->setEnabled(row > 0);
        m_btnCodecMoveDown->setEnabled(row >= 0 && row < count - 1);
    });

    layout->addWidget(tipLabel);
    layout->addWidget(m_codecsListWidget, 1);
    layout->addLayout(btnRow);
    return widget;
}

void SettingsDialog::onMoveCodecUp() {
    int row = m_codecsListWidget->currentRow();
    if (row > 0) {
        auto item = m_codecsListWidget->takeItem(row);
        m_codecsListWidget->insertItem(row - 1, item);
        m_codecsListWidget->setCurrentRow(row - 1);
    }
}

void SettingsDialog::onMoveCodecDown() {
    int row = m_codecsListWidget->currentRow();
    if (row >= 0 && row < m_codecsListWidget->count() - 1) {
        auto item = m_codecsListWidget->takeItem(row);
        m_codecsListWidget->insertItem(row + 1, item);
        m_codecsListWidget->setCurrentRow(row + 1);
    }
}

QWidget* SettingsDialog::createRecordingTab() {
    auto widget = new QWidget();
    auto layout = new QVBoxLayout(widget);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    m_chkAutoRecord = new QCheckBox("Gravar todas as chamadas automaticamente", widget);
    layout->addWidget(m_chkAutoRecord);

    auto formLayout = new QFormLayout();
    auto pathLayout = new QHBoxLayout();
    m_recordingPathEdit = new QLineEdit(widget);
    m_recordingPathEdit->setReadOnly(true);

    m_btnBrowseRecordPath = new QPushButton("Procurar...", widget);
    connect(m_btnBrowseRecordPath, &QPushButton::clicked, this, &SettingsDialog::onBrowseRecordingPath);

    m_btnOpenRecordFolder = new QPushButton("Abrir Diretório", widget);
    connect(m_btnOpenRecordFolder, &QPushButton::clicked, this, &SettingsDialog::onOpenRecordingFolder);

    pathLayout->addWidget(m_recordingPathEdit, 1);
    pathLayout->addWidget(m_btnBrowseRecordPath);
    pathLayout->addWidget(m_btnOpenRecordFolder);

    m_comboRecordFormat = new QComboBox(widget);
    m_comboRecordFormat->addItems({"WAV (PCM 16-bit Alta Fidelidade)", "MP3 (Compactado)"});

    formLayout->addRow("Diretório de Gravações:", pathLayout);
    formLayout->addRow("Formato de Áudio:", m_comboRecordFormat);

    layout->addLayout(formLayout);
    layout->addStretch();
    return widget;
}

void SettingsDialog::onOpenRecordingFolder() {
    QString path = m_recordingPathEdit->text();
    QDir dir(path);
    if (!dir.exists()) {
        dir.mkpath(".");
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

QWidget* SettingsDialog::createAboutTab() {
    auto widget = new QWidget();
    auto layout = new QVBoxLayout(widget);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(8);

    m_lblAboutTitle = new QLabel("<b>VxVOICE</b>", widget);
    auto updateAboutTitleColor = [this](ThemeManager::Theme t) {
        if (!m_lblAboutTitle) return;
        const QString color = ThemeManager::isLightTheme(t) ? "#000000" : "#FFFFFF";
        m_lblAboutTitle->setStyleSheet(QString("font-size: 16px; font-weight: bold; color: %1;").arg(color));
    };
    updateAboutTitleColor(ThemeManager::instance().currentTheme());
    connect(&ThemeManager::instance(), &ThemeManager::themeChanged, this, updateAboutTitleColor);

    auto lblAutor = new QLabel("<b>Autor:</b> Leonardo Machado da Silva", widget);
    auto lblAno = new QLabel("<b>Ano:</b> 2026", widget);
    auto lblVersion = new QLabel(QString("<b>Versão:</b> %1").arg(SettingsManager::APP_VERSION), widget);
    auto lblLicense = new QLabel("<b>Licença:</b> GNU General Public License v3.0 (GPLv3) / Open Source", widget);
    auto lblGithubLink = new QLabel(
        "<a href=\"https://github.com/ghost-alone1996/VxVoice\" style=\"color: #3498DB; text-decoration: none; font-weight: bold;\">🔗 Acessar Repositório Github</a>",
        widget
    );
    lblGithubLink->setOpenExternalLinks(true);
    lblGithubLink->setCursor(Qt::PointingHandCursor);

    // Card de Atualizações Automáticas via Git
    auto updateCard = new QFrame(widget);
    updateCard->setObjectName("callInfoFrame");
    auto updateLayout = new QVBoxLayout(updateCard);
    updateLayout->setContentsMargins(14, 12, 14, 12);
    updateLayout->setSpacing(8);

    auto lblUpdateHeader = new QLabel("<b>🔄 Atualização de Software (GitHub)</b>", updateCard);
    lblUpdateHeader->setStyleSheet("font-size: 14px; font-weight: bold; color: #3498DB;");

    auto formGrid = new QGridLayout();
    formGrid->setHorizontalSpacing(14);
    formGrid->setVerticalSpacing(6);

    auto lblCurVerTitle = new QLabel("<b>Versão Atual Instalada:</b>", updateCard);
    m_lblCurrentVersion = new QLabel(QString("v%1").arg(SettingsManager::APP_VERSION), updateCard);
    m_lblCurrentVersion->setStyleSheet("font-weight: bold; font-size: 13px;");

    auto lblGitVerTitle = new QLabel("<b>Versão Disponível (GitHub):</b>", updateCard);
    m_lblGitVersion = new QLabel("Clique em verificar para consultar...", updateCard);
    m_lblGitVersion->setStyleSheet("font-weight: bold; color: #3498DB; font-size: 13px;");

    auto lblStatusTitle = new QLabel("<b>Status:</b>", updateCard);
    m_lblUpdateStatus = new QLabel("Pronto para verificar atualizações no GitHub.", updateCard);
    m_lblUpdateStatus->setStyleSheet("color: #7F8C8D; font-size: 12px;");

    formGrid->addWidget(lblCurVerTitle, 0, 0);
    formGrid->addWidget(m_lblCurrentVersion, 0, 1);
    formGrid->addWidget(lblGitVerTitle, 1, 0);
    formGrid->addWidget(m_lblGitVersion, 1, 1);
    formGrid->addWidget(lblStatusTitle, 2, 0);
    formGrid->addWidget(m_lblUpdateStatus, 2, 1);
    formGrid->setColumnStretch(1, 1);

    auto btnUpdateRow = new QHBoxLayout();
    btnUpdateRow->setSpacing(8);

    m_btnCheckUpdates = new QPushButton("🔍 Buscar Atualizações", updateCard);
    m_btnCheckUpdates->setCursor(Qt::PointingHandCursor);
    connect(m_btnCheckUpdates, &QPushButton::clicked, this, &SettingsDialog::onCheckGitUpdates);

    m_btnApplyUpdate = new QPushButton("⬇ Aplicar Atualização", updateCard);
    m_btnApplyUpdate->setCursor(Qt::PointingHandCursor);
    m_btnApplyUpdate->setEnabled(false);
    m_btnApplyUpdate->setStyleSheet(
        "QPushButton {"
        "  background-color: #27AE60;"
        "  color: white;"
        "  font-weight: bold;"
        "  padding: 6px 14px;"
        "  border-radius: 4px;"
        "}"
        "QPushButton:hover { background-color: #2ECC71; }"
        "QPushButton:disabled { background-color: #6C757D; color: #E5E7EB; }"
    );
    connect(m_btnApplyUpdate, &QPushButton::clicked, this, &SettingsDialog::onApplyGitUpdate);

    m_btnShowChangelog = new QPushButton("📋 Ver Novidades e Correções", updateCard);
    m_btnShowChangelog->setCursor(Qt::PointingHandCursor);
    connect(m_btnShowChangelog, &QPushButton::clicked, this, &SettingsDialog::onShowChangelog);

    btnUpdateRow->addWidget(m_btnCheckUpdates);
    btnUpdateRow->addWidget(m_btnApplyUpdate);
    btnUpdateRow->addWidget(m_btnShowChangelog);
    btnUpdateRow->addStretch();

    updateLayout->addWidget(lblUpdateHeader);
    updateLayout->addLayout(formGrid);
    updateLayout->addLayout(btnUpdateRow);

    layout->addWidget(m_lblAboutTitle);
    layout->addWidget(lblAutor);
    layout->addWidget(lblAno);
    layout->addWidget(lblVersion);
    layout->addWidget(lblLicense);
    layout->addWidget(lblGithubLink);
    layout->addWidget(updateCard);
    layout->addStretch();

    // Consulta inicial rápida de versão Git
    QTimer::singleShot(200, this, [this]() {
        onCheckGitUpdates();
    });

    return widget;
}

QWidget* SettingsDialog::createSipLogTab() {
    auto widget = new QWidget();
    auto layout = new QVBoxLayout(widget);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(8);

    auto topBar = new QHBoxLayout();
    topBar->setSpacing(8);

    m_txtLogFilter = new QLineEdit(widget);
    m_txtLogFilter->setPlaceholderText("Filtrar logs SIP (ex: INVITE, REGISTER, 200 OK, erro)...");
    m_txtLogFilter->setClearButtonEnabled(true);
    connect(m_txtLogFilter, &QLineEdit::textChanged, this, &SettingsDialog::onFilterSipLogs);

    m_chkAutoScrollSipLogs = new QCheckBox("Auto-rolagem", widget);
    m_chkAutoScrollSipLogs->setChecked(true);

    topBar->addWidget(m_txtLogFilter, 1);
    topBar->addWidget(m_chkAutoScrollSipLogs);

    m_txtSipLogs = new QPlainTextEdit(widget);
    m_txtSipLogs->setReadOnly(true);
    m_txtSipLogs->setLineWrapMode(QPlainTextEdit::NoWrap);
    QFont monoFont("Monospace");
    monoFont.setStyleHint(QFont::Monospace);
    monoFont.setPointSize(9);
    m_txtSipLogs->setFont(monoFont);
    m_txtSipLogs->setStyleSheet(
        "QPlainTextEdit { "
        "  background-color: #121820; "
        "  color: #E2E8F0; "
        "  border: 1px solid #2D3748; "
        "  border-radius: 4px; "
        "  font-family: monospace; "
        "}"
    );

    const auto existingLogs = SipManager::instance().sipLogs();
    for (const auto &line : existingLogs) {
        m_txtSipLogs->appendPlainText(line);
    }
    if (m_chkAutoScrollSipLogs->isChecked()) {
        m_txtSipLogs->verticalScrollBar()->setValue(m_txtSipLogs->verticalScrollBar()->maximum());
    }

    auto bottomBar = new QHBoxLayout();
    auto btnClear = new QPushButton("🗑 Limpar Logs", widget);
    connect(btnClear, &QPushButton::clicked, this, &SettingsDialog::onClearSipLogs);

    auto btnCopy = new QPushButton("📋 Copiar Tudo", widget);
    connect(btnCopy, &QPushButton::clicked, this, &SettingsDialog::onCopySipLogs);

    auto btnSave = new QPushButton("💾 Salvar em Arquivo...", widget);
    connect(btnSave, &QPushButton::clicked, this, &SettingsDialog::onSaveSipLogs);

    bottomBar->addWidget(btnClear);
    bottomBar->addWidget(btnCopy);
    bottomBar->addWidget(btnSave);
    bottomBar->addStretch();

    layout->addLayout(topBar);
    layout->addWidget(m_txtSipLogs, 1);
    layout->addLayout(bottomBar);

    connect(&SipManager::instance(), &SipManager::sipLogReceived, this, &SettingsDialog::onSipLogReceived);

    return widget;
}

void SettingsDialog::onSipLogReceived(const QString &line, int level) {
    Q_UNUSED(level);
    if (!m_txtSipLogs) return;

    QString filter = m_txtLogFilter ? m_txtLogFilter->text().trimmed() : QString();
    if (!filter.isEmpty() && !line.contains(filter, Qt::CaseInsensitive)) {
        return;
    }

    m_txtSipLogs->appendPlainText(line);

    if (m_chkAutoScrollSipLogs && m_chkAutoScrollSipLogs->isChecked()) {
        m_txtSipLogs->verticalScrollBar()->setValue(m_txtSipLogs->verticalScrollBar()->maximum());
    }
}

void SettingsDialog::onFilterSipLogs(const QString &filterText) {
    if (!m_txtSipLogs) return;
    m_txtSipLogs->clear();
    const auto allLogs = SipManager::instance().sipLogs();
    QString f = filterText.trimmed();
    for (const auto &l : allLogs) {
        if (f.isEmpty() || l.contains(f, Qt::CaseInsensitive)) {
            m_txtSipLogs->appendPlainText(l);
        }
    }
    if (m_chkAutoScrollSipLogs && m_chkAutoScrollSipLogs->isChecked()) {
        m_txtSipLogs->verticalScrollBar()->setValue(m_txtSipLogs->verticalScrollBar()->maximum());
    }
}

void SettingsDialog::onClearSipLogs() {
    SipManager::instance().clearSipLogs();
    if (m_txtSipLogs) {
        m_txtSipLogs->clear();
    }
}

void SettingsDialog::onCopySipLogs() {
    if (!m_txtSipLogs) return;
    QClipboard *clipboard = QGuiApplication::clipboard();
    if (clipboard) {
        clipboard->setText(m_txtSipLogs->toPlainText());
        QMessageBox::information(this, "Logs Copiados", "Os logs SIP foram copiados para a área de transferência.");
    }
}

void SettingsDialog::onSaveSipLogs() {
    if (!m_txtSipLogs) return;
    QString defaultPath = QDir::homePath() + QString("/vxvoice_sip_log_%1.txt").arg(QDateTime::currentDateTime().toString("yyyyMMdd_hhmmss"));
    QString filePath = QFileDialog::getSaveFileName(this, "Salvar Logs SIP", defaultPath, "Arquivos de Log (*.txt *.log)");
    if (filePath.isEmpty()) return;

    QFile file(filePath);
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream out(&file);
        out << m_txtSipLogs->toPlainText();
        file.close();
        QMessageBox::information(this, "Logs Salvos", QString("Logs SIP exportados com sucesso para:\n%1").arg(filePath));
    } else {
        QMessageBox::warning(this, "Erro", "Não foi possível gravar o arquivo de logs selecionado.");
    }
}

void SettingsDialog::onCheckGitUpdates() {
    m_btnCheckUpdates->setEnabled(false);
    m_btnCheckUpdates->setText("Verificando...");
    m_lblUpdateStatus->setText("Consultando repositório no GitHub...");
    m_lblCurrentVersion->setText(QString("v%1").arg(SettingsManager::APP_VERSION));

    auto &um = UpdateManager::instance();

    // Desconecta listeners anteriores se houver
    disconnect(&um, &UpdateManager::updateChecked, this, nullptr);
    disconnect(&um, &UpdateManager::updateError, this, nullptr);

    connect(&um, &UpdateManager::updateChecked, this, [this](const QString &curVer, const QString &gitVer, bool hasUpdate, const QString &/*changelog*/) {
        m_btnCheckUpdates->setEnabled(true);
        m_btnCheckUpdates->setText("🔍 Buscar Atualizações");
        m_lblCurrentVersion->setText(QString("v%1").arg(curVer));

        if (hasUpdate) {
            m_lblGitVersion->setText(QString("v%1 (Nova versão disponível!)").arg(gitVer));
            m_lblGitVersion->setStyleSheet("font-weight: bold; color: #2ECC71; font-size: 13px;");
            m_lblUpdateStatus->setText("Uma versão mais recente foi localizada no GitHub.");
            m_lblUpdateStatus->setStyleSheet("color: #2ECC71; font-weight: bold; font-size: 12px;");
            m_btnApplyUpdate->setEnabled(true);
            m_btnApplyUpdate->setText(QString("⬇ Aplicar Atualização (v%1)").arg(gitVer));
        } else {
            m_lblGitVersion->setText(QString("v%1 (Versão mais recente)").arg(gitVer));
            m_lblGitVersion->setStyleSheet("font-weight: bold; color: #3498DB; font-size: 13px;");
            m_lblUpdateStatus->setText("O software já está na versão mais recente disponível no GitHub.");
            m_lblUpdateStatus->setStyleSheet("color: #2ECC71; font-size: 12px;");
            m_btnApplyUpdate->setEnabled(false);
            m_btnApplyUpdate->setText("⬇ Aplicar Atualização");
        }
    });

    connect(&um, &UpdateManager::updateError, this, [this](const QString &err) {
        m_btnCheckUpdates->setEnabled(true);
        m_btnCheckUpdates->setText("🔍 Buscar Atualizações");
        m_lblGitVersion->setText("Indisponível");
        m_lblGitVersion->setStyleSheet("color: #E74C3C; font-size: 13px;");
        m_lblUpdateStatus->setText("⚠ " + err);
        m_lblUpdateStatus->setStyleSheet("color: #E74C3C; font-size: 12px;");
        m_btnApplyUpdate->setEnabled(false);
        m_btnApplyUpdate->setText("⬇ Aplicar Atualização");
    });

    um.checkForUpdates(false);
}

void SettingsDialog::onApplyGitUpdate() {
    auto confirm = QMessageBox::question(this, "Atualizar VxVOICE",
        "Deseja iniciar a atualização do software agora?\n\nO aplicativo irá instalar o novo pacote e reiniciar automaticamente na nova versão, exibindo as novidades e melhorias.",
        QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);

    if (confirm != QMessageBox::Yes) {
        return;
    }

    m_btnApplyUpdate->setEnabled(false);
    m_btnApplyUpdate->setText("Atualizando...");
    m_lblUpdateStatus->setText("Baixando pacote e instalando com privilégios...");

    auto progressDlg = new UpdateProgressDialog(this);
    progressDlg->setAttribute(Qt::WA_DeleteOnClose);

    auto &um = UpdateManager::instance();
    disconnect(&um, &UpdateManager::updateCompleted, this, nullptr);
    disconnect(&um, &UpdateManager::updateProgress, progressDlg, nullptr);
    disconnect(&um, &UpdateManager::updateCompleted, progressDlg, nullptr);

    connect(&um, &UpdateManager::updateProgress, progressDlg, &UpdateProgressDialog::setProgress);
    connect(&um, &UpdateManager::updateCompleted, progressDlg, &UpdateProgressDialog::onUpdateCompleted);

    connect(&um, &UpdateManager::updateCompleted, this, [this](bool ok, const QString &msg) {
        m_btnApplyUpdate->setEnabled(UpdateManager::instance().isUpdateAvailable());
        m_btnApplyUpdate->setText("⬇ Aplicar Atualização");
        if (ok) {
            m_lblUpdateStatus->setText("✓ " + msg);
            m_lblUpdateStatus->setStyleSheet("color: #2ECC71; font-weight: bold; font-size: 12px;");
        } else {
            m_lblUpdateStatus->setText("⚠ " + msg);
            m_lblUpdateStatus->setStyleSheet("color: #E74C3C; font-size: 12px;");
        }
    });

    progressDlg->show();
    um.applyUpdate();
}

void SettingsDialog::onShowChangelog() {
    ChangelogDialog dlg(this);
    dlg.exec();
}

void SettingsDialog::loadSettings() {
    auto &sm = SettingsManager::instance();

    m_chkStartWithSystem->setChecked(sm.startWithSystem());
    m_chkStartMinimized->setChecked(sm.startMinimized());
    m_autostartSubOptions->setEnabled(sm.startWithSystem());
    m_chkMinimizeToTrayOnClose->setChecked(sm.minimizeToTrayOnClose());
    m_comboRegistrationStatus->setCurrentIndex(qBound(0, sm.registrationStatus(), 2));

    int ringIdx = m_comboRingtone->findText(sm.ringtone());
    if (ringIdx >= 0) m_comboRingtone->setCurrentIndex(ringIdx);

    // Theme selector
    QString savedTheme = ThemeManager::themeToString(ThemeManager::themeFromString(sm.theme()));
    int themeIdx = m_comboTheme->findData(savedTheme);
    if (themeIdx >= 0) m_comboTheme->setCurrentIndex(themeIdx);

    // Perfis SIP
    m_profiles = sm.profiles();
    refreshProfilesTable();

    // Audio & Voice
    m_sliderInputVolume->setValue(sm.inputVolume());
    m_lblInputVolVal->setText(QString("%1%").arg(sm.inputVolume()));
    m_sliderOutputVolume->setValue(sm.outputVolume());
    m_lblOutputVolVal->setText(QString("%1%").arg(sm.outputVolume()));
    m_chkEchoCancellation->setChecked(sm.echoCancellation());
    m_chkAutoGainControl->setChecked(sm.autoGainControl());
    m_chkVoiceActivityDetection->setChecked(sm.voiceActivityDetection());

    m_comboInputDevice->setCurrentIndex(findAudioComboIndex(m_comboInputDevice, sm.inputDevice()));
    m_comboOutputDevice->setCurrentIndex(findAudioComboIndex(m_comboOutputDevice, sm.outputDevice()));

    // Codecs
    m_codecsListWidget->clear();
    auto codecs = sm.codecs();
    for (const auto &c : codecs) {
        auto item = new QListWidgetItem(c.name, m_codecsListWidget);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsDragEnabled);
        item->setCheckState(c.enabled ? Qt::Checked : Qt::Unchecked);
    }

    // Recording
    m_recordingPathEdit->setText(sm.recordingPath());
    int formatIdx = m_comboRecordFormat->findText(sm.recordingFormat(), Qt::MatchStartsWith);
    if (formatIdx >= 0) m_comboRecordFormat->setCurrentIndex(formatIdx);
    m_chkAutoRecord->setChecked(sm.autoRecord());
}

void SettingsDialog::saveSettings() {
    auto &sm = SettingsManager::instance();

    sm.setStartWithSystem(m_chkStartWithSystem->isChecked());
    sm.setStartMinimized(m_chkStartMinimized->isChecked());
    sm.setMinimizeToTrayOnClose(m_chkMinimizeToTrayOnClose->isChecked());

    int regStatus = qBound(0, m_comboRegistrationStatus->currentIndex(), 2);
    sm.setRegistrationStatus(regStatus);

    sm.setRingtone(m_comboRingtone->currentText());

    // Theme
    QString themeKey = m_comboTheme->currentData().toString();
    auto selectedTheme = ThemeManager::themeFromString(themeKey);
    ThemeManager::instance().setTheme(selectedTheme);
    sm.setTheme(ThemeManager::themeToString(selectedTheme));

    // Audio & Voice
    const QString selectedInDev = m_comboInputDevice->currentData(Qt::UserRole).toString().isEmpty()
        ? m_comboInputDevice->currentText()
        : m_comboInputDevice->currentData(Qt::UserRole).toString();
    const QString selectedOutDev = m_comboOutputDevice->currentData(Qt::UserRole).toString().isEmpty()
        ? m_comboOutputDevice->currentText()
        : m_comboOutputDevice->currentData(Qt::UserRole).toString();

    sm.setInputVolume(m_sliderInputVolume->value());
    sm.setOutputVolume(m_sliderOutputVolume->value());
    sm.setInputDevice(selectedInDev);
    sm.setOutputDevice(selectedOutDev);
    sm.setEchoCancellation(m_chkEchoCancellation->isChecked());
    sm.setAutoGainControl(m_chkAutoGainControl->isChecked());
    sm.setVoiceActivityDetection(m_chkVoiceActivityDetection->isChecked());

    SipManager::instance().setAudioProcessing(
        m_chkEchoCancellation->isChecked(),
        m_chkAutoGainControl->isChecked(),
        m_chkVoiceActivityDetection->isChecked()
    );
    SipManager::instance().setAudioDevices(selectedInDev, selectedOutDev);
    SipManager::instance().setAudioVolume(m_sliderInputVolume->value(), m_sliderOutputVolume->value());

    // Codecs
    QList<CodecConfig> codecList;
    for (int i = 0; i < m_codecsListWidget->count(); ++i) {
        auto item = m_codecsListWidget->item(i);
        codecList.append({item->text(), item->checkState() == Qt::Checked});
    }
    sm.setCodecs(codecList);
    SipManager::instance().applyCodecs();

    // Recording
    sm.setRecordingPath(m_recordingPathEdit->text());
    sm.setRecordingFormat(m_comboRecordFormat->currentIndex() == 0 ? "WAV" : "MP3");
    sm.setAutoRecord(m_chkAutoRecord->isChecked());
}

void SettingsDialog::onBrowseRecordingPath() {
    QString dir = QFileDialog::getExistingDirectory(this, "Selecionar Diretório de Gravações",
                                                    m_recordingPathEdit->text(),
                                                    QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (!dir.isEmpty()) {
        m_recordingPathEdit->setText(dir);
    }
}

void SettingsDialog::onToggleRingtonePreview() {
    if (m_isPreviewPlaying) {
        SoundManager::instance().stopPreview();
        m_btnPlayRingtone->setText("▶ Ouvir Toque");
        m_isPreviewPlaying = false;
    } else {
        SoundManager::instance().playPreview(m_comboRingtone->currentText());
        m_btnPlayRingtone->setText("⏹ Parar Toque");
        m_isPreviewPlaying = true;
    }
}

void SettingsDialog::onSaveClicked() {
    saveSettings();
    accept();
}

// ===================================================================
// Aba Perfil SIP & Diálogo de Edição de Perfil
// ===================================================================

static bool openSipProfileEditor(QWidget *parent, SipProfileConfig &prof, bool isNew) {
    QDialog dlg(parent);
    dlg.setWindowTitle(isNew ? "Novo Perfil SIP" : "Editar Perfil SIP");
    dlg.setWindowIcon(QIcon(":/icons/app_icon.png"));
    dlg.setMinimumWidth(420);

    auto mainLayout = new QVBoxLayout(&dlg);
    mainLayout->setContentsMargins(16, 16, 16, 16);
    mainLayout->setSpacing(12);

    auto form = new QFormLayout();
    form->setSpacing(10);

    auto editName = new QLineEdit(&dlg);
    editName->setPlaceholderText("Ex: Matriz PABX Cloud");
    editName->setText(prof.name);

    auto editServer = new QLineEdit(&dlg);
    editServer->setPlaceholderText("Ex: pbx.empresa.com.br ou 192.168.1.100");
    editServer->setText(prof.server);

    auto spinPort = new QSpinBox(&dlg);
    spinPort->setRange(1, 65535);
    spinPort->setValue(prof.port > 0 ? prof.port : 5060);

    auto editDomain = new QLineEdit(&dlg);
    editDomain->setPlaceholderText("Ex: empresa.com.br");
    editDomain->setText(prof.domain);

    auto comboTransport = new QComboBox(&dlg);
    comboTransport->addItems({"UDP", "TCP", "TLS"});
    int tIdx = comboTransport->findText(prof.transport.isEmpty() ? "UDP" : prof.transport);
    if (tIdx >= 0) comboTransport->setCurrentIndex(tIdx);

    form->addRow("Nome do Perfil:*", editName);
    form->addRow("Servidor SIP/Host:*", editServer);
    form->addRow("Porta SIP:", spinPort);
    form->addRow("Domínio PBX:", editDomain);
    form->addRow("Transporte:", comboTransport);
    mainLayout->addLayout(form);

    auto btnRow = new QHBoxLayout();
    btnRow->addStretch();
    auto btnCancel = new QPushButton("Cancelar", &dlg);
    QObject::connect(btnCancel, &QPushButton::clicked, &dlg, &QDialog::reject);

    auto btnOk = new QPushButton("Salvar Perfil", &dlg);
    btnOk->setObjectName("primaryButton");
    btnOk->setDefault(true);
    QObject::connect(btnOk, &QPushButton::clicked, &dlg, [&]() {
        if (editName->text().trimmed().isEmpty() || editServer->text().trimmed().isEmpty()) {
            QMessageBox::warning(&dlg, "Validação", "Nome do Perfil e Servidor SIP/Host são obrigatórios.");
            return;
        }
        dlg.accept();
    });

    btnRow->addWidget(btnCancel);
    btnRow->addWidget(btnOk);
    mainLayout->addLayout(btnRow);

    if (dlg.exec() != QDialog::Accepted) {
        return false;
    }

    if (prof.id.isEmpty()) {
        prof.id = QString("prof_%1").arg(QDateTime::currentMSecsSinceEpoch());
    }
    prof.name = editName->text().trimmed();
    prof.server = editServer->text().trimmed();
    prof.port = spinPort->value();
    prof.domain = editDomain->text().trimmed();
    prof.transport = comboTransport->currentText();
    return true;
}

QWidget* SettingsDialog::createSipProfileTab() {
    auto widget = new QWidget();
    auto layout = new QVBoxLayout(widget);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);

    auto lblInfo = new QLabel(
        "Cadastre perfis SIP reutilizáveis (Servidor, Porta, Domínio e Transporte) para agilizar a criação de contas SIP:",
        widget
    );
    lblInfo->setWordWrap(true);
    layout->addWidget(lblInfo);

    m_profilesTable = new QTableWidget(0, 5, widget);
    m_profilesTable->setHorizontalHeaderLabels({"Perfil", "Servidor SIP/Host", "Porta", "Domínio PBX", "Transporte"});
    m_profilesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_profilesTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_profilesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_profilesTable->verticalHeader()->setVisible(false);
    m_profilesTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_profilesTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_profilesTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_profilesTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_profilesTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);

    connect(m_profilesTable, &QTableWidget::itemSelectionChanged, this, [this]() {
        bool hasSel = !m_profilesTable->selectedItems().isEmpty();
        m_btnProfileEdit->setEnabled(hasSel);
        m_btnProfileCopy->setEnabled(hasSel);
        m_btnProfileDelete->setEnabled(hasSel);
    });
    connect(m_profilesTable, &QTableWidget::doubleClicked, this, &SettingsDialog::onEditProfile);

    layout->addWidget(m_profilesTable, 1);

    auto btnRow = new QHBoxLayout();
    btnRow->setSpacing(6);

    m_btnProfileAdd = new QPushButton("➕ Adicionar", widget);
    m_btnProfileAdd->setCursor(Qt::PointingHandCursor);
    connect(m_btnProfileAdd, &QPushButton::clicked, this, &SettingsDialog::onAddProfile);

    m_btnProfileEdit = new QPushButton("✏ Editar", widget);
    m_btnProfileEdit->setEnabled(false);
    m_btnProfileEdit->setCursor(Qt::PointingHandCursor);
    connect(m_btnProfileEdit, &QPushButton::clicked, this, &SettingsDialog::onEditProfile);

    m_btnProfileCopy = new QPushButton("📋 Copiar", widget);
    m_btnProfileCopy->setEnabled(false);
    m_btnProfileCopy->setCursor(Qt::PointingHandCursor);
    connect(m_btnProfileCopy, &QPushButton::clicked, this, &SettingsDialog::onCopyProfile);

    m_btnProfileDelete = new QPushButton("🗑 Excluir", widget);
    m_btnProfileDelete->setEnabled(false);
    m_btnProfileDelete->setCursor(Qt::PointingHandCursor);
    connect(m_btnProfileDelete, &QPushButton::clicked, this, &SettingsDialog::onDeleteProfile);

    btnRow->addWidget(m_btnProfileAdd);
    btnRow->addWidget(m_btnProfileEdit);
    btnRow->addWidget(m_btnProfileCopy);
    btnRow->addWidget(m_btnProfileDelete);
    btnRow->addStretch();

    layout->addLayout(btnRow);
    return widget;
}

void SettingsDialog::refreshProfilesTable() {
    if (!m_profilesTable) return;
    m_profilesTable->setRowCount(0);

    for (const auto &p : m_profiles) {
        int row = m_profilesTable->rowCount();
        m_profilesTable->insertRow(row);
        m_profilesTable->setItem(row, 0, new QTableWidgetItem(p.name));
        m_profilesTable->setItem(row, 1, new QTableWidgetItem(p.server));
        m_profilesTable->setItem(row, 2, new QTableWidgetItem(QString::number(p.port > 0 ? p.port : 5060)));
        m_profilesTable->setItem(row, 3, new QTableWidgetItem(p.domain));
        m_profilesTable->setItem(row, 4, new QTableWidgetItem(p.transport.isEmpty() ? "UDP" : p.transport));
    }

    bool hasSel = !m_profilesTable->selectedItems().isEmpty();
    if (m_btnProfileEdit) m_btnProfileEdit->setEnabled(hasSel);
    if (m_btnProfileCopy) m_btnProfileCopy->setEnabled(hasSel);
    if (m_btnProfileDelete) m_btnProfileDelete->setEnabled(hasSel);
}

void SettingsDialog::onAddProfile() {
    SipProfileConfig prof;
    if (openSipProfileEditor(this, prof, true)) {
        m_profiles.append(prof);
        SettingsManager::instance().saveProfiles(m_profiles);
        refreshProfilesTable();
    }
}

void SettingsDialog::onEditProfile() {
    int row = m_profilesTable ? m_profilesTable->currentRow() : -1;
    if (row < 0 || row >= m_profiles.size()) return;

    SipProfileConfig copy = m_profiles[row];
    if (openSipProfileEditor(this, copy, false)) {
        m_profiles[row] = copy;
        SettingsManager::instance().saveProfiles(m_profiles);
        refreshProfilesTable();
    }
}

void SettingsDialog::onCopyProfile() {
    int row = m_profilesTable ? m_profilesTable->currentRow() : -1;
    if (row < 0 || row >= m_profiles.size()) return;

    SipProfileConfig copy = m_profiles[row];
    copy.id = QString("prof_%1").arg(QDateTime::currentMSecsSinceEpoch());
    copy.name = copy.name + " (Cópia)";
    m_profiles.append(copy);
    SettingsManager::instance().saveProfiles(m_profiles);
    refreshProfilesTable();
}

void SettingsDialog::onDeleteProfile() {
    int row = m_profilesTable ? m_profilesTable->currentRow() : -1;
    if (row < 0 || row >= m_profiles.size()) return;

    auto ans = QMessageBox::question(this, "Excluir Perfil SIP",
                                     QString("Deseja excluir o perfil '%1'?").arg(m_profiles[row].name),
                                     QMessageBox::Yes | QMessageBox::No);
    if (ans == QMessageBox::Yes) {
        m_profiles.removeAt(row);
        SettingsManager::instance().saveProfiles(m_profiles);
        refreshProfilesTable();
    }
}
