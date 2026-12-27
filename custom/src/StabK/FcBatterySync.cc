#include "FcBatterySync.h"

#include "BatteryBook.h"
#include "FcParams.h"
#include "MAVLinkProtocol.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

#include <cmath>
#include <cstring>

FcBatterySync::FcBatterySync(BatteryBook *book, FcParams *params, QObject *parent)
    : QObject(parent)
    , _book(book)
    , _params(params)
{
    _retry.setSingleShot(true);
    (void) connect(&_retry, &QTimer::timeout, this, &FcBatterySync::_next);
    (void) connect(_book, &BatteryBook::activePackChanged, this, &FcBatterySync::_packChanged);
    (void) connect(_params, &FcParams::changed, this, &FcBatterySync::_paramsChanged);
    _compare();
}

void FcBatterySync::setVehicle(Vehicle *vehicle)
{
    if (_vehicle) {
        (void) disconnect(_vehicle, nullptr, this, nullptr);
    }
    _vehicle = vehicle;
    _queue.clear();
    _retry.stop();
    _failed.clear();
    if (_vehicle) {
        (void) connect(_vehicle, &Vehicle::armedChanged, this, [this]() { emit changed(); });
    }
    _compare();
}

QList<FcBatterySync::Item> FcBatterySync::_targets() const
{
    if (!_book || _book->activeIndex() < 0) {
        return {};
    }
    const int cells = _book->activeCells();
    const double warn = _book->activeVWarn();
    const double crit = _book->activeVCrit();
    const double full = _book->activeVFull();
    const double arm = _book->activeVArm();
    return {
        { QStringLiteral("OSD_CELL_COUNT"),   double(cells) },
        { QStringLiteral("BATT_LOW_VOLT"),    warn * cells },
        { QStringLiteral("BATT_CRT_VOLT"),    crit * cells },
        { QStringLiteral("OSD_W_AVGCELLV"),   warn },
        { QStringLiteral("OSD_W_BATVOLT"),    warn * cells },
        { QStringLiteral("MOT_BAT_VOLT_MAX"), full * cells },
        { QStringLiteral("MOT_BAT_VOLT_MIN"), 3.3 * cells },
        { QStringLiteral("BATT_ARM_VOLT"),    arm * cells },
        { QStringLiteral("BATT_CAPACITY"),    std::round(_book->activeCapacity()) },
    };
}

bool FcBatterySync::_same(double a, double b)
{
    // the FC stores floats: 14.4 comes back as 14.3999996
    return !std::isnan(a) && !std::isnan(b) && std::fabs(a - b) < 0.011;
}

bool FcBatterySync::canWrite() const
{
    return _vehicle && !_vehicle->armed() && _book && _book->activeIndex() >= 0 && _state != StateWriting;
}

QString FcBatterySync::statusText() const
{
    switch (_state) {
    case StateNoPack:   return tr("пак не обрано: діють значення політника");
    case StateUnknown:  return _vehicle ? tr("значення політника ще не прочитано") : tr("немає зв'язку з дроном");
    case StateInSync:   return tr("у політнику значення цього пака");
    case StateMismatch: return tr("у політнику інші значення: %1").arg(_mismatched.join(QStringLiteral(", ")));
    case StateWriting:  return tr("записую %1 …").arg(_queue.isEmpty() ? QString() : _queue.first().name);
    case StateFailed:   return _failed.isEmpty() ? tr("записано не всі: перервано (дрон заармлено або зв'язок втрачено)")
                                             : tr("записано не всі: %1 не підтверджено").arg(_failed.join(QStringLiteral(", ")));
    }
    return QString();
}

void FcBatterySync::_packChanged()
{
    // the pilot chose or edited the installed pack: write it if we can, else say it differs
    _failed.clear();
    if (canWrite()) {
        write();
    } else {
        _compare();
    }
}

void FcBatterySync::write()
{
    if (!canWrite()) {
        _compare();
        return;
    }
    _queue.clear();
    _failed.clear();
    for (const Item &item : _targets()) {
        if (!_same(_params->value(item.name), item.value)) {
            _queue.append(item);
        }
    }
    if (_queue.isEmpty()) {
        _compare();
        return;
    }
    _tries = 0;
    _setState(StateWriting);
    _next();
}

void FcBatterySync::_next()
{
    if (_queue.isEmpty()) {
        // every item sent: leave Writing; any unconfirmed one keeps the red state until the next write
        _retry.stop();
        if (!_failed.isEmpty()) {
            _setState(StateFailed);
            return;
        }
        _state = StateUnknown;
        _compare();
        return;
    }
    if (!_vehicle || _vehicle->armed()) {
        // armed or gone mid-way: stop, what is left stays a mismatch
        _queue.clear();
        _retry.stop();
        _failed.clear();
        _setState(StateFailed);
        return;
    }
    if (_tries >= kMaxTries) {
        // not confirmed: note it and go on with the rest, one at a time
        _failed.append(_queue.takeFirst().name);
        _tries = 0;
        _next();
        return;
    }
    ++_tries;
    _send(_queue.first());
    _retry.start(kRetryMs);
    emit changed();
}

void FcBatterySync::_paramsChanged()
{
    if (_state == StateWriting && !_queue.isEmpty()) {
        const Item &item = _queue.first();
        if (_same(_params->value(item.name), item.value)) {
            _queue.removeFirst();
            _tries = 0;
            _retry.stop();
            _next();
        }
        return;
    }
    if (_state != StateFailed) {
        _compare();
    }
}

void FcBatterySync::_compare()
{
    const QList<Item> targets = _targets();
    if (targets.isEmpty()) {
        _setState(StateNoPack);
        return;
    }
    if (_state == StateWriting) {
        return;
    }
    _mismatched.clear();
    if (!_vehicle) {
        _setState(StateUnknown);        // cached values say nothing about a drone that is not connected
        return;
    }
    bool unknown = false;
    for (const Item &item : targets) {
        const double v = _params->value(item.name);
        if (std::isnan(v)) {
            unknown = true;
        } else if (!_same(v, item.value)) {
            _mismatched.append(item.name);
        }
    }
    if (!_mismatched.isEmpty()) {
        _setState(StateMismatch);
    } else if (unknown) {
        _setState(StateUnknown);
    } else {
        _failed.clear();
        _setState(StateInSync);
    }
}

void FcBatterySync::_send(const Item &item)
{
    const SharedLinkInterfacePtr link = _vehicle ? _vehicle->vehicleLinkManager()->primaryLink().lock() : nullptr;
    if (!link) {
        return;
    }
    char id[MAVLINK_MSG_PARAM_SET_FIELD_PARAM_ID_LEN] = {};
    const QByteArray latin = item.name.toLatin1();
    std::memcpy(id, latin.constData(), qMin<qsizetype>(latin.size(), sizeof(id)));
    // QGC keeps parameter values bytewise (mavlink_param_union_t); ArduPilotFirmwarePlugin turns an
    // outgoing PARAM_SET into ArduPilot's C-cast float, so an integer goes in as its union bytes
    mavlink_param_union_t u{};
    if (item.name == QLatin1String("OSD_CELL_COUNT")) {
        u.param_int8 = static_cast<int8_t>(std::lround(item.value));
        u.type = MAV_PARAM_TYPE_INT8;
    } else if (item.name == QLatin1String("BATT_CAPACITY")) {
        u.param_int32 = static_cast<int32_t>(std::lround(item.value));
        u.type = MAV_PARAM_TYPE_INT32;
    } else {
        u.param_float = static_cast<float>(item.value);
        u.type = MAV_PARAM_TYPE_REAL32;
    }
    mavlink_message_t msg{};
    mavlink_msg_param_set_pack_chan(MAVLinkProtocol::instance()->getSystemId(), MAVLinkProtocol::getComponentId(),
                                    link->mavlinkChannel(), &msg,
                                    static_cast<uint8_t>(_vehicle->id()), MAV_COMP_ID_AUTOPILOT1,
                                    id, u.param_float, u.type);
    (void) _vehicle->sendMessageOnLinkThreadSafe(link.get(), msg);
}

void FcBatterySync::_setState(int state)
{
    _state = state;
    emit changed();
}
