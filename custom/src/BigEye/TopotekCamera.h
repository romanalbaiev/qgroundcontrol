#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QPointF>
#include <QtCore/QString>
#include <QtCore/QTimer>

class QUdpSocket;

/// Two-band camera (day + thermal) on a 3-axis Topotek gimbal, reached over the network.
///
/// The camera hangs on the on-board Ethernet and the digital link carries that network to the
/// ground, so the station talks to the camera itself; the flight controller is not in this path.
///
/// Everything below was confirmed against a real ASV290G610-V on 28.12.2026, after the camera's
/// own Config.ini gave away what port scans could not:
///
///   * commands go to UDP 9003 on the camera (its ControlPortConfig);
///   * the camera answers to UDP 9004 on our side, from a port of its own choosing, so the
///     socket is bound to 9004 rather than waiting for a reply to whoever asked;
///   * the sender byte is 'P' (network client), not 'U' (serial). With 'U' the camera ignores
///     every frame -- that one byte is why nothing moved for an evening;
///   * Windows blocks the unsolicited inbound stream on 9004 until a firewall rule allows it.
///
/// Frame, as the ArduPilot driver documents it and as the camera accepts it:
///
///     '#'  'T'|'t'  'P'|'p'  src  dst  len  'r'|'w'  id[3]  data[len]  crcHi crcLo
///
/// len is one hex character, crc the sum of every byte before it, high nibble first. The camera's
/// own telemetry uses an older variant: two length characters and no 'r'/'w'. The parser takes
/// both, because the airframe may later carry a newer camera that answers in the documented form.
///
/// This model answers no read request (model, zoom level, SD card): it only streams TMP, its
/// temperature telemetry, about twenty times a second. So pitch and magnification are tracked
/// from the commands we send, and the interface marks them as estimates.
class TopotekCamera : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QString host     READ host     WRITE setHost     NOTIFY settingsChanged)
    Q_PROPERTY(int     port     READ port     WRITE setPort     NOTIFY settingsChanged) ///< camera's command port
    Q_PROPERTY(int     rxPort   READ rxPort   WRITE setRxPort   NOTIFY settingsChanged) ///< our port the camera sends to
    Q_PROPERTY(bool    enabled  READ enabled  WRITE setEnabled  NOTIFY settingsChanged)
    Q_PROPERTY(double  pitchMin READ pitchMin WRITE setPitchMin NOTIFY settingsChanged) ///< deg, down
    Q_PROPERTY(double  pitchMax READ pitchMax WRITE setPitchMax NOTIFY settingsChanged) ///< deg, up
    Q_PROPERTY(int     aimSpeed READ aimSpeed WRITE setAimSpeed NOTIFY settingsChanged) ///< 1..99
    /// Send an angle straight to the camera (GIP/GAY), the way the manufacturer's own ArduPilot
    /// driver does, instead of driving at a rate until its own feedback says to stop. On by
    /// default; the rate loop is kept because that is what the bench firmware was seen to obey.
    Q_PROPERTY(bool    angleCommands READ angleCommands WRITE setAngleCommands NOTIFY angleCommandsChanged)
    /// Hold the RTSP conversation in the application instead of leaving it to GStreamer's
    /// rtspsrc, which this camera refuses from version 1.20 on. On by default.
    Q_PROPERTY(bool    ownRtsp READ ownRtsp WRITE setOwnRtsp NOTIFY ownRtspChanged)
    /// Show the video at 5:4. The camera stretches its 640x512 thermal picture to the full 16:9
    /// frame when thermal is the main view (TOPOTEK V41 shows it stretched too, 31.12.2026); it
    /// does not report which view is main, so the pilot switches this.
    Q_PROPERTY(bool    irAspect READ irAspect WRITE setIrAspect NOTIFY irAspectChanged)
    /// Degrees per second the gimbal turns at full command; the angle is followed with it while
    /// the camera reports none. Measure once on the bench and set it here.
    Q_PROPERTY(double  degPerSec    READ degPerSec    WRITE setDegPerSec    NOTIFY settingsChanged)
    /// Seconds of continuous zoom from ×1 to the far end, likewise measured on the bench
    Q_PROPERTY(double  zoomSweepSec READ zoomSweepSec WRITE setZoomSweepSec NOTIFY settingsChanged)
    Q_PROPERTY(double  zoomMax      READ zoomMax      WRITE setZoomMax      NOTIFY settingsChanged)
    Q_PROPERTY(QString streamUrl    READ streamUrl    WRITE setStreamUrl    NOTIFY settingsChanged)
    Q_PROPERTY(QString streamUrlAlt READ streamUrlAlt WRITE setStreamUrlAlt NOTIFY settingsChanged)

    Q_PROPERTY(bool    online        READ online        NOTIFY changed)   ///< telemetry arriving
    Q_PROPERTY(QString status        READ status        NOTIFY changed)
    Q_PROPERTY(double  pitch         READ pitch         NOTIFY attitudeChanged)  ///< deg, negative down
    Q_PROPERTY(double  yaw           READ yaw           NOTIFY attitudeChanged)  ///< deg off the nose
    Q_PROPERTY(bool    attitudeKnown READ attitudeKnown NOTIFY attitudeChanged)  ///< false: our own estimate
    Q_PROPERTY(double  zoom          READ zoom          NOTIFY changed)
    Q_PROPERTY(bool    zoomKnown     READ zoomKnown     NOTIFY changed)   ///< false: our own estimate
    Q_PROPERTY(int     zoomDir       READ zoomDir       NOTIFY changed)   ///< -1 out, 0 idle, +1 in
    Q_PROPERTY(int     zoomStepValue READ zoomStepValue NOTIFY changed)   ///< optical zoom step the camera reports
    Q_PROPERTY(int     digitalZoom   READ digitalZoom   NOTIFY changed)   ///< digital zoom level
    Q_PROPERTY(int     defog         READ defog         NOTIFY changed)
    Q_PROPERTY(int     gimbalSpeed   READ gimbalSpeed   NOTIFY changed)
    Q_PROPERTY(int     bitrateMbit   READ bitrateMbit   NOTIFY changed)
    Q_PROPERTY(QString videoMode     READ videoMode     NOTIFY changed)   ///< raw VID value, until its values are known
    Q_PROPERTY(bool    autoVideo     READ autoVideo     WRITE setAutoVideo NOTIFY changed)
    Q_PROPERTY(bool    rtspTcpOnly   READ rtspTcpOnly   WRITE setRtspTcpOnly NOTIFY changed)
    Q_PROPERTY(bool    recording     READ recording     NOTIFY changed)
    Q_PROPERTY(bool    recordingKnown READ recordingKnown NOTIFY changed) ///< false: commanded, not confirmed
    Q_PROPERTY(int     sdState       READ sdState       NOTIFY changed)   ///< 0 unknown, 1 ok, 2 fault
    Q_PROPERTY(QString sdText        READ sdText        NOTIFY changed)
    Q_PROPERTY(int     lens          READ lens          NOTIFY changed)   ///< picture layout, see Lens
    Q_PROPERTY(double  temperature   READ temperature   NOTIFY changed)   ///< centre of the frame, TMP stream
    Q_PROPERTY(double  temperatureMin READ temperatureMin NOTIFY changed)  ///< coldest point (L)
    Q_PROPERTY(double  temperatureMax READ temperatureMax NOTIFY changed)  ///< hottest point (H)
    Q_PROPERTY(QPointF hotSpot       READ hotSpot       NOTIFY changed)   ///< 0..1 of the thermal frame
    Q_PROPERTY(QPointF coldSpot      READ coldSpot      NOTIFY changed)   ///< 0..1 of the thermal frame
    Q_PROPERTY(bool    temperatureKnown READ temperatureKnown NOTIFY changed)
    Q_PROPERTY(QString model         READ model         NOTIFY changed)
    Q_PROPERTY(QString firmware      READ firmware      NOTIFY changed)
    Q_PROPERTY(QString lastMessage   READ lastMessage   NOTIFY lastMessageChanged)

public:
    /// Picture layout, as the camera's PIP command numbers it
    enum Lens {
        LensMainOnly = 0,   ///< day only
        LensMainSub  = 1,   ///< day, thermal inset
        LensSubMain  = 2,   ///< thermal, day inset
        LensSubOnly  = 3,   ///< thermal only
        LensUnknown  = -1,
    };
    Q_ENUM(Lens)

    /// What a photo captures, as the camera's CAP command numbers it
    enum PhotoBands {
        PhotoBoth     = 0x01,
        PhotoDay      = 0x02,
        PhotoIr       = 0x03,
        PhotoBothTemp = 0x05,
    };
    Q_ENUM(PhotoBands)

    explicit TopotekCamera(QObject *parent = nullptr);
    ~TopotekCamera() override;

    QString host() const { return _host; }
    int port() const { return _port; }
    int rxPort() const { return _rxPort; }
    bool enabled() const { return _enabled; }
    double pitchMin() const { return _pitchMin; }
    double pitchMax() const { return _pitchMax; }
    int aimSpeed() const { return _aimSpeed; }
    bool angleCommands() const { return _angleCommands; }
    bool ownRtsp() const { return _ownRtsp; }
    void setOwnRtsp(bool v);
    bool irAspect() const { return _irAspect; }
    void setIrAspect(bool v);
    void setAngleCommands(bool v);
    double degPerSec() const { return _degPerSec; }
    double zoomSweepSec() const { return _zoomSweepSec; }
    double zoomMax() const { return _zoomMax; }
    QString streamUrl() const;
    QString streamUrlAlt() const;

    void setHost(const QString &v);
    void setPort(int v);
    void setRxPort(int v);
    void setEnabled(bool v);
    void setPitchMin(double v);
    void setPitchMax(double v);
    void setAimSpeed(int v);
    void setDegPerSec(double v);
    void setZoomSweepSec(double v);
    void setZoomMax(double v);
    void setStreamUrl(const QString &v);
    void setStreamUrlAlt(const QString &v);

    bool online() const;
    QString status() const;
    double pitch() const { return _pitch; }
    double yaw() const { return _yaw; }
    bool attitudeKnown() const { return _attitudeReported; }
    double zoom() const { return _zoom; }
    bool zoomKnown() const { return _zoomReported; }
    int zoomDir() const { return _zoomDir; }
    int zoomStepValue() const { return _zoomStep; }
    int digitalZoom() const { return _digitalZoom; }
    int defog() const { return _defog; }
    int gimbalSpeed() const { return _gimbalSpeed; }
    int bitrateMbit() const { return _bitrate; }
    QString videoMode() const { return _videoMode; }
    bool autoVideo() const { return _autoVideo; }
    void setAutoVideo(bool on);
    bool rtspTcpOnly() const { return _rtspTcpOnly; }
    void setRtspTcpOnly(bool on);
    bool recording() const { return _recording; }
    bool recordingKnown() const { return _recordingReported; }
    int sdState() const { return _sdState; }
    QString sdText() const { return _sdText; }
    int lens() const { return _lens; }
    double temperature() const { return _temperature; }
    double temperatureMin() const { return _temperatureMin; }
    double temperatureMax() const { return _temperatureMax; }
    QPointF hotSpot() const { return _hotSpot; }
    QPointF coldSpot() const { return _coldSpot; }
    bool temperatureKnown() const;
    QString model() const { return _model; }
    QString firmware() const { return _firmware; }
    QString lastMessage() const { return _lastMessage; }

    /// Photo onto the camera's own SD card. bands: PhotoBands
    Q_INVOKABLE void takePhoto(int bands = PhotoBoth);
    Q_INVOKABLE void setRecording(bool on);
    Q_INVOKABLE void toggleRecording();
    /// dir: -1 out, 0 stop, +1 in. The lens keeps moving until it is stopped.
    Q_INVOKABLE void zoomStep(int dir);
    /// Digital zoom, a separate command from the optical one: level 1..16
    Q_INVOKABLE void setDigitalZoom(int level);
    Q_INVOKABLE void digitalZoomStep(int delta);
    Q_INVOKABLE void setLens(int lens);
    Q_INVOKABLE void nextLens();
    /// Aims at a pitch angle by driving the gimbal at a rate and watching the angle we track
    /// ourselves, because this camera reports none. Repeated calls while dragging are fine.
    Q_INVOKABLE void setPitch(double pitchDeg);
    /// Rates in deg/s: positive pitch is up, positive yaw to the right. Zero stops.
    Q_INVOKABLE void setRates(double pitchRate, double yawRate);
    /// Send the gimbal straight to an angle, in degrees, the way the manufacturer's own
    /// ArduPilot driver does: one command per axis, no rate loop of ours in between.
    Q_INVOKABLE void aimPitch(double deg);
    Q_INVOKABLE void aimYaw(double deg);
    Q_INVOKABLE void stopMotion();
    Q_INVOKABLE void goHome();
    /// This airframe keeps the camera following the nose, so follow is set once on connect and
    /// the pilot is not offered the choice.
    Q_INVOKABLE void setYawLock(bool lock);
    Q_INVOKABLE void trackStop();
    /// Laser rangefinder, which this model carries: 0 off, 1 on, 2 single, 3 continuous
    Q_INVOKABLE void setRangefinder(int mode);

    /// Thermal colour palette: the camera steps through its own list, so one button covers
    /// every model without us having to know the list
    Q_INVOKABLE void nextPalette();
    /// Step the day/night mode on. This is what IRC does; the palette is IMG.
    Q_INVOKABLE void nextDayNight();
    /// Drops the control link to the camera and opens it again at once (instead of a camera
    /// restart, which the camera's documented commands do not offer).
    Q_INVOKABLE void reconnect();
    /// Haze reduction, 0 off .. 2 strongest
    Q_INVOKABLE void setDefog(int level);
    /// Gimbal speed as the native program's slider sets it: 1..100
    Q_INVOKABLE void setGimbalSpeed(int percent);
    /// Video mode, as the camera numbers them (meaning of the values not yet known)
    Q_INVOKABLE void setVideoMode(int mode);
    /// Recording and stream quality, in megabits per second
    Q_INVOKABLE void setBitrate(int mbit);
    /// Asks for everything this camera might answer. Harmless when it answers nothing.
    Q_INVOKABLE void requestState();
    /// Takes the tracked pitch and zoom as correct again, after the pilot has checked the picture
    Q_INVOKABLE void resetEstimates(double pitchDeg, double zoomX);

signals:
    void changed();
    void attitudeChanged();
    void settingsChanged();
    void angleCommandsChanged();
    void ownRtspChanged();
    void irAspectChanged();
    void lastMessageChanged();

private slots:
    void _readDatagrams();
    void _tick();

private:
    void _open();
    void _close();
    void _save();
    void _setLastMessage(const QString &text);
    void _send(char dst, const char *id, bool write, const QByteArray &data, char src = 0);
    void _sendByte(char dst, const char *id, bool write, quint8 value, char src = 0) { _send(dst, id, write, _hex2(value), src); }
    void _handleFrame(char sender, const QByteArray &id, const QByteArray &data);
    void _sendVariable(char dst, const char *id, bool write, const QByteArray &data,
                       char src = '\0');
    /// One axis to an absolute angle: id is GIP (pitch), GAY (yaw) or GIR (roll). The angle
    /// goes as four hex characters of hundredths of a degree, followed by two of travel speed.
    void _sendAngle(const char *id, double deg);
    void _sendPitchRaw(int raw);
    void _sendYawRaw(int raw);
    void _integrate();

    static QByteArray _hex2(quint8 value);
    static char _hexChar(quint8 nibble);
    static bool _hexValue(const QByteArray &text, int offset, int length, quint32 &out);

    QUdpSocket *_socket = nullptr;
    QString _host;
    int _port = 0;
    int _rxPort = 0;
    bool _enabled = true;
    double _pitchMin = -90;
    double _pitchMax = 45;
    int _aimSpeed = 60;
    bool _angleCommands = true;
    bool _ownRtsp = true;
    bool _irAspect = false;
    /// Which frame the angle readout follows, so two reports cannot fight over it.
    QByteArray _attitudeFrom;
    double _degPerSec = 40;         ///< at full command; bench figure, corrected in settings
    double _zoomSweepSec = 6;
    double _zoomMax = 10;
    QString _streamUrl;
    QString _streamUrlAlt;

    QElapsedTimer _lastReply;
    QElapsedTimer _lastTemp;
    QElapsedTimer _lastStep;        ///< time base for tracking pitch and zoom
    QTimer _timer;
    int _step = 0;
    bool _followSent = false;

    double _pitch = 0;              ///< ours unless the camera ever reports one
    double _yaw = 0;
    bool _attitudeReported = false;
    double _aimTarget = qQNaN();    ///< where setPitch is driving to
    int _pitchRaw = 0;              ///< rate currently commanded, -99..99
    int _yawRaw = 0;

    double _zoom = 1.0;
    bool _zoomReported = false;
    int _zoomDir = 0;
    int _zoomStep = 0;              ///< as ODZ reports it, 0..kZoomStepMax
    int _digitalZoom = 1;
    int _defog = 0;
    int _gimbalSpeed = 75;      ///< what the native program's config had
    int _bitrate = 0;           ///< megabits per second, 0 until the camera says
    QString _videoMode;         ///< what VID answers, shown as-is
    bool _autoVideo = true;     ///< start the stream only once the camera answers
    bool _rtspTcpOnly = false;  ///< this camera answers a UDP SETUP and ignores a TCP one
    bool _recording = false;
    bool _recordingReported = false;
    int _sdState = 0;
    QString _sdText;
    int _lens = LensUnknown;
    double _temperature = qQNaN();
    double _temperatureMin = qQNaN();
    double _temperatureMax = qQNaN();
    QPointF _hotSpot;
    QPointF _coldSpot;
    QString _model;
    QString _firmware;
    QString _lastMessage;
    QByteArray _buffer;
};
