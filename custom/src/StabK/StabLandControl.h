#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QTimer>

#include <cmath>

#include "MAVLinkLib.h"

class Vehicle;

/// StabLand: soft landing that keeps the Stab-K position (stabland.lua 1.1 on the FC, Pi 0.13).
/// The GCS sends MAV_CMD_DO_AUX_FUNCTION 301 with 2 = start, 1 = cancel, then 0 = "button released".
/// The script answers with the mode (LAND while landing) and STATUSTEXT "StabLand: ...".
///
/// Like cruise, a COMMAND_ACK over ELRS is easily lost: a start counts as done when the FC goes to
/// LAND or a "StabLand:" text arrives; up to 3 tries 1.5 s apart, a cancel stops a start at once.
/// The GCS allows a start only in PosHold / Loiter at 3 m or lower (Roman, 27.12); the script's own
/// limit is SLND_ALT_MAX (8 m), the pilot's F switch still works up to that.
class StabLandControl : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool    landing        READ landing        NOTIFY changed)   ///< StabLand is bringing the drone down
    Q_PROPERTY(bool    commandPending READ commandPending NOTIFY changed)
    Q_PROPERTY(bool    canStart       READ canStart       NOTIFY changed)
    Q_PROPERTY(bool    altitudeOk     READ altitudeOk     NOTIFY changed)   ///< at or below maxAlt
    Q_PROPERTY(double  maxAlt         READ maxAlt         NOTIFY changed)   ///< SLND_ALT_MAX from the FC, else 3 m
    Q_PROPERTY(bool    modeOk         READ modeOk         NOTIFY changed)   ///< armed, PosHold or Loiter
    Q_PROPERTY(double  altitude       READ altitude       NOTIFY changed)   ///< m from take-off, NaN unknown
    Q_PROPERTY(QString blockReason    READ blockReason    NOTIFY changed)

public:
    static constexpr int    kAuxFunction = 301;     // Scripting2
    static constexpr double kMaxAltM     = 3.0;     // Roman 27.12: 3 m while SLND_ALT_MAX is not known (28.12: the FC's value)
    static constexpr int    kRetryMs     = 1500;
    static constexpr int    kMaxTries    = 3;
    static constexpr int    kConfirmMs   = 6000;
    static constexpr int    kModeLand    = 9;

    explicit StabLandControl(QObject *parent = nullptr);

    bool landing() const { return _landing; }
    bool commandPending() const { return _cmd != 0; }
    bool canStart() const { return blockReason().isEmpty(); }
    bool altitudeOk() const { return !std::isnan(_alt) && _alt <= _maxAlt; }
    double maxAlt() const { return _maxAlt; }
    void setMaxAlt(double m) { if (m > 0 && m != _maxAlt) { _maxAlt = m; emit changed(); } }
    bool modeOk() const { return _armed && (_mode == 5 || _mode == 16); }
    double altitude() const { return _alt; }
    QString blockReason() const;

    Q_INVOKABLE void start();
    Q_INVOKABLE void cancel();

    void setVehicle(Vehicle *vehicle);
    void handleMessage(Vehicle *vehicle, const mavlink_message_t &message);

signals:
    void changed();
    void message(const QString &text);   ///< one notice per event, for the toast

private:
    void _begin(int pos);
    void _retry();
    void _finish(const QString &text);
    void _sendAux(int pos);
    void _onText(const QString &text);

    Vehicle *_vehicle = nullptr;
    bool _armed = false;
    int _mode = -1;
    double _alt = qQNaN();
    bool _landing = false;

    int _cmd = 0;                   // 2 start, 1 cancel, 0 none
    int _tries = 0;
    QTimer _retryTimer;
    QElapsedTimer _cmdAge;

    QString _lastText;
    QElapsedTimer _textAge;
    double _maxAlt = kMaxAltM;
};
