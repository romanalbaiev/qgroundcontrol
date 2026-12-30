#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>
#include <QtPositioning/QGeoCoordinate>

#include "MAVLinkLib.h"
#include "VehicleTypes.h"

class Vehicle;
class MarkBook;
class FcParams;

/// Navigation helpers for GPS-free flight:
///  - take-off point picked on the map -> SET_GPS_GLOBAL_ORIGIN + DO_SET_HOME on the FC (before flight)
///  - projection of "Home" and mission waypoints onto the video (camera model: FOV + tilt)
///
/// Camera tilt comes from the FC mount (MNT1_TYPE servo: GIMBAL_DEVICE_ATTITUDE_STATUS, the demanded
/// body-frame servo angle). Without it: the O3 tilt servo output (SERVO_OUTPUT_RAW) when a channel is
/// set, otherwise a fixed angle. Projection is rectilinear; the O3 wide lens is not, so markers near
/// the frame edge are approximate.
class NavOverlay : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QVariantList points          READ points         NOTIFY pointsChanged)
    Q_PROPERTY(bool         hasPosition     READ hasPosition    NOTIFY pointsChanged)
    Q_PROPERTY(bool         originKnown     READ originKnown    NOTIFY pointsChanged)
    Q_PROPERTY(double       cameraTilt      READ cameraTilt     NOTIFY pointsChanged)   ///< deg to the frame, negative = down
    /// Angle the pilot set: to the horizon when the mount holds it, to the frame when it is fixed to the frame
    Q_PROPERTY(double       cameraTiltSet   READ cameraTiltSet  NOTIFY pointsChanged)
    Q_PROPERTY(bool         gimbalKnown     READ gimbalKnown    NOTIFY pointsChanged)   ///< FC mount reports its angle
    /// From the switch with RCn_OPTION 185 (Mount Roll/Pitch Lock): 0 unknown, 1 fixed to the frame,
    /// 2 pitch held to the horizon, 3 roll and pitch held
    Q_PROPERTY(int          gimbalMode      READ gimbalMode     NOTIFY pointsChanged)
    /// The camera angle was last set from this app (DO_MOUNT_CONTROL); false again once the pilot turns
    /// the knob (RCn_OPTION 213): ArduPilot then follows the knob, the last one to act wins
    Q_PROPERTY(bool         tiltFromGcs     READ tiltFromGcs    NOTIFY pointsChanged)
    Q_PROPERTY(double       tiltTarget      READ tiltTarget     NOTIFY pointsChanged)
    Q_PROPERTY(QString      lastMessage     READ lastMessage    NOTIFY lastMessageChanged)
    /// Flight time, s. Read here: QML must not call Vehicle.getFact() — it returns a member Fact
    /// without parent, the QML engine takes ownership and later deletes it (crash on startup).
    Q_PROPERTY(double       flightTime      READ flightTime     NOTIFY pointsChanged)

    Q_PROPERTY(double hfov          READ hfov          WRITE setHfov          NOTIFY settingsChanged)
    Q_PROPERTY(double aspect        READ aspect        WRITE setAspect        NOTIFY settingsChanged)
    Q_PROPERTY(int    tiltChannel   READ tiltChannel   WRITE setTiltChannel   NOTIFY settingsChanged) ///< 0 = fixed tilt
    Q_PROPERTY(double tiltPwmLevel  READ tiltPwmLevel  WRITE setTiltPwmLevel  NOTIFY settingsChanged) ///< PWM at 0°
    Q_PROPERTY(double tiltPwmDown   READ tiltPwmDown   WRITE setTiltPwmDown   NOTIFY settingsChanged) ///< PWM at -90°
    Q_PROPERTY(double fixedTilt     READ fixedTilt     WRITE setFixedTilt     NOTIFY settingsChanged)
    Q_PROPERTY(double originAltAmsl READ originAltAmsl WRITE setOriginAltAmsl NOTIFY settingsChanged)

public:
    explicit NavOverlay(QObject *parent = nullptr);

    QVariantList points() const { return _points; }
    bool hasPosition() const;
    bool originKnown() const { return _originKnown; }
    double cameraTilt() const;
    double cameraTiltSet() const;
    bool gimbalKnown() const;
    int gimbalMode() const;
    bool tiltFromGcs() const { return _tiltFromGcs; }
    double tiltTarget() const { return _tiltTarget; }
    QString lastMessage() const { return _lastMessage; }
    double flightTime() const { return _flightTime; }

    double hfov() const { return _hfov; }
    double aspect() const { return _aspect; }
    int tiltChannel() const { return _tiltChannel; }
    double tiltPwmLevel() const { return _tiltPwmLevel; }
    double tiltPwmDown() const { return _tiltPwmDown; }
    double fixedTilt() const { return _fixedTilt; }
    double originAltAmsl() const { return _originAltAmsl; }

    void setHfov(double v);
    void setAspect(double v);
    void setTiltChannel(int v);
    void setTiltPwmLevel(double v);
    void setTiltPwmDown(double v);
    void setFixedTilt(double v);
    void setOriginAltAmsl(double v);

    /// Sets EKF origin + home. ArduPilot accepts the origin only while it is not set yet (before flight).
    Q_INVOKABLE void setTakeoffPoint(double lat, double lon);
    /// The pilot's own points: drawn over the video with home and the route
    void setMarkBook(MarkBook *book) { _marks = book; }

    /// Camera pitch from the tilt scale, deg (0 level, -90 down). While dragging (final false) at most
    /// 4 commands a second go out; the final one is repeated until the mount reports the angle.
    Q_INVOKABLE void setCameraTilt(double deg, bool final);

    /// Projects a point; result: {x, y} in 0..1 of the video, inFrame, dist (m), edgeX/edgeY, arrow (deg)
    Q_INVOKABLE QVariantMap project(double lat, double lon, double altRel) const;

    void setVehicle(Vehicle *vehicle);
    void setFcParams(FcParams *params) { _fcParams = params; }
    void handleMessage(Vehicle *vehicle, const mavlink_message_t &message);

signals:
    void pointsChanged();
    void settingsChanged();
    void lastMessageChanged();

private slots:
    void _recompute();

private:
    void _save();
    void _setLastMessage(const QString &text);
    void _sendHome();
    void _sendTilt();
    void _tiltTick();
    int _knobChannel() const;
    static void _homeAck(void *data, int compId, const mavlink_command_ack_t &ack, VehicleTypes::MavCmdResultFailureCode_t failureCode);

    Vehicle *_vehicle = nullptr;
    FcParams *_fcParams = nullptr;
    QVariantList _points;
    double _flightTime = qQNaN();
    QString _lastMessage;
    QTimer _timer;

    double _roll = 0;
    double _pitch = 0;
    double _yaw = 0;
    double _lat = 0;
    double _lon = 0;
    double _altRel = 0;
    QElapsedTimer _lastPos;
    bool _originKnown = false;
    uint16_t _servo[16] = {};
    uint16_t _rc[18] = {};
    double _gimbalPitchBf = 0;   ///< deg, servo demand relative to the frame
    QElapsedTimer _lastGimbal;
    QElapsedTimer _lastOriginRequest;
    MarkBook *_marks = nullptr;
    double _homeLat = 0;
    double _homeLon = 0;
    int _homeTries = 0;

    bool _tiltFromGcs = false;
    double _tiltTarget = 0;
    bool _tiltDirty = false;
    int _tiltRepeatsLeft = 0;
    uint16_t _tiltKnobPwm = 0;
    QElapsedTimer _tiltLastSend;
    QTimer _tiltTimer;

    double _hfov = 117;   // DJI O3: ~117° H / ~128° D (community estimate from sensor + lens geometry)
    double _aspect = 16.0 / 9.0;
    int _tiltChannel = 0;
    double _tiltPwmLevel = 1100;
    double _tiltPwmDown = 1900;
    double _fixedTilt = -20;
    double _originAltAmsl = 150;
};
