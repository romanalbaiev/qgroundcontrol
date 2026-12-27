#include "FlightEfficiency.h"
#include "GcsOptions.h"
#include "BatteryBook.h"

#include <QtCore/QSettings>

#include <algorithm>
#include <cmath>

namespace {
constexpr const char *kGroup = "StabK/Efficiency";
constexpr int kStaleMs = 3000;
}

FlightEfficiency::FlightEfficiency(QObject *parent)
    : QObject(parent)
{
    QSettings s;
    s.beginGroup(QLatin1String(kGroup));
    _massG      = s.value(QStringLiteral("dryMassG"), 0.0).toDouble();   // the old "massG" included a pack
    _motorCount = s.value(QStringLiteral("motorCount"), 4).toInt();
    _loadGreen  = s.value(QStringLiteral("loadGreen"), 60.0).toDouble();
    _loadYellow = s.value(QStringLiteral("loadYellow"), 80.0).toDouble();
    _effGreen   = s.value(QStringLiteral("effGreen"), 90.0).toDouble();
    _effYellow  = s.value(QStringLiteral("effYellow"), 75.0).toDouble();
    if (s.contains(QStringLiteral("props/size"))) {
        const int n = qMin(s.beginReadArray(QStringLiteral("props")), kPropCount);
        for (int i = 0; i < n; i++) {
            s.setArrayIndex(i);
            _props[i].name     = s.value(QStringLiteral("name")).toString();
            _props[i].passport = s.value(QStringLiteral("passport")).toString();
            _props[i].maxRpm   = s.value(QStringLiteral("maxRpm"), 0.0).toDouble();
        }
        s.endArray();
        _propIndex = qBound(0, s.value(QStringLiteral("propActive"), 0).toInt(), kPropCount - 1);
    } else {
        // before the prop list: one passport, measured for GF1050-3R, which is not among the props Roman
        // flies (26.12: 9x5x3, 10x4.5x3, HQProp MQ10x5x3). Their passports are not known yet: the entries
        // start empty and the efficiency is not shown, rather than judged against a foreign prop.
        _props[0] = { QStringLiteral("9x5x3"), QString(), 0.0 };
        _props[1] = { QStringLiteral("10x4.5x3"), QString(), 0.0 };
        _props[2] = { QStringLiteral("HQProp MQ10x5x3"), QString(), 0.0 };
        _propIndex = 0;
    }
    s.endGroup();
    _parsePassport();

    _timer.setInterval(500);
    (void) connect(&_timer, &QTimer::timeout, this, &FlightEfficiency::_recompute);
    _timer.start();
}

void FlightEfficiency::_save()
{
    if (GcsOptions::importDone()) {
        return;                     // a settings file was loaded: do not overwrite it with the old copy
    }
    QSettings s;
    s.beginGroup(QLatin1String(kGroup));
    s.setValue(QStringLiteral("dryMassG"), _massG);
    s.setValue(QStringLiteral("motorCount"), _motorCount);
    s.setValue(QStringLiteral("loadGreen"), _loadGreen);
    s.setValue(QStringLiteral("loadYellow"), _loadYellow);
    s.setValue(QStringLiteral("effGreen"), _effGreen);
    s.setValue(QStringLiteral("effYellow"), _effYellow);
    s.remove(QStringLiteral("passport"));   // moved into props/1
    s.remove(QStringLiteral("maxRpm"));
    s.beginWriteArray(QStringLiteral("props"), kPropCount);
    for (int i = 0; i < kPropCount; i++) {
        s.setArrayIndex(i);
        s.setValue(QStringLiteral("name"), _props[i].name);
        s.setValue(QStringLiteral("passport"), _props[i].passport);
        s.setValue(QStringLiteral("maxRpm"), _props[i].maxRpm);
    }
    s.endArray();
    s.setValue(QStringLiteral("propActive"), _propIndex);
    s.endGroup();
    emit settingsChanged();
}

#define EFF_SETTER(NAME, MEMBER, TYPE) \
    void FlightEfficiency::NAME(TYPE v) { if (MEMBER != v) { MEMBER = v; _save(); } }

EFF_SETTER(setMassG, _massG, double)
EFF_SETTER(setMotorCount, _motorCount, int)
EFF_SETTER(setMaxRpm, _props[_propIndex].maxRpm, double)
EFF_SETTER(setLoadGreen, _loadGreen, double)
EFF_SETTER(setLoadYellow, _loadYellow, double)
EFF_SETTER(setEffGreen, _effGreen, double)
EFF_SETTER(setEffYellow, _effYellow, double)

void FlightEfficiency::setPassport(const QString &v)
{
    const QString trimmed = v.trimmed();
    if (_props[_propIndex].passport != trimmed) {
        _props[_propIndex].passport = trimmed;
        _parsePassport();
        _save();
    }
}

void FlightEfficiency::setPropIndex(int v)
{
    if (v < 0 || v >= kPropCount || v == _propIndex) {
        return;
    }
    _propIndex = v;
    _parsePassport();
    _save();
}

void FlightEfficiency::setPropName(const QString &v)
{
    const QString trimmed = v.trimmed();
    if (_props[_propIndex].name != trimmed) {
        _props[_propIndex].name = trimmed;
        _save();
    }
}

QStringList FlightEfficiency::propNames() const
{
    QStringList names;
    for (int i = 0; i < kPropCount; i++) {
        names << (_props[i].name.isEmpty() ? tr("Пропелер %1").arg(i + 1) : _props[i].name);
    }
    return names;
}

void FlightEfficiency::_parsePassport()
{
    _passportPts.clear();
    const QStringList pairs = _props[_propIndex].passport.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (const QString &p : pairs) {
        const QStringList kv = p.split(QLatin1Char(':'));
        if (kv.size() != 2) {
            continue;
        }
        bool ok1 = false, ok2 = false;
        const double t = kv[0].trimmed().toDouble(&ok1);
        const double g = kv[1].trimmed().toDouble(&ok2);
        if (ok1 && ok2 && t > 0 && g > 0) {
            _passportPts.append({t, g});
        }
    }
    std::sort(_passportPts.begin(), _passportPts.end());
}

double FlightEfficiency::passportGpw(double t) const
{
    if (_passportPts.isEmpty()) {
        return qQNaN();
    }
    if (t <= _passportPts.first().first) {
        return _passportPts.first().second;
    }
    if (t >= _passportPts.last().first) {
        return _passportPts.last().second;
    }
    for (int i = 1; i < _passportPts.size(); i++) {
        const auto &a = _passportPts[i - 1];
        const auto &b = _passportPts[i];
        if (t <= b.first) {
            const double k = (t - a.first) / (b.first - a.first);
            return a.second + k * (b.second - a.second);
        }
    }
    return _passportPts.last().second;
}

void FlightEfficiency::handleMessage(Vehicle *vehicle, const mavlink_message_t &message)
{
    Q_UNUSED(vehicle);
    if (message.compid != MAV_COMP_ID_AUTOPILOT1) {
        return;
    }
    switch (message.msgid) {
    case MAVLINK_MSG_ID_ATTITUDE: {
        mavlink_attitude_t a;
        mavlink_msg_attitude_decode(&message, &a);
        _roll = a.roll;
        _pitch = a.pitch;
        break;
    }
    case MAVLINK_MSG_ID_SYS_STATUS: {
        mavlink_sys_status_t st;
        mavlink_msg_sys_status_decode(&message, &st);
        _voltage = (st.voltage_battery != UINT16_MAX) ? st.voltage_battery / 1000.0 : qQNaN();
        _current = (st.current_battery >= 0) ? st.current_battery / 100.0 : qQNaN();
        break;
    }
    case MAVLINK_MSG_ID_SERVO_OUTPUT_RAW: {
        mavlink_servo_output_raw_t so;
        mavlink_msg_servo_output_raw_decode(&message, &so);
        if (so.port != 0) {
            break;
        }
        const uint16_t raw[8] = { so.servo1_raw, so.servo2_raw, so.servo3_raw, so.servo4_raw,
                                  so.servo5_raw, so.servo6_raw, so.servo7_raw, so.servo8_raw };
        _outPct.clear();
        for (int i = 0; i < qBound(1, _motorCount, 8); i++) {
            // ArduPilot reports motor outputs as PWM 1000..2000 also with DShot
            _outPct.append(qBound(0.0, (raw[i] - 1000.0) / 10.0, 100.0));
        }
        _lastOutputs.start();
        break;
    }
    case MAVLINK_MSG_ID_ESC_TELEMETRY_1_TO_4: {
        mavlink_esc_telemetry_1_to_4_t esc;
        mavlink_msg_esc_telemetry_1_to_4_decode(&message, &esc);
        while (_rpmRaw.size() < 4) {
            _rpmRaw.append(0);
        }
        for (int i = 0; i < 4; i++) {
            _rpmRaw[i] = esc.rpm[i];
        }
        _lastRpm.start();
        break;
    }
    default:
        break;
    }
}

void FlightEfficiency::_recompute()
{
    const bool haveOutputs = _lastOutputs.isValid() && _lastOutputs.elapsed() < kStaleMs;
    const bool haveRpm = _lastRpm.isValid() && _lastRpm.elapsed() < kStaleMs;

    _outputs.clear();
    for (double v : std::as_const(_outPct)) {
        _outputs.append(haveOutputs ? v : qQNaN());
    }
    _rpm.clear();
    bool anyRpm = false;
    for (int i = 0; i < qMin(_rpmRaw.size(), _motorCount); i++) {
        anyRpm = anyRpm || _rpmRaw[i] > 0;
    }
    if (haveRpm && anyRpm) {   // ESC telemetry with all zeros = no RPM source (e.g. no bidirectional DShot)
        for (int i = 0; i < qMin(_rpmRaw.size(), _motorCount); i++) {
            _rpm.append(_rpmRaw[i]);
        }
    }

    _available = haveOutputs || haveRpm;
    if (!_available) {
        _zone = -1;
        _reason = tr("немає даних про мотори");
        emit updated();
        return;
    }

    // Load: RPM against max RPM when both known, otherwise the motor output
    double load = 0;
    const double maxRpm = _props[_propIndex].maxRpm;
    if (!_rpm.isEmpty() && maxRpm > 0) {
        for (const QVariant &r : std::as_const(_rpm)) {
            load = qMax(load, r.toDouble() / maxRpm * 100.0);
        }
    } else {
        for (double v : std::as_const(_outPct)) {
            load = qMax(load, v);
        }
    }
    _load = qBound(0.0, load, 100.0);

    // Efficiency against the passport
    _power = (!qIsNaN(_voltage) && !qIsNaN(_current) && _current > 0.5) ? _voltage * _current : qQNaN();
    _eff = qQNaN();
    const double tilt = std::cos(_roll) * std::cos(_pitch);
    const double mass = totalMassG();
    if (!qIsNaN(_power) && mass > 0 && _motorCount > 0 && tilt > 0.3) {
        const double thrustTotal = mass / tilt;
        const double ref = passportGpw(thrustTotal / _motorCount);
        if (!qIsNaN(ref)) {
            _eff = (thrustTotal / _power) / ref * 100.0;
        }
    }

    int zone = 0;
    QStringList why;
    if (_load > _loadYellow) {
        zone = 2;
        why << tr("навантаження %1%").arg(qRound(_load));
    } else if (_load > _loadGreen) {
        zone = 1;
        why << tr("навантаження %1%").arg(qRound(_load));
    }
    if (!qIsNaN(_eff)) {
        if (_eff < _effYellow) {
            zone = 2;
            why << tr("ефективність %1%").arg(qRound(_eff));
        } else if (_eff < _effGreen) {
            zone = qMax(zone, 1);
            why << tr("ефективність %1%").arg(qRound(_eff));
        }
    }
    _zone = zone;
    _reason = why.join(QStringLiteral(", "));
    emit updated();
}

double FlightEfficiency::totalMassG() const
{
    // without a chosen pack (or its weight) the mass is unknown: the efficiency is not estimated
    const double pack = _book ? _book->activeWeight() : 0.0;
    return (_massG > 0 && pack > 0) ? _massG + pack : 0.0;
}

void FlightEfficiency::setBatteryBook(BatteryBook *book)
{
    _book = book;
    if (_book) {
        (void) connect(_book, &BatteryBook::changed, this, &FlightEfficiency::settingsChanged);
    }
}
