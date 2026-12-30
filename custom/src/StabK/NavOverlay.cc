#include "NavOverlay.h"
#include "MarkBook.h"

#include "MAVLinkProtocol.h"
#include "MissionManager.h"
#include "MissionItem.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"
#include "Fact.h"
#include "FcParams.h"

#include <QtCore/QSettings>

#include <cmath>
#include <cstdlib>
#include <numbers>

namespace {
constexpr const char *kGroup = "StabK/Overlay";
constexpr double kDeg = std::numbers::pi / 180.0;
constexpr qint64 kGimbalStaleMs = 5000;   // EXTRA3 at 1 Hz over ELRS
constexpr int kAuxMountRpLock = 185;      // RCn_OPTION: Mount Roll/Pitch Lock
constexpr int kAuxMountPitch = 213;       // RCn_OPTION: Mount1 Pitch (the camera knob)
constexpr int kTiltSendMs = 250;          // while dragging: 4 commands a second over ELRS
constexpr int kTiltRepeatMs = 800;
constexpr int kTiltRepeats = 2;
constexpr double kTiltReachedDeg = 3.0;
constexpr int kKnobMovedUs = 12;          // SITL: the FC takes the knob back at a change of ~10 us
constexpr int kStaleMs = 3000;

// Rotation about Y (pitch), aerospace convention, applied as transpose: v' = Ry(a)^T v
void rotYT(double a, double v[3])
{
    const double c = std::cos(a), s = std::sin(a);
    const double x = c * v[0] - s * v[2];
    const double z = s * v[0] + c * v[2];
    v[0] = x;
    v[2] = z;
}
void rotXT(double a, double v[3])
{
    const double c = std::cos(a), s = std::sin(a);
    const double y = c * v[1] + s * v[2];
    const double z = -s * v[1] + c * v[2];
    v[1] = y;
    v[2] = z;
}
void rotZT(double a, double v[3])
{
    const double c = std::cos(a), s = std::sin(a);
    const double x = c * v[0] + s * v[1];
    const double y = -s * v[0] + c * v[1];
    v[0] = x;
    v[1] = y;
}
} // namespace

NavOverlay::NavOverlay(QObject *parent)
    : QObject(parent)
{
    QSettings s;
    s.beginGroup(QLatin1String(kGroup));
    _hfov          = s.value(QStringLiteral("hfov"), _hfov).toDouble();
    _aspect        = s.value(QStringLiteral("aspect"), _aspect).toDouble();
    _tiltChannel   = s.value(QStringLiteral("tiltChannel"), _tiltChannel).toInt();
    _tiltPwmLevel  = s.value(QStringLiteral("tiltPwmLevel"), _tiltPwmLevel).toDouble();
    _tiltPwmDown   = s.value(QStringLiteral("tiltPwmDown"), _tiltPwmDown).toDouble();
    _fixedTilt     = s.value(QStringLiteral("fixedTilt"), _fixedTilt).toDouble();
    _originAltAmsl = s.value(QStringLiteral("originAltAmsl"), _originAltAmsl).toDouble();
    s.endGroup();

    _timer.setInterval(100);
    (void) connect(&_timer, &QTimer::timeout, this, &NavOverlay::_recompute);
    _timer.start();
    _tiltTimer.setSingleShot(true);
    (void) connect(&_tiltTimer, &QTimer::timeout, this, &NavOverlay::_tiltTick);
}

void NavOverlay::_save()
{
    QSettings s;
    s.beginGroup(QLatin1String(kGroup));
    s.setValue(QStringLiteral("hfov"), _hfov);
    s.setValue(QStringLiteral("aspect"), _aspect);
    s.setValue(QStringLiteral("tiltChannel"), _tiltChannel);
    s.setValue(QStringLiteral("tiltPwmLevel"), _tiltPwmLevel);
    s.setValue(QStringLiteral("tiltPwmDown"), _tiltPwmDown);
    s.setValue(QStringLiteral("fixedTilt"), _fixedTilt);
    s.setValue(QStringLiteral("originAltAmsl"), _originAltAmsl);
    s.endGroup();
    emit settingsChanged();
}

#define OV_SETTER(NAME, MEMBER, TYPE) \
    void NavOverlay::NAME(TYPE v) { if (MEMBER != v) { MEMBER = v; _save(); } }

OV_SETTER(setHfov, _hfov, double)
OV_SETTER(setAspect, _aspect, double)
OV_SETTER(setTiltChannel, _tiltChannel, int)
OV_SETTER(setTiltPwmLevel, _tiltPwmLevel, double)
OV_SETTER(setTiltPwmDown, _tiltPwmDown, double)
OV_SETTER(setFixedTilt, _fixedTilt, double)
OV_SETTER(setOriginAltAmsl, _originAltAmsl, double)

void NavOverlay::setVehicle(Vehicle *vehicle)
{
    _vehicle = vehicle;
    _lastGimbal.invalidate();
    std::fill(std::begin(_rc), std::end(_rc), uint16_t(0));
    _originKnown = false;
    _lastPos.invalidate();
    _tiltFromGcs = false;
    _tiltDirty = false;
    _tiltRepeatsLeft = 0;
    _tiltTimer.stop();
    _recompute();
}

int NavOverlay::_knobChannel() const
{
    if (!_fcParams) {
        return 0;
    }
    for (int ch = 1; ch <= 16; ++ch) {
        if (_fcParams->value(QStringLiteral("RC%1_OPTION").arg(ch)) == kAuxMountPitch) {
            return ch;
        }
    }
    return 0;
}

void NavOverlay::setCameraTilt(double deg, bool final)
{
    if (!_vehicle) {
        _setLastMessage(tr("Немає підключення до дрона"));
        return;
    }
    _tiltTarget = qBound(-90.0, deg, 0.0);
    _tiltDirty = true;
    if (final) {
        _tiltRepeatsLeft = kTiltRepeats;
        _sendTilt();
        _tiltTimer.start(kTiltRepeatMs);
        return;
    }
    if (!_tiltLastSend.isValid() || _tiltLastSend.elapsed() >= kTiltSendMs) {
        _sendTilt();
    } else if (!_tiltTimer.isActive()) {
        _tiltTimer.start(int(kTiltSendMs - _tiltLastSend.elapsed()));
    }
}

void NavOverlay::_tiltTick()
{
    if (_tiltRepeatsLeft > 0) {
        --_tiltRepeatsLeft;
        const bool reached = gimbalKnown() && std::fabs(cameraTiltSet() - _tiltTarget) < kTiltReachedDeg;
        if (!reached && _tiltFromGcs) {
            _sendTilt();
        }
        if (_tiltRepeatsLeft > 0) {
            _tiltTimer.start(kTiltRepeatMs);
        }
        return;
    }
    if (_tiltDirty) {
        _sendTilt();
    }
}

void NavOverlay::_sendTilt()
{
    const SharedLinkInterfacePtr link = _vehicle ? _vehicle->vehicleLinkManager()->primaryLink().lock() : nullptr;
    if (!link) {
        return;
    }
    mavlink_message_t msg{};
    mavlink_msg_command_long_pack_chan(MAVLinkProtocol::instance()->getSystemId(), MAVLinkProtocol::getComponentId(),
                                       link->mavlinkChannel(), &msg,
                                       static_cast<uint8_t>(_vehicle->id()), MAV_COMP_ID_AUTOPILOT1,
                                       MAV_CMD_DO_MOUNT_CONTROL, 0,
                                       static_cast<float>(_tiltTarget), 0, 0, 0, 0, 0,
                                       MAV_MOUNT_MODE_MAVLINK_TARGETING);
    (void) _vehicle->sendMessageOnLinkThreadSafe(link.get(), msg);
    _tiltLastSend.restart();
    _tiltDirty = false;
    const int knob = _knobChannel();
    _tiltKnobPwm = knob > 0 ? _rc[knob - 1] : 0;
    if (!_tiltFromGcs) {
        _tiltFromGcs = true;
    }
    emit pointsChanged();
}

bool NavOverlay::hasPosition() const
{
    return _lastPos.isValid() && _lastPos.elapsed() < kStaleMs;
}

bool NavOverlay::gimbalKnown() const
{
    return _lastGimbal.isValid() && _lastGimbal.elapsed() < kGimbalStaleMs;
}

int NavOverlay::gimbalMode() const
{
    if (!_vehicle || !_fcParams) {
        return 0;
    }
    for (int ch = 1; ch <= 16; ++ch) {
        if (_fcParams->value(QStringLiteral("RC%1_OPTION").arg(ch)) != kAuxMountRpLock) {
            continue;
        }
        const uint16_t pwm = _rc[ch - 1];
        if (pwm == 0 || pwm == UINT16_MAX) {
            return 0;
        }
        // ArduPilot aux switch: low < 1200 < middle < 1800 < high
        return pwm > 1800 ? 3 : (pwm < 1200 ? 1 : 2);
    }
    return 0;
}

double NavOverlay::cameraTiltSet() const
{
    const double tilt = cameraTilt();
    // A held mount points at (set angle); the servo demand is that minus the frame pitch
    return (gimbalKnown() && gimbalMode() >= 2) ? tilt + _pitch / kDeg : tilt;
}

double NavOverlay::cameraTilt() const
{
    if (gimbalKnown()) {
        return _gimbalPitchBf;
    }
    if (_tiltChannel >= 1 && _tiltChannel <= 16 && _servo[_tiltChannel - 1] > 0
            && std::fabs(_tiltPwmDown - _tiltPwmLevel) > 1) {
        const double k = (_servo[_tiltChannel - 1] - _tiltPwmLevel) / (_tiltPwmDown - _tiltPwmLevel);
        return qBound(-90.0, -90.0 * k, 30.0);
    }
    return _fixedTilt;
}

void NavOverlay::handleMessage(Vehicle *vehicle, const mavlink_message_t &message)
{
    if (vehicle != _vehicle) {
        return;
    }
    // QGC's ArduPilot plugin re-sends RC_CHANNELS under its own component id (RSSI rescaled)
    if (message.msgid == MAVLINK_MSG_ID_RC_CHANNELS) {
        mavlink_rc_channels_t rc;
        mavlink_msg_rc_channels_decode(&message, &rc);
        const uint16_t raw[18] = { rc.chan1_raw, rc.chan2_raw, rc.chan3_raw, rc.chan4_raw, rc.chan5_raw, rc.chan6_raw,
                                   rc.chan7_raw, rc.chan8_raw, rc.chan9_raw, rc.chan10_raw, rc.chan11_raw, rc.chan12_raw,
                                   rc.chan13_raw, rc.chan14_raw, rc.chan15_raw, rc.chan16_raw, rc.chan17_raw, rc.chan18_raw };
        std::copy(raw, raw + 18, _rc);
        if (_tiltFromGcs) {
            const int knob = _knobChannel();
            const uint16_t now = knob > 0 ? _rc[knob - 1] : 0;
            if (knob == 0) {
                return; // no knob on the remote: the app keeps the angle
            }
            const auto valid = [](uint16_t pwm) { return pwm > 0 && pwm != UINT16_MAX; };
            // A knob that starts sending after the command (no RC on it before) counts as turned too
            if (valid(now) && (!valid(_tiltKnobPwm) || std::abs(int(now) - int(_tiltKnobPwm)) > kKnobMovedUs)) {
                _tiltFromGcs = false;   // the FC follows the knob again
                _tiltRepeatsLeft = 0;
                emit pointsChanged();
            }
        }
        return;
    }
    if (message.compid != MAV_COMP_ID_AUTOPILOT1) {
        return;
    }
    switch (message.msgid) {
    case MAVLINK_MSG_ID_ATTITUDE: {
        mavlink_attitude_t a;
        mavlink_msg_attitude_decode(&message, &a);
        _roll = a.roll;
        _pitch = a.pitch;
        _yaw = a.yaw;
        break;
    }
    case MAVLINK_MSG_ID_GLOBAL_POSITION_INT: {
        mavlink_global_position_int_t p;
        mavlink_msg_global_position_int_decode(&message, &p);
        if (p.lat != 0 || p.lon != 0) {
            _lat = p.lat / 1e7;
            _lon = p.lon / 1e7;
            _altRel = p.relative_alt / 1000.0;
            _lastPos.start();
        }
        break;
    }
    case MAVLINK_MSG_ID_GPS_GLOBAL_ORIGIN: {
        mavlink_gps_global_origin_t o;
        mavlink_msg_gps_global_origin_decode(&message, &o);
        _originKnown = (o.latitude != 0 || o.longitude != 0);
        break;
    }
    case MAVLINK_MSG_ID_GIMBAL_DEVICE_ATTITUDE_STATUS: {
        mavlink_gimbal_device_attitude_status_t g;
        mavlink_msg_gimbal_device_attitude_status_decode(&message, &g);
        if (g.gimbal_device_id <= 1 && !std::isnan(g.q[0])) {
            // q = w, x, y, z; pitch of the servo demand (ArduPilot reports body-frame angles for a servo mount)
            const double sinp = qBound(-1.0, 2.0 * (double(g.q[0]) * g.q[2] - double(g.q[3]) * g.q[1]), 1.0);
            _gimbalPitchBf = std::asin(sinp) / kDeg;
            _lastGimbal.start();
        }
        break;
    }
    case MAVLINK_MSG_ID_SERVO_OUTPUT_RAW: {
        mavlink_servo_output_raw_t so;
        mavlink_msg_servo_output_raw_decode(&message, &so);
        if (so.port == 0) {
            const uint16_t raw[16] = { so.servo1_raw, so.servo2_raw, so.servo3_raw, so.servo4_raw,
                                       so.servo5_raw, so.servo6_raw, so.servo7_raw, so.servo8_raw,
                                       so.servo9_raw, so.servo10_raw, so.servo11_raw, so.servo12_raw,
                                       so.servo13_raw, so.servo14_raw, so.servo15_raw, so.servo16_raw };
            std::copy(raw, raw + 16, _servo);
        }
        break;
    }
    default:
        break;
    }
}

QVariantMap NavOverlay::project(double lat, double lon, double altRel) const
{
    QVariantMap r;
    // Local flat-earth offset, metres, NED
    const double dN = (lat - _lat) * 111320.0;
    const double dE = (lon - _lon) * 111320.0 * std::cos(_lat * kDeg);
    const double dD = _altRel - altRel;
    const double dist = std::sqrt(dN * dN + dE * dE);
    r[QStringLiteral("dist")] = dist;

    double v[3] = { dN, dE, dD };
    rotZT(_yaw, v);
    rotYT(_pitch, v);
    rotXT(_roll, v);
    rotYT(cameraTilt() * kDeg, v);

    const double th = std::tan(_hfov * kDeg / 2.0);
    const double tv = th / qMax(0.5, _aspect);
    bool inFrame = false;
    double x = 0.5, y = 0.5;
    if (v[0] > 0.1) {
        x = 0.5 + (v[1] / v[0]) / (2.0 * th);
        y = 0.5 + (v[2] / v[0]) / (2.0 * tv);
        inFrame = x >= 0 && x <= 1 && y >= 0 && y <= 1;
    }
    // Direction for the edge arrow: angle in the image plane (0 = right, 90 = down)
    const double ang = std::atan2(v[2] / tv, v[1] / th);
    r[QStringLiteral("x")] = x;
    r[QStringLiteral("y")] = y;
    r[QStringLiteral("inFrame")] = inFrame;
    r[QStringLiteral("arrow")] = ang / kDeg;
    // Edge position: walk from the centre in the arrow direction to the frame border (5 % margin)
    const double cx = std::cos(ang), cy = std::sin(ang);
    const double kx = std::fabs(cx) > 1e-6 ? 0.45 / std::fabs(cx) : 1e9;
    const double ky = std::fabs(cy) > 1e-6 ? 0.45 / std::fabs(cy) : 1e9;
    const double k = std::min(kx, ky);
    r[QStringLiteral("edgeX")] = 0.5 + cx * k;
    r[QStringLiteral("edgeY")] = 0.5 + cy * k;
    return r;
}

void NavOverlay::_recompute()
{
    // QGC does not ask for GPS_GLOBAL_ORIGIN; ask every 10 s until the FC reports one
    if (_vehicle && !_originKnown && (!_lastOriginRequest.isValid() || _lastOriginRequest.elapsed() > 10000)) {
        _lastOriginRequest.start();
        _vehicle->sendMavCommand(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_REQUEST_MESSAGE, false,
                                 MAVLINK_MSG_ID_GPS_GLOBAL_ORIGIN);
    }
    if (_vehicle) {
        const Fact *ft = _vehicle->getFact(QStringLiteral("flightTime"));
        _flightTime = ft ? ft->rawValue().toDouble() : qQNaN();
    } else {
        _flightTime = qQNaN();
    }
    QVariantList pts;
    if (_vehicle && hasPosition()) {
        const QGeoCoordinate home = _vehicle->homePosition();
        if (home.isValid()) {
            QVariantMap m = project(home.latitude(), home.longitude(), 0);
            m[QStringLiteral("kind")] = QStringLiteral("home");
            m[QStringLiteral("label")] = tr("ДІМ");
            pts.append(m);
        }
        const QList<MissionItem *> &items = _vehicle->missionManager()->missionItems();
        for (const MissionItem *item : items) {
            if (item->sequenceNumber() == 0) {
                continue; // ArduPilot keeps home at index 0
            }
            const QGeoCoordinate c = item->coordinate();
            if (!c.isValid() || (c.latitude() == 0 && c.longitude() == 0)) {
                continue;
            }
            const bool rel = item->frame() == MAV_FRAME_GLOBAL_RELATIVE_ALT
                             || item->frame() == MAV_FRAME_GLOBAL_RELATIVE_ALT_INT;
            QVariantMap m = project(c.latitude(), c.longitude(), rel ? item->param7() : 0);
            m[QStringLiteral("kind")] = QStringLiteral("wp");
            m[QStringLiteral("label")] = QString::number(item->sequenceNumber());
            m[QStringLiteral("current")] = item->isCurrentItem();
            pts.append(m);
        }
        if (_marks) {
            for (const QVariant &v : _marks->marks()) {
                const QVariantMap mk = v.toMap();
                QVariantMap m = project(mk.value("lat").toDouble(), mk.value("lon").toDouble(), 0);
                m[QStringLiteral("kind")] = QStringLiteral("mark");
                m[QStringLiteral("label")] = mk.value("name").toString();
                pts.append(m);
            }
        }
    }
    _points = pts;
    emit pointsChanged();
}

void NavOverlay::setTakeoffPoint(double lat, double lon)
{
    if (!_vehicle) {
        _setLastMessage(tr("Немає підключення до дрона"));
        return;
    }
    const SharedLinkInterfacePtr link = _vehicle->vehicleLinkManager()->primaryLink().lock();
    if (!link) {
        return;
    }
    mavlink_message_t msg{};
    mavlink_msg_set_gps_global_origin_pack_chan(MAVLinkProtocol::instance()->getSystemId(),
                                                MAVLinkProtocol::getComponentId(),
                                                link->mavlinkChannel(),
                                                &msg,
                                                _vehicle->id(),
                                                static_cast<int32_t>(std::lround(lat * 1e7)),
                                                static_cast<int32_t>(std::lround(lon * 1e7)),
                                                static_cast<int32_t>(std::lround(_originAltAmsl * 1000.0)),
                                                0);
    (void) _vehicle->sendMessageOnLinkThreadSafe(link.get(), msg);

    // Home at the same point. SITL check: right after SET_GPS_GLOBAL_ORIGIN the FC rejects DO_SET_HOME
    // (MAV_RESULT_FAILED); ~3 s later it accepts it. So: wait, then retry a few times.
    _homeLat = lat;
    _homeLon = lon;
    _homeTries = 0;
    QTimer::singleShot(3000, this, &NavOverlay::_sendHome);

    _setLastMessage(_originKnown
                    ? tr("Точку відліку вже задано: польотник змінить лише «Дім». Для уточнення в польоті — «Дрон тут»")
                    : tr("Точку зльоту надіслано, чекаю підтвердження…"));
}

void NavOverlay::_sendHome()
{
    if (!_vehicle) {
        return;
    }
    _homeTries++;
    // Height of "Дім" = the level the FC already counts relative altitude from (take-off), so the
    // altitude shown stays "from the take-off point" and does not jump by the difference between the
    // typed AMSL and the EKF's. AMSL minus relative altitude gives that level once the FC has a position;
    // before that the origin just sent is the reference.
    double homeAlt = _originAltAmsl;
    const double amsl = _vehicle->altitudeAMSL()->rawValue().toDouble();
    const double rel = _vehicle->altitudeRelative()->rawValue().toDouble();
    if (_vehicle->coordinate().isValid() && std::isfinite(amsl) && std::isfinite(rel)) {
        homeAlt = amsl - rel;
    }
    const Vehicle::MavCmdAckHandlerInfo_t info = { &NavOverlay::_homeAck, this, nullptr, nullptr };
    _vehicle->sendMavCommandIntWithHandler(&info, MAV_COMP_ID_AUTOPILOT1, MAV_CMD_DO_SET_HOME, MAV_FRAME_GLOBAL,
                                           0, 0, 0, 0, _homeLat, _homeLon, static_cast<float>(homeAlt));
}

void NavOverlay::_homeAck(void *data, int compId, const mavlink_command_ack_t &ack,
                          VehicleTypes::MavCmdResultFailureCode_t failureCode)
{
    Q_UNUSED(compId);
    auto *self = static_cast<NavOverlay *>(data);
    const bool ok = failureCode == VehicleTypes::MavCmdResultCommandResultOnly && ack.result == MAV_RESULT_ACCEPTED;
    if (ok) {
        self->_setLastMessage(tr("Точку зльоту і «Дім» задано"));
    } else if (self->_homeTries < 4) {
        QTimer::singleShot(2000, self, &NavOverlay::_sendHome);
    } else {
        self->_setLastMessage(tr("Польотник не прийняв «Дім»"));
    }
}

void NavOverlay::_setLastMessage(const QString &text)
{
    _lastMessage = text;
    emit lastMessageChanged();
}
