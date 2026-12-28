#include "TopotekCamera.h"

#include "QGCLoggingCategory.h"

#include <QtCore/QSettings>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QUdpSocket>

#include <cmath>
#include <utility>

QGC_LOGGING_CATEGORY(TopotekCameraLog, "BigEye.TopotekCamera")

namespace {
constexpr const char *kGroup = "BigEye/Camera";
constexpr const char *kDefaultHost = "192.168.144.108";   // ArduPilot's documented default for Topotek
constexpr int kDefaultPort = 9003;                        // the port the camera listens on for commands

constexpr char kSrc = 'U';
constexpr char kDstSystem = 'D';    // system and image: photo, recording, picture layout, SD card
constexpr char kDstGimbal = 'G';    // gimbal: angles, rates, mode, version, model
constexpr char kDstLens   = 'M';    // lens: zoom, focus

constexpr int kTickMs = 250;
constexpr qint64 kOnlineMs = 2500;      ///< no reply for this long: the camera counts as lost
constexpr qint64 kAttitudeStaleMs = 1500;
constexpr qint64 kZoomStaleMs = 5000;
constexpr int kPacketMin = 12;
constexpr int kPacketMax = 72;
} // namespace

TopotekCamera::TopotekCamera(QObject *parent)
    : QObject(parent)
{
    QSettings settings;
    settings.beginGroup(kGroup);
    _host = settings.value(QStringLiteral("host"), QString::fromLatin1(kDefaultHost)).toString();
    _port = settings.value(QStringLiteral("port"), kDefaultPort).toInt();
    _enabled = settings.value(QStringLiteral("enabled"), true).toBool();
    _zoomScale = qBound(1, settings.value(QStringLiteral("zoomScale"), 10).toInt(), 1000);
    _pitchMin = qBound(-90.0, settings.value(QStringLiteral("pitchMin"), -90.0).toDouble(), 0.0);
    _pitchMax = qBound(0.0, settings.value(QStringLiteral("pitchMax"), 45.0).toDouble(), 120.0);
    _aimSpeed = qBound(1, settings.value(QStringLiteral("aimSpeed"), 60).toInt(), 99);
    _streamUrl = settings.value(QStringLiteral("streamUrl")).toString();
    _streamUrlAlt = settings.value(QStringLiteral("streamUrlAlt")).toString();
    settings.endGroup();

    _timer.setInterval(kTickMs);
    (void) connect(&_timer, &QTimer::timeout, this, &TopotekCamera::_tick);
    if (_enabled) {
        _open();
    }
}

TopotekCamera::~TopotekCamera()
{
    _close();
}

// ---------------------------------------------------------------------------- settings

void TopotekCamera::setHost(const QString &v)
{
    const QString trimmed = v.trimmed();
    if (trimmed == _host) {
        return;
    }
    _host = trimmed;
    _save();
    if (_enabled) {
        _close();
        _open();
    }
    emit settingsChanged();
    emit changed();
}

void TopotekCamera::setPort(int v)
{
    const int port = qBound(1, v, 65535);
    if (port == _port) {
        return;
    }
    _port = port;
    _save();
    if (_enabled) {
        _close();
        _open();
    }
    emit settingsChanged();
    emit changed();
}

void TopotekCamera::setEnabled(bool v)
{
    if (v == _enabled) {
        return;
    }
    _enabled = v;
    _save();
    if (_enabled) {
        _open();
    } else {
        _close();
    }
    emit settingsChanged();
    emit changed();
}

void TopotekCamera::setZoomScale(int v)
{
    const int scale = qBound(1, v, 1000);
    if (scale == _zoomScale) {
        return;
    }
    _zoomScale = scale;
    _save();
    emit settingsChanged();
    emit changed();
}

void TopotekCamera::setPitchMin(double v)
{
    const double value = qBound(-90.0, v, 0.0);
    if (qFuzzyCompare(value, _pitchMin)) {
        return;
    }
    _pitchMin = value;
    _save();
    emit settingsChanged();
}

void TopotekCamera::setPitchMax(double v)
{
    const double value = qBound(0.0, v, 120.0);
    if (qFuzzyCompare(value, _pitchMax)) {
        return;
    }
    _pitchMax = value;
    _save();
    emit settingsChanged();
}

void TopotekCamera::setAimSpeed(int v)
{
    const int value = qBound(1, v, 99);
    if (value == _aimSpeed) {
        return;
    }
    _aimSpeed = value;
    _save();
    emit settingsChanged();
}

QString TopotekCamera::streamUrl() const
{
    // Topotek serves its own RTSP: stream=0 is the full-size picture, stream=1 the small one
    return _streamUrl.isEmpty() ? QStringLiteral("rtsp://%1:554/stream=0").arg(_host) : _streamUrl;
}

QString TopotekCamera::streamUrlAlt() const
{
    return _streamUrlAlt.isEmpty() ? QStringLiteral("rtsp://%1:554/stream=1").arg(_host) : _streamUrlAlt;
}

void TopotekCamera::setStreamUrl(const QString &v)
{
    const QString url = v.trimmed();
    if (url == _streamUrl) {
        return;
    }
    _streamUrl = url;
    _save();
    emit settingsChanged();
}

void TopotekCamera::setStreamUrlAlt(const QString &v)
{
    const QString url = v.trimmed();
    if (url == _streamUrlAlt) {
        return;
    }
    _streamUrlAlt = url;
    _save();
    emit settingsChanged();
}

void TopotekCamera::_save()
{
    QSettings settings;
    settings.beginGroup(kGroup);
    settings.setValue(QStringLiteral("host"), _host);
    settings.setValue(QStringLiteral("port"), _port);
    settings.setValue(QStringLiteral("enabled"), _enabled);
    settings.setValue(QStringLiteral("zoomScale"), _zoomScale);
    settings.setValue(QStringLiteral("pitchMin"), _pitchMin);
    settings.setValue(QStringLiteral("pitchMax"), _pitchMax);
    settings.setValue(QStringLiteral("aimSpeed"), _aimSpeed);
    settings.setValue(QStringLiteral("streamUrl"), _streamUrl);
    settings.setValue(QStringLiteral("streamUrlAlt"), _streamUrlAlt);
    settings.endGroup();
}

// ---------------------------------------------------------------------------- state

bool TopotekCamera::online() const
{
    return _lastReply.isValid() && _lastReply.elapsed() < kOnlineMs;
}

bool TopotekCamera::attitudeKnown() const
{
    return _lastAttitude.isValid() && _lastAttitude.elapsed() < kAttitudeStaleMs;
}

bool TopotekCamera::zoomKnown() const
{
    return _zoomSeen && _lastZoom.isValid() && _lastZoom.elapsed() < kZoomStaleMs;
}

double TopotekCamera::zoom() const
{
    if (!zoomKnown()) {
        return qQNaN();
    }
    return double(_zoomRaw) / double(_zoomScale);
}

QString TopotekCamera::status() const
{
    if (!_enabled) {
        return tr("вимкнено в налаштуваннях");
    }
    if (!_socket) {
        return tr("сокет не відкрито");
    }
    if (!online()) {
        return tr("немає відповіді від %1:%2").arg(_host).arg(_port);
    }
    if (!_model.isEmpty()) {
        return tr("на зв'язку · %1").arg(_model);
    }
    return tr("на зв'язку");
}

void TopotekCamera::_setLastMessage(const QString &text)
{
    _lastMessage = text;
    emit lastMessageChanged();
}

// ---------------------------------------------------------------------------- link

void TopotekCamera::_open()
{
    if (_socket || _host.isEmpty()) {
        return;
    }
    _socket = new QUdpSocket(this);
    (void) connect(_socket, &QUdpSocket::readyRead, this, &TopotekCamera::_readDatagrams);
    // Bound rather than connected: the socket holds a local port from the first moment, so the
    // camera's replies land on it, and a command never waits on a connection state
    if (!_socket->bind(QHostAddress::AnyIPv4, 0)) {
        qCWarning(TopotekCameraLog) << "bind failed" << _socket->errorString();
    }
    _timer.start();
    qCDebug(TopotekCameraLog) << "camera link to" << _host << _port;
    emit changed();
}

void TopotekCamera::_close()
{
    _timer.stop();
    if (_socket) {
        _socket->deleteLater();
        _socket = nullptr;
    }
    _lastReply.invalidate();
    _lastAttitude.invalidate();
    _lastZoom.invalidate();
    _zoomSeen = false;
    _followSent = false;
    _buffer.clear();
    emit changed();
    emit attitudeChanged();
}

void TopotekCamera::_tick()
{
    if (!_socket) {
        return;
    }
    ++_step;

    // The camera streams its angles for a while once asked, so the ask is repeated every second
    if (_step % 4 == 0) {
        _sendByte(kDstGimbal, "GIA", true, 0x01);
    }
    // Zoom level: the only way to show a real magnification rather than a guess.
    // While the lens is moving it is asked every tick, otherwise once a second.
    if ((_zoomDir != 0) || (_step % 4 == 2)) {
        _send(kDstLens, "ZOM", false, QByteArray());
    }
    // SD card: asked for the remaining capacity, which also answers whether a card is there
    if (_step % 20 == 0) {
        _sendByte(kDstSystem, "SDC", false, 0x00);
    }
    if ((_step % 12 == 0) && (_trackState == TrackUnknown)) {
        _sendByte(kDstSystem, "TRC", false, 0x00);
    }
    if (_step % 20 == 4) {
        if (_model.isEmpty()) {
            _sendByte(kDstGimbal, "PA2", false, 0x00);
        }
        if (_firmware.isEmpty()) {
            _sendByte(kDstGimbal, "VSN", false, 0x00);
        }
    }
    // The camera follows the airframe's nose (Roman, 28.12): that mode is set once the camera
    // answers, so a power cycle or a swap to another camera cannot leave it holding a heading
    if (online() && !_followSent) {
        _followSent = true;
        _sendByte(kDstGimbal, "PTZ", true, 0x07);
    }
    if (_step % 4 == 0) {
        emit changed();                 // online, status and the readings the panel shows
    }
}

char TopotekCamera::_hexChar(quint8 nibble)
{
    return nibble <= 9 ? char('0' + nibble) : char('A' + nibble - 10);
}

QByteArray TopotekCamera::_hex2(quint8 value)
{
    QByteArray out(2, '0');
    out[0] = _hexChar((value >> 4) & 0x0f);
    out[1] = _hexChar(value & 0x0f);
    return out;
}

bool TopotekCamera::_hexValue(const QByteArray &text, int offset, int length, quint32 &out)
{
    if (text.size() < offset + length) {
        return false;
    }
    bool ok = false;
    const quint32 value = text.mid(offset, length).toUInt(&ok, 16);
    if (ok) {
        out = value;
    }
    return ok;
}

void TopotekCamera::_send(char dst, const char *id, bool write, const QByteArray &data, bool fixedLen)
{
    if (!_socket || (data.size() > 0x0f)) {
        return;
    }
    QByteArray frame;
    frame.reserve(kPacketMin + data.size());
    frame.append('#');
    frame.append(fixedLen ? 'T' : 't');
    frame.append(fixedLen ? 'P' : 'p');
    frame.append(kSrc);
    frame.append(dst);
    frame.append(_hexChar(quint8(data.size())));
    frame.append(write ? 'w' : 'r');
    frame.append(id, 3);
    frame.append(data);

    quint8 crc = 0;
    for (const char byte : std::as_const(frame)) {
        crc += quint8(byte);
    }
    frame.append(_hexChar((crc >> 4) & 0x0f));
    frame.append(_hexChar(crc & 0x0f));

    if (_socket->writeDatagram(frame, QHostAddress(_host), quint16(_port)) < 0) {
        qCWarning(TopotekCameraLog) << "send failed" << _socket->errorString();
    }
}

void TopotekCamera::_readDatagrams()
{
    if (!_socket) {
        return;
    }
    while (_socket->hasPendingDatagrams()) {
        QByteArray datagram(int(_socket->pendingDatagramSize()), Qt::Uninitialized);
        const qint64 read = _socket->readDatagram(datagram.data(), datagram.size());
        if (read <= 0) {
            continue;
        }
        datagram.truncate(int(read));
        _buffer.append(datagram);
        if (_buffer.size() > 4 * kPacketMax) {
            _buffer = _buffer.right(2 * kPacketMax);
        }

        // Frames can share a datagram or be split across two, so the buffer is walked frame by frame
        for (;;) {
            const int start = _buffer.indexOf('#');
            if (start < 0) {
                _buffer.clear();
                break;
            }
            if (start > 0) {
                _buffer.remove(0, start);
            }
            if (_buffer.size() < kPacketMin) {
                break;
            }
            const char h2 = _buffer.at(1);
            const char h3 = _buffer.at(2);
            if (((h2 != 'T') && (h2 != 't')) || ((h3 != 'P') && (h3 != 'p'))) {
                _buffer.remove(0, 1);
                continue;
            }
            quint32 dataLen = 0;
            if (!_hexValue(_buffer, 5, 1, dataLen)) {
                _buffer.remove(0, 1);
                continue;
            }
            const int frameLen = kPacketMin + int(dataLen);
            if (_buffer.size() < frameLen) {
                break;                      // the rest has not arrived yet
            }
            quint8 crc = 0;
            for (int i = 0; i < frameLen - 2; ++i) {
                crc += quint8(_buffer.at(i));
            }
            quint32 crcSent = 0;
            const bool crcRead = _hexValue(_buffer, frameLen - 2, 2, crcSent);
            if (!crcRead || (quint8(crcSent) != crc)) {
                qCDebug(TopotekCameraLog) << "bad crc" << _buffer.left(frameLen);
                _buffer.remove(0, 1);
                continue;
            }
            const char sender = _buffer.at(3);
            const QByteArray id = _buffer.mid(7, 3);
            const QByteArray data = _buffer.mid(10, int(dataLen));
            _buffer.remove(0, frameLen);
            _handleFrame(sender, id, data);
        }
    }
}

void TopotekCamera::_handleFrame(char dst, const QByteArray &id, const QByteArray &data)
{
    Q_UNUSED(dst);
    _lastReply.start();

    if (id == "GIA") {
        // yaw, pitch, roll, each four hex characters in hundredths of a degree; the protocol counts
        // pitch positive downwards, the interface negative (as on the Stab-K tilt scale)
        quint32 yawRaw = 0;
        quint32 pitchRaw = 0;
        quint32 rollRaw = 0;
        if (_hexValue(data, 0, 4, yawRaw) && _hexValue(data, 4, 4, pitchRaw) && _hexValue(data, 8, 4, rollRaw)) {
            _yaw = qint16(yawRaw) / 100.0;
            _pitch = -qint16(pitchRaw) / 100.0;
            _roll = qint16(rollRaw) / 100.0;
            _lastAttitude.start();
            emit attitudeChanged();
        }
        return;
    }
    if (id == "ZOM") {
        quint32 raw = 0;
        // The driver never reads this reply, so its width is not documented there: four hex
        // characters are tried first, then two. zoomScale turns the number into a magnification.
        if (_hexValue(data, 0, 4, raw) || _hexValue(data, 0, 2, raw)) {
            _zoomRaw = raw;
            _zoomSeen = true;
            _lastZoom.start();
            emit changed();
        }
        return;
    }
    if (id == "REC") {
        const bool recording = (data.size() > 0) && (data.at(0) == '1' || (data.size() > 1 && data.at(1) == '1'));
        if (recording != _recording) {
            _recording = recording;
            _setLastMessage(recording ? tr("Камера: запис почався") : tr("Камера: запис зупинено"));
        }
        emit changed();
        return;
    }
    if (id == "SDC") {
        if (data.startsWith("NNNN")) {
            if (_sdState != 2) {
                _setLastMessage(tr("Камера: немає SD-картки або вона несправна"));
            }
            _sdState = 2;
            _sdText = tr("немає або несправна");
        } else {
            _sdState = 1;
            _sdText = QString::fromLatin1(data).trimmed();
        }
        emit changed();
        return;
    }
    if (id == "PIP") {
        quint32 raw = 0;
        if (_hexValue(data, 0, 2, raw) && (raw <= LensSubOnly)) {
            _lens = int(raw);
            emit changed();
        }
        return;
    }
    if (id == "TRC") {
        if (!data.isEmpty()) {
            switch (data.at(0)) {
            case '0': _trackState = TrackOff; break;
            case '1': _trackState = TrackWaiting; break;
            case '2': _trackState = TrackRunning; break;
            case '4': _trackState = TrackUnsupported; break;
            default: _trackState = TrackUnknown; break;
            }
            emit changed();
        }
        return;
    }
    if (id == "PA2") {
        const QString model = QString::fromLatin1(data).trimmed();
        if (!model.isEmpty() && (model != _model)) {
            _model = model;
            emit changed();
        }
        return;
    }
    if (id == "VSN") {
        const QString version = QString::fromLatin1(data).trimmed();
        if (!version.isEmpty() && (version != _firmware)) {
            _firmware = version;
            emit changed();
        }
        return;
    }
    qCDebug(TopotekCameraLog) << "unhandled reply" << id << data;
}

// ---------------------------------------------------------------------------- commands

void TopotekCamera::takePhoto(int bands)
{
    if (_sdState == 2) {
        _setLastMessage(tr("Фото не зроблено: немає SD-картки"));
        return;
    }
    const quint8 value = (bands == PhotoDay || bands == PhotoIr || bands == PhotoBothTemp)
                         ? quint8(bands) : quint8(PhotoBoth);
    _sendByte(kDstSystem, "CAP", true, value);
    _setLastMessage(tr("Фото"));
}

void TopotekCamera::setRecording(bool on)
{
    if (on && (_sdState == 2)) {
        _setLastMessage(tr("Запис не почато: немає SD-картки"));
        return;
    }
    _sendByte(kDstSystem, "REC", true, on ? 0x01 : 0x00);
    // The camera answers with REC; until then the button shows the command that went out
    _sendByte(kDstSystem, "REC", false, 0x00);
}

void TopotekCamera::toggleRecording()
{
    setRecording(!_recording);
}

void TopotekCamera::zoomStep(int dir)
{
    const int clamped = (dir > 0) ? 1 : ((dir < 0) ? -1 : 0);
    // 00 stop, 01 out, 02 in
    const quint8 value = (clamped > 0) ? 0x02 : ((clamped < 0) ? 0x01 : 0x00);
    _sendByte(kDstLens, "ZMC", true, value);
    if (clamped == 0) {
        // the driver re-sends the stop once, because losing it leaves the lens running
        _sendByte(kDstLens, "ZMC", true, 0x00);
    }
    _zoomDir = clamped;
    requestZoom();
    emit changed();
}

void TopotekCamera::requestZoom()
{
    _send(kDstLens, "ZOM", false, QByteArray());
}

void TopotekCamera::setLens(int lens)
{
    if ((lens < LensMainOnly) || (lens > LensSubOnly)) {
        return;
    }
    _sendByte(kDstSystem, "PIP", true, quint8(lens));
    _lens = lens;
    emit changed();
}

void TopotekCamera::nextLens()
{
    _sendByte(kDstSystem, "PIP", true, 0x0a);
    _lens = LensUnknown;            // the camera reports which layout it ended on
    emit changed();
}

void TopotekCamera::setPitchYaw(double pitchDeg, double yawDeg, int speed)
{
    setPitch(pitchDeg, speed);
    const int rate = (speed > 0) ? speed : _aimSpeed;

    const int yawCd = qBound(-18000, int(std::lround(yawDeg * 100.0)), 18000);
    QByteArray data(6, '0');
    const QByteArray yawHex = QByteArray::number(quint16(qint16(yawCd)), 16).toUpper().rightJustified(4, '0');
    const QByteArray speedHex = _hex2(quint8(qBound(1, rate, 99)));
    data.replace(0, 4, yawHex);
    data.replace(4, 2, speedHex);
    _send(kDstGimbal, "GAY", true, data, false);
}

void TopotekCamera::setPitch(double pitchDeg, int speed)
{
    // the protocol counts pitch positive downwards
    const double clamped = qBound(_pitchMin, pitchDeg, _pitchMax);
    const int pitchCd = qBound(-9000, int(std::lround(-clamped * 100.0)), 9000);
    QByteArray data(6, '0');
    const QByteArray pitchHex = QByteArray::number(quint16(qint16(pitchCd)), 16).toUpper().rightJustified(4, '0');
    const QByteArray speedHex = _hex2(quint8(qBound(1, speed > 0 ? speed : _aimSpeed, 99)));
    data.replace(0, 4, pitchHex);
    data.replace(4, 2, speedHex);
    _send(kDstGimbal, "GIP", true, data, false);
}

void TopotekCamera::setRates(double pitchRate, double yawRate)
{
    const auto raw = [](double rate) {
        return quint8(qint8(qBound(-99, int(std::lround(rate)), 99)));
    };
    QByteArray data;
    data.append(_hex2(raw(yawRate)));
    data.append(_hex2(raw(-pitchRate)));   // positive downwards, as above
    data.append(_hex2(0));
    _send(kDstGimbal, "YPR", true, data, false);
}

void TopotekCamera::stopMotion()
{
    _sendByte(kDstGimbal, "PTZ", true, 0x00);
}

void TopotekCamera::goHome()
{
    _sendByte(kDstGimbal, "PTZ", true, 0x05);
    _setLastMessage(tr("Камера: у початкове положення"));
}

void TopotekCamera::setYawLock(bool lock)
{
    _sendByte(kDstGimbal, "PTZ", true, lock ? 0x06 : 0x07);
    _setLastMessage(lock ? tr("Камера: тримає напрямок") : tr("Камера: за курсом борту"));
}

void TopotekCamera::trackStop()
{
    _sendByte(kDstSystem, "TRC", true, 0x01);
    _trackState = TrackOff;
    emit changed();
}
