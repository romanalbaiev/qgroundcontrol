#include "FcParams.h"

#include "Fact.h"
#include "MAVLinkProtocol.h"
#include "ParameterManager.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

#include <QtCore/QSettings>

#include <cstring>

namespace {
constexpr const char *kGroup = "StabK/FcParams";
constexpr int kRequestIntervalMs = 1500;   // one request + reply ≈ 70 bytes: under 0.4 kbit/s of the ELRS link
} // namespace

const QStringList &FcParams::names()
{
    static const QStringList list = [] {
        QStringList l = { QStringLiteral("MOT_BAT_VOLT_MAX"), QStringLiteral("BATT_CAPACITY"),
                          QStringLiteral("BATT_LOW_VOLT"), QStringLiteral("BATT_CRT_VOLT"),
                          QStringLiteral("FS_THR_ENABLE"), QStringLiteral("FS_EKF_ACTION"),
                          QStringLiteral("FLTMODE_CH"), QStringLiteral("EK3_SRC1_YAW"),
                          // the pack's values, compared and written by FcBatterySync
                          QStringLiteral("MOT_BAT_VOLT_MIN"), QStringLiteral("OSD_CELL_COUNT"),
                          QStringLiteral("OSD_W_AVGCELLV"), QStringLiteral("OSD_W_BATVOLT"),
                          QStringLiteral("BATT_ARM_VOLT"),
                          // compass calibration state (offsets, the FC's own limit)
                          QStringLiteral("COMPASS_OFS_X"), QStringLiteral("COMPASS_OFS_Y"),
                          QStringLiteral("COMPASS_OFS_Z"), QStringLiteral("COMPASS_OFFS_MAX"),
                          // stabret.lua / stabland.lua (queue item 20): only there when the scripts run
                          QStringLiteral("RET_ALT"), QStringLiteral("SLND_ALT_MAX") };
        for (int ch = 1; ch <= 16; ++ch) {
            l.append(QStringLiteral("RC%1_OPTION").arg(ch));
        }
        return l;
    }();
    return list;
}

FcParams::FcParams(QObject *parent)
    : QObject(parent)
{
    QSettings settings;
    settings.beginGroup(kGroup);
    for (const QString &name : names()) {
        if (settings.contains(name)) {
            _values.insert(name, settings.value(name).toDouble());
        }
    }
    settings.endGroup();

    _timer.setInterval(kRequestIntervalMs);
    (void) connect(&_timer, &QTimer::timeout, this, &FcParams::_requestNext);
}

double FcParams::liveValue(const QString &name) const
{
    if (_fresh.contains(name)) {
        return _values.value(name, qQNaN());
    }
    ParameterManager *pm = _vehicle ? _vehicle->parameterManager() : nullptr;
    if (pm && pm->parametersReady() && pm->parameterExists(ParameterManager::defaultComponentId, name)) {
        return pm->getParameter(ParameterManager::defaultComponentId, name)->rawValue().toDouble();
    }
    return qQNaN();
}

double FcParams::value(const QString &name) const
{
    // a PARAM_VALUE seen on this connection is the FC's latest word (QGC's parameter list may
    // update after the plugin hook has run)
    if (_fresh.contains(name)) {
        return _values.value(name, qQNaN());
    }
    if (_vehicle) {
        ParameterManager *pm = _vehicle->parameterManager();
        if (pm && pm->parametersReady() && pm->parameterExists(ParameterManager::defaultComponentId, name)) {
            return pm->getParameter(ParameterManager::defaultComponentId, name)->rawValue().toDouble();
        }
    }
    return _values.value(name, qQNaN());
}

void FcParams::setVehicle(Vehicle *vehicle)
{
    if (_vehicle) {
        (void) disconnect(_vehicle->parameterManager(), nullptr, this, nullptr);
    }
    _vehicle = vehicle;
    _fresh.clear();
    _reads.clear();
    _missing.clear();
    _pending.clear();
    _timer.stop();
    if (_vehicle) {
        (void) connect(_vehicle->parameterManager(), &ParameterManager::parametersReadyChanged, this, [this](bool ready) {
            if (ready) {
                _storeFromParameterManager();
            }
            emit changed();
        });
        _pending = names();
        _timer.start();
    }
    emit changed();
}

void FcParams::handleMessage(Vehicle *vehicle, const mavlink_message_t &message)
{
    if (vehicle != _vehicle || message.msgid != MAVLINK_MSG_ID_PARAM_VALUE || message.compid != MAV_COMP_ID_AUTOPILOT1) {
        return;
    }
    mavlink_param_value_t pv;
    mavlink_msg_param_value_decode(&message, &pv);
    char id[MAVLINK_MSG_PARAM_VALUE_FIELD_PARAM_ID_LEN + 1] = {};
    std::memcpy(id, pv.param_id, MAVLINK_MSG_PARAM_VALUE_FIELD_PARAM_ID_LEN);
    const QString name = QString::fromLatin1(id);
    if (!names().contains(name)) {
        return;
    }
    // QGC's ArduPilot plugin has already converted the C-cast float to the bytewise union by now
    mavlink_param_union_t u {};
    u.param_float = pv.param_value;
    u.type = pv.param_type;
    double value = qQNaN();
    switch (u.type) {
    case MAV_PARAM_TYPE_REAL32: value = u.param_float; break;
    case MAV_PARAM_TYPE_UINT8:  value = u.param_uint8; break;
    case MAV_PARAM_TYPE_INT8:   value = u.param_int8; break;
    case MAV_PARAM_TYPE_UINT16: value = u.param_uint16; break;
    case MAV_PARAM_TYPE_INT16:  value = u.param_int16; break;
    case MAV_PARAM_TYPE_UINT32: value = u.param_uint32; break;
    case MAV_PARAM_TYPE_INT32:  value = u.param_int32; break;
    default: return;
    }
    _pending.removeAll(name);
    _fresh.insert(name);
    _missing.remove(name);
    _store(name, value);
    emit changed();
}

void FcParams::refresh(const QStringList &names)
{
    // ask now and once more a little later (a lost reply over ELRS), even when QGC's list is loaded:
    // values the FC changed on its own (a compass calibration) are not in that list
    for (const QString &name : names) {
        _missing.remove(name);
        _reads.remove(name);
        _sendRead(name);
    }
    QTimer::singleShot(3000, this, [this, names]() {
        for (const QString &name : names) {
            _sendRead(name);
        }
    });
}

void FcParams::_sendRead(const QString &name)
{
    if (!_vehicle) {
        return;
    }
    const SharedLinkInterfacePtr link = _vehicle->vehicleLinkManager()->primaryLink().lock();
    if (!link) {
        return;
    }
    char id[MAVLINK_MSG_PARAM_REQUEST_READ_FIELD_PARAM_ID_LEN] = {};
    const QByteArray latin = name.toLatin1();
    std::memcpy(id, latin.constData(), qMin<qsizetype>(latin.size(), sizeof(id)));
    mavlink_message_t msg;
    mavlink_msg_param_request_read_pack_chan(MAVLinkProtocol::instance()->getSystemId(),
                                             MAVLinkProtocol::getComponentId(), link->mavlinkChannel(), &msg,
                                             static_cast<uint8_t>(_vehicle->id()), MAV_COMP_ID_AUTOPILOT1, id, -1);
    (void) _vehicle->sendMessageOnLinkThreadSafe(link.get(), msg);
}

void FcParams::_requestNext()
{
    if (!_vehicle || !_vehicle->apmFirmware()) {
        return;
    }
    ParameterManager *pm = _vehicle->parameterManager();
    if (_pending.isEmpty() || (pm && pm->parametersReady())) {
        _timer.stop();
        return;
    }
    const SharedLinkInterfacePtr link = _vehicle->vehicleLinkManager()->primaryLink().lock();
    if (!link) {
        return;
    }
    // Round robin: a lost reply is asked for again after the others, at most kMaxReads times
    // (a parameter of a script that is not on the FC never answers; asking forever would load ELRS)
    const QString name = _pending.takeFirst();
    if (++_reads[name] < kMaxReads) {
        _pending.append(name);
    } else {
        QTimer::singleShot(kRequestIntervalMs * 3, this, [this, name]() {
            if (!_fresh.contains(name) && _reads.value(name) >= kMaxReads && !_missing.contains(name)) {
                _missing.insert(name);
                emit changed();
            }
        });
    }

    char id[MAVLINK_MSG_PARAM_REQUEST_READ_FIELD_PARAM_ID_LEN] = {};
    const QByteArray latin = name.toLatin1();
    std::memcpy(id, latin.constData(), qMin<qsizetype>(latin.size(), sizeof(id)));
    mavlink_message_t msg;
    mavlink_msg_param_request_read_pack_chan(MAVLinkProtocol::instance()->getSystemId(),
                                             MAVLinkProtocol::getComponentId(),
                                             link->mavlinkChannel(),
                                             &msg,
                                             static_cast<uint8_t>(_vehicle->id()),
                                             MAV_COMP_ID_AUTOPILOT1,
                                             id,
                                             -1);
    (void) _vehicle->sendMessageOnLinkThreadSafe(link.get(), msg);
}

void FcParams::_storeFromParameterManager()
{
    ParameterManager *pm = _vehicle ? _vehicle->parameterManager() : nullptr;
    if (!pm) {
        return;
    }
    for (const QString &name : names()) {
        if (pm->parameterExists(ParameterManager::defaultComponentId, name)) {
            _store(name, pm->getParameter(ParameterManager::defaultComponentId, name)->rawValue().toDouble());
        }
    }
    _pending.clear();
}

void FcParams::_store(const QString &name, double value)
{
    if (_values.contains(name) && qFuzzyCompare(_values.value(name) + 1, value + 1)) {
        return;
    }
    _values.insert(name, value);
    QSettings settings;
    settings.beginGroup(kGroup);
    settings.setValue(name, value);
    settings.endGroup();
}
