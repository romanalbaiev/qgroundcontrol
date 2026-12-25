#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QTimer>

#include "MAVLinkLib.h"

class Vehicle;

/// FR-90..93: cruise control. The logic runs on the flight controller in the Lua script cruise.lua
/// (2.1, see claude/kruiz-protokol-ta-vymohy-gcs.md). The GCS sends MAV_CMD_DO_AUX_FUNCTION 300 with
/// 2 = engage only, 1 = disengage only, 0 = "button released", and reads the script's
/// NAMED_VALUE_FLOAT CRZ_ST (state), CRZ_RSN (refusal / exit reason), CRZ_PIT, CRZ_ALT.
///
/// Over ELRS a COMMAND_ACK is easily lost, so a command counts as done by CRZ_ST / CRZ_RSN, not by
/// the ack. Commands go out directly (not through QGC's command queue, which would hold a disengage
/// behind an unanswered engage), up to 3 tries 1.5 s apart; a disengage cancels an engage at once.
class CruiseControl : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool    scriptPresent  READ scriptPresent  NOTIFY changed)
    Q_PROPERTY(int     state          READ state          NOTIFY changed)   ///< 0 off, 1 cruising, 2 braking / exiting
    Q_PROPERTY(double  pitch          READ pitch          NOTIFY changed)   ///< deg, negative = nose down (forward)
    Q_PROPERTY(double  altitude       READ altitude       NOTIFY changed)   ///< m (baro, from take-off)
    Q_PROPERTY(bool    commandPending READ commandPending NOTIFY changed)
    Q_PROPERTY(bool    canEngage      READ canEngage      NOTIFY changed)   ///< armed and in a mode cruise accepts
    Q_PROPERTY(QString blockReason    READ blockReason    NOTIFY changed)   ///< why it cannot engage now, "" if it can

public:
    static constexpr int kAuxFunction = 300;        // Scripting1
    static constexpr int kPresentMs   = 7000;       // CRZ_ST comes every 2 s; survive two lost packets
    static constexpr int kRetryMs     = 1500;
    static constexpr int kMaxTries    = 3;
    static constexpr int kConfirmMs   = 6000;

    explicit CruiseControl(QObject *parent = nullptr);

    bool scriptPresent() const { return _lastHeard.isValid() && _lastHeard.elapsed() < kPresentMs; }
    int state() const { return scriptPresent() ? _state : 0; }
    double pitch() const { return _pitch; }
    double altitude() const { return _alt; }
    bool commandPending() const { return _cmd != 0; }
    bool canEngage() const { return blockReason().isEmpty(); }
    QString blockReason() const;

    Q_INVOKABLE void engage();
    Q_INVOKABLE void disengage();

    void setVehicle(Vehicle *vehicle);
    void handleMessage(Vehicle *vehicle, const mavlink_message_t &message);

    static QString reasonText(int code);

signals:
    void changed();
    void message(const QString &text);   ///< one notice per event, for the toast

private:
    void _start(int pos);
    void _sendAux(int pos);
    void _retry();
    void _finish(const QString &text);
    void _tick();
    void _onState(int st);
    void _onReason(int code);

    Vehicle *_vehicle = nullptr;
    int _state = 0;
    double _pitch = 0;
    double _alt = 0;
    bool _armed = false;
    int _mode = -1;                 // ArduCopter custom mode from the FC heartbeat
    bool _wasPresent = false;

    int _cmd = 0;                   // command in progress: 2 engage, 1 disengage, 0 none
    int _tries = 0;
    QTimer _retryTimer;
    QElapsedTimer _cmdAge;

    int _lastReason = -1;           // CRZ_RSN arrives twice per event
    QElapsedTimer _reasonAge;

    QElapsedTimer _lastHeard;
    QTimer _ticker;
};
