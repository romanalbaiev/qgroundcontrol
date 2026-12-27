#include "StabLandControl.h"

#include "MAVLinkProtocol.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

#include <cmath>
#include <cstring>

StabLandControl::StabLandControl(QObject *parent)
    : QObject(parent)
{
    _retryTimer.setSingleShot(true);
    (void) connect(&_retryTimer, &QTimer::timeout, this, &StabLandControl::_retry);
}

void StabLandControl::setVehicle(Vehicle *vehicle)
{
    _vehicle = vehicle;
    _armed = false;
    _mode = -1;
    _alt = qQNaN();
    _landing = false;
    _cmd = 0;
    _retryTimer.stop();
    emit changed();
}

QString StabLandControl::blockReason() const
{
    if (!_vehicle) {
        return tr("немає зв'язку з дроном");
    }
    if (!_armed) {
        return tr("дрон не озброєний");
    }
    if (_mode != 5 && _mode != 16) {
        return tr("спершу PosHold");
    }
    if (std::isnan(_alt)) {
        return tr("висота невідома");
    }
    if (_alt > kMaxAltM) {
        return tr("висота %1 м, знизьтесь до %2 м").arg(_alt, 0, 'f', 1).arg(kMaxAltM, 0, 'f', 0);
    }
    return QString();
}

void StabLandControl::handleMessage(Vehicle *vehicle, const mavlink_message_t &message)
{
    if (vehicle != _vehicle || message.compid != MAV_COMP_ID_AUTOPILOT1) {
        return;
    }
    switch (message.msgid) {
    case MAVLINK_MSG_ID_HEARTBEAT: {
        mavlink_heartbeat_t hb;
        mavlink_msg_heartbeat_decode(&message, &hb);
        const bool armed = (hb.base_mode & MAV_MODE_FLAG_SAFETY_ARMED) != 0;
        const int mode = (hb.base_mode & MAV_MODE_FLAG_CUSTOM_MODE_ENABLED) ? static_cast<int>(hb.custom_mode) : -1;
        if (armed == _armed && mode == _mode) {
            return;
        }
        _armed = armed;
        _mode = mode;
        if (_landing && (mode != kModeLand || !armed)) {
            _landing = false;               // cancelled, landed (disarmed) or the pilot took over
        }
        if (_cmd == 2 && mode == kModeLand) {
            _landing = true;
            _finish(QString());             // the script's own text says the rest
        } else if (_cmd == 1 && mode != kModeLand) {
            _finish(QString());
        }
        emit changed();
        return;
    }
    case MAVLINK_MSG_ID_GLOBAL_POSITION_INT: {
        _alt = mavlink_msg_global_position_int_get_relative_alt(&message) / 1000.0;   // ~1 Hz
        emit changed();
        return;
    }
    case MAVLINK_MSG_ID_STATUSTEXT: {
        char text[MAVLINK_MSG_STATUSTEXT_FIELD_TEXT_LEN + 1] = {};
        mavlink_msg_statustext_get_text(&message, text);
        if (std::strncmp(text, "StabLand:", 9) == 0) {
            _onText(QString::fromUtf8(text));
        }
        return;
    }
    default:
        return;
    }
}

void StabLandControl::_onText(const QString &text)
{
    // a lost-and-resent or doubled text is one event
    if (text == _lastText && _textAge.isValid() && _textAge.elapsed() < 3000) {
        return;
    }
    _lastText = text;
    _textAge.start();

    const QString body = text.mid(9).trimmed();
    if (body.startsWith(QStringLiteral("сідаю"))) {
        _landing = true;
        if (_cmd == 2) {
            _finish(QString());
        }
    } else if (body.startsWith(QStringLiteral("без камери"))) {
        // 1.1: camera lost low down, the script keeps landing blind: still landing, still cancellable
    } else {
        // refusal ("спершу PosHold", "зависоко", "немає позиції", "не в повітрі"), stop, or landed
        _landing = false;
        if (_cmd != 0) {
            _finish(QString());
        }
    }
    emit message(text);
    emit changed();
}

void StabLandControl::start()
{
    const QString why = blockReason();
    if (!why.isEmpty()) {
        emit message(tr("StabLand не ввімкнено: %1").arg(why));
        return;
    }
    if (_landing || _cmd == 2) {
        return;
    }
    _begin(2);
}

void StabLandControl::cancel()
{
    if (!_vehicle) {
        return;
    }
    _begin(1);                       // stops a start in progress, goes out at once
}

void StabLandControl::_begin(int pos)
{
    _cmd = pos;
    _tries = 0;
    _cmdAge.start();
    _retry();
    emit changed();
}

void StabLandControl::_retry()
{
    if (_cmd == 0) {
        return;
    }
    if (_cmdAge.elapsed() >= kConfirmMs) {
        _finish(_cmd == 2 ? tr("StabLand: немає підтвердження, перевір режим")
                          : tr("StabLand: немає підтвердження скасування, перевір режим"));
        return;
    }
    if (_tries < kMaxTries) {
        _sendAux(_cmd);
        ++_tries;
        _retryTimer.start(kRetryMs);
    } else {
        _retryTimer.start(int(kConfirmMs - _cmdAge.elapsed()));
    }
}

void StabLandControl::_finish(const QString &text)
{
    const bool wasPending = _cmd != 0;
    _cmd = 0;
    _retryTimer.stop();
    if (wasPending) {
        // "button released", twice in case one is lost
        _sendAux(0);
        QTimer::singleShot(300, this, [this]() { if (_cmd == 0) { _sendAux(0); } });
    }
    if (!text.isEmpty()) {
        emit message(text);
    }
    emit changed();
}

void StabLandControl::_sendAux(int pos)
{
    const SharedLinkInterfacePtr link = _vehicle ? _vehicle->vehicleLinkManager()->primaryLink().lock() : nullptr;
    if (!link) {
        return;
    }
    mavlink_message_t msg{};
    mavlink_msg_command_long_pack_chan(MAVLinkProtocol::instance()->getSystemId(), MAVLinkProtocol::getComponentId(),
                                       link->mavlinkChannel(), &msg,
                                       static_cast<uint8_t>(_vehicle->id()), MAV_COMP_ID_AUTOPILOT1,
                                       MAV_CMD_DO_AUX_FUNCTION, 0,
                                       static_cast<float>(kAuxFunction), static_cast<float>(pos), 0, 0, 0, 0, 0);
    (void) _vehicle->sendMessageOnLinkThreadSafe(link.get(), msg);
}
