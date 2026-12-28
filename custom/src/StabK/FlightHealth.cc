#include "FlightHealth.h"
#include "FcParams.h"
#include "FcBatterySync.h"
#include "CompassCal.h"
#include "StabReturn.h"
#include "BatteryBook.h"

#include "GcsOptions.h"
#include "ParameterManager.h"
#include "PowerLink.h"
#include "StabKController.h"
#include "Vehicle.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr int kRssiLowPct = 30;          ///< caution below this link quality
constexpr double kRestChargeOkPct = 80;  ///< pre-flight: resting charge considered "charged"

QVariantMap warning(const QString &text, int level)
{
    return { { QStringLiteral("text"), text }, { QStringLiteral("level"), level } };
}

QVariantMap check(const QString &label, int state, const QString &detail)
{
    return { { QStringLiteral("label"), label }, { QStringLiteral("state"), state }, { QStringLiteral("detail"), detail } };
}
}

FlightHealth::FlightHealth(PowerLink *power, StabKController *stabK, GcsOptions *options, QObject *parent)
    : QObject(parent)
    , _power(power)
    , _stabK(stabK)
    , _options(options)
{
    _timer.setInterval(500);
    (void) connect(&_timer, &QTimer::timeout, this, &FlightHealth::_recompute);
    _timer.start();
    _rateWindow.start();
}

FlightHealth::Heading FlightHealth::_heading() const
{
    // EK3_SRC1_YAW decides where the EKF takes its heading from; a healthy compass alone does not
    // (26.12: compass wired and calibrated, yaw still from the camera, SRC1_YAW=6)
    const double yaw = _param("EK3_SRC1_YAW");
    if (std::isnan(yaw)) {
        return HeadingUnknown;
    }
    switch (static_cast<int>(yaw)) {
    case 1:    // compass
    case 2:    // GPS with compass fallback
    case 3:    // GPS with compass fallback
        return (_magPresent && _magHealthy) ? HeadingCompass : HeadingCompassBad;
    case 6:    // external navigation: the Stab-K camera
        return HeadingCamera;
    default:
        return HeadingGyro;
    }
}

QString FlightHealth::headingSource() const
{
    switch (_heading()) {
    case HeadingCompass:    return tr("КОМПАС");
    case HeadingCompassBad: return tr("КОМПАС НЕСПРАВНИЙ");
    case HeadingCamera:     return tr("КАМЕРА");
    case HeadingGyro:       return tr("ГІРО");
    case HeadingUnknown:    break;
    }
    return _sysStatusSeen ? QStringLiteral("?") : QStringLiteral("—");
}

void FlightHealth::setVehicle(Vehicle *vehicle)
{
    _vehicle = vehicle;
    _lastMsg.invalidate();
    _clocks.clear();
    _msgCount = 0;
    _sysStatusSeen = _magPresent = _magHealthy = false;
    _ekfFlags = -1;
    _systemStatus = MAV_STATE_UNINIT;
    _recompute();
}

void FlightHealth::handleMessage(Vehicle *vehicle, const mavlink_message_t &message)
{
    if (!vehicle || vehicle != _vehicle || message.compid != MAV_COMP_ID_AUTOPILOT1) {
        return;
    }
    _lastMsg.start();
    ++_msgCount;
    {
        MsgClock &c = _clocks[message.msgid];
        if (c.last.isValid()) {
            const double dt = c.last.elapsed();
            c.periodMs = c.periodMs <= 0 ? dt : 0.8 * c.periodMs + 0.2 * dt;   // follows a new stream rate in a few packets
        }
        c.last.start();
    }

    switch (message.msgid) {
    case MAVLINK_MSG_ID_HEARTBEAT:
        _systemStatus = mavlink_msg_heartbeat_get_system_status(&message);
        break;
    case MAVLINK_MSG_ID_SYS_STATUS: {
        const uint32_t present = mavlink_msg_sys_status_get_onboard_control_sensors_present(&message);
        const uint32_t enabled = mavlink_msg_sys_status_get_onboard_control_sensors_enabled(&message);
        const uint32_t health = mavlink_msg_sys_status_get_onboard_control_sensors_health(&message);
        _sysStatusSeen = true;
        _magPresent = (present & MAV_SYS_STATUS_SENSOR_3D_MAG) && (enabled & MAV_SYS_STATUS_SENSOR_3D_MAG);
        _magHealthy = _magPresent && (health & MAV_SYS_STATUS_SENSOR_3D_MAG);
        break;
    }
    case MAVLINK_MSG_ID_EKF_STATUS_REPORT:
        _ekfFlags = mavlink_msg_ekf_status_report_get_flags(&message);
        _compassVar = mavlink_msg_ekf_status_report_get_compass_variance(&message);
        break;
    default:
        break;
    }
}

// How far the compass can be trusted before take-off: the calibration offsets the FC holds
// (zero = never calibrated; above COMPASS_OFFS_MAX it refuses to arm; above 600 usually metal or a
// magnet nearby), the EKF's live compass variance (MP's colours: < 0.5, 0.5-0.8, >= 0.8 = rejected)
// and the fit of the last calibration made in this app. The worst of them sets the state.
double FlightHealth::compassOffsets() const
{
    const double x = _param("COMPASS_OFS_X"), y = _param("COMPASS_OFS_Y"), z = _param("COMPASS_OFS_Z");
    return (std::isnan(x) || std::isnan(y) || std::isnan(z)) ? qQNaN() : std::sqrt(x * x + y * y + z * z);
}

int FlightHealth::compassState() const
{
    if (!_magPresent && _sysStatusSeen) {
        return 0;
    }
    int state = 1;
    bool known = false;
    const double x = _param("COMPASS_OFS_X"), y = _param("COMPASS_OFS_Y"), z = _param("COMPASS_OFS_Z");
    if (!std::isnan(x) && !std::isnan(y) && !std::isnan(z)) {
        known = true;
        const double len = std::sqrt(x * x + y * y + z * z);
        const double maxOfs = _param("COMPASS_OFFS_MAX");
        if (x == 0 && y == 0 && z == 0) {
            state = 0;
        } else if (!std::isnan(maxOfs) && maxOfs > 0 && len > maxOfs) {
            state = 0;
        } else if (len > 600) {
            state = 2;
        }
    }
    if (!std::isnan(_compassVar) && _heading() == HeadingCompass) {
        known = true;
        if (_compassVar >= 0.8) {
            state = 0;
        } else if (_compassVar >= 0.5 && state == 1) {
            state = 2;
        }
    }
    // the fit of the last calibration made here: up to 8 good, up to 16 (COMPASS_CAL_FIT) accepted but weak
    if (_compassCal && !std::isnan(_compassCal->lastFitness()) && _compassCal->lastFitness() > 8 && state == 1) {
        state = 2;
    }
    if (_magPresent && !_magHealthy) {
        state = 0;
    }
    return known ? state : -1;
}

QString FlightHealth::compassText() const
{
    if (!_magPresent && _sysStatusSeen) {
        return tr("компаса немає або вимкнено");
    }
    QStringList parts;
    if (_magPresent && !_magHealthy) {
        parts << tr("несправний");
    }
    const double x = _param("COMPASS_OFS_X"), y = _param("COMPASS_OFS_Y"), z = _param("COMPASS_OFS_Z");
    if (std::isnan(x) || std::isnan(y) || std::isnan(z)) {
        parts << tr("зміщення ще не отримано");
    } else if (x == 0 && y == 0 && z == 0) {
        parts << tr("НЕ КАЛІБРОВАНО (зміщення 0)");
    } else {
        const double len = std::sqrt(x * x + y * y + z * z);
        const double maxOfs = _param("COMPASS_OFFS_MAX");
        QString t = tr("зміщення %1").arg(std::lround(len));
        if (!std::isnan(maxOfs) && maxOfs > 0 && len > maxOfs) {
            t += tr(" — більше за COMPASS_OFFS_MAX %1, арм не пройде").arg(std::lround(maxOfs));
        } else if (len > 600) {
            t += tr(" — велике (норма до 600): метал, магніт чи дроти поруч");
        }
        parts << t;
    }
    if (std::isnan(_compassVar)) {
        parts << tr("EKF ще не прислав");
    } else if (_heading() == HeadingCompass) {
        parts << tr("EKF %1%2").arg(_compassVar, 0, 'f', 2)
                     .arg(_compassVar >= 0.8 ? tr(" — не довіряє компасу") : (_compassVar >= 0.5 ? tr(" — завади") : QString()));
    } else {
        parts << tr("EKF курс не від компаса");
    }
    if (_compassCal && !std::isnan(_compassCal->lastFitness())) {
        parts << tr("калібр. %1, якість %2").arg(_compassCal->lastDate()).arg(_compassCal->lastFitness(), 0, 'f', 1);
    }
    const int st = compassState();
    const QString verdict = st == 1 ? tr("ДОБРЕ") : st == 2 ? tr("ПРИЙНЯТНО") : st == 0 ? tr("ПОГАНО") : tr("НЕВІДОМО");
    return verdict + QStringLiteral(" · ") + parts.join(QStringLiteral(" · "));
}

double FlightHealth::_param(const char *name) const
{
    // Live value when QGC loaded all parameters, else the copy FcParams keeps (ELRS: no full download)
    return _fcParams ? _fcParams->value(QLatin1String(name)) : qQNaN();
}

void FlightHealth::_recompute()
{
    // freshness and message rate
    _dataAge = _lastMsg.isValid() ? _lastMsg.elapsed() / 1000.0 : qQNaN();
    _stale = !_vehicle || std::isnan(_dataAge) || _dataAge > _options->staleSec();
    {
        // Each reading by its own message: at the slow ELRS rates (attitude 2 Hz ... battery 0.1 Hz)
        // one limit for everything would either grey the battery all the time or hide a frozen horizon
        static const QList<QPair<QString, uint32_t>> items = {
            { QStringLiteral("attitude"), MAVLINK_MSG_ID_ATTITUDE },
            { QStringLiteral("position"), MAVLINK_MSG_ID_GLOBAL_POSITION_INT },
            { QStringLiteral("hud"),      MAVLINK_MSG_ID_VFR_HUD },
            { QStringLiteral("sys"),      MAVLINK_MSG_ID_SYS_STATUS },
            { QStringLiteral("rc"),       MAVLINK_MSG_ID_RC_CHANNELS },
            { QStringLiteral("servo"),    MAVLINK_MSG_ID_SERVO_OUTPUT_RAW },
            { QStringLiteral("ekf"),      MAVLINK_MSG_ID_EKF_STATUS_REPORT },
            { QStringLiteral("gimbal"),   MAVLINK_MSG_ID_GIMBAL_DEVICE_ATTITUDE_STATUS },
            { QStringLiteral("battery"),  MAVLINK_MSG_ID_BATTERY_STATUS },
        };
        QStringList stale;
        const double minMs = _options->staleSec() * 1000.0;
        for (const auto &it : items) {
            const auto c = _clocks.constFind(it.second);
            if (c == _clocks.constEnd() || !c->last.isValid()) {
                continue;                           // never received: the reading shows "—" anyway
            }
            const double limit = std::max(minMs, 3.0 * c->periodMs);
            if (c->last.elapsed() > limit) {
                stale.append(it.first);
            }
        }
        _staleItems = stale;
    }
    const qint64 windowMs = _rateWindow.elapsed();
    if (windowMs >= 2000) {
        _msgRate = _msgCount * 1000.0 / windowMs;
        _msgCount = 0;
        _rateWindow.restart();
    }

    const bool armed = _vehicle && _vehicle->armed();
    const double volts = _power->voltage();
    // the installed pack's warning / critical voltages (Roman 27.12), else the FC's own
    const bool pack = _book && _book->activeIndex() >= 0;
    const double low = pack ? _book->activeVWarn() * _book->activeCells() : _param("BATT_LOW_VOLT");
    const double crit = pack ? _book->activeVCrit() * _book->activeCells() : _param("BATT_CRT_VOLT");
    const int rssi = _power->rssiPct();

    // warnings: limits from the FC parameters, no user thresholds
    _warnings.clear();
    if (_vehicle) {
        if (_stale) {
            _warnings.append(warning(std::isnan(_dataAge) ? tr("НЕМАЄ ТЕЛЕМЕТРІЇ")
                                                          : tr("ТЕЛЕМЕТРІЯ: %1 с без даних").arg(std::lround(_dataAge)), 2));
        }
        if (failsafe()) {
            _warnings.append(warning(tr("FAILSAFE ПОЛЬОТНИКА"), 2));
        }
        // the installed pack's own minimum per cell, on top of the FC's thresholds
        const double packMin = (_book && _book->activeIndex() >= 0) ? _book->activeVMin() * _book->activeCells() : qQNaN();
        if (!std::isnan(packMin) && !std::isnan(volts) && volts < packMin) {
            _warnings.append(warning(tr("АКБ НИЖЧЕ МІНІМУМУ ПАКА: %1 В (мін. %2 В)").arg(volts, 0, 'f', 1).arg(packMin, 0, 'f', 1), 2));
        } else if (crit > 0 && !std::isnan(volts) && volts < crit) {
            _warnings.append(warning(tr("АКБ КРИТИЧНО: %1 В").arg(volts, 0, 'f', 1), 2));
        } else if (low > 0 && !std::isnan(volts) && volts < low) {
            _warnings.append(warning(tr("АКБ НИЗЬКА: %1 В").arg(volts, 0, 'f', 1), 1));
        }
        if (_batterySync && _batterySync->state() == FcBatterySync::StateFailed) {
            _warnings.append(warning(tr("ПАРАМЕТРИ БАТАРЕЇ ЗАПИСАНО НЕ ВСІ"), 2));
        } else if (_batterySync && _batterySync->state() == FcBatterySync::StateMismatch && !armed) {
            _warnings.append(warning(tr("ПАРАМЕТРИ БАТАРЕЇ В ПОЛІТНИКУ НЕ ЯК У ПАКУ"), 1));
        }
        if (rssi >= 0 && rssi < kRssiLowPct) {
            _warnings.append(warning(tr("СЛАБКИЙ СИГНАЛ ELRS: %1%").arg(rssi), rssi < 10 ? 2 : 1));
        }
        if (armed && ekfKnown() && !ekfAttitude()) {
            _warnings.append(warning(tr("EKF: НЕМАЄ ОРІЄНТАЦІЇ"), 2));
        }
        const Heading hdg = _heading();
        if (armed && hdg == HeadingCompassBad) {
            _warnings.append(warning(tr("КУРС ВІД НЕСПРАВНОГО КОМПАСА"), 2));
        } else if (armed && (hdg == HeadingCamera || hdg == HeadingGyro)) {
            _warnings.append(warning(tr("КУРС БЕЗ КОМПАСА — «ДІМ» ПЛИВЕ"), 1));
        }
    }

    // pre-flight check list: each item from live telemetry or an FC parameter
    _checks.clear();
    if (_vehicle) {
        _checks.append(check(tr("Телеметрія"), _stale ? 0 : 1,
                             std::isnan(_dataAge) ? tr("немає") : tr("%1 повідомл./с").arg(_msgRate, 0, 'f', 1)));
        _checks.append(check(tr("Сигнал пульта (ELRS)"), rssi > kRssiLowPct ? 1 : (rssi >= 0 ? 2 : 0),
                             rssi >= 0 ? QStringLiteral("%1%").arg(rssi) : tr("немає даних (RSSI_TYPE?)")));

        const double pct = _power->percent();
        _checks.append(check(tr("Заряд АКБ у спокої"),
                             std::isnan(pct) ? 0 : (pct >= kRestChargeOkPct ? 1 : 2),
                             std::isnan(pct) ? tr("немає даних")
                                             : tr("~%1% · %2 В/банку").arg(std::lround(pct)).arg(_power->cellVoltage(), 0, 'f', 2)));

        if (_book && _book->activeIndex() >= 0) {
            // The chosen pack must match what the voltage says is plugged in
            const double cellV = _power->cellVoltage();
            const double vMin = _book->activeVMin();
            const double vFull = _book->activeVFull();
            const bool plausible = std::isnan(cellV) || (cellV > vMin - 0.3 && cellV < vFull + 0.15);
            _checks.append(check(tr("Встановлена батарея"), plausible ? 1 : 0,
                                 plausible ? tr("%1 · %2S · %3 мА·год").arg(_book->activeName()).arg(_book->activeCells())
                                                 .arg(std::lround(_book->activeCapacity()))
                                           : tr("%1: %2S не збігається з напругою").arg(_book->activeName()).arg(_book->activeCells())));
            // the pack's cells and voltages in the FC (OSD_CELL_COUNT, BATT_LOW/CRT_VOLT, OSD_W_*, MOT_BAT_VOLT_*)
            if (_batterySync) {
                const int st = _batterySync->state();
                _checks.append(check(tr("Параметри батареї в політнику"),
                                     st == FcBatterySync::StateInSync ? 1
                                         : (st == FcBatterySync::StateFailed || st == FcBatterySync::StateMismatch) ? 0 : 2,
                                     _batterySync->statusText()));
            }
        } else {
            const double cap = _param("BATT_CAPACITY");
            _checks.append(check(tr("Батарея (не обрано, BATT_CAPACITY)"), cap > 0 ? 2 : 0,
                                 cap > 0 ? tr("%1 мА·год — оберіть пак у списку батарей").arg(std::lround(cap)) : tr("не задано")));
        }

        const double fsThr = _param("FS_THR_ENABLE");
        _checks.append(check(tr("Failsafe пульта (FS_THR_ENABLE)"),
                             std::isnan(fsThr) ? 2 : (fsThr > 0 ? 1 : 0),
                             std::isnan(fsThr) ? tr("ще не отримано") : QString::number(fsThr)));

        const double fsEkf = _param("FS_EKF_ACTION");
        _checks.append(check(tr("Дія при збої EKF (FS_EKF_ACTION)"),
                             std::isnan(fsEkf) ? 2 : (fsEkf == 2 ? 1 : 2),
                             std::isnan(fsEkf) ? tr("ще не отримано")
                                               : (fsEkf == 2 ? tr("2 — AltHold") : tr("%1 — план вимагає 2 (AltHold)").arg(fsEkf))));

        const double modeCh = _param("FLTMODE_CH");
        // the switch channel is wiring-specific (CH7 on our quad, checked 23.12): show it, do not judge it
        _checks.append(check(tr("Канал режимів (FLTMODE_CH)"), std::isnan(modeCh) ? 2 : (modeCh > 0 ? 1 : 0),
                             std::isnan(modeCh) ? tr("ще не отримано")
                                                : (modeCh > 0 ? QStringLiteral("CH%1").arg(modeCh) : tr("не задано"))));

        switch (_heading()) {
        case HeadingCompass:
            _checks.append(check(tr("Курс"), 1, tr("компас")));
            break;
        case HeadingCompassBad:
            _checks.append(check(tr("Курс"), 0, tr("від компаса, але компас несправний")));
            break;
        case HeadingCamera:
            _checks.append(check(tr("Курс"), 2, tr("від камери: азимут «ДІМ» відносний, не від півночі")));
            break;
        case HeadingGyro:
            _checks.append(check(tr("Курс"), 2, tr("лише гіро: азимут «ДІМ» пливе")));
            break;
        case HeadingUnknown:
            _checks.append(check(tr("Курс"), 2, tr("? — EK3_SRC1_YAW ще не отримано")));
            break;
        }

        _checks.append(check(tr("Компас: калібрування"), compassState() < 0 ? 2 : compassState(), compassText()));

        // return on radio loss (stabret.lua, queue item 20)
        if (_ret) {
            const double retAlt = _ret->retAlt();
            if (!std::isnan(retAlt)) {
                _checks.append(check(tr("Висота повернення (RET_ALT)"), 1, tr("%1 м над точкою зльоту").arg(std::lround(retAlt))));
            } else if (_ret->scriptMissing()) {
                _checks.append(check(tr("Висота повернення (RET_ALT)"), 2, tr("скрипта повернення на дроні немає")));
            } else {
                _checks.append(check(tr("Висота повернення (RET_ALT)"), 2, tr("ще не прочитано")));
            }
            if (_ret->seen()) {
                _checks.append(check(tr("Без пульта (SF)"), 1, _ret->sfText()));
                const bool homeWait = armed && _ret->home() < 2;
                _checks.append(check(tr("Дім"), homeWait ? 2 : 1,
                                     homeWait ? tr("%1 — дочекайся ДІМ ЗАФІКСОВАНО, потім лети далі").arg(_ret->homeText())
                                              : tr("після зльоту дочекайся ДІМ ЗАФІКСОВАНО, потім лети далі")));
            }
        }

        // free card space on the Pi for flight recordings (SK_DISK, minutes; Pi from the version after 0.11)
        const double diskMin = _stabK ? _stabK->diskMinutes() : qQNaN();
        _checks.append(check(tr("Місце для запису на Pi"),
                             std::isnan(diskMin) ? 2 : (diskMin < 30 ? 0 : (diskMin < 60 ? 2 : 1)),
                             std::isnan(diskMin) ? tr("невідомо") : tr("%1 хв").arg(qRound(diskMin))));

        const bool skLink = _stabK && _stabK->connected();
        const int sk = skLink ? _stabK->state() : StabKController::StateNoLink;
        const bool skBad = sk == StabKController::StateNoCamera || sk == StabKController::StateLost || sk == StabKController::StateError;
        _checks.append(check(tr("Stab-K"), (!skLink || skBad) ? 0 : 1,
                             skLink ? _stabK->stateText() : tr("немає зв'язку з Pi")));
    }

    emit changed();
}
