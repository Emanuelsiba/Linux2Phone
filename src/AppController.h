#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include "linux/capture/PipeWireCapture.h"
#include "linux/playback/OpusAudioReceiver.h"
#include "shared/network/OpusAudioSender.h"

class AppController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString appMode READ appMode NOTIFY appModeChanged)
    Q_PROPERTY(QString connectionState READ connectionState NOTIFY connectionStateChanged)
    Q_PROPERTY(QString connectionMode READ connectionMode NOTIFY connectionModeChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(QString targetAddress READ targetAddress WRITE setTargetAddress NOTIFY targetAddressChanged)
    Q_PROPERTY(QString playerAddress READ playerAddress NOTIFY playerAddressChanged)
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool transmitting READ transmitting NOTIFY transmittingChanged)
    Q_PROPERTY(bool receiving READ receiving NOTIFY receivingChanged)

public:
    explicit AppController(QObject *parent = nullptr);
    ~AppController() override;

    [[nodiscard]] QString appMode() const;
    [[nodiscard]] QString connectionState() const;
    [[nodiscard]] QString connectionMode() const;
    [[nodiscard]] QString statusMessage() const;
    [[nodiscard]] QString targetAddress() const;
    [[nodiscard]] QString playerAddress() const;
    [[nodiscard]] int volume() const;
    [[nodiscard]] bool transmitting() const;
    [[nodiscard]] bool receiving() const;

    Q_INVOKABLE void setAppMode(const QString &mode);
    Q_INVOKABLE void setMode(const QString &mode);
    Q_INVOKABLE void startReceiving();
    Q_INVOKABLE void stopReceiving();
    Q_INVOKABLE void startTransmission(const QString &host);
    Q_INVOKABLE void stopTransmission();

    void setTargetAddress(const QString &address);
    void setVolume(int volume);

signals:
    void appModeChanged();
    void connectionStateChanged();
    void connectionModeChanged();
    void statusMessageChanged();
    void targetAddressChanged();
    void playerAddressChanged();
    void volumeChanged();
    void transmittingChanged();
    void receivingChanged();

private:
    PipeWireCapture m_capture;
    OpusAudioSender m_sender;
    OpusAudioReceiver m_receiver;
    QString m_appMode = QStringLiteral("Server");
    QString m_connectionMode = QStringLiteral("Wi-Fi");
    QString m_targetAddress;
    QString m_connectionState = QStringLiteral("Desconectado");
    QString m_statusMessage =
        QStringLiteral("Pronto para configurar a transmissão.");
    int m_volume = 80;
    bool m_transmitting = false;
    bool m_receiving = false;
    bool m_adbForwarded = false;
    bool m_adbReversed = false;
    QString m_adbExecutable;
    QTimer m_senderMonitor;

    [[nodiscard]] QString findAdbExecutable() const;
    [[nodiscard]] QString runAdbCommand(const QStringList &arguments) const;
    [[nodiscard]] QString createAdbForward();
    [[nodiscard]] QString removeAdbForward();
    [[nodiscard]] QString createAdbReverse();
    [[nodiscard]] QString removeAdbReverse();
};
