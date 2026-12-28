#include "UsbVideo.h"

#include <QtCore/QLoggingCategory>
#include <QtCore/QSettings>
#include <QtCore/QStringList>
#include <QtGui/QImage>
#include <QtMultimedia/QVideoFrame>
#include <QtMultimedia/QVideoFrameFormat>

#include <algorithm>

#ifdef STABK_DESKTOP_CAMERA
#include <QtCore/QRegularExpression>
#include <QtMultimedia/QCamera>
#include <QtMultimedia/QCameraFormat>
#include <QtMultimedia/QMediaCaptureSession>
#include <QtMultimedia/QMediaDevices>
#endif

#ifdef STABK_USB_VIDEO
#include <QtCore/QCoreApplication>
#include <QtCore/QJniEnvironment>
#include <QtCore/QPermissions>
#include <libusb.h>
#include <libuvc/libuvc.h>

#include <cstring>
#endif

Q_STATIC_LOGGING_CATEGORY(UsbVideoLog, "StabK.UsbVideo")

namespace {
constexpr const char *kGroup = "StabK/UsbVideo";
constexpr int kTickMs = 1000;
constexpr qint64 kFrameTimeoutMs = 3000;
} // namespace

#ifdef STABK_USB_VIDEO
namespace {

constexpr jint kUsbClassVideo = 14;
constexpr jint kFlagMutable = 0x02000000; // PendingIntent.FLAG_MUTABLE: the system adds the result extras

QJniObject usbManager()
{
    const QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid()) {
        return {};
    }
    return context.callObjectMethod("getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;",
                                    QJniObject::fromString(QStringLiteral("usb")).object<jstring>());
}

bool isVideoDevice(const QJniObject &device)
{
    const jint count = device.callMethod<jint>("getInterfaceCount");
    for (jint i = 0; i < count; ++i) {
        const QJniObject itf = device.callObjectMethod("getInterface", "(I)Landroid/hardware/usb/UsbInterface;", i);
        if (itf.isValid() && itf.callMethod<jint>("getInterfaceClass") == kUsbClassVideo) {
            return true;
        }
    }
    return false;
}

QJniObject findVideoDevice(const QJniObject &manager)
{
    const QJniObject map = manager.callObjectMethod("getDeviceList", "()Ljava/util/HashMap;");
    if (!map.isValid()) {
        return {};
    }
    const QJniObject values = map.callObjectMethod("values", "()Ljava/util/Collection;");
    const QJniObject array = values.callObjectMethod("toArray", "()[Ljava/lang/Object;");
    if (!array.isValid()) {
        return {};
    }
    QJniEnvironment env;
    const jobjectArray items = array.object<jobjectArray>();
    const jsize n = env->GetArrayLength(items);
    for (jsize i = 0; i < n; ++i) {
        const QJniObject device = QJniObject::fromLocalRef(env->GetObjectArrayElement(items, i));
        if (device.isValid() && isVideoDevice(device)) {
            return device;
        }
    }
    return {};
}

QString deviceName(const QJniObject &device)
{
    const QString product = device.callObjectMethod("getProductName", "()Ljava/lang/String;").toString();
    if (!product.trimmed().isEmpty()) {
        return product.trimmed();
    }
    return QStringLiteral("%1:%2")
        .arg(device.callMethod<jint>("getVendorId"), 4, 16, QLatin1Char('0'))
        .arg(device.callMethod<jint>("getProductId"), 4, 16, QLatin1Char('0'));
}

void requestPermission(const QJniObject &manager, const QJniObject &device)
{
    const QJniObject context = QNativeInterface::QAndroidApplication::context();
    QJniObject intent("android/content/Intent", "(Ljava/lang/String;)V",
                      QJniObject::fromString(QStringLiteral("org.bigeye.gcs.USB_VIDEO_PERMISSION")).object<jstring>());
    const QJniObject package = context.callObjectMethod("getPackageName", "()Ljava/lang/String;");
    // Android 14 refuses a mutable PendingIntent around an implicit intent
    (void) intent.callObjectMethod("setPackage", "(Ljava/lang/String;)Landroid/content/Intent;", package.object<jstring>());
    const QJniObject pending = QJniObject::callStaticObjectMethod(
        "android/app/PendingIntent", "getBroadcast",
        "(Landroid/content/Context;ILandroid/content/Intent;I)Landroid/app/PendingIntent;",
        context.object(), jint(0), intent.object(), kFlagMutable);
    if (!pending.isValid()) {
        return;
    }
    manager.callMethod<void>("requestPermission", "(Landroid/hardware/usb/UsbDevice;Landroid/app/PendingIntent;)V",
                             device.object(), pending.object());
}

} // namespace
#endif

namespace {
// Automatic choice: the most pixels at a smooth rate first, so a 1080p card gives 1080p;
// uncompressed YUYV beats MJPEG at the same size and rate (no compression artefacts)
constexpr int kSmoothFps = 25;
} // namespace

UsbVideo::UsbVideo(QObject *parent)
    : QObject(parent)
{
    QSettings settings;
    settings.beginGroup(kGroup);
    _enabled = settings.value("enabled", true).toBool();
    _modeKey = settings.value("mode").toString();
    _brightness = std::clamp(settings.value("brightness", 0).toInt(), -50, 50);
    _contrast = std::clamp(settings.value("contrast", 100).toInt(), 50, 200);
    _saturation = std::clamp(settings.value("saturation", 100).toInt(), 0, 200);
    _gamma = std::clamp(settings.value("gamma", 100).toInt(), 50, 200);
    _sharpness = std::clamp(settings.value("sharpness", 0).toInt(), 0, 200);
    _fillMode = std::clamp(settings.value("fillMode", 0).toInt(), 0, 2);
    settings.endGroup();

    _cameraId = settings.value("camera").toString();
    _status = supported() ? tr("шукаю карту") : tr("лише на Android");
#ifdef STABK_DESKTOP_CAMERA
    _mediaDevices = new QMediaDevices(this);
    _session = new QMediaCaptureSession(this);
    _cameraSink = new QVideoSink(this);
    _session->setVideoSink(_cameraSink);
    connect(_cameraSink, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame &frame) {
        if (frame.isValid()) {
            _deliver(frame);
        }
    });
    connect(_mediaDevices, &QMediaDevices::videoInputsChanged, this, [this]() {
        _refreshCameras();
        QTimer::singleShot(0, this, &UsbVideo::_tick);
    });
    _refreshCameras();
#endif
    _timer.setInterval(kTickMs);
    connect(&_timer, &QTimer::timeout, this, &UsbVideo::_tick);
    if (supported()) {
        _timer.start();
        QTimer::singleShot(0, this, &UsbVideo::_tick);
    }
}

UsbVideo::~UsbVideo()
{
#ifdef STABK_USB_VIDEO
    _close();
#endif
#ifdef STABK_DESKTOP_CAMERA
    _closeCamera();
#endif
}

bool UsbVideo::supported() const
{
#if defined(STABK_USB_VIDEO) || defined(STABK_DESKTOP_CAMERA)
    return true;
#else
    return false;
#endif
}

void UsbVideo::setEnabled(bool enabled)
{
    if (enabled == _enabled) {
        return;
    }
    _enabled = enabled;
    QSettings settings;
    settings.beginGroup(kGroup);
    settings.setValue("enabled", _enabled);
    settings.endGroup();
    emit enabledChanged();
#ifdef STABK_USB_VIDEO
    if (!_enabled) {
        _close();
        _setState(false, tr("вимкнено"));
    }
    _tick();
#endif
#ifdef STABK_DESKTOP_CAMERA
    if (!_enabled) {
        _closeCamera();
        _setState(false, tr("вимкнено"));
    }
    _tick();
#endif
}

QString UsbVideo::CardMode::key() const
{
    const QString name = !pix.isEmpty() ? pix : (mjpeg ? QStringLiteral("MJPEG") : QStringLiteral("YUYV"));
    return QStringLiteral("%1 %2x%3 %4").arg(name).arg(width).arg(height).arg(fps);
}

QString UsbVideo::CardMode::label() const
{
    const QString name = mjpeg ? QStringLiteral("MJPEG")
                       : (!pix.isEmpty() ? pix + QStringLiteral(", без стиснення") : QStringLiteral("YUYV, без стиснення"));
    return QStringLiteral("%1×%2 · %3 к/с · %4").arg(width).arg(height).arg(fps).arg(name);
}

QStringList UsbVideo::cameras() const
{
#ifdef STABK_DESKTOP_CAMERA
    QStringList list { tr("Автоматично — карта захоплення, не вбудована камера") };
    bool savedListed = _cameraId.isEmpty();
    for (const QCameraDevice &cam : _cams) {
        list << cam.description();
        savedListed = savedListed || QString::fromUtf8(cam.id()) == _cameraId;
    }
    if (!savedListed) {
        list << tr("обрана камера зараз не під'єднана");
    }
    return list;
#else
    return {};
#endif
}

int UsbVideo::cameraIndex() const
{
#ifdef STABK_DESKTOP_CAMERA
    if (_cameraId.isEmpty()) {
        return 0;
    }
    for (int i = 0; i < _cams.size(); ++i) {
        if (QString::fromUtf8(_cams[i].id()) == _cameraId) {
            return i + 1;
        }
    }
    return int(_cams.size()) + 1;
#else
    return 0;
#endif
}

void UsbVideo::setCameraIndex(int index)
{
#ifdef STABK_DESKTOP_CAMERA
    QString id;
    if (index >= 1 && index <= _cams.size()) {
        id = QString::fromUtf8(_cams[index - 1].id());
    } else if (index != 0) {
        return; // the "not plugged in" entry: keep the choice
    }
    if (id == _cameraId) {
        return;
    }
    _cameraId = id;
    QSettings settings;
    settings.beginGroup(kGroup);
    settings.setValue("camera", _cameraId);
    settings.endGroup();
    emit camerasChanged();
    _restartStream();
#else
    Q_UNUSED(index)
#endif
}

QStringList UsbVideo::modes() const
{
    QStringList list { tr("Автоматично — найкраща якість (1080p, якщо є)") };
    bool savedListed = _modeKey.isEmpty();
    for (const CardMode &mode : _cardModes) {
        list << mode.label();
        savedListed = savedListed || mode.key() == _modeKey;
    }
    if (!savedListed) {
        // Card not plugged in yet: still show what was picked
        list << tr("%1 (обрано; карти зараз немає)").arg(_modeKey);
    }
    return list;
}

int UsbVideo::modeIndex() const
{
    if (_modeKey.isEmpty()) {
        return 0;
    }
    for (int i = 0; i < _cardModes.size(); ++i) {
        if (_cardModes[i].key() == _modeKey) {
            return i + 1;
        }
    }
    return int(_cardModes.size()) + 1;
}

void UsbVideo::setModeIndex(int index)
{
    QString key;
    if (index >= 1 && index <= _cardModes.size()) {
        key = _cardModes[index - 1].key();
    } else if (index != 0) {
        return; // the "not plugged in" entry: keep the choice
    }
    if (key == _modeKey) {
        return;
    }
    _modeKey = key;
    QSettings settings;
    settings.beginGroup(kGroup);
    settings.setValue("mode", _modeKey);
    settings.endGroup();
    emit modesChanged();
    _restartStream();
}

void UsbVideo::_restartStream()
{
#ifdef STABK_DESKTOP_CAMERA
    if (_camera) {
        _closeCamera();
        _setState(false, tr("перемикаю режим"));
    }
    _sinceFail.invalidate();
    QTimer::singleShot(0, this, &UsbVideo::_tick);
#endif
#ifdef STABK_USB_VIDEO
    if (_streaming || _devh) {
        _close();
        _setState(false, tr("перемикаю режим"));
        QTimer::singleShot(0, this, &UsbVideo::_tick);
    }
#endif
}

bool UsbVideo::processed() const
{
    return _brightness != 0 || _contrast != 100 || _saturation != 100 || _gamma != 100 || _sharpness != 0;
}

void UsbVideo::_setProcessing(int &field, int value, int min, int max, const char *key)
{
    value = std::clamp(value, min, max);
    if (value == field) {
        return;
    }
    field = value;
    QSettings settings;
    settings.beginGroup(kGroup);
    settings.setValue(key, value);
    settings.endGroup();
    emit processingChanged();
}

void UsbVideo::setBrightness(int v) { _setProcessing(_brightness, v, -50, 50, "brightness"); }
void UsbVideo::setContrast(int v)   { _setProcessing(_contrast, v, 50, 200, "contrast"); }
void UsbVideo::setSaturation(int v) { _setProcessing(_saturation, v, 0, 200, "saturation"); }
void UsbVideo::setGamma(int v)      { _setProcessing(_gamma, v, 50, 200, "gamma"); }
void UsbVideo::setSharpness(int v)  { _setProcessing(_sharpness, v, 0, 200, "sharpness"); }
void UsbVideo::setFillMode(int v)   { _setProcessing(_fillMode, v, 0, 2, "fillMode"); }

void UsbVideo::resetProcessing()
{
    setBrightness(0);
    setContrast(100);
    setSaturation(100);
    setGamma(100);
    setSharpness(0);
}

void UsbVideo::setVideoSink(QVideoSink *sink)
{
    if (sink == _sink) {
        return;
    }
    _sink = sink;
    emit videoSinkChanged();
}

void UsbVideo::_setState(bool active, const QString &status)
{
    if (active == _active && status == _status) {
        return;
    }
    _active = active;
    _status = status;
    emit stateChanged();
}

void UsbVideo::_deliver(const QVideoFrame &frame)
{
    if (_sink) {
        _sink->setVideoFrame(frame);
    }
    _sinceFrame.restart();
    ++_framesThisSecond;
    _setState(true, tr("відео є"));
}

void UsbVideo::_tick()
{
    if (_sinceFpsUpdate.isValid()) {
        const qint64 ms = _sinceFpsUpdate.restart();
        const double fps = ms > 0 ? _framesThisSecond * 1000.0 / ms : 0;
        _framesThisSecond = 0;
        if (!qFuzzyCompare(fps + 1, _fps + 1)) {
            _fps = fps;
            emit fpsChanged();
        }
    } else {
        _sinceFpsUpdate.start();
    }

#ifdef STABK_USB_VIDEO
    if (!_enabled) {
        return;
    }
    if (_streaming) {
        if (_sinceFrame.isValid() && _sinceFrame.elapsed() > kFrameTimeoutMs) {
            // Unplugged, goggles switched off or the card stalled: start over
            qCWarning(UsbVideoLog) << "no frames for" << _sinceFrame.elapsed() << "ms, reopening";
            _close();
            _setState(false, tr("немає кадрів, перепідключаю"));
        }
        return;
    }
    (void) _open();
#endif

#ifdef STABK_DESKTOP_CAMERA
    if (!_enabled) {
        return;
    }
    if (_camera) {
        if (_sinceFrame.isValid() && _sinceFrame.elapsed() > kFrameTimeoutMs) {
            qCWarning(UsbVideoLog) << "no frames for" << _sinceFrame.elapsed() << "ms, reopening";
            _closeCamera();
            _setState(false, tr("немає кадрів, перепідключаю"));
            _sinceFail.restart();
        }
        return;
    }
    if (_sinceFail.isValid() && _sinceFail.elapsed() < 5000) {
        return;
    }
    if (!_openCamera()) {
        _sinceFail.restart();
    }
#endif
}

#ifdef STABK_DESKTOP_CAMERA

void UsbVideo::_refreshCameras()
{
    _cams = QMediaDevices::videoInputs();
    emit camerasChanged();
}

bool UsbVideo::_openCamera()
{
    _refreshCameras();
    if (_cams.isEmpty()) {
        _setState(false, tr("карту не підключено"));
        return false;
    }

    // The chosen camera, else the capture card: built-in webcams of laptops are skipped by name
    // when another camera is there; a capture card usually says "capture", "HDMI" or "video".
    const QCameraDevice *dev = nullptr;
    for (const QCameraDevice &cam : _cams) {
        if (!_cameraId.isEmpty() && QString::fromUtf8(cam.id()) == _cameraId) {
            dev = &cam;
        }
    }
    if (!dev && !_cameraId.isEmpty()) {
        _setState(false, tr("обрана камера не під'єднана"));
        return false;
    }
    if (!dev) {
        static const QRegularExpression webcam(QStringLiteral("integrated|built-?in|webcam|facetime|hd camera|ir camera|front|rear"),
                                               QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression card(QStringLiteral("capture|hdmi|video|cam ?link|usb3|uvc"),
                                             QRegularExpression::CaseInsensitiveOption);
        for (const QCameraDevice &cam : _cams) {
            if (!dev && card.match(cam.description()).hasMatch() && !webcam.match(cam.description()).hasMatch()) {
                dev = &cam;
            }
        }
        for (const QCameraDevice &cam : _cams) {
            if (!dev && !webcam.match(cam.description()).hasMatch()) {
                dev = &cam;
            }
        }
        if (!dev) {
            dev = &_cams.last();
        }
    }
    _device = dev->description();

    QList<CardMode> found;
    QList<QCameraFormat> formats;
    for (const QCameraFormat &f : dev->videoFormats()) {
        CardMode mode;
        mode.mjpeg = f.pixelFormat() == QVideoFrameFormat::Format_Jpeg;
        mode.pix = mode.mjpeg ? QStringLiteral("MJPEG") : QVideoFrameFormat::pixelFormatToString(f.pixelFormat()).remove(QStringLiteral("Format_"));
        mode.width = f.resolution().width();
        mode.height = f.resolution().height();
        mode.fps = qRound(f.maxFrameRate());
        bool dup = false;
        for (const CardMode &m : std::as_const(found)) {
            dup = dup || m.key() == mode.key();
        }
        if (!dup && mode.width > 0 && mode.height > 0) {
            found << mode;
            formats << f;
        }
    }
    QList<int> order(found.size());
    for (int i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    std::sort(order.begin(), order.end(), [&found](int ia, int ib) {
        const CardMode &a = found[ia], &b = found[ib];
        const bool smoothA = a.fps >= kSmoothFps, smoothB = b.fps >= kSmoothFps;
        if (smoothA != smoothB) return smoothA;
        const int pa = a.width * a.height, pb = b.width * b.height;
        if (pa != pb) return pa > pb;
        if (a.mjpeg != b.mjpeg) return !a.mjpeg;
        return a.fps > b.fps;
    });
    _cardModes.clear();
    QList<QCameraFormat> sortedFormats;
    for (int i : std::as_const(order)) {
        _cardModes << found[i];
        sortedFormats << formats[i];
    }
    emit modesChanged();

    int chosen = -1;
    _modeNote.clear();
    if (!_modeKey.isEmpty()) {
        for (int i = 0; i < _cardModes.size(); ++i) {
            if (_cardModes[i].key() == _modeKey) {
                chosen = i;
            }
        }
        if (chosen < 0) {
            _modeNote = tr("обраного режиму %1 карта не дає — автоматично").arg(_modeKey);
        }
    }
    if (chosen < 0 && !_cardModes.isEmpty()) {
        chosen = 0;
    }

    _camera = new QCamera(*dev, this);
    if (chosen >= 0) {
        _camera->setCameraFormat(sortedFormats[chosen]);
    }
    connect(_camera, &QCamera::errorOccurred, this, [this](QCamera::Error error, const QString &text) {
        if (error == QCamera::NoError) {
            return;
        }
        qCWarning(UsbVideoLog) << "camera error" << text;
        _closeCamera();
        _setState(false, tr("камера не відкривається: %1 (зайнята іншою програмою або закрита в налаштуваннях Windows → Конфіденційність → Камера)").arg(text));
        _sinceFail.restart();
    });
    _session->setCamera(_camera);
    _camera->start();

    _sinceFrame.restart();
    _format = (chosen >= 0 ? _cardModes[chosen].label() : tr("режим камери за замовчуванням"))
              + (_modeKey.isEmpty() ? tr(" (авто)") : QString())
              + (_modeNote.isEmpty() ? QString() : QStringLiteral(" — ") + _modeNote);
    qCDebug(UsbVideoLog) << "camera" << _device << _format;
    emit stateChanged();
    _setState(false, tr("чекаю кадрів"));
    return true;
}

void UsbVideo::_closeCamera()
{
    if (_session) {
        _session->setCamera(nullptr);
    }
    if (_camera) {
        _camera->stop();
        _camera->deleteLater();
        _camera = nullptr;
    }
    _sinceFrame.invalidate();
}

#endif // STABK_DESKTOP_CAMERA

#ifdef STABK_USB_VIDEO

bool UsbVideo::_open()
{
    const QJniObject manager = usbManager();
    if (!manager.isValid()) {
        _setState(false, tr("USB недоступний"));
        return false;
    }
    const QJniObject device = findVideoDevice(manager);
    if (!device.isValid()) {
        _permissionAsked = false;
        if (!_device.isEmpty() || !_format.isEmpty()) {
            _device.clear();
            _format.clear();
            emit stateChanged();
        }
        _setState(false, tr("карту не підключено"));
        return false;
    }

    const QString name = deviceName(device);
    if (name != _device) {
        _device = name;
        emit stateChanged();
    }

    // Android 9+ opens a USB video-class device only for an app that holds the CAMERA permission
    const QCameraPermission cameraPermission;
    switch (qApp->checkPermission(cameraPermission)) {
    case Qt::PermissionStatus::Granted:
        break;
    case Qt::PermissionStatus::Undetermined:
        if (!_cameraAsked) {
            _cameraAsked = true;
            qApp->requestPermission(cameraPermission, this, [this](const QPermission &) { _tick(); });
        }
        _setState(false, tr("дозвольте застосунку «Камеру»"));
        return false;
    case Qt::PermissionStatus::Denied:
        _setState(false, tr("немає дозволу «Камера»: Налаштування Android → Програми → BigEye-GCS → Дозволи"));
        return false;
    }

    const bool permitted = manager.callMethod<jboolean>("hasPermission", "(Landroid/hardware/usb/UsbDevice;)Z", device.object());
    if (!permitted) {
        if (!_permissionAsked) {
            _permissionAsked = true;
            requestPermission(manager, device);
        }
        _setState(false, tr("дозвольте доступ до карти (або від'єднайте й під'єднайте її)"));
        return false;
    }

    _connection = manager.callObjectMethod("openDevice",
                                           "(Landroid/hardware/usb/UsbDevice;)Landroid/hardware/usb/UsbDeviceConnection;",
                                           device.object());
    if (!_connection.isValid()) {
        _setState(false, tr("карта не відкривається"));
        return false;
    }
    _usbDevice = device;

    if (!_startStream()) {
        _close();
        return false;
    }
    return true;
}

bool UsbVideo::_startStream()
{
    // Android apps may not scan /dev/bus/usb: libusb works only on the descriptor UsbManager gave us
    (void) libusb_set_option(nullptr, LIBUSB_OPTION_NO_DEVICE_DISCOVERY);

    uvc_error_t res = uvc_init(&_uvc, nullptr);
    if (res != UVC_SUCCESS) {
        _uvc = nullptr;
        _setState(false, tr("libuvc: %1").arg(QString::fromLatin1(uvc_strerror(res))));
        return false;
    }

    const jint fd = _connection.callMethod<jint>("getFileDescriptor");
    res = uvc_wrap(fd, _uvc, &_devh);
    if (res != UVC_SUCCESS) {
        _devh = nullptr;
        _setState(false, tr("карта не відповідає (%1)").arg(QString::fromLatin1(uvc_strerror(res))));
        return false;
    }

    // Every MJPEG / YUYV size and rate the card lists
    QList<CardMode> found;
    for (const uvc_format_desc_t *fmt = uvc_get_format_descs(_devh); fmt; fmt = fmt->next) {
        bool mjpeg = false;
        if (fmt->bDescriptorSubtype == UVC_VS_FORMAT_MJPEG) {
            mjpeg = true;
        } else if (fmt->bDescriptorSubtype == UVC_VS_FORMAT_UNCOMPRESSED) {
            if (std::memcmp(fmt->guidFormat, "YUY2", 4) != 0) {
                continue; // NV12 and others: not decoded here
            }
        } else {
            continue;
        }
        for (const uvc_frame_desc_t *frame = fmt->frame_descs; frame; frame = frame->next) {
            QList<int> rates;
            if (frame->intervals) {
                for (const uint32_t *iv = frame->intervals; *iv; ++iv) {
                    rates << int(10000000 / *iv);
                }
            } else if (frame->dwMinFrameInterval > 0) {
                rates << int(10000000 / frame->dwMinFrameInterval);
            }
            for (int fps : rates) {
                if (fps <= 0) {
                    continue;
                }
                const CardMode mode { mjpeg, frame->wWidth, frame->wHeight, fps, {} };
                bool dup = false;
                for (const CardMode &m : found) {
                    dup = dup || m.key() == mode.key();
                }
                if (!dup) {
                    found << mode;
                }
            }
        }
    }
    std::sort(found.begin(), found.end(), [](const CardMode &a, const CardMode &b) {
        const bool smoothA = a.fps >= kSmoothFps, smoothB = b.fps >= kSmoothFps;
        if (smoothA != smoothB) return smoothA;
        const int pa = a.width * a.height, pb = b.width * b.height;
        if (pa != pb) return pa > pb;
        if (a.mjpeg != b.mjpeg) return !a.mjpeg;
        return a.fps > b.fps;
    });
    _cardModes = found;
    emit modesChanged();

    uvc_stream_ctrl_t ctrl;
    const CardMode *chosen = nullptr;
    _modeNote.clear();
    auto tryMode = [&](const CardMode &mode) {
        return uvc_get_stream_ctrl_format_size(_devh, &ctrl, mode.mjpeg ? UVC_FRAME_FORMAT_MJPEG : UVC_FRAME_FORMAT_YUYV,
                                               mode.width, mode.height, mode.fps) == UVC_SUCCESS;
    };
    if (!_modeKey.isEmpty()) {
        for (const CardMode &mode : _cardModes) {
            if (mode.key() == _modeKey && tryMode(mode)) {
                chosen = &mode;
            }
        }
        if (!chosen) {
            _modeNote = tr("обраного режиму %1 карта не дає — автоматично").arg(_modeKey);
        }
    }
    for (int i = 0; !chosen && i < _cardModes.size(); ++i) {
        if (tryMode(_cardModes[i])) {
            chosen = &_cardModes[i];
        }
    }
    if (!chosen) {
        _setState(false, tr("карта не дає MJPEG чи YUYV"));
        return false;
    }

    _mjpeg = chosen->mjpeg;
    _framePending = false;
    _decodeErrors = 0;
    res = uvc_start_streaming(_devh, &ctrl, &UsbVideo::_frameCallback, this, 0);
    if (res != UVC_SUCCESS) {
        _setState(false, tr("потік не стартує (%1)").arg(QString::fromLatin1(uvc_strerror(res))));
        return false;
    }

    _streaming = true;
    _sinceFrame.restart();
    _format = chosen->label() + (_modeKey.isEmpty() ? tr(" (авто)") : QString())
              + (_modeNote.isEmpty() ? QString() : QStringLiteral(" — ") + _modeNote);
    qCDebug(UsbVideoLog) << "streaming" << _device << _format;
    emit stateChanged();
    _setState(false, tr("чекаю кадрів"));
    return true;
}

void UsbVideo::_close()
{
    if (_devh) {
        if (_streaming) {
            uvc_stop_streaming(_devh); // joins the callback thread: no _onFrame after this
        }
        uvc_close(_devh);
        _devh = nullptr;
    }
    _streaming = false;
    if (_uvc) {
        uvc_exit(_uvc);
        _uvc = nullptr;
    }
    if (_connection.isValid()) {
        _connection.callMethod<void>("close");
        _connection = QJniObject();
    }
    _usbDevice = QJniObject();
    _sinceFrame.invalidate();
    if (_fps != 0) {
        _fps = 0;
        emit fpsChanged();
    }
}

void UsbVideo::_frameCallback(uvc_frame *frame, void *user)
{
    static_cast<UsbVideo *>(user)->_onFrame(frame);
}

// libuvc's callback thread. A frame still waiting for the GUI thread means the screen is behind: drop this one.
void UsbVideo::_onFrame(const uvc_frame *frame)
{
    if (!frame || !frame->data || frame->data_bytes == 0 || _framePending.load()) {
        return;
    }

    QVideoFrame videoFrame;
    if (_mjpeg) {
        // Qt's libjpeg-turbo supplies the standard Huffman tables that UVC MJPEG frames usually omit
        const QImage image = QImage::fromData(static_cast<const uchar *>(frame->data), static_cast<int>(frame->data_bytes), "JPG");
        if (image.isNull()) {
            if (++_decodeErrors % 30 == 1) {
                qCWarning(UsbVideoLog) << "MJPEG frame did not decode," << frame->data_bytes << "bytes";
            }
            return;
        }
        videoFrame = QVideoFrame(image);
    } else {
        const QVideoFrameFormat format(QSize(int(frame->width), int(frame->height)), QVideoFrameFormat::Format_YUYV);
        videoFrame = QVideoFrame(format);
        if (!videoFrame.map(QVideoFrame::WriteOnly)) {
            return;
        }
        const size_t srcStride = frame->step ? frame->step : size_t(frame->width) * 2;
        const size_t dstStride = size_t(videoFrame.bytesPerLine(0));
        const size_t rowBytes = qMin(srcStride, dstStride);
        const uchar *src = static_cast<const uchar *>(frame->data);
        uchar *dst = videoFrame.bits(0);
        for (uint32_t y = 0; y < frame->height && (y + 1) * srcStride <= frame->data_bytes; ++y) {
            std::memcpy(dst + y * dstStride, src + y * srcStride, rowBytes);
        }
        videoFrame.unmap();
    }

    _framePending = true;
    QMetaObject::invokeMethod(this, [this, videoFrame]() {
        _framePending = false;
        if (_streaming) {
            _deliver(videoFrame);
        }
    }, Qt::QueuedConnection);
}

#endif
