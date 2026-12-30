#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtMultimedia/QVideoSink>
#include <QtQmlIntegration/QtQmlIntegration>

#include <atomic>

class QVideoFrame;

// Desktop (Windows exe): the card is a normal camera of the system, read through Qt Multimedia
#if !defined(STABK_USB_VIDEO) && !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
#define STABK_DESKTOP_CAMERA
#include <QtMultimedia/QCameraDevice>
class QCamera;
class QMediaCaptureSession;
class QMediaDevices;
#endif

#ifdef STABK_USB_VIDEO
#include <QtCore/QJniObject>
#include <memory>
namespace StabKGoggles {
class Stream;
struct Picture;
}
struct uvc_context;
struct uvc_device_handle;
struct uvc_frame;
#endif

/// HDMI→USB capture card (UVC) read straight through the Android USB host API.
///
/// Android's camera service exposes external UVC devices only on some tablets, so QGC's
/// own video source does not list the card there. This class finds a USB video-class device,
/// asks for permission, opens it with libuvc on the file descriptor that UsbManager hands out,
/// and pushes the frames into a QML VideoOutput. On the desktop the card is a camera of the
/// system: it is opened through Qt Multimedia with the same mode choice and picture processing.
class UsbVideo : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created by CustomPlugin")
    Q_PROPERTY(bool        supported READ supported CONSTANT)
    Q_PROPERTY(bool        enabled   READ enabled   WRITE setEnabled NOTIFY enabledChanged)
    /// 0: HDMI→USB capture card; 1: DJI Goggles 2 on the tablet's USB-C, as DJI Fly takes their video
    Q_PROPERTY(int         source    READ source    WRITE setSource  NOTIFY sourceChanged)
    Q_PROPERTY(bool        gogglesSupported READ gogglesSupported CONSTANT)
    Q_PROPERTY(bool        active    READ active    NOTIFY stateChanged)
    Q_PROPERTY(QString     status    READ status    NOTIFY stateChanged)
    Q_PROPERTY(QString     device    READ device    NOTIFY stateChanged)
    Q_PROPERTY(QString     format    READ format    NOTIFY stateChanged)
    Q_PROPERTY(double      fps       READ fps       NOTIFY fpsChanged)
    Q_PROPERTY(QVideoSink *videoSink READ videoSink WRITE setVideoSink NOTIFY videoSinkChanged)
    /// Choices for the mode picker: [0] is automatic, then what the card offers, best first
    Q_PROPERTY(QStringList modes     READ modes     NOTIFY modesChanged)
    Q_PROPERTY(int         modeIndex READ modeIndex WRITE setModeIndex NOTIFY modesChanged)
    /// Desktop only: [0] is automatic (the capture card, not the built-in webcam), then the cameras of the system
    Q_PROPERTY(QStringList cameras     READ cameras     NOTIFY camerasChanged)
    Q_PROPERTY(int         cameraIndex READ cameraIndex WRITE setCameraIndex NOTIFY camerasChanged)
    // Picture processing on the GPU (UsbVideoView), in percent; 0 / 100 leave the picture as is
    Q_PROPERTY(int brightness READ brightness WRITE setBrightness NOTIFY processingChanged) ///< -50..50
    Q_PROPERTY(int contrast   READ contrast   WRITE setContrast   NOTIFY processingChanged) ///< 50..200
    Q_PROPERTY(int saturation READ saturation WRITE setSaturation NOTIFY processingChanged) ///< 0..200
    Q_PROPERTY(int gamma      READ gamma      WRITE setGamma      NOTIFY processingChanged) ///< 50..200
    Q_PROPERTY(int sharpness  READ sharpness  WRITE setSharpness  NOTIFY processingChanged) ///< 0..200
    Q_PROPERTY(int fillMode   READ fillMode   WRITE setFillMode   NOTIFY processingChanged) ///< 0 fit, 1 fill (crop), 2 stretch
    Q_PROPERTY(bool processed READ processed NOTIFY processingChanged)

public:
    explicit UsbVideo(QObject *parent = nullptr);
    ~UsbVideo() override;

    bool supported() const;
    bool enabled() const { return _enabled; }
    int source() const { return _source; }
    bool gogglesSupported() const;
    bool active() const { return _active; }
    QString status() const { return _status; }
    QString device() const { return _device; }
    QString format() const { return _format; }
    double fps() const { return _fps; }
    QVideoSink *videoSink() const { return _sink; }
    QStringList modes() const;
    int modeIndex() const;
    QStringList cameras() const;
    int cameraIndex() const;
    int brightness() const { return _brightness; }
    int contrast() const { return _contrast; }
    int saturation() const { return _saturation; }
    int gamma() const { return _gamma; }
    int sharpness() const { return _sharpness; }
    int fillMode() const { return _fillMode; }
    bool processed() const;

    void setEnabled(bool enabled);
    void setSource(int source);
    void setVideoSink(QVideoSink *sink);
    void setModeIndex(int index);
    void setCameraIndex(int index);
    void setBrightness(int v);
    void setContrast(int v);
    void setSaturation(int v);
    void setGamma(int v);
    void setSharpness(int v);
    void setFillMode(int v);
    Q_INVOKABLE void resetProcessing();

signals:
    void enabledChanged();
    void sourceChanged();
    void stateChanged();
    void fpsChanged();
    void videoSinkChanged();
    void modesChanged();
    void camerasChanged();
    void processingChanged();

private:
    void _tick();
    void _setState(bool active, const QString &status);
    void _deliver(const QVideoFrame &frame);
    void _setProcessing(int &field, int value, int min, int max, const char *key);
    void _restartStream();

    /// One stream mode of the card; key() is what the settings keep
    struct CardMode
    {
        bool mjpeg = true;
        int width = 0;
        int height = 0;
        int fps = 0;
        QString pix;            ///< desktop: pixel format name from Qt; empty means MJPEG/YUYV by `mjpeg`
        QString key() const;
        QString label() const;
    };
    QList<CardMode> _cardModes;     ///< from the card's descriptors, best first
    QString _modeKey;               ///< empty: automatic
    QString _cameraId;              ///< desktop: chosen camera id, empty: automatic
    QString _modeNote;              ///< why the forced mode was not used
    int _brightness = 0;
    int _contrast = 100;
    int _saturation = 100;
    int _gamma = 100;
    int _sharpness = 0;
    int _fillMode = 0;

    QPointer<QVideoSink> _sink;
    QTimer _timer;
    bool _enabled = true;
    int _source = 0;
    bool _active = false;
    QString _status;
    QString _device;
    QString _format;
    double _fps = 0;
    int _framesThisSecond = 0;
    QElapsedTimer _sinceFrame;
    QElapsedTimer _sinceFpsUpdate;

#ifdef STABK_DESKTOP_CAMERA
    bool _openCamera();
    void _closeCamera();
    void _refreshCameras();
    QMediaDevices *_mediaDevices = nullptr;
    QMediaCaptureSession *_session = nullptr;
    QVideoSink *_cameraSink = nullptr;
    QCamera *_camera = nullptr;
    QList<QCameraDevice> _cams;
    QElapsedTimer _sinceFail;       ///< pause before the next attempt after an error
#endif

#ifdef STABK_USB_VIDEO
    bool _open();
    void _close();
    bool _startStream();
    static void _frameCallback(uvc_frame *frame, void *user);
    void _onFrame(const uvc_frame *frame);

    QJniObject _usbDevice;
    QJniObject _connection;
    bool _permissionAsked = false;
    bool _cameraAsked = false;
    uvc_context *_uvc = nullptr;
    uvc_device_handle *_devh = nullptr;
    bool _streaming = false;
    bool _mjpeg = false;
    std::atomic<bool> _framePending { false };
    std::atomic<int> _decodeErrors { 0 };

    // DJI goggles as a USB accessory (the tablet is the "phone")
    void _tickGoggles();
    bool _openGoggles();
    void _closeGoggles();
    void _onGogglesPicture(const StabKGoggles::Picture &picture);
    std::shared_ptr<StabKGoggles::Stream> _goggles;
    QJniObject _accessoryFile;      ///< ParcelFileDescriptor from openAccessory
    bool _accessoryAsked = false;
    QElapsedTimer _gogglesQuiet;    ///< since the last byte from the goggles
    quint64 _gogglesBytes = 0;
#endif
};
