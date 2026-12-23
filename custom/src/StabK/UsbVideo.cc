#include "UsbVideo.h"

#include <QtCore/QLoggingCategory>
#include <QtCore/QSettings>
#include <QtGui/QImage>
#include <QtMultimedia/QVideoFrame>
#include <QtMultimedia/QVideoFrameFormat>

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
                      QJniObject::fromString(QStringLiteral("org.stabk.gcs.USB_VIDEO_PERMISSION")).object<jstring>());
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

struct Mode
{
    uvc_frame_format format;
    int width;
    int height;
    int fps;
};

// MJPEG first: a USB 2.0 card can carry 720p30 only compressed; 720p decodes fast enough on a tablet
constexpr Mode kModes[] = {
    { UVC_FRAME_FORMAT_MJPEG, 1280, 720, 30 },
    { UVC_FRAME_FORMAT_MJPEG, 1280, 720, 60 },
    { UVC_FRAME_FORMAT_MJPEG, 1920, 1080, 30 },
    { UVC_FRAME_FORMAT_MJPEG, 1280, 720, 25 },
    { UVC_FRAME_FORMAT_MJPEG, 1920, 1080, 25 },
    { UVC_FRAME_FORMAT_MJPEG, 1024, 768, 30 },
    { UVC_FRAME_FORMAT_MJPEG, 800, 600, 30 },
    { UVC_FRAME_FORMAT_MJPEG, 640, 480, 30 },
    { UVC_FRAME_FORMAT_YUYV, 720, 576, 25 },
    { UVC_FRAME_FORMAT_YUYV, 720, 480, 30 },
    { UVC_FRAME_FORMAT_YUYV, 640, 480, 30 },
    { UVC_FRAME_FORMAT_YUYV, 1280, 720, 10 },
};

} // namespace
#endif

UsbVideo::UsbVideo(QObject *parent)
    : QObject(parent)
{
    QSettings settings;
    settings.beginGroup(kGroup);
    _enabled = settings.value("enabled", true).toBool();
    settings.endGroup();

    _status = supported() ? tr("шукаю карту") : tr("лише на Android");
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
}

bool UsbVideo::supported() const
{
#ifdef STABK_USB_VIDEO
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
}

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
        _setState(false, tr("немає дозволу «Камера»: Налаштування Android → Програми → StabK-GCS → Дозволи"));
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

    uvc_stream_ctrl_t ctrl;
    const Mode *chosen = nullptr;
    for (const Mode &mode : kModes) {
        if (uvc_get_stream_ctrl_format_size(_devh, &ctrl, mode.format, mode.width, mode.height, mode.fps) == UVC_SUCCESS) {
            chosen = &mode;
            break;
        }
    }
    if (!chosen) {
        _setState(false, tr("карта не дає MJPEG чи YUYV у знайомих розмірах"));
        return false;
    }

    _mjpeg = chosen->format == UVC_FRAME_FORMAT_MJPEG;
    _framePending = false;
    _decodeErrors = 0;
    res = uvc_start_streaming(_devh, &ctrl, &UsbVideo::_frameCallback, this, 0);
    if (res != UVC_SUCCESS) {
        _setState(false, tr("потік не стартує (%1)").arg(QString::fromLatin1(uvc_strerror(res))));
        return false;
    }

    _streaming = true;
    _sinceFrame.restart();
    _format = QStringLiteral("%1 %2×%3 %4 к/с")
                  .arg(_mjpeg ? QStringLiteral("MJPEG") : QStringLiteral("YUYV"))
                  .arg(chosen->width).arg(chosen->height).arg(chosen->fps);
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
