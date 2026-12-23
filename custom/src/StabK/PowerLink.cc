#include "PowerLink.h"
#include "FcParams.h"
#include "BatteryBook.h"

#include "ParameterManager.h"
#include "Vehicle.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace {
constexpr int kStaleMs = 3000;
constexpr double kRestCurrentA = 2.0;     ///< below this the voltage is taken as resting
constexpr double kFullCellV = 4.2;

struct CurvePoint { double volts; double percent; };
// Resting LiPo cell voltage vs charge, common hobby table (approximate, pack dependent).
constexpr CurvePoint kLipo[] = {
    {3.27, 0}, {3.61, 5}, {3.69, 10}, {3.71, 15}, {3.73, 20}, {3.75, 25}, {3.77, 30},
    {3.79, 35}, {3.80, 40}, {3.82, 45}, {3.84, 50}, {3.85, 55}, {3.87, 60}, {3.91, 65},
    {3.95, 70}, {3.98, 75}, {4.02, 80}, {4.08, 85}, {4.11, 90}, {4.15, 95}, {4.20, 100},
};
}

PowerLink::PowerLink(QObject *parent)
    : QObject(parent)
{
    _timer.setInterval(500);
    (void) connect(&_timer, &QTimer::timeout, this, &PowerLink::_recompute);
    _timer.start();
}

double PowerLink::lipoPercent(double cellVolts)
{
    if (std::isnan(cellVolts)) {
        return qQNaN();
    }
    if (cellVolts <= kLipo[0].volts) {
        return 0;
    }
    for (size_t i = 1; i < std::size(kLipo); ++i) {
        if (cellVolts <= kLipo[i].volts) {
            const CurvePoint &a = kLipo[i - 1];
            const CurvePoint &b = kLipo[i];
            return a.percent + (cellVolts - a.volts) / (b.volts - a.volts) * (b.percent - a.percent);
        }
    }
    return 100;
}

double PowerLink::_cellPercent(double cellVolts) const
{
    // the installed pack's chemistry and limits, else a LiPo curve
    if (_book && _book->activeIndex() >= 0) {
        return BatteryBook::percentFromCell(_book->activeChemistry(), _book->activeVMin(), _book->activeVFull(), cellVolts);
    }
    return lipoPercent(cellVolts);
}

double PowerLink::cellVoltage() const
{
    return (_cells > 0 && !std::isnan(_voltage)) ? _voltage / _cells : qQNaN();
}

void PowerLink::setVehicle(Vehicle *vehicle)
{
    _vehicle = vehicle;
    _rssi = -1;
    _voltage = _currentA = _currentFiltA = _consumedMah = qQNaN();
    _restPercent = _armPercent = _armConsumedMah = qQNaN();
    _wasArmed = false;
    _recompute();
}

void PowerLink::handleMessage(Vehicle *vehicle, const mavlink_message_t &message)
{
    if (!vehicle || vehicle != _vehicle) {
        return;
    }
    if (message.msgid == MAVLINK_MSG_ID_RC_CHANNELS) {
        const uint8_t raw = mavlink_msg_rc_channels_get_rssi(&message);
        if (raw == UINT8_MAX) {
            _rssi = -1;
        } else if (message.compid == MAV_COMP_ID_AUTOPILOT1) {
            _rssi = static_cast<int>(std::lround(raw * 100.0 / 254.0));   // straight from ArduPilot
        } else {
            _rssi = std::min<int>(raw, 100);                             // already rescaled by QGC
        }
        _rssiAge.start();
        return;
    }
    if (message.compid != MAV_COMP_ID_AUTOPILOT1) {
        return;
    }
    switch (message.msgid) {
    case MAVLINK_MSG_ID_SYS_STATUS: {
        const uint16_t mv = mavlink_msg_sys_status_get_voltage_battery(&message);
        const int16_t ca = mavlink_msg_sys_status_get_current_battery(&message);
        _voltage = (mv == UINT16_MAX) ? qQNaN() : mv / 1000.0;
        _currentA = (ca < 0) ? qQNaN() : ca / 100.0;
        if (!std::isnan(_currentA)) {
            _currentFiltA = std::isnan(_currentFiltA) ? _currentA : _currentFiltA * 0.9 + _currentA * 0.1;
        }
        _powerAge.start();
        break;
    }
    case MAVLINK_MSG_ID_BATTERY_STATUS:
        if (mavlink_msg_battery_status_get_id(&message) == 0) {
            const int32_t mah = mavlink_msg_battery_status_get_current_consumed(&message);
            _consumedMah = (mah < 0) ? qQNaN() : static_cast<double>(mah);
        }
        break;
    default:
        break;
    }
}

double PowerLink::_param(const char *name) const
{
    // Live value when QGC loaded all parameters, else the copy FcParams keeps (ELRS: no full download)
    return _fcParams ? _fcParams->value(QLatin1String(name)) : qQNaN();
}

void PowerLink::_recompute()
{
    _rssiPct = (_rssiAge.isValid() && _rssiAge.elapsed() < kStaleMs) ? _rssi : -1;

    const bool fresh = _powerAge.isValid() && _powerAge.elapsed() < kStaleMs;
    if (!_vehicle || !fresh || std::isnan(_voltage)) {
        _cells = 0;
        _percent = _minutesLeft = qQNaN();
        emit changed();
        return;
    }

    // Cell count and capacity: the installed pack from the pilot's list, else the FC parameters
    // (cells from the motor voltage limit, else from the voltage itself).
    const int bookCells = _book ? _book->activeCells() : 0;
    const double vMax = _param("MOT_BAT_VOLT_MAX");
    _cells = (bookCells > 0) ? bookCells
           : (vMax > 0) ? static_cast<int>(std::lround(vMax / kFullCellV))
                        : static_cast<int>(std::ceil(_voltage / (kFullCellV + 0.05)));
    _cells = std::max(1, _cells);

    const double capacity = (_book && _book->activeCapacity() > 0) ? _book->activeCapacity() : _param("BATT_CAPACITY");
    const bool armed = _vehicle->armed();
    const bool canCount = capacity > 0 && !std::isnan(_consumedMah);

    if (!armed) {
        if (std::isnan(_currentA) || _currentA < kRestCurrentA) {
            const double p = _cellPercent(_voltage / _cells);
            _restPercent = std::isnan(_restPercent) ? p : _restPercent * 0.8 + p * 0.2;
        }
        _percent = _restPercent;
        _fromVoltage = true;
    } else {
        if (!_wasArmed) {
            _armPercent = _restPercent;
            _armConsumedMah = _consumedMah;
        }
        if (canCount && !std::isnan(_armPercent) && !std::isnan(_armConsumedMah)) {
            _percent = std::clamp(_armPercent - (_consumedMah - _armConsumedMah) / capacity * 100.0, 0.0, 100.0);
            _fromVoltage = false;
        } else {
            _percent = _cellPercent(_voltage / _cells);   // under load: reads low
            _fromVoltage = true;
        }
    }
    _wasArmed = armed;

    _minutesLeft = (armed && capacity > 0 && !std::isnan(_percent) && _currentFiltA > 1.0)
                       ? (_percent / 100.0 * capacity) / (_currentFiltA * 1000.0) * 60.0 : qQNaN();
    emit changed();
}
