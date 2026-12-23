#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>

#include "MAVLinkLib.h"

class Vehicle;
class FcParams;
class BatteryBook;
class PowerLink;
class StabKController;
class GcsOptions;

/// Telemetry freshness, navigation state (FR-19), fixed warnings and the pre-flight check list.
/// Warning limits come from the FC's own parameters (BATT_LOW_VOLT, BATT_CRT_VOLT), not from the user.
class FlightHealth : public QObject
{
    Q_OBJECT

    Q_PROPERTY(double  dataAge      READ dataAge      NOTIFY changed)   ///< s since the last autopilot message, NaN = never
    Q_PROPERTY(bool    stale        READ stale        NOTIFY changed)
    Q_PROPERTY(double  msgRate      READ msgRate      NOTIFY changed)   ///< autopilot messages per second
    Q_PROPERTY(bool    magPresent   READ magPresent   NOTIFY changed)
    Q_PROPERTY(bool    magHealthy   READ magHealthy   NOTIFY changed)
    Q_PROPERTY(QString headingSource READ headingSource NOTIFY changed)
    Q_PROPERTY(bool    ekfKnown     READ ekfKnown     NOTIFY changed)
    Q_PROPERTY(bool    ekfAttitude  READ ekfAttitude  NOTIFY changed)
    Q_PROPERTY(bool    ekfHorizPos  READ ekfHorizPos  NOTIFY changed)
    Q_PROPERTY(bool    failsafe     READ failsafe     NOTIFY changed)
    Q_PROPERTY(QVariantList warnings READ warnings    NOTIFY changed)   ///< [{text, level}] level 1 = caution, 2 = critical
    Q_PROPERTY(QVariantList checks   READ checks      NOTIFY changed)   ///< [{label, state, detail}] state 0 bad, 1 ok, 2 attention

public:
    FlightHealth(PowerLink *power, StabKController *stabK, GcsOptions *options, QObject *parent = nullptr);

    double dataAge() const { return _dataAge; }
    bool stale() const { return _stale; }
    double msgRate() const { return _msgRate; }
    bool magPresent() const { return _magPresent; }
    bool magHealthy() const { return _magHealthy; }
    QString headingSource() const;
    bool ekfKnown() const { return _ekfFlags >= 0; }
    bool ekfAttitude() const { return _ekfFlags >= 0 && (_ekfFlags & EKF_ATTITUDE); }
    bool ekfHorizPos() const { return _ekfFlags >= 0 && (_ekfFlags & (EKF_POS_HORIZ_REL | EKF_POS_HORIZ_ABS)); }
    bool failsafe() const { return _systemStatus >= MAV_STATE_CRITICAL; }
    QVariantList warnings() const { return _warnings; }
    QVariantList checks() const { return _checks; }

    void setVehicle(Vehicle *vehicle);

    void setFcParams(FcParams *params) { _fcParams = params; }
    void setBatteryBook(BatteryBook *book) { _book = book; }
    void handleMessage(Vehicle *vehicle, const mavlink_message_t &message);

signals:
    void changed();

private:
    void _recompute();
    double _param(const char *name) const;
    FcParams *_fcParams = nullptr;
    BatteryBook *_book = nullptr;

    PowerLink *_power;
    StabKController *_stabK;
    GcsOptions *_options;
    QPointer<Vehicle> _vehicle;
    QTimer _timer;

    QElapsedTimer _lastMsg;
    int _msgCount = 0;
    QElapsedTimer _rateWindow;

    double _dataAge = qQNaN();
    bool _stale = true;
    double _msgRate = 0;
    bool _sysStatusSeen = false;
    bool _magPresent = false;
    bool _magHealthy = false;
    int _ekfFlags = -1;
    int _systemStatus = MAV_STATE_UNINIT;

    QVariantList _warnings;
    QVariantList _checks;
};
