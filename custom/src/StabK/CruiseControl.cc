#include "CruiseControl.h"

#include "Vehicle.h"

#include <cstring>

CruiseControl::CruiseControl(QObject *parent)
    : QObject(parent)
{
    _tick.setInterval(1000);
    (void) connect(&_tick, &QTimer::timeout, this, &CruiseControl::changed); // re-evaluate scriptPresent
    _tick.start();
}

void CruiseControl::handleMessage(Vehicle *vehicle, const mavlink_message_t &message)
{
    if (vehicle != _vehicle || message.compid != MAV_COMP_ID_AUTOPILOT1
            || message.msgid != MAVLINK_MSG_ID_NAMED_VALUE_FLOAT) {
        return;
    }
    mavlink_named_value_float_t nv;
    mavlink_msg_named_value_float_decode(&message, &nv);
    char name[MAVLINK_MSG_NAMED_VALUE_FLOAT_FIELD_NAME_LEN + 1] = {};
    std::memcpy(name, nv.name, MAVLINK_MSG_NAMED_VALUE_FLOAT_FIELD_NAME_LEN);
    if (std::strcmp(name, "CRZ_ST") == 0) {
        _state = qRound(nv.value);
        _lastHeard.start();
    } else if (std::strcmp(name, "CRZ_PIT") == 0) {
        _pitch = nv.value;
    } else if (std::strcmp(name, "CRZ_ALT") == 0) {
        _alt = nv.value;
    } else {
        return;
    }
    emit changed();
}

void CruiseControl::_send(int switchPos)
{
    if (!_vehicle) {
        _lastMessage = tr("Немає підключення до дрона");
        emit changed();
        return;
    }
    if (!scriptPresent()) {
        _lastMessage = tr("На польотнику немає скрипта cruise.lua");
        emit changed();
        return;
    }
    const Vehicle::MavCmdAckHandlerInfo_t info = { &CruiseControl::_ackHandler, this, nullptr, nullptr };
    _pending = true;
    emit changed();
    _vehicle->sendMavCommandWithHandler(&info, MAV_COMP_ID_AUTOPILOT1, MAV_CMD_DO_AUX_FUNCTION,
                                        kAuxFunction, switchPos);
}

void CruiseControl::_ackHandler(void *data, int compId, const mavlink_command_ack_t &ack,
                                VehicleTypes::MavCmdResultFailureCode_t failureCode)
{
    Q_UNUSED(compId);
    auto *self = static_cast<CruiseControl *>(data);
    self->_pending = false;
    if (failureCode != VehicleTypes::MavCmdResultCommandResultOnly) {
        self->_lastMessage = tr("Польотник не відповів на команду круїзу");
    } else if (ack.result != MAV_RESULT_ACCEPTED) {
        self->_lastMessage = tr("Польотник відхилив команду круїзу (код %1)").arg(ack.result);
    } else {
        self->_lastMessage.clear();
    }
    emit self->changed();
}
