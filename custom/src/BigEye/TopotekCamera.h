#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QTimer>

class QUdpSocket;

/// Two-band camera (day + IR) on a 3-axis Topotek gimbal, reached over the network.
///
/// The camera hangs on the on-board Ethernet and the digital link carries that network to the
/// ground, so the station talks to the camera itself: the flight controller is not in this path.
/// That matters because going through ArduPilot would lose two of the readings the pilot asked
/// for -- its Topotek driver never forwards the zoom level (CAMERA_SETTINGS.zoomLevel is NaN) nor
/// the SD card state (only a text when a photo or a recording is refused).
///
/// Frame (from the ArduPilot driver, libraries/AP_Mount/AP_Mount_Topotek.cpp):
///
///     '#'  'T'|'t'  'P'|'p'  src  dst  len  'r'|'w'  id[3]  data[len]  crcHi crcLo
///
/// '#TP' carries a two-character data field, '#tp' a variable one; len is one hex character;
/// 'r' reads and 'w' writes; crc is the sum of every byte before it, high nibble first.
/// There is no sequence number and no acknowledgement: a reply is matched to its command by the
/// three-character id alone, so a command without a reply (zoom, mode) is confirmed from the state
/// the camera reports afterwards.
class TopotekCamera : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QString host     READ host     WRITE setHost     NOTIFY settingsChanged)
    Q_PROPERTY(int     port     READ port     WRITE setPort     NOTIFY settingsChanged)
    Q_PROPERTY(bool    enabled  READ enabled  WRITE setEnabled  NOTIFY settingsChanged)
    /// Divisor turning the raw ZOM reading into a magnification; the reply's scale is not
    /// documented in the driver, so the pilot can correct it against the picture (default 10)
    Q_PROPERTY(int     zoomScale READ zoomScale WRITE setZoomScale NOTIFY settingsChanged)
    Q_PROPERTY(double  pitchMin  READ pitchMin  WRITE setPitchMin  NOTIFY settingsChanged) ///< deg, down
    Q_PROPERTY(double  pitchMax  READ pitchMax  WRITE setPitchMax  NOTIFY settingsChanged) ///< deg, up
    Q_PROPERTY(int     aimSpeed  READ aimSpeed  WRITE setAimSpeed  NOTIFY settingsChanged) ///< 1..99
    /// Video the camera serves itself; the station plays it through QGC's RTSP source
    Q_PROPERTY(QString streamUrl    READ streamUrl    WRITE setStreamUrl    NOTIFY settingsChanged)
    Q_PROPERTY(QString streamUrlAlt READ streamUrlAlt WRITE setStreamUrlAlt NOTIFY settingsChanged)

    Q_PROPERTY(bool    online        READ online        NOTIFY changed)   ///< a reply arrived recently
    Q_PROPERTY(QString status        READ status        NOTIFY changed)
    Q_PROPERTY(double  pitch         READ pitch         NOTIFY attitudeChanged)  ///< deg, negative down
    Q_PROPERTY(double  yaw           READ yaw           NOTIFY attitudeChanged)  ///< deg in the frame
    Q_PROPERTY(double  roll          READ roll          NOTIFY attitudeChanged)
    Q_PROPERTY(bool    attitudeKnown READ attitudeKnown NOTIFY attitudeChanged)
    Q_PROPERTY(double  zoom          READ zoom          NOTIFY changed)   ///< magnification, NaN unknown
    Q_PROPERTY(bool    zoomKnown     READ zoomKnown     NOTIFY changed)
    Q_PROPERTY(int     zoomDir       READ zoomDir       NOTIFY changed)   ///< -1 out, 0 idle, +1 in
    Q_PROPERTY(bool    recording     READ recording     NOTIFY changed)
    Q_PROPERTY(int     sdState       READ sdState       NOTIFY changed)   ///< 0 unknown, 1 ok, 2 fault
    Q_PROPERTY(QString sdText        READ sdText        NOTIFY changed)
    Q_PROPERTY(int     lens          READ lens          NOTIFY changed)   ///< picture layout, see Lens
    Q_PROPERTY(int     trackState    READ trackState    NOTIFY changed)   ///< see TrackState
    Q_PROPERTY(QString model         READ model         NOTIFY changed)
    Q_PROPERTY(QString firmware      READ firmware      NOTIFY changed)
    Q_PROPERTY(QString lastMessage   READ lastMessage   NOTIFY lastMessageChanged)

public:
    /// Picture layout, as the camera's PIP command numbers it
    enum Lens {
        LensMainOnly = 0,   ///< day only
        LensMainSub  = 1,   ///< day, IR inset
        LensSubMain  = 2,   ///< IR, day inset
        LensSubOnly  = 3,   ///< IR only
        LensUnknown  = -1,
    };
    Q_ENUM(Lens)

    enum TrackState {
        TrackOff         = 0,
        TrackWaiting     = 1,
        TrackRunning     = 2,
        TrackUnsupported = 3,
        TrackUnknown     = -1,
    };
    Q_ENUM(TrackState)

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
    bool enabled() const { return _enabled; }
    int zoomScale() const { return _zoomScale; }
    double pitchMin() const { return _pitchMin; }
    double pitchMax() const { return _pitchMax; }
    int aimSpeed() const { return _aimSpeed; }
    QString streamUrl() const;
    QString streamUrlAlt() const;
    void setHost(const QString &v);
    void setPort(int v);
    void setEnabled(bool v);
    void setZoomScale(int v);
    void setPitchMin(double v);
    void setPitchMax(double v);
    void setAimSpeed(int v);
    void setStreamUrl(const QString &v);
    void setStreamUrlAlt(const QString &v);

    bool online() const;
    QString status() const;
    double pitch() const { return _pitch; }
    double yaw() const { return _yaw; }
    double roll() const { return _roll; }
    bool attitudeKnown() const;
    double zoom() const;
    bool zoomKnown() const;
    int zoomDir() const { return _zoomDir; }
    bool recording() const { return _recording; }
    int sdState() const { return _sdState; }
    QString sdText() const { return _sdText; }
    int lens() const { return _lens; }
    int trackState() const { return _trackState; }
    QString model() const { return _model; }
    QString firmware() const { return _firmware; }
    QString lastMessage() const { return _lastMessage; }

    /// Photo onto the camera's own SD card. bands: PhotoBands
    Q_INVOKABLE void takePhoto(int bands = PhotoBoth);
    /// Starts or stops the recording on the camera's own SD card
    Q_INVOKABLE void setRecording(bool on);
    Q_INVOKABLE void toggleRecording();
    /// dir: -1 zoom out, 0 stop, +1 zoom in. The camera keeps moving until it is stopped.
    Q_INVOKABLE void zoomStep(int dir);
    Q_INVOKABLE void setLens(int lens);
    Q_INVOKABLE void nextLens();
    /// Pitch and yaw in the frame, deg; speed 0..99, 0 takes the setting (aimSpeed)
    Q_INVOKABLE void setPitchYaw(double pitchDeg, double yawDeg, int speed = 0);
    Q_INVOKABLE void setPitch(double pitchDeg, int speed = 0);
    /// Rates, deg/s, as a share of the camera's own range (-99..99 raw)
    Q_INVOKABLE void setRates(double pitchRate, double yawRate);
    Q_INVOKABLE void stopMotion();
    Q_INVOKABLE void goHome();
    /// true: hold the earth-frame heading, false: follow the airframe's nose. This airframe keeps
    /// the camera following the nose (Roman, 28.12), so the station sets follow once on connect
    /// and the pilot is not offered the choice.
    Q_INVOKABLE void setYawLock(bool lock);
    Q_INVOKABLE void trackStop();
    Q_INVOKABLE void requestZoom();

signals:
    void changed();
    void attitudeChanged();
    void settingsChanged();
    void lastMessageChanged();

private slots:
    void _readDatagrams();
    void _tick();

private:
    void _open();
    void _close();
    void _save();
    void _setLastMessage(const QString &text);
    void _send(char dst, const char *id, bool write, const QByteArray &data, bool fixedLen = true);
    void _sendByte(char dst, const char *id, bool write, quint8 value) { _send(dst, id, write, _hex2(value)); }
    void _handleFrame(char dst, const QByteArray &id, const QByteArray &data);

    static QByteArray _hex2(quint8 value);
    static char _hexChar(quint8 nibble);
    static bool _hexValue(const QByteArray &text, int offset, int length, quint32 &out);

    QUdpSocket *_socket = nullptr;
    QString _host;
    int _port = 0;
    bool _enabled = true;
    int _zoomScale = 10;
    double _pitchMin = -90;
    double _pitchMax = 45;
    int _aimSpeed = 60;
    QString _streamUrl;
    QString _streamUrlAlt;

    QElapsedTimer _lastReply;
    QElapsedTimer _lastAttitude;
    QElapsedTimer _lastZoom;
    QTimer _timer;
    int _step = 0;
    bool _followSent = false;

    double _pitch = 0;
    double _yaw = 0;
    double _roll = 0;
    quint32 _zoomRaw = 0;
    bool _zoomSeen = false;
    int _zoomDir = 0;
    bool _recording = false;
    int _sdState = 0;
    QString _sdText;
    int _lens = LensUnknown;
    int _trackState = TrackUnknown;
    QString _model;
    QString _firmware;
    QString _lastMessage;
    QByteArray _buffer;
};
