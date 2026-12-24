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

#ifdef STABK_USB_VIDEO
#include <QtCore/QJniObject>
struct uvc_context;
struct uvc_device_handle;
struct uvc_frame;
#endif

/// HDMI→USB capture card (UVC) read straight through the Android USB host API.
///
/// Android's camera service exposes external UVC devices only on some tablets, so QGC's
/// own video source does not list the card there. This class finds a USB video-class device,
/// asks for permission, opens it with libuvc on the file descriptor that UsbManager hands out,
/// and pushes the frames into a QML VideoOutput. On other platforms it is inert: QGC's own
/// "Video Source" handles the card.
class UsbVideo : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created by CustomPlugin")
    Q_PROPERTY(bool        supported READ supported CONSTANT)
    Q_PROPERTY(bool        enabled   READ enabled   WRITE setEnabled NOTIFY enabledChanged)
    Q_PROPERTY(bool        active    READ active    NOTIFY stateChanged)
    Q_PROPERTY(QString     status    READ status    NOTIFY stateChanged)
    Q_PROPERTY(QString     device    READ device    NOTIFY stateChanged)
    Q_PROPERTY(QString     format    READ format    NOTIFY stateChanged)
    Q_PROPERTY(double      fps       READ fps       NOTIFY fpsChanged)
    Q_PROPERTY(QVideoSink *videoSink READ videoSink WRITE setVideoSink NOTIFY videoSinkChanged)
    /// Choices for the mode picker: [0] is automatic, then what the card offers, best first
    Q_PROPERTY(QStringList modes     READ modes     NOTIFY modesChanged)
    Q_PROPERTY(int         modeIndex READ modeIndex WRITE setModeIndex NOTIFY modesChanged)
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
    bool active() const { return _active; }
    QString status() const { return _status; }
    QString device() const { return _device; }
    QString format() const { return _format; }
    double fps() const { return _fps; }
    QVideoSink *videoSink() const { return _sink; }
    QStringList modes() const;
    int modeIndex() const;
    int brightness() const { return _brightness; }
    int contrast() const { return _contrast; }
    int saturation() const { return _saturation; }
    int gamma() const { return _gamma; }
    int sharpness() const { return _sharpness; }
    int fillMode() const { return _fillMode; }
    bool processed() const;

    void setEnabled(bool enabled);
    void setVideoSink(QVideoSink *sink);
    void setModeIndex(int index);
    void setBrightness(int v);
    void setContrast(int v);
    void setSaturation(int v);
    void setGamma(int v);
    void setSharpness(int v);
    void setFillMode(int v);
    Q_INVOKABLE void resetProcessing();

signals:
    void enabledChanged();
    void stateChanged();
    void fpsChanged();
    void videoSinkChanged();
    void modesChanged();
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
        QString key() const;
        QString label() const;
    };
    QList<CardMode> _cardModes;     ///< from the card's descriptors, best first
    QString _modeKey;               ///< empty: automatic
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
    bool _active = false;
    QString _status;
    QString _device;
    QString _format;
    double _fps = 0;
    int _framesThisSecond = 0;
    QElapsedTimer _sinceFrame;
    QElapsedTimer _sinceFpsUpdate;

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
#endif
};
