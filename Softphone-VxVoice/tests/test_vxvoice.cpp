#include <QtTest/QtTest>
#include <QApplication>
#include "ThemeManager.h"
#include "SettingsManager.h"
#include "ContactsManager.h"
#include "UpdateManager.h"

#ifdef HAVE_QT_MULTIMEDIA
#include <QMediaDevices>
#include <QAudioDevice>
#endif

class VxVoiceTestSuite : public QObject {
    Q_OBJECT

private slots:
    void testThemeMappings() {
        const QList<ThemeManager::Theme> themes = {
            ThemeManager::Theme::Dark,
            ThemeManager::Theme::Light,
            ThemeManager::Theme::Purple,
            ThemeManager::Theme::Red,
            ThemeManager::Theme::Win2000,
            ThemeManager::Theme::WinXP,
            ThemeManager::Theme::Win7,
            ThemeManager::Theme::CinnamonLight,
            ThemeManager::Theme::CinnamonDark
        };

        for (auto t : themes) {
            QString str = ThemeManager::themeToString(t);
            QVERIFY(!str.isEmpty());
            QCOMPARE(ThemeManager::themeFromString(str), t);
            QVERIFY(!ThemeManager::instance().themeName(t).isEmpty());
        }
        QVERIFY(ThemeManager::isLightTheme(ThemeManager::Theme::CinnamonLight));
        QVERIFY(!ThemeManager::isLightTheme(ThemeManager::Theme::CinnamonDark));
    }

    void testThemePersistence() {
        auto &sm = SettingsManager::instance();
        const QString original = sm.theme();

        sm.setTheme("Dark");
        QCOMPARE(sm.theme(), QString("Dark"));

        sm.setTheme("Red");
        QCOMPARE(sm.theme(), QString("Red"));

        sm.setTheme(original);
    }

    void testRegistrationStatusPersistence() {
        auto &sm = SettingsManager::instance();
        const int original = sm.registrationStatus();

        sm.setRegistrationStatus(1);
        QCOMPARE(sm.registrationStatus(), 1);

        sm.setRegistrationStatus(2);
        QCOMPARE(sm.registrationStatus(), 2);

        sm.setRegistrationStatus(original);
    }

    void testUpdateManagerConfig() {
        auto &um = UpdateManager::instance();
        QCOMPARE(um.currentVersion(), QString(SettingsManager::APP_VERSION));
        QCOMPARE(um.githubRepoUrl(), QString("https://github.com/ghost-alone1996/VxVoice"));
    }

    void testContactsSearch() {
        auto &cm = ContactsManager::instance();
        int prevCount = cm.contacts().size();

        ContactEntry c;
        c.name = "Teste Automatizado";
        c.extension = "9999";
        c.number = "11999998888";
        c.additionalNumbers = QStringList{"21988887777", "3133334444"};
        c.company = "VxNET";
        QCOMPARE(c.allNumbers().size(), 4);
        cm.addContact(c);

        QCOMPARE(cm.findContactNameByNumber("9999"), QString("Teste Automatizado"));
        QCOMPARE(cm.findContactNameByNumber("21988887777"), QString("Teste Automatizado"));

        auto suggestions = cm.searchContacts("9999");
        QVERIFY(!suggestions.isEmpty());
        auto extraSuggestions = cm.searchContacts("3133334444");
        QVERIFY(!extraSuggestions.isEmpty());

        // Remove o contato de teste adicionado
        if (cm.contacts().size() > prevCount) {
            cm.removeContact(cm.contacts().size() - 1);
        }
        QCOMPARE(cm.contacts().size(), prevCount);
    }

    void testSipProfilesPersistence() {
        auto &sm = SettingsManager::instance();
        QList<SipProfileConfig> backup = sm.profiles();

        SipProfileConfig testProf;
        testProf.id = "prof_test_206";
        testProf.name = "PBX Teste 2.0.6";
        testProf.server = "pbx.teste.local";
        testProf.port = 5080;
        testProf.domain = "teste.local";
        testProf.transport = "TLS";

        QList<SipProfileConfig> updated = backup;
        updated.append(testProf);
        sm.saveProfiles(updated);

        SipProfileConfig loaded = sm.findProfileById("prof_test_206");
        QCOMPARE(loaded.id, QString("prof_test_206"));
        QCOMPARE(loaded.name, QString("PBX Teste 2.0.6"));
        QCOMPARE(loaded.server, QString("pbx.teste.local"));
        QCOMPARE(loaded.port, 5080);
        QCOMPARE(loaded.domain, QString("teste.local"));
        QCOMPARE(loaded.transport, QString("TLS"));

        sm.saveProfiles(backup);
        QCOMPARE(sm.profiles().size(), backup.size());
    }

    void testAutoRecordSettingPersistence() {
        auto &sm = SettingsManager::instance();
        bool original = sm.autoRecord();

        sm.setAutoRecord(false);
        QCOMPARE(sm.autoRecord(), false);

        sm.setAutoRecord(true);
        QCOMPARE(sm.autoRecord(), true);

        sm.setAutoRecord(original);
        QCOMPARE(sm.autoRecord(), original);
    }

    void testAudioDeviceSettingsPersistence() {
        auto &sm = SettingsManager::instance();
        const QString origIn = sm.inputDevice();
        const QString origOut = sm.outputDevice();
        const int origInVol = sm.inputVolume();
        const int origOutVol = sm.outputVolume();

        sm.setInputDevice("Microfone USB Teste");
        sm.setOutputDevice("Headset USB Teste");
        sm.setInputVolume(75);
        sm.setOutputVolume(90);

        QCOMPARE(sm.inputDevice(), QString("Microfone USB Teste"));
        QCOMPARE(sm.outputDevice(), QString("Headset USB Teste"));
        QCOMPARE(sm.inputVolume(), 75);
        QCOMPARE(sm.outputVolume(), 90);

#ifdef HAVE_QT_MULTIMEDIA
        // Garante que a enumeração nativa de dispositivos de áudio do SO funciona sem falhas
        const auto inputs = QMediaDevices::audioInputs();
        const auto outputs = QMediaDevices::audioOutputs();
        for (const auto &dev : inputs) {
            QVERIFY(!dev.description().trimmed().isEmpty());
        }
        for (const auto &dev : outputs) {
            QVERIFY(!dev.description().trimmed().isEmpty());
        }
#endif

        sm.setInputDevice(origIn);
        sm.setOutputDevice(origOut);
        sm.setInputVolume(origInVol);
        sm.setOutputVolume(origOutVol);
    }
};

QTEST_MAIN(VxVoiceTestSuite)
#include "test_vxvoice.moc"
