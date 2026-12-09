#include "AppController.h"

#include <algorithm>

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

namespace {

constexpr std::uint16_t udpPort = 50005;
constexpr std::uint16_t adbLocalPort = 50006;

} // namespace

AppController::AppController(QObject *parent)
    : QObject(parent)
{
    m_sender.setVolume(static_cast<float>(m_volume) / 100.0F);
    m_senderMonitor.setInterval(500);
    connect(&m_senderMonitor, &QTimer::timeout, this, [this]() {
        if (!m_transmitting || m_sender.running()) {
            return;
        }

        m_capture.stop();
        m_capture.setFrameCallback({});
        m_sender.stop();
        const QString adbError = removeAdbForward();
        m_connectionState = QStringLiteral("Erro");
        m_statusMessage = QStringLiteral("A transmissão falhou.");
        if (!adbError.isEmpty()) {
            m_statusMessage += QStringLiteral(" ") + adbError;
        }
        m_transmitting = false;
        emit connectionStateChanged();
        emit statusMessageChanged();
        emit transmittingChanged();
    });
}

AppController::~AppController()
{
    m_senderMonitor.stop();
    m_capture.stop();
    m_capture.setFrameCallback({});
    m_sender.stop();
    const QString adbError = removeAdbForward();
    if (!adbError.isEmpty()) {
        qWarning().noquote() << adbError;
    }
}

QString AppController::connectionState() const { return m_connectionState; }
QString AppController::connectionMode() const { return m_connectionMode; }
QString AppController::statusMessage() const { return m_statusMessage; }
QString AppController::targetAddress() const { return m_targetAddress; }
int AppController::volume() const { return m_volume; }
bool AppController::transmitting() const { return m_transmitting; }

void AppController::setMode(const QString &mode)
{
    if (m_transmitting) {
        return;
    }

    if (mode != QStringLiteral("Wi-Fi") && mode != QStringLiteral("USB")) {
        return;
    }

    if (m_connectionMode != mode) {
        m_connectionMode = mode;
        emit connectionModeChanged();
    }
}

void AppController::startTransmission(const QString &host)
{
    if (m_transmitting) {
        return;
    }

    const bool usbMode = m_connectionMode == QStringLiteral("USB");
    OpusAudioSender::Transport transport = OpusAudioSender::Transport::Udp;
    QString targetHost = host.trimmed();
    std::uint16_t targetPort = udpPort;
    if (usbMode) {
        const QString forwardError = createAdbForward();
        if (!forwardError.isEmpty()) {
            m_connectionState = QStringLiteral("Erro");
            m_statusMessage = forwardError;
            emit connectionStateChanged();
            emit statusMessageChanged();
            return;
        }
        transport = OpusAudioSender::Transport::Tcp;
        targetHost = QStringLiteral("127.0.0.1");
        targetPort = adbLocalPort;
    } else {
        setTargetAddress(targetHost);
    }

    const QString senderError = m_sender.start(targetHost, targetPort, transport);
    if (!senderError.isEmpty()) {
        const QString adbError = removeAdbForward();
        m_connectionState = QStringLiteral("Erro");
        m_statusMessage = senderError;
        if (!adbError.isEmpty()) {
            m_statusMessage += QStringLiteral(" ") + adbError;
        }
        emit connectionStateChanged();
        emit statusMessageChanged();
        return;
    }

    m_capture.setFrameCallback([this](const std::vector<float> &samples) {
        m_sender.pushSamples(samples);
    });

    const QString error = m_capture.start();
    if (!error.isEmpty()) {
        m_capture.setFrameCallback({});
        m_sender.stop();
        const QString adbError = removeAdbForward();
        m_connectionState = QStringLiteral("Erro");
        m_statusMessage = error;
        if (!adbError.isEmpty()) {
            m_statusMessage += QStringLiteral(" ") + adbError;
        }
        emit connectionStateChanged();
        emit statusMessageChanged();
        return;
    }

    m_connectionState = QStringLiteral("Transmitindo");
    m_statusMessage = usbMode
        ? QStringLiteral("Enviando áudio Opus via USB/ADB.")
        : QStringLiteral("Enviando áudio Opus para %1:%2.")
              .arg(targetHost)
              .arg(udpPort);
    m_transmitting = true;
    m_senderMonitor.start();
    emit connectionStateChanged();
    emit statusMessageChanged();
    emit transmittingChanged();
}

void AppController::stopTransmission()
{
    if (!m_transmitting) {
        return;
    }

    m_capture.stop();
    m_capture.setFrameCallback({});
    m_sender.stop();
    m_senderMonitor.stop();
    const QString adbError = removeAdbForward();
    m_connectionState = QStringLiteral("Desconectado");
    m_statusMessage = adbError.isEmpty()
        ? QStringLiteral("Transmissão interrompida.")
        : QStringLiteral("Transmissão interrompida. %1").arg(adbError);
    m_transmitting = false;
    emit connectionStateChanged();
    emit statusMessageChanged();
    emit transmittingChanged();
}

QString AppController::findAdbExecutable() const
{
    const QString pathAdb = QStandardPaths::findExecutable(QStringLiteral("adb"));
    if (!pathAdb.isEmpty()) {
        return pathAdb;
    }

    QStringList sdkRoots{
        qEnvironmentVariable("ANDROID_SDK_ROOT"),
        qEnvironmentVariable("ANDROID_HOME")
    };
    for (const QString &sdkRoot : sdkRoots) {
        if (sdkRoot.isEmpty()) {
            continue;
        }
        const QString candidate =
            QDir(sdkRoot).filePath(QStringLiteral("platform-tools/adb"));
        if (QFileInfo::exists(candidate) && QFileInfo(candidate).isExecutable()) {
            return candidate;
        }
    }
    return {};
}

QString AppController::runAdbCommand(const QStringList &arguments) const
{
    if (m_adbExecutable.isEmpty()) {
        return QStringLiteral(
            "ADB não encontrado. Instale Android SDK Platform-Tools ou configure "
            "ANDROID_HOME/PATH.");
    }

    QProcess process;
    process.start(m_adbExecutable, arguments);
    if (!process.waitForStarted(3000)) {
        return QStringLiteral("Não foi possível iniciar o ADB: %1")
            .arg(process.errorString());
    }
    if (!process.waitForFinished(10000)) {
        process.kill();
        process.waitForFinished();
        return QStringLiteral("O comando ADB excedeu o tempo limite.");
    }

    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        QString details = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        if (details.isEmpty()) {
            details = QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();
        }
        return QStringLiteral("ADB falhou: %1")
            .arg(details.isEmpty()
                     ? QStringLiteral("verifique a ligação USB e autorize a depuração USB.")
                     : details);
    }
    return {};
}

QString AppController::createAdbForward()
{
    if (m_adbForwarded) {
        return {};
    }
    m_adbExecutable = findAdbExecutable();
    const QString error = runAdbCommand({
        QStringLiteral("forward"),
        QStringLiteral("tcp:%1").arg(adbLocalPort),
        QStringLiteral("tcp:%1").arg(udpPort)
    });
    if (error.isEmpty()) {
        m_adbForwarded = true;
    }
    return error;
}

QString AppController::removeAdbForward()
{
    if (!m_adbForwarded) {
        return {};
    }
    const QString error = runAdbCommand({
        QStringLiteral("forward"),
        QStringLiteral("--remove"),
        QStringLiteral("tcp:%1").arg(adbLocalPort)
    });
    m_adbForwarded = false;
    return error;
}

void AppController::setTargetAddress(const QString &address)
{
    const QString trimmed = address.trimmed();
    if (m_targetAddress == trimmed) {
        return;
    }

    m_targetAddress = trimmed;
    emit targetAddressChanged();
}

void AppController::setVolume(int volume)
{
    volume = std::clamp(volume, 0, 100);
    if (m_volume == volume) {
        return;
    }

    m_volume = volume;
    m_sender.setVolume(static_cast<float>(m_volume) / 100.0F);
    emit volumeChanged();
}
