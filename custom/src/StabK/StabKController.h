#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>

#include "MAVLinkLib.h"
#include "VehicleTypes.h"

class Vehicle;

/// Ground side of the Stab-K protocol (see tools/stabk/PROTOCOL.md).
///
/// Stab-K runs on the companion Raspberry Pi as MAVLink component 191 of the
/// vehicle's system. The flight controller routes its traffic to the GCS link.
///   status   : HEARTBEAT 1 Hz + NAMED_VALUE_INT "SK_STAT" 2 Hz + NAMED_VALUE_FLOAT "SK_HACC" 1 Hz
///   commands : COMMAND_LONG MAV_CMD_USER_1 (31010), param1 = action, answered by COMMAND_ACK
///   settings : standard PARAM_* protocol addressed to component 191 (Pi saves on every PARAM_SET)
class StabKController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool         connected       READ connected          NOTIFY statusChanged)
    /// Stab-K's messages come re-sent by the FC (stabk_relay.lua, the Pi's port does not forward): from
    /// component 1, no heartbeat of the Pi and no COMMAND_ACK, so status and commands go by SK_STAT
    Q_PROPERTY(bool         viaRelay        READ viaRelay           NOTIFY statusChanged)
    Q_PROPERTY(int          state           READ state              NOTIFY statusChanged)
    Q_PROPERTY(QString      stateText       READ stateText          NOTIFY statusChanged)
    Q_PROPERTY(bool         sendingPosition READ sendingPosition    NOTIFY statusChanged)
    Q_PROPERTY(bool         positionEnabled READ positionEnabled    NOTIFY statusChanged)   ///< pilot switched position output on
    Q_PROPERTY(bool         highAltMode     READ highAltMode        NOTIFY statusChanged)
    Q_PROPERTY(bool         ffcFreeze       READ ffcFreeze          NOTIFY statusChanged)
    Q_PROPERTY(bool         originSet       READ originSet          NOTIFY statusChanged)
    Q_PROPERTY(int          quality         READ quality            NOTIFY statusChanged)
    Q_PROPERTY(int          fps             READ fps                NOTIFY statusChanged)
    Q_PROPERTY(int          cpuTemp         READ cpuTemp            NOTIFY statusChanged)
    Q_PROPERTY(double       hAcc            READ hAcc               NOTIFY statusChanged)
    Q_PROPERTY(double       diskMinutes     READ diskMinutes        NOTIFY statusChanged)   ///< recording time left on the Pi's card (SK_DISK), NaN unknown
    Q_PROPERTY(double       statusAge       READ statusAge          NOTIFY statusChanged)
    Q_PROPERTY(QString      lastMessage     READ lastMessage        NOTIFY lastMessageChanged)
    Q_PROPERTY(bool         commandPending  READ commandPending     NOTIFY commandPendingChanged)
    Q_PROPERTY(QVariantList settings        READ settings           NOTIFY settingsChanged)
    Q_PROPERTY(bool         settingsLoaded  READ settingsLoaded     NOTIFY settingsChanged)
    Q_PROPERTY(int          componentId     READ componentId        WRITE setComponentId NOTIFY componentIdChanged)
    Q_PROPERTY(bool         gpsReported     READ gpsReported        NOTIFY statusChanged)   ///< a GPS is wired to the Pi
    Q_PROPERTY(int          gpsState        READ gpsState           NOTIFY statusChanged)   ///< 0 none, 1 ok, 2 suspect, 3 unverified
    Q_PROPERTY(int          gpsOkSeconds    READ gpsOkSeconds       NOTIFY statusChanged)

public:
    enum State {
        StateNoLink   = -1, ///< nothing heard from the Pi for kStaleMs
        StateOff      = 0,  ///< estimator stopped
        StateNoCamera = 1,  ///< no frames from the grabber
        StateAcquire  = 2,  ///< frames arrive, no lock yet
        StateTracking = 3,  ///< locked, estimate valid
        StateLost     = 4,  ///< lock lost (low quality / texture)
        StateError    = 5,  ///< internal error, see STATUSTEXT
    };
    Q_ENUM(State)

    enum Action {
        ActionEnable        = 1, ///< start sending VISION_POSITION_ESTIMATE to the FC
        ActionDisable       = 2, ///< stop sending (FC falls back via EKF failsafe)
        ActionResetRef      = 3, ///< take a new reference frame here
        ActionSetOrigin     = 4, ///< Pi sets a default EKF origin (only when the GCS has not set one)
        ActionDronePosition = 5, ///< "drone is here": COMMAND_INT, x/y = lat/lon*1e7, Pi shifts its estimate
        ActionGpsAsPosition = 6, ///< take the Pi's GPS fix as "drone is here" (only when it agrees with the camera)
    };
    Q_ENUM(Action)

    static constexpr int kDefaultCompId = 191; // MAV_COMP_ID_ONBOARD_COMPUTER
    static constexpr int kStaleMs       = 3000;

    explicit StabKController(QObject *parent = nullptr);

    bool connected() const { return _state != StateNoLink; }
    int state() const { return _state; }
    QString stateText() const;
    bool sendingPosition() const { return _sending; }
    bool viaRelay() const { return _viaRelay; }
    bool positionEnabled() const { return _enabled; }
    bool highAltMode() const { return _highAlt; }
    bool ffcFreeze() const { return _ffc; }
    bool originSet() const { return _origin; }
    int quality() const { return _quality; }
    int fps() const { return _fps; }
    int cpuTemp() const { return _temp; }
    double hAcc() const { return _hAcc; }
    double diskMinutes() const { return (_diskHeard.isValid() && _diskHeard.elapsed() < kDiskStaleMs) ? _diskMin : qQNaN(); }
    double statusAge() const;
    QString lastMessage() const { return _lastMessage; }
    bool commandPending() const { return _commandPending; }
    QVariantList settings() const;
    bool settingsLoaded() const { return _settingsLoaded; }
    int componentId() const { return _compId; }
    bool gpsReported() const { return _gpsHeard.isValid() && _gpsHeard.elapsed() < kStaleMs; }
    int gpsState() const { return gpsReported() ? _gpsState : 0; }
    int gpsOkSeconds() const { return gpsReported() ? _gpsOkSec : 0; }
    void setComponentId(int compId);

    Q_INVOKABLE void enable()           { _sendAction(ActionEnable); }
    Q_INVOKABLE void disable()          { _sendAction(ActionDisable); }
    Q_INVOKABLE void resetReference()   { _sendAction(ActionResetRef); }
    Q_INVOKABLE void setOrigin()        { _sendAction(ActionSetOrigin); }
    Q_INVOKABLE void useGpsAsPosition() { _sendAction(ActionGpsAsPosition); }
    /// "Дрон тут": the pilot marks the real vehicle position on the map
    Q_INVOKABLE void setDronePosition(double lat, double lon);
    Q_INVOKABLE void requestSettings();
    Q_INVOKABLE void setSetting(const QString &name, double value);

    /// Called by CustomPlugin for every message of the active vehicle.
    /// Returns false when the message is fully consumed here (PARAM_VALUE of the Pi),
    /// so QGC's ParameterManager does not try to manage the Pi's parameters.
    bool handleMessage(Vehicle *vehicle, const mavlink_message_t &message);

signals:
    void statusChanged();
    void lastMessageChanged();
    void commandPendingChanged();
    void settingsChanged();
    void componentIdChanged();

private slots:
    void _activeVehicleChanged(Vehicle *vehicle);
    void _checkStale();
    void _retryPendingSets();

private:
    struct Setting {
        double value = 0;
        bool pending = false;
        double pendingValue = 0;
        int retries = 0;
    };

    void _sendAction(int action);
    void _setLastMessage(const QString &text);
    void _resetStatus();
    void _handleStatus(int32_t packed);
    void _handleParamValue(const mavlink_message_t &message);
    void _sendParamSet(const QString &name, double value);
    // Own command path instead of QGC's queue (1.2 s per try): over ELRS the Pi's ack often comes later
    void _transmitCommand();
    void _commandTimeout();
    void _finishCommand(const QString &message);

    Vehicle *_vehicle = nullptr;
    int _compId = kDefaultCompId;

    int _state = StateNoLink;
    bool _sending = false;
    bool _viaRelay = false;
    bool _isStabKMessage(const mavlink_message_t &message, bool &relayed) const;
    bool _enabled = false;
    bool _highAlt = false;
    bool _ffc = false;
    bool _origin = false;
    int _quality = 0;
    int _fps = 0;
    int _temp = 0;
    double _hAcc = qQNaN();
    double _diskMin = qQNaN();
    QElapsedTimer _diskHeard;
    static constexpr qint64 kDiskStaleMs = 95000;   ///< SK_DISK comes every 30 s: three missed in a row = unknown
    QElapsedTimer _lastHeard;
    QElapsedTimer _gpsHeard;
    QElapsedTimer _lastParamRequest;
    int _gpsState = 0;
    int _gpsOkSec = 0;
    QTimer _staleTimer;
    QTimer _retryTimer;

    QString _lastMessage;
    bool _commandPending = false;
    QTimer _commandTimer;
    int _pendingAction = 0;
    int _commandTries = 0;
    double _pendingLat = qQNaN();
    double _pendingLon = qQNaN();

    QMap<QString, Setting> _settings;
    bool _settingsLoaded = false;
    int _paramCount = -1;
};
