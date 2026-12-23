#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>

#include "MAVLinkLib.h"

class Vehicle;
class FcParams;
class BatteryBook;

/// ELRS link quality from RC_CHANNELS.rssi (ArduPilot reports 0..254; QGC's APM plugin rescales
/// it to 0..100 and re-encodes the message as its own component before plugins see it).
///
/// Battery charge for the OSD strip. ArduPilot's battery_remaining assumes a full pack at power-on
/// (consumed mAh vs BATT_CAPACITY), so a half-charged pack reads 99 %. Here the charge is taken
/// from the resting cell voltage while disarmed (LiPo table, approximate) and counted down by
/// consumed mAh after arming.
class PowerLink : public QObject
{
    Q_OBJECT

    Q_PROPERTY(int    rssiPct     READ rssiPct     NOTIFY changed)   ///< 0..100, -1 = unknown
    Q_PROPERTY(double voltage     READ voltage     NOTIFY changed)   ///< V, NaN = unknown
    Q_PROPERTY(int    cells       READ cells       NOTIFY changed)   ///< 0 = unknown
    Q_PROPERTY(double current     READ current     NOTIFY changed)   ///< A, NaN = no current sensor
    Q_PROPERTY(double consumedMah READ consumedMah NOTIFY changed)   ///< mAh since FC power-on, NaN = unknown
    Q_PROPERTY(double cellVoltage READ cellVoltage NOTIFY changed)   ///< V per cell, NaN = unknown
    Q_PROPERTY(double percent     READ percent     NOTIFY changed)   ///< estimated charge, NaN = unknown
    Q_PROPERTY(bool   percentFromVoltage READ percentFromVoltage NOTIFY changed) ///< true: rough, from voltage only
    Q_PROPERTY(double minutesLeft READ minutesLeft NOTIFY changed)   ///< to 0 %, at the recent current; NaN = unknown

public:
    explicit PowerLink(QObject *parent = nullptr);

    int rssiPct() const { return _rssiPct; }
    double voltage() const { return _voltage; }
    int cells() const { return _cells; }
    double current() const { return _currentA; }
    double consumedMah() const { return _consumedMah; }
    double cellVoltage() const;
    double percent() const { return _percent; }
    bool percentFromVoltage() const { return _fromVoltage; }
    double minutesLeft() const { return _minutesLeft; }

    void setVehicle(Vehicle *vehicle);

    void setFcParams(FcParams *params) { _fcParams = params; }
    void setBatteryBook(BatteryBook *book) { _book = book; }
    void handleMessage(Vehicle *vehicle, const mavlink_message_t &message);

    /// Resting LiPo cell voltage -> charge, %. Approximate: the curve differs between packs.
    static double lipoPercent(double cellVolts);
    double _cellPercent(double cellVolts) const;

signals:
    void changed();

private:
    void _recompute();
    double _param(const char *name) const;
    FcParams *_fcParams = nullptr;
    BatteryBook *_book = nullptr;

    QPointer<Vehicle> _vehicle;
    QTimer _timer;

    int _rssi = -1;                     ///< 0..100, -1 = unknown
    QElapsedTimer _rssiAge;
    double _voltage = qQNaN();
    double _currentA = qQNaN();
    double _currentFiltA = qQNaN();
    double _consumedMah = qQNaN();
    QElapsedTimer _powerAge;

    int _rssiPct = -1;
    int _cells = 0;
    double _percent = qQNaN();
    bool _fromVoltage = true;
    double _minutesLeft = qQNaN();

    bool _wasArmed = false;
    double _restPercent = qQNaN();      ///< filtered voltage estimate while disarmed
    double _armPercent = qQNaN();       ///< charge at arming
    double _armConsumedMah = qQNaN();   ///< consumed mAh at arming
};
