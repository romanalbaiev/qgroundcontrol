#include "LibVlcVideoReceiver.h"

#include "QGCLoggingCategory.h"

#include <QtCore/QMetaObject>
#include <QtCore/QMutexLocker>
#include <QtGui/QImage>
#include <QtMultimedia/QVideoFrame>
#include <QtMultimedia/QVideoSink>

#include <cstring>

// The libVLC headers use POSIX ssize_t, which MSVC does not define.
#ifdef _MSC_VER
#include <BaseTsd.h>
typedef SSIZE_T ssize_t;
#endif
#include <vlc/vlc.h>

QGC_LOGGING_CATEGORY(LibVlcVideoReceiverLog, "VideoReceiver.LibVlc")

namespace {
// Options for libVLC itself. vmem: frames come to us, nothing is drawn by libVLC; no audio.
// The camera needs UDP for the video (confirmed on hardware), libVLC's default transport.
const char *const kVlcArgs[] = {
    "--vout=vmem",
    "--aout=dummy",
    "--no-audio",
    "--no-video-title-show",
    "--network-caching=300",
};
} // namespace

libvlc_instance_t *LibVlcVideoReceiver::_instance()
{
    // One instance for the whole process: libVLC instances are heavy and the app has one video.
    static libvlc_instance_t *instance = libvlc_new(int(sizeof(kVlcArgs) / sizeof(kVlcArgs[0])), kVlcArgs);
    if (!instance) {
        qCCritical(LibVlcVideoReceiverLog) << "libvlc_new failed - libVLC plugins not found next to the executable?";
    }
    return instance;
}

LibVlcVideoReceiver::LibVlcVideoReceiver(QObject *parent)
    : VideoReceiver(parent)
{
}

LibVlcVideoReceiver::~LibVlcVideoReceiver()
{
    stop();
}

VideoReceiver *LibVlcVideoReceiver::createVideoReceiver(QObject *parent)
{
    return new LibVlcVideoReceiver(parent);
}

void LibVlcVideoReceiver::start(uint32_t timeout)
{
    Q_UNUSED(timeout);
    qCDebug(LibVlcVideoReceiverLog) << Q_FUNC_INFO << _uri;

    if (_player) {
        emit onStartComplete(STATUS_INVALID_STATE);
        return;
    }
    if (_uri.isEmpty()) {
        emit onStartComplete(STATUS_INVALID_URL);
        return;
    }
    libvlc_instance_t *vlc = _instance();
    if (!vlc) {
        emit onStartComplete(STATUS_FAIL);
        return;
    }

    // libVLC 3.0.20 cannot open this camera's RTSP URL with a trailing slash ("stream=0/"):
    // checked in VLC on the target PC, 30.12.2026 - "stream=0" plays, "stream=0/" fails to open.
    QString uri = _uri;
    if (uri.startsWith(QLatin1String("rtsp://"), Qt::CaseInsensitive)) {
        while (uri.endsWith(QLatin1Char('/'))) {
            uri.chop(1);
        }
    }
    qCDebug(LibVlcVideoReceiverLog) << "opening" << uri;

    libvlc_media_t *media = libvlc_media_new_location(vlc, uri.toUtf8().constData());
    if (!media) {
        emit onStartComplete(STATUS_INVALID_URL);
        return;
    }
    // Low latency: libVLC buffers about 1 s of network input by default before showing anything.
    libvlc_media_add_option(media, ":network-caching=150");
    libvlc_media_add_option(media, ":clock-jitter=0");
    libvlc_media_add_option(media, ":clock-synchro=0");
    libvlc_media_add_option(media, ":avcodec-hw=any");

    _player = libvlc_media_player_new_from_media(media);
    libvlc_media_release(media);
    if (!_player) {
        emit onStartComplete(STATUS_FAIL);
        return;
    }

    _frames = 0;
    libvlc_event_manager_t *events = libvlc_media_player_event_manager(_player);
    for (const libvlc_event_type_t type : {libvlc_MediaPlayerOpening, libvlc_MediaPlayerBuffering,
                                          libvlc_MediaPlayerPlaying, libvlc_MediaPlayerEncounteredError,
                                          libvlc_MediaPlayerEndReached, libvlc_MediaPlayerStopped,
                                          libvlc_MediaPlayerVout}) {
        (void) libvlc_event_attach(events, type, onVlcEvent, this);
    }

    libvlc_video_set_format_callbacks(_player, setupFormat, cleanupFormat);
    libvlc_video_set_callbacks(_player, lockFrame, unlockFrame, displayFrame, this);

    if (libvlc_media_player_play(_player) != 0) {
        qCWarning(LibVlcVideoReceiverLog) << "libvlc_media_player_play failed for" << _uri;
        stop();
        emit onStartComplete(STATUS_FAIL);
        return;
    }

    setStarted(true);
    emit streamingChanged(true);
    emit onStartComplete(STATUS_OK);
}

void LibVlcVideoReceiver::stop()
{
    if (!_player) {
        return;
    }
    // Blocks until libVLC has finished with the vmem callbacks, so no frame arrives after this.
    libvlc_media_player_stop(_player);
    libvlc_media_player_release(_player);
    _player = nullptr;

    setStarted(false);
    emit streamingChanged(false);
    emit onStopComplete(STATUS_OK);
}

void LibVlcVideoReceiver::startDecoding(void *sink)
{
    if (!sink) {
        qCCritical(LibVlcVideoReceiverLog) << "video sink is NULL";
        emit onStartDecodingComplete(STATUS_FAIL);
        return;
    }
    _videoSink = reinterpret_cast<QVideoSink *>(sink);
    emit decodingChanged(true);
    emit onStartDecodingComplete(STATUS_OK);
}

void LibVlcVideoReceiver::stopDecoding()
{
    _videoSink = nullptr;
    emit decodingChanged(false);
    emit onStopDecodingComplete(STATUS_OK);
}

void LibVlcVideoReceiver::startRecording(const QString &videoFile, VideoReceiver::FILE_FORMAT format)
{
    Q_UNUSED(videoFile);
    Q_UNUSED(format);
    emit onStartRecordingComplete(STATUS_NOT_IMPLEMENTED);
}

void LibVlcVideoReceiver::stopRecording()
{
    emit onStopRecordingComplete(STATUS_NOT_IMPLEMENTED);
}

void LibVlcVideoReceiver::takeScreenshot(const QString &imageFile)
{
    Q_UNUSED(imageFile);
    emit onTakeScreenshotComplete(STATUS_NOT_IMPLEMENTED);
}

// --- vmem callbacks: run on libVLC's threads -------------------------------------------------

unsigned LibVlcVideoReceiver::setupFormat(void **opaque, char *chroma, unsigned *width, unsigned *height,
                                          unsigned *pitches, unsigned *lines)
{
    auto *self = static_cast<LibVlcVideoReceiver *>(*opaque);
    QMutexLocker lock(&self->_bufferMutex);

    // RGBA in memory order is what QImage::Format_RGBA8888 reads, so no conversion is needed.
    std::memcpy(chroma, "RGBA", 4);
    self->_width = *width;
    self->_height = *height;
    self->_pitch = self->_width * 4;
    self->_buffer.resize(int(self->_pitch * self->_height));

    pitches[0] = self->_pitch;
    lines[0] = self->_height;

    // The buffer may be taller than the picture (libVLC pads it); the visible size is read per frame.
    return 1;
}

void LibVlcVideoReceiver::cleanupFormat(void *opaque)
{
    auto *self = static_cast<LibVlcVideoReceiver *>(opaque);
    QMutexLocker lock(&self->_bufferMutex);
    self->_buffer.clear();
}

void *LibVlcVideoReceiver::lockFrame(void *opaque, void **planes)
{
    auto *self = static_cast<LibVlcVideoReceiver *>(opaque);
    self->_bufferMutex.lock();
    planes[0] = self->_buffer.data();
    return nullptr;
}

void LibVlcVideoReceiver::unlockFrame(void *opaque, void *picture, void *const *planes)
{
    Q_UNUSED(picture);
    Q_UNUSED(planes);
    auto *self = static_cast<LibVlcVideoReceiver *>(opaque);
    self->_bufferMutex.unlock();
}

void LibVlcVideoReceiver::displayFrame(void *opaque, void *picture)
{
    Q_UNUSED(picture);
    auto *self = static_cast<LibVlcVideoReceiver *>(opaque);

    // Visible size comes from libVLC, not from the buffer, which may be padded (640x360 shows as 640x386).
    unsigned visibleWidth = 0;
    unsigned visibleHeight = 0;
    if (self->_player) {
        libvlc_video_get_size(self->_player, 0, &visibleWidth, &visibleHeight);
    }

    const int n = ++self->_frames;
    if ((n == 1) || (n % 300 == 0)) {
        qCDebug(LibVlcVideoReceiverLog) << "frame" << n << visibleWidth << "x" << visibleHeight;
    }

    // The buffer is reused for the next frame, so the picture is copied out before it goes on.
    QImage frame;
    {
        QMutexLocker lock(&self->_bufferMutex);
        if ((visibleWidth == 0) || (visibleHeight == 0) || (visibleWidth > self->_width)
            || (visibleHeight > self->_height)) {
            return;
        }
        frame = QImage(self->_buffer.constData(), int(visibleWidth), int(visibleHeight), int(self->_pitch),
                       QImage::Format_RGBA8888)
                    .copy();
    }
    if (frame.size() != self->_lastSize) {
        self->_lastSize = frame.size();
        QMetaObject::invokeMethod(self, [self, size = frame.size()]() { emit self->videoSizeChanged(size); },
                                  Qt::QueuedConnection);
    }
    self->_deliverFrame(frame);
}

void LibVlcVideoReceiver::onVlcEvent(const struct libvlc_event_t *event, void *opaque)
{
    auto *self = static_cast<LibVlcVideoReceiver *>(opaque);
    switch (event->type) {
    case libvlc_MediaPlayerOpening:
        qCDebug(LibVlcVideoReceiverLog) << "libVLC: opening";
        break;
    case libvlc_MediaPlayerBuffering:
        break;
    case libvlc_MediaPlayerPlaying:
        qCDebug(LibVlcVideoReceiverLog) << "libVLC: playing";
        break;
    case libvlc_MediaPlayerVout:
        qCDebug(LibVlcVideoReceiverLog) << "libVLC: video outputs" << event->u.media_player_vout.new_count;
        break;
    case libvlc_MediaPlayerEncounteredError:
        qCWarning(LibVlcVideoReceiverLog) << "libVLC: error opening or playing" << self->_uri
                                          << "frames so far" << self->_frames.load();
        break;
    case libvlc_MediaPlayerEndReached:
        qCWarning(LibVlcVideoReceiverLog) << "libVLC: stream ended, frames" << self->_frames.load();
        break;
    case libvlc_MediaPlayerStopped:
        qCDebug(LibVlcVideoReceiverLog) << "libVLC: stopped, frames" << self->_frames.load();
        break;
    default:
        break;
    }
}

void LibVlcVideoReceiver::_deliverFrame(const QImage &frame)
{
    // Only the newest frame goes to the GUI thread. If the previous one has not been shown yet it
    // is replaced, not queued behind: a queue of stale frames is what turns into growing latency.
    {
        QMutexLocker lock(&_pendingMutex);
        _pendingFrame = frame;
        if (_framePosted) {
            return;
        }
        _framePosted = true;
    }
    QMetaObject::invokeMethod(
        this,
        [this]() {
            QImage latest;
            {
                QMutexLocker lock(&_pendingMutex);
                latest = std::move(_pendingFrame);
                _pendingFrame = QImage();
                _framePosted = false;
            }
            if (_videoSink && !latest.isNull()) {
                _videoSink->setVideoFrame(QVideoFrame(latest));
            }
        },
        Qt::QueuedConnection);
}
