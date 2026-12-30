#pragma once

#include <atomic>

#include <QtCore/QMutex>
#include <QtCore/QSize>
#include <QtCore/QString>
#include <QtCore/QVector>
#include <QtGui/QImage>

#include "VideoReceiver.h"

struct libvlc_instance_t;
struct libvlc_media_player_t;
struct libvlc_event_t;
class QVideoSink;

/// Video receiver on libVLC. libVLC owns the RTSP/UDP session (the same stack VLC uses); frames
/// come out as RGBA through the vmem callbacks and are handed to the QtMultimedia video sink.
class LibVlcVideoReceiver : public VideoReceiver
{
    Q_OBJECT

public:
    explicit LibVlcVideoReceiver(QObject *parent = nullptr);
    ~LibVlcVideoReceiver() override;

    static VideoReceiver *createVideoReceiver(QObject *parent);

public slots:
    void start(uint32_t timeout) override;
    void stop() override;
    void startDecoding(void *sink) override;
    void stopDecoding() override;
    void startRecording(const QString &videoFile, VideoReceiver::FILE_FORMAT format) override;
    void stopRecording() override;
    void takeScreenshot(const QString &imageFile) override;

private:
    // vmem callbacks, run on libVLC's own threads.
    static unsigned setupFormat(void **opaque, char *chroma, unsigned *width, unsigned *height,
                                unsigned *pitches, unsigned *lines);
    static void cleanupFormat(void *opaque);
    static void *lockFrame(void *opaque, void **planes);
    static void unlockFrame(void *opaque, void *picture, void *const *planes);
    static void displayFrame(void *opaque, void *picture);

    void _deliverFrame(const QImage &frame);

    // libVLC player events (opening, playing, errors), logged so a failed stream says why.
    static void onVlcEvent(const struct libvlc_event_t *event, void *opaque);

    static libvlc_instance_t *_instance();

    libvlc_media_player_t *_player = nullptr;
    QVideoSink *_videoSink = nullptr;

    QMutex _bufferMutex;
    QVector<uchar> _buffer;
    unsigned _width = 0;
    unsigned _height = 0;
    unsigned _pitch = 0;
    QSize _lastSize;
    std::atomic<int> _frames{0};

    QMutex _pendingMutex;
    QImage _pendingFrame;
    bool _framePosted = false;
};
