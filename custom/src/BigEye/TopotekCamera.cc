#include "TopotekCamera.h"

#include "TopotekFrame.h"

#include "QGCLoggingCategory.h"

#include <QtCore/QSettings>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QUdpSocket>

#include <cmath>
#include <utility>

QGC_LOGGING_CATEGORY(TopotekCameraLog, "BigEye.TopotekCamera")

namespace {
constexpr const char *kGroup = "BigEye/Camera";
constexpr const char *kDefaultHost = "192.168.144.108";
constexpr int kDefaultPort = 9003;      // the camera's ControlPortConfig
constexpr int kDefaultRxPort = 9004;    // where the camera sends, confirmed on the wire

constexpr char kSrc = 'P';          // network client, what the camera's own program uses for almost everything
// The one exception, straight out of a capture of that program: it sends the rate commands
// GSP and GSY with 'U'. With 'P' this camera accepts the frame's CRC but does not move, which
// is why the arrow buttons did nothing while the angle buttons worked (Roman, 29.12 on the bench).
constexpr char kSrcRate = 'U';
constexpr char kDstSystem = 'D';    // system and image: photo, recording, picture layout, SD card
constexpr char kDstGimbal = 'G';    // gimbal: rates, angles, mode, version, model
constexpr char kDstLens   = 'M';    // lens: zoom, focus, rangefinder

constexpr int kTickMs = 100;
constexpr qint64 kOnlineMs = 2500;
constexpr qint64 kTempStaleMs = 3000;
constexpr int kPacketMin = 12;
constexpr int kPacketMax = 72;
constexpr int kMaxRaw = 99;         // the speed commands take -99..99
constexpr double kAimDoneDeg = 1.0;
constexpr int kZoomStepMax = 80;    // the range ODZ was seen to cover, ×1 .. full optical zoom
constexpr int kDigitalZoomMax = 16;
constexpr int kBitrateMaxMbit = 8;
// Degrees per second to the camera's own rate unit, from Topotek's ArduPilot driver.
constexpr double kRateConversion = 1.220740379;
} // namespace

TopotekCamera::TopotekCamera(QObject *parent)
    : QObject(parent)
{
    QSettings settings;
    settings.beginGroup(kGroup);
    _host = settings.value(QStringLiteral("host"), QString::fromLatin1(kDefaultHost)).toString();
    _port = settings.value(QStringLiteral("port"), kDefaultPort).toInt();
    _rxPort = settings.value(QStringLiteral("rxPort"), kDefaultRxPort).toInt();
    _enabled = settings.value(QStringLiteral("enabled"), true).toBool();
    _pitchMin = qBound(-90.0, settings.value(QStringLiteral("pitchMin"), -90.0).toDouble(), 0.0);
    _pitchMax = qBound(0.0, settings.value(QStringLiteral("pitchMax"), 45.0).toDouble(), 120.0);
    _aimSpeed = qBound(1, settings.value(QStringLiteral("aimSpeed"), 60).toInt(), kMaxRaw);
    _degPerSec = qBound(1.0, settings.value(QStringLiteral("degPerSec"), 40.0).toDouble(), 200.0);
    _zoomSweepSec = qBound(0.5, settings.value(QStringLiteral("zoomSweepSec"), 6.0).toDouble(), 60.0);
    _zoomMax = qBound(1.0, settings.value(QStringLiteral("zoomMax"), 10.0).toDouble(), 100.0);
    _autoVideo = settings.value(QStringLiteral("autoVideo"), true).toBool();
    _rtspTcpOnly = settings.value(QStringLiteral("rtspTcpOnly"), false).toBool();
    _angleCommands = settings.value(QStringLiteral("angleCommands"), true).toBool();
    _ownRtsp = settings.value(QStringLiteral("ownRtsp"), true).toBool();
    _irAspect = settings.value(QStringLiteral("irAspect"), false).toBool();
    // Write it back straight away: the video pipeline reads this key on its own, and until the
    // user changes something there would be no key for it to find.
    settings.setValue(QStringLiteral("rtspTcpOnly"), _rtspTcpOnly);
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
    emit settingsChanged();
    emit changed();
}

void TopotekCamera::setRxPort(int v)
{
    const int port = qBound(1, v, 65535);
    if (port == _rxPort) {
        return;
    }
    _rxPort = port;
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

void TopotekCamera::setAngleCommands(bool v)
{
    if (v == _angleCommands) {
        return;
    }
    _angleCommands = v;
    _save();
    emit angleCommandsChanged();
}

void TopotekCamera::setOwnRtsp(bool v)
{
    if (v == _ownRtsp) {
        return;
    }
    _ownRtsp = v;
    _save();
    emit ownRtspChanged();
}

void TopotekCamera::setIrAspect(bool v)
{
    if (v == _irAspect) {
        return;
    }
    _irAspect = v;
    _save();
    emit irAspectChanged();
}

void TopotekCamera::setAimSpeed(int v)
{
    const int value = qBound(1, v, kMaxRaw);
    if (value == _aimSpeed) {
        return;
    }
    _aimSpeed = value;
    _save();
    emit settingsChanged();
}

void TopotekCamera::setDegPerSec(double v)
{
    const double value = qBound(1.0, v, 200.0);
    if (qFuzzyCompare(value, _degPerSec)) {
        return;
    }
    _degPerSec = value;
    _save();
    emit settingsChanged();
}

void TopotekCamera::setZoomSweepSec(double v)
{
    const double value = qBound(0.5, v, 60.0);
    if (qFuzzyCompare(value, _zoomSweepSec)) {
        return;
    }
    _zoomSweepSec = value;
    _save();
    emit settingsChanged();
}

void TopotekCamera::setZoomMax(double v)
{
    const double value = qBound(1.0, v, 100.0);
    if (qFuzzyCompare(value, _zoomMax)) {
        return;
    }
    _zoomMax = value;
    _save();
    emit settingsChanged();
}

QString TopotekCamera::streamUrl() const
{
    // stream=0 is the picture-in-picture view on this camera, stream=1 the thermal one.
    // No trailing slash: the camera maker's own ground station (QGroundControl with stock
    // GStreamer rtspsrc) opens "stream=0" and gets SETUP stream=0/realvideo answered, and VLC
    // plays "stream=0" but fails on "stream=0/". Both seen on the target PC, 30.12.2026.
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
    settings.setValue(QStringLiteral("rxPort"), _rxPort);
    settings.setValue(QStringLiteral("enabled"), _enabled);
    settings.setValue(QStringLiteral("pitchMin"), _pitchMin);
    settings.setValue(QStringLiteral("pitchMax"), _pitchMax);
    settings.setValue(QStringLiteral("aimSpeed"), _aimSpeed);
    settings.setValue(QStringLiteral("degPerSec"), _degPerSec);
    settings.setValue(QStringLiteral("zoomSweepSec"), _zoomSweepSec);
    settings.setValue(QStringLiteral("zoomMax"), _zoomMax);
    settings.setValue(QStringLiteral("autoVideo"), _autoVideo);
    settings.setValue(QStringLiteral("angleCommands"), _angleCommands);
    settings.setValue(QStringLiteral("ownRtsp"), _ownRtsp);
    settings.setValue(QStringLiteral("irAspect"), _irAspect);
    settings.setValue(QStringLiteral("rtspTcpOnly"), _rtspTcpOnly);
    settings.setValue(QStringLiteral("streamUrl"), _streamUrl);
    settings.setValue(QStringLiteral("streamUrlAlt"), _streamUrlAlt);
    settings.endGroup();
}

// ---------------------------------------------------------------------------- state

bool TopotekCamera::online() const
{
    return _lastReply.isValid() && _lastReply.elapsed() < kOnlineMs;
}

bool TopotekCamera::temperatureKnown() const
{
    return !std::isnan(_temperature) && _lastTemp.isValid() && _lastTemp.elapsed() < kTempStaleMs;
}

QString TopotekCamera::status() const
{
    if (!_enabled) {
        return tr("вимкнено в налаштуваннях");
    }
    if (!_socket) {
        return tr("порт %1 зайнятий іншою програмою").arg(_rxPort);
    }
    if (!online()) {
        return tr("немає телеметрії на порт %1").arg(_rxPort);
    }
    return _model.isEmpty() ? tr("на зв'язку") : tr("на зв'язку · %1").arg(_model);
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
    // Bound to the port the camera sends to: it answers there, not to whichever port asked
    if (!_socket->bind(QHostAddress::AnyIPv4, quint16(_rxPort), QUdpSocket::ShareAddress)) {
        qCWarning(TopotekCameraLog) << "bind" << _rxPort << "failed:" << _socket->errorString();
        _socket->deleteLater();
        _socket = nullptr;
        emit changed();
        return;
    }
    _lastStep.start();
    _timer.start();
    qCDebug(TopotekCameraLog) << "camera" << _host << _port << "listening on" << _rxPort;
    emit changed();
}

void TopotekCamera::reconnect()
{
    if (!_enabled) {
        return;
    }
    qCDebug(TopotekCameraLog) << "reconnect requested";
    _close();
    _open();
    _setLastMessage(tr("керування камерою перепідключено"));
}

void TopotekCamera::_close()
{
    _timer.stop();
    if (_socket) {
        _socket->close();       // frees the port now, so a reopen right after can bind it again
        _socket->deleteLater();
        _socket = nullptr;
    }
    _lastReply.invalidate();
    _lastTemp.invalidate();
    _followSent = false;
    _pitchRaw = 0;
    _yawRaw = 0;
    _zoomDir = 0;
    _aimTarget = qQNaN();
    _buffer.clear();
    emit changed();
    emit attitudeChanged();
}

// Keeps our own idea of where the gimbal points and how far the lens has zoomed, because this
// camera reports neither. Both are estimates and the interface says so.
void TopotekCamera::_integrate()
{
    if (!_lastStep.isValid()) {
        _lastStep.start();
        return;
    }
    const double dt = _lastStep.restart() / 1000.0;
    if (dt <= 0 || dt > 1.0) {
        return;                     // a long gap means the app was busy; do not invent movement
    }
    bool moved = false;
    if ((_pitchRaw != 0) && !_attitudeReported) {
        _pitch = qBound(_pitchMin, _pitch + (_pitchRaw / double(kMaxRaw)) * _degPerSec * dt, _pitchMax);
        moved = true;
    }
    if ((_yawRaw != 0) && !_attitudeReported) {
        _yaw += (_yawRaw / double(kMaxRaw)) * _degPerSec * dt;
        _yaw = qBound(-180.0, _yaw, 180.0);
        moved = true;
    }
    if ((_zoomDir != 0) && !_zoomReported && (_zoomSweepSec > 0)) {
        const double perSec = (_zoomMax - 1.0) / _zoomSweepSec;
        _zoom = qBound(1.0, _zoom + _zoomDir * perSec * dt, _zoomMax);
        emit changed();
    }
    if (moved) {
        emit attitudeChanged();
    }
}

void TopotekCamera::_tick()
{
    if (!_socket) {
        return;
    }
    ++_step;
    _integrate();

    // Driving to a commanded angle: slow down near it, stop on arrival
    if (!std::isnan(_aimTarget)) {
        const double left = _aimTarget - _pitch;
        if (std::fabs(left) <= kAimDoneDeg) {
            _aimTarget = qQNaN();
            _sendPitchRaw(0);
        } else {
            const double slowFrom = qMax(5.0, _degPerSec * 0.25);
            double share = qMin(1.0, std::fabs(left) / slowFrom);
            share = qMax(0.15, share);
            const int raw = int(std::lround(share * _aimSpeed)) * (left > 0 ? 1 : -1);
            if (raw != _pitchRaw) {
                _sendPitchRaw(raw);
            }
        }
    }

    // The camera follows the airframe's nose on this aircraft; set once it is answering
    if (online() && !_followSent) {
        _followSent = true;
        _sendByte(kDstGimbal, "PTZ", true, 0x07);
    }
    if (_step % 50 == 0) {
        requestState();             // harmless; this model answers nothing, a newer one will
    }
    if (_step % 10 == 0) {
        emit changed();             // online, status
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

void TopotekCamera::_send(char dst, const char *id, bool write, const QByteArray &data, char src)
{
    if (!_socket || (data.size() > 0x0f)) {
        return;
    }
    // Built by the same code the frame test checks against Topotek's own examples, so a
    // change here cannot quietly stop matching what the camera accepts.
    const QByteArray frame = QByteArray::fromStdString(
        Topotek::frame(src ? src : kSrc, dst, write, id, data.toStdString(), false));

    if (_socket->writeDatagram(frame, QHostAddress(_host), quint16(_port)) < 0) {
        qCWarning(TopotekCameraLog) << "send failed" << _socket->errorString();
    }
}

void TopotekCamera::_sendVariable(char dst, const char *id, bool write, const QByteArray &data,
                                  char src)
{
    if (!_socket || (data.size() > 0x0f)) {
        return;
    }
    const QByteArray frame = QByteArray::fromStdString(
        Topotek::frame(src ? src : kSrc, dst, write, id, data.toStdString(), true));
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

        // Frames can share a datagram or be split across two, so the buffer is walked frame by
        // frame. Two layouts are accepted: the documented one (one length character then r/w)
        // and the older one this camera streams (two length characters, no r/w).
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
            const char ctrl = _buffer.at(6);
            const bool documented = (ctrl == 'r') || (ctrl == 'w');
            quint32 dataLen = 0;
            int idAt = 0;
            if (documented) {
                if (!_hexValue(_buffer, 5, 1, dataLen)) {
                    _buffer.remove(0, 1);
                    continue;
                }
                idAt = 7;
            } else {
                if (!_hexValue(_buffer, 5, 2, dataLen)) {
                    _buffer.remove(0, 1);
                    continue;
                }
                idAt = 7;
            }
            const int frameLen = idAt + 3 + int(dataLen) + 2;
            if (frameLen > kPacketMax) {
                _buffer.remove(0, 1);
                continue;
            }
            if (_buffer.size() < frameLen) {
                break;                      // the rest has not arrived yet
            }
            quint8 crc = 0;
            for (int i = 0; i < frameLen - 2; ++i) {
                crc += quint8(_buffer.at(i));
            }
            quint32 crcSent = 0;
            if (!_hexValue(_buffer, frameLen - 2, 2, crcSent) || (quint8(crcSent) != crc)) {
                _buffer.remove(0, 1);
                continue;
            }
            const char sender = _buffer.at(3);
            const QByteArray id = _buffer.mid(idAt, 3);
            const QByteArray data = _buffer.mid(idAt + 3, int(dataLen));
            _buffer.remove(0, frameLen);
            _handleFrame(sender, id, data);
        }
    }
}

void TopotekCamera::_handleFrame(char sender, const QByteArray &id, const QByteArray &data)
{
    Q_UNUSED(sender);
    _lastReply.start();

    if (id == "TMP") {
        // Temperature telemetry, 22 hex characters. Worked out against TOPOTEK V41 on the target
        // PC (31.12.2026): frame 0CA 46 015F 12F 79 0075 0114 is what V41 shows as
        // H35.1 at (202,70), L11.7 at (303,121), C27.6. Coordinates are on a 320x256 grid.
        //   [0..2] hot X   [3..4] hot Y   [5..8] H x10
        //   [9..11] cold X [12..13] cold Y [14..17] L x10   [18..21] C (centre) x10
        quint32 hi = 0, lo = 0, centre = 0, hx = 0, hy = 0, cx = 0, cy = 0;
        if (_hexValue(data, 0, 3, hx) && _hexValue(data, 3, 2, hy) && _hexValue(data, 5, 4, hi)
            && _hexValue(data, 9, 3, cx) && _hexValue(data, 12, 2, cy) && _hexValue(data, 14, 4, lo)
            && _hexValue(data, 18, 4, centre)) {
            _temperature = qint16(quint16(centre)) / 10.0;
            _temperatureMax = qint16(quint16(hi)) / 10.0;
            _temperatureMin = qint16(quint16(lo)) / 10.0;
            _hotSpot = QPointF(hx / 320.0, hy / 256.0);
            _coldSpot = QPointF(cx / 320.0, cy / 256.0);
            _lastTemp.start();
        }
        return;
    }
    if (id == "GAC") {
        // What this camera really streams: yaw, pitch and roll, hundredths of a degree.
        // The protocol counts pitch positive downwards, the interface positive up.
        quint32 yawRaw = 0;
        quint32 pitchRaw = 0;
        quint32 rollRaw = 0;
        if (_hexValue(data, 0, 4, yawRaw) && _hexValue(data, 4, 4, pitchRaw) && _hexValue(data, 8, 4, rollRaw)) {
            _yaw = qint16(yawRaw) / 100.0;
            _pitch = -qint16(pitchRaw) / 100.0;
            _attitudeReported = true;
            _attitudeFrom = "GAC";
            emit attitudeChanged();
        }
        return;
    }
    if (id == "ODZ") {
        // Optical zoom as a step, 0 .. kZoomStepMax; the magnification follows from the range
        quint32 step = 0;
        if (_hexValue(data, 4, 4, step)) {
            _zoomStep = int(step);
            _zoom = 1.0 + (qMin(int(step), kZoomStepMax) / double(kZoomStepMax)) * (_zoomMax - 1.0);
            _zoomReported = true;
            emit changed();
        }
        return;
    }
    if (id == "DZM") {
        quint32 level = 0;
        if (_hexValue(data, 1, 2, level)) {
            _digitalZoom = qBound(1, int(level), kDigitalZoomMax);
            emit changed();
        }
        return;
    }
    if (id == "GIA") {
        // Another angle report: yaw, pitch, roll, hundredths of a degree, pitch positive down.
        //
        // A camera that streams both GAC and GIA made the readout jump between two numbers
        // (29.12.2026), so only one of them is believed: whichever spoke first keeps the
        // readout, and the other is ignored while it keeps arriving.
        if (_attitudeFrom == "GAC") {
            return;
        }
        quint32 yawRaw = 0;
        quint32 pitchRaw = 0;
        if (_hexValue(data, 0, 4, yawRaw) && _hexValue(data, 4, 4, pitchRaw)) {
            _yaw = qint16(yawRaw) / 100.0;
            _pitch = -qint16(pitchRaw) / 100.0;
            _attitudeReported = true;
            _attitudeFrom = "GIA";
            emit attitudeChanged();
        }
        return;
    }
    if (id == "ZOM") {
        quint32 raw = 0;
        if (_hexValue(data, 0, 4, raw) || _hexValue(data, 0, 2, raw)) {
            _zoom = raw / 10.0;         // tenths; corrected against the picture if a camera differs
            _zoomReported = true;
            emit changed();
        }
        return;
    }
    if (id == "REC") {
        const bool recording = (data.size() > 0) && (data.at(0) == '1' || (data.size() > 1 && data.at(1) == '1'));
        _recordingReported = true;
        if (recording != _recording) {
            _recording = recording;
            _setLastMessage(recording ? tr("Камера: запис почався") : tr("Камера: запис зупинено"));
        }
        emit changed();
        return;
    }
    if (id == "SDC") {
        if (data.startsWith("NNNN")) {   // NNNN or NNNNN, depending on the model
            if (_sdState != 2) {
                _setLastMessage(tr("Камера: немає SD-картки"));
            }
            _sdState = 2;
            _sdText = tr("немає");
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
    if (id == "PA2") {
        const QString model = QString::fromLatin1(data).trimmed();
        if (!model.isEmpty() && (model != _model)) {
            _model = model;
            emit changed();
        }
        return;
    }
    if (id == "VID") {
        // Kept as the camera spells it: the resolutions behind these values are not known yet
        const QString value = QString::fromLatin1(data).trimmed();
        if (!value.isEmpty() && (value != _videoMode)) {
            _videoMode = value;
            emit changed();
        }
        return;
    }
    if (id == "BIT") {
        // The answer carries two characters; the first matched the megabits that had just
        // been set, and what the second one means is not yet known.
        quint32 mbit = 0;
        if (_hexValue(data, 0, 1, mbit) && (mbit > 0)) {
            _bitrate = int(mbit);
            emit changed();
        }
        return;
    }
    if (id == "DFG") {
        quint32 level = 0;
        if (_hexValue(data, 1, 2, level)) {
            _defog = qBound(0, int(level), 2);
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
    if (!_recordingReported) {
        // This camera confirms nothing, so the button follows the command that went out
        _recording = on;
        _setLastMessage(on ? tr("Запис увімкнено (камера не підтверджує)")
                           : tr("Запис вимкнено (камера не підтверджує)"));
    }
    // No status request here. REC with 00 is "stop recording" in the manufacturer's own
    // command list, and asking right after starting was enough to stop it again: recording
    // began and ended at once on the bench (29.12.2026).
    emit changed();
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
        _sendByte(kDstLens, "ZMC", true, 0x00);   // losing the stop would leave the lens running
    }
    _zoomDir = clamped;
    _send(kDstLens, "ZOM", false, QByteArray());
    emit changed();
}

void TopotekCamera::setDigitalZoom(int level)
{
    const int value = qBound(1, level, kDigitalZoomMax);
    QByteArray data;
    data.append('1');
    data.append(_hex2(quint8(value)));
    _sendVariable(kDstSystem, "DZM", true, data);
    _digitalZoom = value;
    emit changed();
}

void TopotekCamera::digitalZoomStep(int delta)
{
    setDigitalZoom(_digitalZoom + (delta > 0 ? 1 : -1));
}

void TopotekCamera::setAutoVideo(bool on)
{
    if (on == _autoVideo) {
        return;
    }
    _autoVideo = on;
    _save();
    emit changed();
}

void TopotekCamera::setRtspTcpOnly(bool on)
{
    if (on == _rtspTcpOnly) {
        return;
    }
    _rtspTcpOnly = on;
    _save();
    emit changed();
}

void TopotekCamera::nextPalette()
{
    // IMG is the palette; IRC, which this used to send, switches day/night instead. The
    // manufacturer's own command table, read out of its commandTool installer (29.12.2026),
    // names them: IMG "Thermal Imaging Pseudo Color", IRC "Day Night Switching".
    // 0x0A is Topotek's "step to the next one" across its commands (PIP, REC), so that is
    // what we send; the camera keeps the list of palettes, we do not need it.
    _sendByte(kDstSystem, "IMG", true, 0x0a);
}

void TopotekCamera::nextDayNight()
{
    _sendByte(kDstSystem, "IRC", true, 0x0a);
}

void TopotekCamera::setDefog(int level)
{
    const int value = qBound(0, level, 2);
    QByteArray data;
    data.append('2');
    data.append(_hex2(quint8(value)));
    _sendVariable(kDstSystem, "DFG", true, data);
    _defog = value;
    emit changed();
}

void TopotekCamera::setGimbalSpeed(int percent)
{
    // The native program's slider runs 1..100 and sends the value as two hex characters,
    // followed by two more whose meaning the capture did not reveal (always 00 there).
    const int value = qBound(1, percent, 100);
    QByteArray data = _hex2(quint8(value));
    data.append("00");
    _sendVariable(kDstGimbal, "GSM", true, data);
    _gimbalSpeed = value;
    emit changed();
}

void TopotekCamera::setVideoMode(int mode)
{
    _sendByte(kDstSystem, "VID", true, quint8(mode));
}

void TopotekCamera::setBitrate(int mbit)
{
    const int value = qBound(1, mbit, kBitrateMaxMbit);
    _sendByte(kDstSystem, "BIT", true, quint8(value));
    _bitrate = value;
    emit changed();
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
    if (_lens >= LensMainOnly) {
        _lens = (_lens + 1) % 4;        // the camera does not say; we follow the command
    }
    emit changed();
}

void TopotekCamera::_sendPitchRaw(int raw)
{
    const int value = qBound(-kMaxRaw, raw, kMaxRaw);
    _pitchRaw = value;
    // The protocol counts pitch positive downwards, the interface positive up
    _sendByte(kDstGimbal, "GSP", true, quint8(qint8(-value)), kSrcRate);
}

void TopotekCamera::_sendYawRaw(int raw)
{
    const int value = qBound(-kMaxRaw, raw, kMaxRaw);
    _yawRaw = value;
    _sendByte(kDstGimbal, "GSY", true, quint8(qint8(value)), kSrcRate);
}

void TopotekCamera::setPitch(double pitchDeg)
{
    const double target = qBound(_pitchMin, pitchDeg, _pitchMax);

    if (_angleCommands) {
        // One command and the camera travels there itself, the way the manufacturer's own
        // ArduPilot driver does it.
        aimPitch(target);
        return;
    }

    // The older way, kept because it is what has actually been seen to work on the bench
    // firmware (M0314): drive at a rate and stop on the camera's own angle feedback.
    _aimTarget = target;
    const double left = _aimTarget - _pitch;
    if (std::fabs(left) <= kAimDoneDeg) {
        _aimTarget = qQNaN();
        _sendPitchRaw(0);
        return;
    }
    _sendPitchRaw(left > 0 ? _aimSpeed : -_aimSpeed);
}

void TopotekCamera::setRates(double pitchRate, double yawRate)
{
    _aimTarget = qQNaN();           // the pilot is steering by hand now

    // Both axes in one YPR frame, which is how Topotek's own ArduPilot driver steers
    // (mount-topotek-driver.lua, 29.12.2026). Its numbers, not ours: degrees per second times
    // kRateConversion, clamped to ±99, and a plain PTZ 00 to stop. Our own rate commands were
    // well formed but their magnitude was guessed, which is why the arrows did nothing.
    if (qFuzzyIsNull(pitchRate) && qFuzzyIsNull(yawRate)) {
        _sendByte(kDstGimbal, "PTZ", true, 0x00);
        return;
    }

    // Pitch goes out negated: on the bench, up drove down with the sign as the driver has it
    // (29.12.2026). Yaw goes out as is: negated, left drove right on the camera (31.12.2026,
    // build 4bd94b8f), so the 29.12 yaw sign was wrong.
    const QByteArray data = QByteArray::fromStdString(
        Topotek::hexByte(Topotek::rateValue(yawRate))
        + Topotek::hexByte(Topotek::rateValue(-pitchRate))
        + Topotek::hexByte(0));
    _sendVariable(kDstGimbal, "YPR", true, data, kSrcRate);
}

void TopotekCamera::aimPitch(double deg)
{
    _aimTarget = qQNaN();                       // the camera does the travelling now, not us
    // The driver negates pitch before sending it, so down is positive on the wire.
    _sendAngle("GIP", -qBound(_pitchMin, deg, _pitchMax));
}

void TopotekCamera::aimYaw(double deg)
{
    _sendAngle("GAY", deg);
}

void TopotekCamera::_sendAngle(const char *id, double deg)
{
    const QByteArray data = QByteArray::fromStdString(
        Topotek::hexAngle(int(deg * 100.0))
        + Topotek::hexByte(Topotek::RateMax));  // travel at full speed; the camera eases itself
    _sendVariable(kDstGimbal, id, true, data, kSrcRate);
}

void TopotekCamera::stopMotion()
{
    _aimTarget = qQNaN();
    // PTZ 00 is the documented stop, and the only thing the native program sends.
    _sendByte(kDstGimbal, "PTZ", true, 0x00);
}

void TopotekCamera::goHome()
{
    _aimTarget = qQNaN();
    _pitchRaw = 0;
    _yawRaw = 0;
    _sendByte(kDstGimbal, "PTZ", true, 0x05);
    if (!_attitudeReported) {
        _pitch = 0;
        _yaw = 0;
        emit attitudeChanged();
    }
    _setLastMessage(tr("Камера: у початкове положення"));
}

void TopotekCamera::setYawLock(bool lock)
{
    _sendByte(kDstGimbal, "PTZ", true, lock ? 0x06 : 0x07);
    _setLastMessage(lock ? tr("Камера: тримає напрямок") : tr("Камера: за носом борту"));
}

void TopotekCamera::trackStop()
{
    _sendByte(kDstSystem, "TRC", true, 0x01);
    emit changed();
}

void TopotekCamera::setRangefinder(int mode)
{
    const quint8 value = quint8(qBound(0, mode, 3));
    _sendByte(kDstLens, "LRF", true, value);
}

void TopotekCamera::requestState()
{
    // What the camera's own program asks for; angles, zoom and temperature then stream by
    // themselves to whichever port asked
    _sendByte(kDstSystem, "TRC", false, 0x00);
    _sendVariable(kDstGimbal, "DRV", false, QByteArray("00000"));
    _sendByte(kDstSystem, "SDC", false, 0x00);
    _sendByte(kDstSystem, "VID", false, 0x00);
    _sendByte(kDstSystem, "BIT", false, 0x00);
    _sendByte(kDstGimbal, "GIA", true, 0x01);   // newer models answer this one
    _send(kDstLens, "ZOM", false, QByteArray());
    if (_model.isEmpty()) {
        _sendByte(kDstGimbal, "PA2", false, 0x00);
    }
    if (_firmware.isEmpty()) {
        _sendByte(kDstGimbal, "VSN", false, 0x00);
    }
}

void TopotekCamera::resetEstimates(double pitchDeg, double zoomX)
{
    if (!_attitudeReported) {
        _pitch = qBound(_pitchMin, pitchDeg, _pitchMax);
        _yaw = 0;
        emit attitudeChanged();
    }
    if (!_zoomReported) {
        _zoom = qBound(1.0, zoomX, _zoomMax);
    }
    emit changed();
}
