#include "StabKController.h"

#include "MAVLinkProtocol.h"
#include "MultiVehicleManager.h"
#include "QGCLoggingCategory.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

#include <QtCore/QCoreApplication>

#include <cmath>
#include <cstring>

QGC_LOGGING_CATEGORY(StabKLog, "Custom.StabK")

namespace {

// Bit layout of NAMED_VALUE_INT "SK_STAT" (keep in sync with tools/stabk/stabk_link.py)
constexpr int32_t kStateMask   = 0x0F;
constexpr int32_t kBitSending  = 1 << 4;
constexpr int32_t kBitHighAlt  = 1 << 5;
constexpr int32_t kBitFfc      = 1 << 6;
constexpr int32_t kBitOrigin   = 1 << 7;
constexpr int     kQualShift   = 8;
constexpr int     kFpsShift    = 16;
constexpr int     kTempShift   = 24;
constexpr uint32_t kBitEnabled = 1u << 31;

struct SettingMeta {
    const char *name;
    const char *label;
    double min;
    double max;
    double step;
    int decimals;
    const char *units;
};

// Known Stab-K settings. Unknown parameters reported by the Pi are still shown, raw.
const SettingMeta kSettingMeta[] = {
    { "SK_AUTO",   QT_TRANSLATE_NOOP("StabK", "Передавати позицію сама, вище 1,5 м (без кнопки)"),  0,    1,    1,    0, "" },
    { "SK_QMIN",   QT_TRANSLATE_NOOP("StabK", "Мінімальна якість прив'язки"),            0.2,  0.95, 0.05, 2, "" },
    { "SK_RATE",   QT_TRANSLATE_NOOP("StabK", "Частота передачі позиції"),                   5,    20,   1,    0, "Гц" },
    { "SK_ALT_LO", QT_TRANSLATE_NOOP("StabK", "Кадр-до-кадру нижче висоти"),       2,    30,   1,    0, "м" },
    { "SK_ALT_HI", QT_TRANSLATE_NOOP("StabK", "Опорний кадр вище висоти"),      5,    60,   1,    0, "м" },
    { "SK_FOV",    QT_TRANSLATE_NOOP("StabK", "Кут огляду камери (гориз.)"),           20,   90,   1,    0, "°" },
    { "SK_CLAHE",  QT_TRANSLATE_NOOP("StabK", "Підсилення контрасту (CLAHE)"),          0,    1,    1,    0, "" },
    { "SK_LAT",    QT_TRANSLATE_NOOP("StabK", "Поправка на затримку відео"),      0,    250,  5,    0, "мс" },
    { "SK_POS_SD", QT_TRANSLATE_NOOP("StabK", "Мінімальна похибка позиції для EKF"),  0.1,  10,   0.1,  1, "м" },
};

const SettingMeta *findMeta(const QString &name)
{
    for (const SettingMeta &m : kSettingMeta) {
        if (name == QLatin1String(m.name)) {
            return &m;
        }
    }
    return nullptr;
}

QString paramIdToString(const char *id)
{
    char buf[MAVLINK_MSG_PARAM_VALUE_FIELD_PARAM_ID_LEN + 1] = {};
    std::memcpy(buf, id, MAVLINK_MSG_PARAM_VALUE_FIELD_PARAM_ID_LEN);
    return QString::fromLatin1(buf);
}

// ELRS round trip with the Pi behind the FC can exceed a second: 3 tries, 2.5 s apart
constexpr int kCommandRetryMs = 2500;
constexpr int kCommandTries = 3;

} // namespace

StabKController::StabKController(QObject *parent)
    : QObject(parent)
{
    _staleTimer.setInterval(500);
    (void) connect(&_staleTimer, &QTimer::timeout, this, &StabKController::_checkStale);
    _staleTimer.start();

    _commandTimer.setSingleShot(true);
    (void) connect(&_commandTimer, &QTimer::timeout, this, &StabKController::_commandTimeout);

    _retryTimer.setInterval(1500);
    (void) connect(&_retryTimer, &QTimer::timeout, this, &StabKController::_retryPendingSets);

    (void) connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged,
                   this, &StabKController::_activeVehicleChanged);
}

void StabKController::setComponentId(int compId)
{
    if (compId != _compId) {
        _compId = compId;
        _resetStatus();
        _settings.clear();
        _settingsLoaded = false;
        emit componentIdChanged();
        emit settingsChanged();
    }
}

QString StabKController::stateText() const
{
    switch (_state) {
    case StateNoLink:   return tr("НЕМАЄ ЗВ'ЯЗКУ");
    case StateOff:      return tr("ВИМКНЕНО");
    case StateNoCamera: return tr("НЕМАЄ КАМЕРИ");
    case StateAcquire:  return tr("ПОШУК");
    case StateTracking: return _sending ? tr("ТРИМАЄ") : tr("ПРИВ'ЯЗКА Є");
    case StateLost:     return tr("ВТРАЧЕНО");
    case StateError:    return tr("ПОМИЛКА");
    default:            return tr("НЕВІДОМО");
    }
}

double StabKController::statusAge() const
{
    return _lastHeard.isValid() ? _lastHeard.elapsed() / 1000.0 : qQNaN();
}

void StabKController::_activeVehicleChanged(Vehicle *vehicle)
{
    _vehicle = vehicle;
    if (_commandPending) {
        _commandTimer.stop();
        _pendingAction = 0;
        _commandPending = false;
        emit commandPendingChanged();
    }
    _resetStatus();
    _settings.clear();
    _settingsLoaded = false;
    _paramCount = -1;
    emit settingsChanged();
}

void StabKController::_resetStatus()
{
    _state = StateNoLink;
    _sending = _enabled = _highAlt = _ffc = _origin = _viaRelay = false;
    _quality = _fps = _temp = 0;
    _hAcc = qQNaN();
    _diskMin = qQNaN();
    _diskHeard.invalidate();
    _lastHeard.invalidate();
    emit statusChanged();
}

void StabKController::_checkStale()
{
    if (_state != StateNoLink && (!_lastHeard.isValid() || _lastHeard.elapsed() > kStaleMs)) {
        qCDebug(StabKLog) << "Stab-K status stale";
        _resetStatus();
        return;
    }
    if (_state != StateNoLink) {
        emit statusChanged(); // refresh statusAge in the UI
        // The first PARAM_REQUEST_LIST can get lost (seen in SITL right after connect): ask again
        if (!_settingsLoaded && (!_lastParamRequest.isValid() || _lastParamRequest.elapsed() > 3000)) {
            requestSettings();
        }
    }
}

bool StabKController::_isStabKMessage(const mavlink_message_t &message, bool &relayed) const
{
    relayed = false;
    if (message.compid == _compId) {
        return true;
    }
    if (message.compid != MAV_COMP_ID_AUTOPILOT1) {
        return false;
    }
    // Re-sent by stabk_relay.lua under the FC's own ids: told apart from the FC's messages by content
    // (the FC has no SK_* names or parameters and does not prefix its texts with "Stab-K:")
    relayed = true;
    switch (message.msgid) {
    case MAVLINK_MSG_ID_NAMED_VALUE_INT: {
        char name[MAVLINK_MSG_NAMED_VALUE_INT_FIELD_NAME_LEN + 1] = {};
        mavlink_msg_named_value_int_get_name(&message, name);
        return std::strncmp(name, "SK_", 3) == 0;
    }
    case MAVLINK_MSG_ID_NAMED_VALUE_FLOAT: {
        char name[MAVLINK_MSG_NAMED_VALUE_FLOAT_FIELD_NAME_LEN + 1] = {};
        mavlink_msg_named_value_float_get_name(&message, name);
        return std::strncmp(name, "SK_", 3) == 0;
    }
    case MAVLINK_MSG_ID_STATUSTEXT: {
        char text[MAVLINK_MSG_STATUSTEXT_FIELD_TEXT_LEN + 1] = {};
        mavlink_msg_statustext_get_text(&message, text);
        return std::strncmp(text, "Stab-K:", 7) == 0;
    }
    case MAVLINK_MSG_ID_PARAM_VALUE: {
        char id[MAVLINK_MSG_PARAM_VALUE_FIELD_PARAM_ID_LEN + 1] = {};
        mavlink_msg_param_value_get_param_id(&message, id);
        return std::strncmp(id, "SK_", 3) == 0;
    }
    case MAVLINK_MSG_ID_COMMAND_ACK:
        return mavlink_msg_command_ack_get_command(&message) == MAV_CMD_USER_1;
    default:
        return false;
    }
}

bool StabKController::handleMessage(Vehicle *vehicle, const mavlink_message_t &message)
{
    bool relayed = false;
    if (vehicle != _vehicle || !_isStabKMessage(message, relayed)) {
        return true;
    }

    switch (message.msgid) {
    case MAVLINK_MSG_ID_HEARTBEAT: {
        const bool wasNoLink = (_state == StateNoLink);
        _lastHeard.start();
        if (wasNoLink) {
            _state = StateOff; // until the first SK_STAT
            emit statusChanged();
            if (!_settingsLoaded) {
                requestSettings();
            }
        }
        return true;
    }
    case MAVLINK_MSG_ID_NAMED_VALUE_INT: {
        mavlink_named_value_int_t nv;
        mavlink_msg_named_value_int_decode(&message, &nv);
        char name[MAVLINK_MSG_NAMED_VALUE_INT_FIELD_NAME_LEN + 1] = {};
        std::memcpy(name, nv.name, MAVLINK_MSG_NAMED_VALUE_INT_FIELD_NAME_LEN);
        if (std::strcmp(name, "SK_STAT") == 0) {
            _lastHeard.start();
            _viaRelay = relayed;
            _handleStatus(nv.value);
        } else if (std::strcmp(name, "SK_GPS") == 0) {
            _gpsHeard.start();
            _gpsState = nv.value & 0x3;
            _gpsOkSec = (nv.value >> 8) & 0xFFFF;
            emit statusChanged();
        } else if (std::strcmp(name, "SK_DISK") == 0) {
            _diskMin = nv.value >= 0 ? nv.value : qQNaN();
            _diskHeard.start();
            emit statusChanged();
        }
        return true;
    }
    case MAVLINK_MSG_ID_NAMED_VALUE_FLOAT: {
        mavlink_named_value_float_t nv;
        mavlink_msg_named_value_float_decode(&message, &nv);
        char name[MAVLINK_MSG_NAMED_VALUE_FLOAT_FIELD_NAME_LEN + 1] = {};
        std::memcpy(name, nv.name, MAVLINK_MSG_NAMED_VALUE_FLOAT_FIELD_NAME_LEN);
        if (std::strcmp(name, "SK_HACC") == 0) {
            _hAcc = (nv.value >= 0) ? nv.value : qQNaN();
            emit statusChanged();
        } else if (std::strcmp(name, "SK_DISK") == 0) {
            _diskMin = nv.value >= 0 ? nv.value : qQNaN();
            _diskHeard.start();
            emit statusChanged();
        }
        return true;
    }
    case MAVLINK_MSG_ID_STATUSTEXT: {
        mavlink_statustext_t st;
        mavlink_msg_statustext_decode(&message, &st);
        char text[MAVLINK_MSG_STATUSTEXT_FIELD_TEXT_LEN + 1] = {};
        std::memcpy(text, st.text, MAVLINK_MSG_STATUSTEXT_FIELD_TEXT_LEN);
        _setLastMessage(QString::fromUtf8(text));
        // A text while a command waits is the Pi's answer to it (e.g. why it refused to enable)
        if (_commandPending) {
            _finishCommand(QString::fromUtf8(text));
        }
        return true; // QGC also shows it in the messages list
    }
    case MAVLINK_MSG_ID_COMMAND_ACK: {
        mavlink_command_ack_t ack;
        mavlink_msg_command_ack_decode(&message, &ack);
        if (!_commandPending || ack.command != MAV_CMD_USER_1) {
            return true;
        }
        if (ack.result == MAV_RESULT_ACCEPTED) {
            _finishCommand(tr("Команду прийнято"));
        } else if (ack.result == MAV_RESULT_DENIED || ack.result == MAV_RESULT_TEMPORARILY_REJECTED) {
            _finishCommand(tr("Stab-K відхилив команду"));
        } else {
            _finishCommand(tr("Команда не виконана (код %1)").arg(ack.result));
        }
        return false; // ours: QGC's command queue did not send it
    }
    case MAVLINK_MSG_ID_PARAM_VALUE:
        _handleParamValue(message);
        return false; // ours, keep ParameterManager out of it
    default:
        return true;
    }
}

void StabKController::_handleStatus(int32_t packed)
{
    const int st = packed & kStateMask;
    _state = (st >= StateOff && st <= StateError) ? st : StateError;
    _sending = packed & kBitSending;
    _enabled = static_cast<uint32_t>(packed) & kBitEnabled;
    _highAlt = packed & kBitHighAlt;
    _ffc = packed & kBitFfc;
    _origin = packed & kBitOrigin;
    _quality = qBound(0, (packed >> kQualShift) & 0xFF, 100);
    _fps = (packed >> kFpsShift) & 0xFF;
    _temp = (packed >> kTempShift) & 0x7F;
    emit statusChanged();

    // The status already shows the result: no need to wait for an ack that ELRS may have dropped
    if (_commandPending && ((_pendingAction == ActionEnable && _enabled) || (_pendingAction == ActionDisable && !_enabled)
                            || (_pendingAction == ActionSetOrigin && _origin))) {
        _finishCommand(tr("Команду прийнято"));
    }
}

void StabKController::requestSettings()
{
    if (!_vehicle) {
        return;
    }
    const SharedLinkInterfacePtr link = _vehicle->vehicleLinkManager()->primaryLink().lock();
    if (!link) {
        return;
    }
    mavlink_message_t msg{};
    mavlink_msg_param_request_list_pack_chan(MAVLinkProtocol::instance()->getSystemId(),
                                             MAVLinkProtocol::getComponentId(),
                                             link->mavlinkChannel(),
                                             &msg,
                                             _vehicle->id(),
                                             _compId);
    (void) _vehicle->sendMessageOnLinkThreadSafe(link.get(), msg);
    _lastParamRequest.start();
    qCDebug(StabKLog) << "PARAM_REQUEST_LIST sent to component" << _compId;
}

void StabKController::_sendParamSet(const QString &name, double value)
{
    if (!_vehicle) {
        return;
    }
    const SharedLinkInterfacePtr link = _vehicle->vehicleLinkManager()->primaryLink().lock();
    if (!link) {
        return;
    }
    char id[MAVLINK_MSG_PARAM_SET_FIELD_PARAM_ID_LEN] = {};
    const QByteArray latin = name.toLatin1();
    std::memcpy(id, latin.constData(), qMin<qsizetype>(latin.size(), sizeof(id)));

    mavlink_message_t msg{};
    mavlink_msg_param_set_pack_chan(MAVLinkProtocol::instance()->getSystemId(),
                                    MAVLinkProtocol::getComponentId(),
                                    link->mavlinkChannel(),
                                    &msg,
                                    _vehicle->id(),
                                    _compId,
                                    id,
                                    static_cast<float>(value),
                                    MAV_PARAM_TYPE_REAL32);
    (void) _vehicle->sendMessageOnLinkThreadSafe(link.get(), msg);
}

void StabKController::setSetting(const QString &name, double value)
{
    if (const SettingMeta *m = findMeta(name)) {
        value = qBound(m->min, value, m->max);
    }
    Setting &s = _settings[name];
    s.pending = true;
    s.pendingValue = value;
    s.retries = 0;
    _sendParamSet(name, value);
    _retryTimer.start();
    emit settingsChanged();
}

void StabKController::_retryPendingSets()
{
    bool anyPending = false;
    for (auto it = _settings.begin(); it != _settings.end(); ++it) {
        Setting &s = it.value();
        if (!s.pending) {
            continue;
        }
        if (s.retries >= 3) {
            s.pending = false;
            _setLastMessage(tr("Stab-K не підтвердив %1").arg(it.key()));
            emit settingsChanged();
            continue;
        }
        s.retries++;
        _sendParamSet(it.key(), s.pendingValue);
        anyPending = true;
    }
    if (!anyPending) {
        _retryTimer.stop();
    }
}

void StabKController::_handleParamValue(const mavlink_message_t &message)
{
    mavlink_param_value_t pv;
    mavlink_msg_param_value_decode(&message, &pv);
    const QString name = paramIdToString(pv.param_id);

    Setting &s = _settings[name];
    s.value = pv.param_value;
    if (s.pending && std::fabs(s.pendingValue - pv.param_value) < 1e-4) {
        s.pending = false;
    }
    _paramCount = pv.param_count;
    _settingsLoaded = (_settings.size() >= _paramCount);
    emit settingsChanged();
}

QVariantList StabKController::settings() const
{
    QVariantList list;
    QStringList names;
    // Known settings first, in table order, then whatever else the Pi reports
    for (const SettingMeta &m : kSettingMeta) {
        if (_settings.contains(QLatin1String(m.name))) {
            names.append(QLatin1String(m.name));
        }
    }
    for (auto it = _settings.cbegin(); it != _settings.cend(); ++it) {
        if (!names.contains(it.key())) {
            names.append(it.key());
        }
    }
    for (const QString &name : names) {
        const Setting &s = _settings[name];
        const SettingMeta *m = findMeta(name);
        QVariantMap e;
        e[QStringLiteral("name")] = name;
        e[QStringLiteral("label")] = m ? QCoreApplication::translate("StabK", m->label) : name;
        e[QStringLiteral("value")] = s.value;
        e[QStringLiteral("pending")] = s.pending;
        e[QStringLiteral("min")] = m ? m->min : -1e6;
        e[QStringLiteral("max")] = m ? m->max : 1e6;
        e[QStringLiteral("step")] = m ? m->step : 0.1;
        e[QStringLiteral("decimals")] = m ? m->decimals : 3;
        e[QStringLiteral("units")] = m ? QString::fromUtf8(m->units) : QString();
        e[QStringLiteral("isSwitch")] = m && m->min == 0 && m->max == 1 && m->step == 1;
        list.append(e);
    }
    return list;
}

void StabKController::_sendAction(int action)
{
    if (!_vehicle) {
        _setLastMessage(tr("Немає підключення до дрона"));
        return;
    }
    if (_state == StateNoLink) {
        _setLastMessage(tr("Немає зв'язку зі Stab-K"));
        return;
    }
    if (_commandPending) {
        _setLastMessage(tr("Попередня команда ще виконується"));
        return;
    }
    _pendingAction = action;
    _commandTries = 0;
    _commandPending = true;
    emit commandPendingChanged();
    _transmitCommand();
}

void StabKController::setDronePosition(double lat, double lon)
{
    _pendingLat = lat;
    _pendingLon = lon;
    _sendAction(ActionDronePosition);
}

void StabKController::_transmitCommand()
{
    const SharedLinkInterfacePtr link = _vehicle ? _vehicle->vehicleLinkManager()->primaryLink().lock() : nullptr;
    if (link) {
        mavlink_message_t msg{};
        const uint8_t sysId = MAVLinkProtocol::instance()->getSystemId();
        const uint8_t compId = MAVLinkProtocol::getComponentId();
        if (_pendingAction == ActionDronePosition) {
            mavlink_msg_command_int_pack_chan(sysId, compId, link->mavlinkChannel(), &msg,
                                              static_cast<uint8_t>(_vehicle->id()), static_cast<uint8_t>(_compId),
                                              MAV_FRAME_GLOBAL, MAV_CMD_USER_1, 0, 0,
                                              ActionDronePosition, 0, 0, 0,
                                              static_cast<int32_t>(std::lround(_pendingLat * 1e7)),
                                              static_cast<int32_t>(std::lround(_pendingLon * 1e7)), 0);
        } else {
            mavlink_msg_command_long_pack_chan(sysId, compId, link->mavlinkChannel(), &msg,
                                               static_cast<uint8_t>(_vehicle->id()), static_cast<uint8_t>(_compId),
                                               MAV_CMD_USER_1, static_cast<uint8_t>(_commandTries),
                                               static_cast<float>(_pendingAction), 0, 0, 0, 0, 0, 0);
        }
        (void) _vehicle->sendMessageOnLinkThreadSafe(link.get(), msg);
    }
    ++_commandTries;
    _commandTimer.start(kCommandRetryMs);
}

void StabKController::_commandTimeout()
{
    if (!_commandPending) {
        return;
    }
    // Through the FC's relay no COMMAND_ACK comes back: an action the status does not show is
    // reported as sent, not as unanswered
    const bool shownInStatus = _pendingAction == ActionEnable || _pendingAction == ActionDisable || _pendingAction == ActionSetOrigin;
    if (_viaRelay && !shownInStatus) {
        _finishCommand(tr("Команду надіслано (через політник Stab-K не підтверджує)"));
        return;
    }
    if (_commandTries < kCommandTries) {
        _transmitCommand();   // the Pi's actions are idempotent: a repeat is harmless
        return;
    }
    _finishCommand(tr("Stab-K не відповів на команду"));
}

void StabKController::_finishCommand(const QString &message)
{
    _commandTimer.stop();
    _pendingAction = 0;
    _commandPending = false;
    emit commandPendingChanged();
    _setLastMessage(message);
}

void StabKController::_setLastMessage(const QString &text)
{
    _lastMessage = text;
    emit lastMessageChanged();
}
