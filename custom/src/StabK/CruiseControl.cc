#include "CruiseControl.h"

#include "MAVLinkProtocol.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

#include <cstring>

namespace {
// ArduCopter modes cruise.lua accepts: Stabilize, AltHold, Loiter (stabk_relay.lua), PosHold
bool modeAllowed(int mode)
{
    return mode == 0 || mode == 2 || mode == 5 || mode == 16;
}
}

CruiseControl::CruiseControl(QObject *parent)
    : QObject(parent)
{
    _retryTimer.setSingleShot(true);
    (void) connect(&_retryTimer, &QTimer::timeout, this, &CruiseControl::_retry);
    _ticker.setInterval(500);
    (void) connect(&_ticker, &QTimer::timeout, this, &CruiseControl::_tick);
    _ticker.start();
}

void CruiseControl::setVehicle(Vehicle *vehicle)
{
    _vehicle = vehicle;
    _lastHeard.invalidate();
    _wasPresent = false;
    _armed = false;
    _mode = -1;
    _cmd = 0;
    _retryTimer.stop();
    emit changed();
}

QString CruiseControl::blockReason() const
{
    if (!_vehicle) {
        return tr("немає підключення до дрона");
    }
    if (!scriptPresent()) {
        return tr("на польотнику немає скрипта cruise.lua");
    }
    if (!_armed) {
        return reasonText(1);
    }
    if (_mode >= 0 && !modeAllowed(_mode)) {
        return reasonText(3);
    }
    return QString();
}

QString CruiseControl::reasonText(int code)
{
    switch (code) {
    case 1:  return tr("дрон не озброєний");
    case 2:  return tr("дрон на землі");
    case 3:  return tr("режим не підходить (потрібен Stabilize, AltHold або PosHold)");
    case 4:  return tr("політник відмовив");
    case 10: return tr("рух стіка");
    case 11: return tr("рух газу");
    case 12: return tr("перемикач на пульті");
    case 13: return tr("кнопка пульта");
    case 14: return tr("команда з планшета");
    case 15: return tr("змінено режим");
    case 16: return tr("роззброєно");
    default: return tr("код %1").arg(code);
    }
}

void CruiseControl::handleMessage(Vehicle *vehicle, const mavlink_message_t &message)
{
    if (vehicle != _vehicle || message.compid != MAV_COMP_ID_AUTOPILOT1) {
        return;
    }
    if (message.msgid == MAVLINK_MSG_ID_HEARTBEAT) {
        mavlink_heartbeat_t hb;
        mavlink_msg_heartbeat_decode(&message, &hb);
        const bool armed = (hb.base_mode & MAV_MODE_FLAG_SAFETY_ARMED) != 0;
        const int mode = (hb.base_mode & MAV_MODE_FLAG_CUSTOM_MODE_ENABLED) ? static_cast<int>(hb.custom_mode) : -1;
        if (armed != _armed || mode != _mode) {
            _armed = armed;
            _mode = mode;
            emit changed();
        }
        return;
    }
    if (message.msgid != MAVLINK_MSG_ID_NAMED_VALUE_FLOAT) {
        return;
    }
    mavlink_named_value_float_t nv;
    mavlink_msg_named_value_float_decode(&message, &nv);
    char name[MAVLINK_MSG_NAMED_VALUE_FLOAT_FIELD_NAME_LEN + 1] = {};
    std::memcpy(name, nv.name, MAVLINK_MSG_NAMED_VALUE_FLOAT_FIELD_NAME_LEN);
    if (std::strcmp(name, "CRZ_ST") == 0) {
        const bool appeared = !_wasPresent;
        _lastHeard.start();
        _wasPresent = true;
        _onState(qRound(nv.value));
        if (appeared) {
            emit changed();
        }
    } else if (std::strcmp(name, "CRZ_RSN") == 0) {
        _lastHeard.start();
        _onReason(qRound(nv.value));
    } else if (std::strcmp(name, "CRZ_PIT") == 0) {
        _pitch = nv.value;
        emit changed();
    } else if (std::strcmp(name, "CRZ_ALT") == 0) {
        _alt = nv.value;
        emit changed();
    }
}

void CruiseControl::_onState(int st)
{
    const bool stateChanged = st != _state;
    _state = st;
    if (_cmd == 2 && st == 1) {
        _finish(QString());                         // engaged; the chip shows it
        return;
    }
    if (_cmd == 1 && (st == 0 || st == 2)) {
        _finish(QString());
        return;
    }
    if (stateChanged) {
        emit changed();
    }
}

void CruiseControl::_onReason(int code)
{
    // Each event is sent twice (0.5 s apart); the same code again within a few seconds is that repeat
    if (code == _lastReason && _reasonAge.isValid() && _reasonAge.elapsed() < 4000) {
        return;
    }
    _lastReason = code;
    _reasonAge.start();

    if (code >= 1 && code <= 4) {
        const QString text = tr("Круїз не ввімкнено: %1").arg(reasonText(code));
        if (_cmd == 2) {
            _finish(text);
        } else {
            emit message(text);                     // refused after the radio's SA button
        }
        return;
    }
    if (code >= 10) {
        if (_cmd == 1) {
            _finish(QString());
        }
        if (code != 14) {                           // our own disengage needs no notice
            emit message(tr("Круїз вимкнено: %1").arg(reasonText(code)));
        }
    }
}

void CruiseControl::engage()
{
    const QString why = blockReason();
    if (!why.isEmpty()) {
        emit message(tr("Круїз не ввімкнено: %1").arg(why));
        return;
    }
    if (state() == 1 || _cmd == 2) {
        return;                                     // already cruising or engaging: a repeat does nothing
    }
    _start(2);
}

void CruiseControl::disengage()
{
    if (!_vehicle) {
        return;
    }
    _start(1);                                      // cancels an engage in progress, goes out at once
}

void CruiseControl::_start(int pos)
{
    _cmd = pos;
    _tries = 0;
    _cmdAge.start();
    _retry();
    emit changed();
}

void CruiseControl::_retry()
{
    if (_cmd == 0) {
        return;
    }
    if (_cmdAge.elapsed() >= kConfirmMs) {
        _finish(_cmd == 2 ? tr("Круїз: немає підтвердження, перевір режим")
                          : tr("Круїз: немає підтвердження вимкнення, перевір режим"));
        return;
    }
    if (_tries < kMaxTries) {
        _sendAux(_cmd);
        ++_tries;
        _retryTimer.start(kRetryMs);
    } else {
        _retryTimer.start(int(kConfirmMs - _cmdAge.elapsed()));   // wait out the confirmation window
    }
}

void CruiseControl::_finish(const QString &text)
{
    const bool wasPending = _cmd != 0;
    _cmd = 0;
    _retryTimer.stop();
    if (wasPending) {
        // "button released": the script takes the next command at once. Cheap and harmless to repeat,
        // and if it were lost the next engage would wait 12 s for the script's own release
        _sendAux(0);
        QTimer::singleShot(300, this, [this]() { if (_cmd == 0) { _sendAux(0); } });
    }
    if (!text.isEmpty()) {
        emit message(text);
    }
    emit changed();
}

void CruiseControl::_sendAux(int pos)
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

void CruiseControl::_tick()
{
    // Only a change of presence is news; the state itself is pushed by _onState
    const bool present = scriptPresent();
    if (present != _wasPresent) {
        _wasPresent = present;
        emit changed();
    }
}
