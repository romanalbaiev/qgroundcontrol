#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QTimer>

#include "MAVLinkLib.h"
#include "VehicleTypes.h"

class Vehicle;

/// FR-90..93: cruise control. The logic runs on the flight controller in the Lua script
/// cruise.lua (Guided_NoGPS: holds pitch and altitude, any stick input exits). The GCS only
/// engages/disengages it through MAV_CMD_DO_AUX_FUNCTION (Scripting1 = 300) and shows the state
/// the script reports as NAMED_VALUE_FLOAT CRZ_ST / CRZ_PIT / CRZ_ALT.
class CruiseControl : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool    scriptPresent READ scriptPresent NOTIFY changed)
    Q_PROPERTY(int     state         READ state         NOTIFY changed)   ///< 0 off, 1 cruising, 2 exiting
    Q_PROPERTY(double  pitch         READ pitch         NOTIFY changed)   ///< deg, negative = nose down (forward)
    Q_PROPERTY(double  altitude      READ altitude      NOTIFY changed)   ///< m (baro, from take-off)
    Q_PROPERTY(bool    commandPending READ commandPending NOTIFY changed)
    Q_PROPERTY(QString lastMessage   READ lastMessage   NOTIFY changed)

public:
    static constexpr int kAuxFunction = 300; // Scripting1

    explicit CruiseControl(QObject *parent = nullptr);

    bool scriptPresent() const { return _lastHeard.isValid() && _lastHeard.elapsed() < 3000; }
    int state() const { return scriptPresent() ? _state : 0; }
    double pitch() const { return _pitch; }
    double altitude() const { return _alt; }
    bool commandPending() const { return _pending; }
    QString lastMessage() const { return _lastMessage; }

    Q_INVOKABLE void engage()    { _send(2); }
    Q_INVOKABLE void disengage() { _send(1); }   // middle position = exit (GCS commands act as pulses)

    void setVehicle(Vehicle *vehicle) { _vehicle = vehicle; _lastHeard.invalidate(); emit changed(); }
    void handleMessage(Vehicle *vehicle, const mavlink_message_t &message);

signals:
    void changed();

private:
    void _send(int switchPos);
    static void _ackHandler(void *data, int compId, const mavlink_command_ack_t &ack, VehicleTypes::MavCmdResultFailureCode_t failureCode);

    Vehicle *_vehicle = nullptr;
    int _state = 0;
    double _pitch = 0;
    double _alt = 0;
    bool _pending = false;
    QString _lastMessage;
    QElapsedTimer _lastHeard;
    QTimer _tick;
};
