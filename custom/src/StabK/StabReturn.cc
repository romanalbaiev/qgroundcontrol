#include "StabReturn.h"

#include "FcParams.h"
#include "MAVLinkProtocol.h"
#include "ParameterManager.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

#include <cmath>
#include <cstring>

StabReturn::StabReturn(FcParams *params, QObject *parent)
    : QObject(parent)
    , _params(params)
{
    _retry.setSingleShot(true);
    (void) connect(&_retry, &QTimer::timeout, this, [this]() {
        if (_writeState != 1) {
            return;
        }
        if (_tries >= kMaxTries) {
            _writeState = 2;
            const double was = _params ? _params->liveValue(_writeName) : qQNaN();
            _writeText = tr("%1 не записано: польотник не підтвердив (3 спроби)").arg(_writeName)
                         + (std::isnan(was) ? QString() : tr(". На дроні лишилось %1").arg(was, 0, 'f', 1));
            emit changed();
            return;
        }
        _send();
    });
    if (_params) {
        (void) connect(_params, &FcParams::changed, this, &StabReturn::_onParams);
    }
    // stale / age texts; RET_ST itself comes every 5 s
    _ticker.setInterval(1000);
    (void) connect(&_ticker, &QTimer::timeout, this, [this]() {
        if (_seen) {
            emit changed();
        }
    });
    _ticker.start();
}

void StabReturn::setVehicle(Vehicle *vehicle)
{
    _vehicle = vehicle;
    _armed = vehicle && vehicle->armed();
    _seen = false;
    _sticky.clear();
    _retry.stop();
    _writeState = 0;
    _writeText.clear();
    _writeName.clear();
    _askedEarly = false;
    _noAnswer = false;
    if (vehicle) {
        // FcParams asks for every name in turn (a round takes ~40 s over ELRS); these two decide
        // whether the return section is usable, so ask them at once: twice, 3 s apart
        QTimer::singleShot(3000, this, [this, vehicle]() {
            if (_vehicle != vehicle || !_params) {
                return;
            }
            _askedEarly = true;
            _params->refresh({ QStringLiteral("RET_ALT"), QStringLiteral("SLND_ALT_MAX") });
            QTimer::singleShot(10000, this, [this, vehicle]() {
                if (_vehicle == vehicle) {
                    _noAnswer = true;
                    emit changed();
                }
            });
        });
    }
    emit changed();
}

bool StabReturn::fresh() const
{
    return _seen && _sinceSt.isValid() && _sinceSt.elapsed() < kStaleMs;
}

int StabReturn::ageSec() const
{
    return _sinceSt.isValid() ? static_cast<int>(_sinceSt.elapsed() / 1000) : -1;
}

QString StabReturn::homeText() const
{
    if (!_seen) {
        return QString();
    }
    if (!fresh()) {
        return tr("ДІМ: ?");
    }
    if (!_armed) {
        return tr("ДІМ: при армі");          // disarmed, units are always 0
    }
    switch (_home) {
    case 2:  return tr("ДІМ ЗАФІКСОВАНО");
    case 1:  return tr("ДІМ НЕТОЧНИЙ");
    default: return tr("ДІМ: чекаю камеру");
    }
}

int StabReturn::homeLevel() const
{
    if (!fresh()) {
        return -1;
    }
    if (!_armed) {
        return 0;
    }
    return _home == 2 ? 2 : 1;
}

QString StabReturn::sfText() const
{
    if (!_seen) {
        return QString();
    }
    if (!fresh()) {
        return tr("БЕЗ ПУЛЬТА: ?");
    }
    if (_sf == 0) {
        return tr("БЕЗ ПУЛЬТА: ПОСАДКА");
    }
    if (_armed && _home == 0) {
        return tr("БЕЗ ПУЛЬТА: ПОСАДКА (дому немає)");
    }
    return tr("БЕЗ ПУЛЬТА: ПОВЕРНЕННЯ");
}

int StabReturn::sfLevel() const
{
    if (!fresh()) {
        return -1;
    }
    return (_sf == 1 && _armed && _home == 0) ? 1 : 0;
}

QString StabReturn::phaseText() const
{
    if (!_seen) {
        return QString();
    }
    switch (_phase) {
    case 1:  return tr("ПОВЕРТАЮСЬ ДОДОМУ");
    case 2:  return tr("БЕЗ КАМЕРИ, ЗА КОМПАСОМ");
    case 3:  return tr("ВИШУ, ЧЕКАЮ ПУЛЬТ");
    default: return QString();
    }
}

bool StabReturn::scriptMissing() const
{
    if (!_params || !_vehicle) {
        return false;
    }
    if (_params->missing(QStringLiteral("RET_ALT")) || (_noAnswer && std::isnan(retAlt()))) {
        return true;
    }
    ParameterManager *pm = _vehicle->parameterManager();
    return pm && pm->parametersReady() && !pm->parameterExists(ParameterManager::defaultComponentId, QStringLiteral("RET_ALT"));
}

double StabReturn::retAlt() const
{
    return _params ? _params->liveValue(QStringLiteral("RET_ALT")) : qQNaN();
}

double StabReturn::slndAltMax() const
{
    return _params ? _params->liveValue(QStringLiteral("SLND_ALT_MAX")) : qQNaN();
}

bool StabReturn::slndMissing() const
{
    if (!_params || !_vehicle) {
        return false;
    }
    if (_params->missing(QStringLiteral("SLND_ALT_MAX")) || (_noAnswer && std::isnan(slndAltMax()))) {
        return true;
    }
    ParameterManager *pm = _vehicle->parameterManager();
    return pm && pm->parametersReady() && !pm->parameterExists(ParameterManager::defaultComponentId, QStringLiteral("SLND_ALT_MAX"));
}

double StabReturn::landAltLimit() const
{
    const double v = slndAltMax();
    return (std::isnan(v) || v <= 0) ? kDefaultLandAlt : v;
}

void StabReturn::write(const QString &name, double value)
{
    if (!canWrite() || (name != QLatin1String("RET_ALT") && name != QLatin1String("SLND_ALT_MAX"))) {
        return;
    }
    _writeName = name;
    _writeValue = value;
    _writeState = 1;
    _tries = 0;
    _writeText = tr("Записую %1 = %2…").arg(name).arg(value, 0, 'f', 1);
    emit changed();
    _send();
}

void StabReturn::_send()
{
    if (!_vehicle || _armed) {
        _retry.stop();
        _writeState = 2;
        _writeText = tr("%1 не записано: %2").arg(_writeName, _armed ? tr("дрон заармлено") : tr("немає зв'язку"));
        emit changed();
        return;
    }
    const SharedLinkInterfacePtr link = _vehicle->vehicleLinkManager()->primaryLink().lock();
    if (!link) {
        return;
    }
    char id[MAVLINK_MSG_PARAM_SET_FIELD_PARAM_ID_LEN] = {};
    const QByteArray latin = _writeName.toLatin1();
    std::memcpy(id, latin.constData(), qMin<qsizetype>(latin.size(), sizeof(id)));
    // REAL32: QGC's bytewise union and ArduPilot's C-cast float are the same thing
    mavlink_message_t msg{};
    mavlink_msg_param_set_pack_chan(MAVLinkProtocol::instance()->getSystemId(), MAVLinkProtocol::getComponentId(),
                                    link->mavlinkChannel(), &msg,
                                    static_cast<uint8_t>(_vehicle->id()), MAV_COMP_ID_AUTOPILOT1,
                                    id, static_cast<float>(_writeValue), MAV_PARAM_TYPE_REAL32);
    (void) _vehicle->sendMessageOnLinkThreadSafe(link.get(), msg);
    ++_tries;
    _retry.start(kRetryMs);
}

void StabReturn::_onParams()
{
    if (_writeState == 1) {
        const double v = _params->liveValue(_writeName);
        if (!std::isnan(v) && std::fabs(v - _writeValue) < 0.05) {
            _retry.stop();
            _writeState = 3;
            _writeText = tr("%1 = %2 записано").arg(_writeName).arg(v, 0, 'f', 1);
        }
    }
    emit changed();
}

int StabReturn::textLevel(const QString &t)
{
    static const char *plain[] = { "ДІМ ЗАФІКСОВАНО", "ДІМ ТУТ", "ДІМ зсунуто", "Без пульта:", "Повернення: дім" };
    static const char *red[] = { "Пульт зник:", "Камери немає", "Знижуюсь", "Посадка:", "Батарея: сідаю" };
    static const char *amber[] = { "ДІМ НЕТОЧНИЙ", "ДІМ:", "Повернення:", "Камера є:", "Повертаюсь далі",
                                   "Бачу землю", "Пульт є:" };
    for (const char *p : plain) {
        if (t.startsWith(QString::fromUtf8(p))) {
            return 0;
        }
    }
    for (const char *p : red) {
        if (t.startsWith(QString::fromUtf8(p))) {
            return 2;
        }
    }
    for (const char *p : amber) {
        if (t.startsWith(QString::fromUtf8(p))) {
            return 1;
        }
    }
    return -1;
}

void StabReturn::_onText(const QString &text)
{
    const int level = textLevel(text);
    if (level < 0) {
        return;
    }
    if (text.startsWith(QString::fromUtf8("Пульт є:"))) {
        _sticky = text;                 // held until the phase is back to 0
        emit changed();
    }
    if (text == _lastText && _textAge.isValid() && _textAge.elapsed() < 3000) {
        return;
    }
    _lastText = text;
    _textAge.start();
    emit message(text, level);
}

void StabReturn::handleMessage(Vehicle *vehicle, const mavlink_message_t &message)
{
    if (vehicle != _vehicle || message.compid != MAV_COMP_ID_AUTOPILOT1) {
        return;
    }
    switch (message.msgid) {
    case MAVLINK_MSG_ID_HEARTBEAT: {
        mavlink_heartbeat_t hb;
        mavlink_msg_heartbeat_decode(&message, &hb);
        const bool armed = (hb.base_mode & MAV_MODE_FLAG_SAFETY_ARMED) != 0;
        if (armed != _armed) {
            _armed = armed;
            emit changed();
        }
        break;
    }
    case MAVLINK_MSG_ID_NAMED_VALUE_FLOAT: {
        mavlink_named_value_float_t nv;
        mavlink_msg_named_value_float_decode(&message, &nv);
        char name[MAVLINK_MSG_NAMED_VALUE_FLOAT_FIELD_NAME_LEN + 1] = {};
        std::memcpy(name, nv.name, MAVLINK_MSG_NAMED_VALUE_FLOAT_FIELD_NAME_LEN);
        if (std::strcmp(name, "RET_ST") != 0) {
            break;
        }
        // the script talks, but its parameters are not known (it started after we connected, or
        // the FC rebooted under the same connection): ask for them again, at most every 20 s
        if (_params && (std::isnan(retAlt()) || std::isnan(slndAltMax()))
            && (!_askAge.isValid() || _askAge.elapsed() > 20000)) {
            _askAge.start();
            _noAnswer = false;
            _params->refresh({ QStringLiteral("RET_ALT"), QStringLiteral("SLND_ALT_MAX") });
        }
        const int v = static_cast<int>(std::lround(nv.value));
        _home = v % 10;
        _sf = (v / 10) % 10;
        _phase = v / 100;
        _seen = true;
        _sinceSt.start();
        if (_phase == 0) {
            _sticky.clear();
        }
        emit changed();
        break;
    }
    case MAVLINK_MSG_ID_STATUSTEXT: {
        char text[MAVLINK_MSG_STATUSTEXT_FIELD_TEXT_LEN + 1] = {};
        mavlink_msg_statustext_get_text(&message, text);
        _onText(QString::fromUtf8(text));
        break;
    }
    default:
        break;
    }
}
