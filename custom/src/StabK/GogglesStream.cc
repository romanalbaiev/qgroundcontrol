#include "GogglesStream.h"

#include <android/log.h>
#include <media/NdkImage.h>
#include <media/NdkImageReader.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>
#include <unistd.h>

#define GLOG(...) __android_log_print(ANDROID_LOG_INFO, "StabK.Goggles", __VA_ARGS__)
#define GWARN(...) __android_log_print(ANDROID_LOG_WARN, "StabK.Goggles", __VA_ARGS__)

namespace StabKGoggles {

namespace {
constexpr size_t kReadSize = 16384;   ///< the accessory function's bulk request size
constexpr int64_t kInputWaitUs = 50000;
constexpr int64_t kKeyWaitUs = 3000000;   ///< no IDR for this long: decode anyway (intra refresh)

// MediaCodecInfo.CodecCapabilities colour formats seen in byte-buffer output
constexpr int32_t kColorPlanar = 19;               ///< I420
constexpr int32_t kColorPackedPlanar = 20;
constexpr int32_t kColorSemiPlanar = 21;           ///< NV12
constexpr int32_t kColorPackedSemiPlanar = 39;
constexpr int32_t kColorQcomSemiPlanar = 0x7FA30C00;
constexpr int32_t kColorQcomSemiPlanar32m = 0x7FA30C04;   ///< NV12, stride 128-aligned, rows 32-aligned
constexpr int32_t kColorFlexible = 0x7F420888;

int32_t alignUp(int32_t v, int32_t a) { return (v + a - 1) / a * a; }
constexpr int kMaxImages = 4;

int64_t nowUs()
{
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
} // namespace

struct Stream::Codec
{
    AMediaCodec *codec = nullptr;
    AImageReader *reader = nullptr;   ///< only in surface mode
    int width = 0;
    int height = 0;
    // Byte-buffer mode: layout from the output format
    int32_t color = -1;
    int32_t stride = 0;
    int32_t sliceHeight = 0;
    int32_t cropLeft = 0;
    int32_t cropTop = 0;
    int32_t cropRight = -1;
    int32_t cropBottom = -1;
};

std::shared_ptr<Stream> Stream::start(int fd)
{
    const int own = ::dup(fd);
    if (own < 0) {
        return {};
    }
    std::shared_ptr<Stream> s(new Stream());
    s->_fd = own;
    s->_self = s;
    s->_link.send = [raw = s.get()](const std::vector<uint8_t> &bytes) { raw->_send(bytes); };
    s->_link.onVideo = [raw = s.get()](const uint8_t *d, size_t n) { raw->_units.feed(d, n); };
    s->_units.onAccessUnit = [raw = s.get()](const std::vector<uint8_t> &au, bool key) { raw->_onAccessUnit(au, key); };
    // The thread keeps the stream alive: stop() does not have to wait for a read() that never returns
    std::thread([s]() { s->_run(); }).detach();
    return s;
}

Stream::~Stream()
{
    _closeCodec();
    if (_fd >= 0) {
        ::close(_fd);
    }
}

void Stream::stop()
{
    _stop = true;
    for (int i = 0; i < 100 && !_done; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::lock_guard<std::mutex> lock(_mutex);
    _handler = nullptr; // nothing more goes to the GUI, even from a thread that is still finishing
}

void Stream::setPictureHandler(std::function<void(const Picture &)> handler)
{
    std::lock_guard<std::mutex> lock(_mutex);
    _handler = std::move(handler);
}

std::string Stream::error() const
{
    std::lock_guard<std::mutex> lock(_mutex);
    return _error;
}

void Stream::_setError(const std::string &e)
{
    {
        std::lock_guard<std::mutex> lock(_mutex);
        _error = e;
    }
    GWARN("%s", e.c_str());
}

void Stream::_send(const std::vector<uint8_t> &bytes)
{
    if (_stop) {
        return;
    }
    std::lock_guard<std::mutex> lock(_writeMutex);
    size_t off = 0;
    while (off < bytes.size()) {
        const ssize_t n = ::write(_fd, bytes.data() + off, bytes.size() - off);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            _setError(std::string("USB write: ") + std::strerror(errno));
            return;
        }
        off += size_t(n);
    }
}

void Stream::tick()
{
    // The goggles ping once a second once they take us for the app; while they do not, register again
    const uint32_t hb = _link.heartbeats;
    if (hb != _lastHeartbeats) {
        _lastHeartbeats = hb;
        _ticksWithoutPing = 0;
        return;
    }
    if (++_ticksWithoutPing >= 2 && !_stop) {
        std::lock_guard<std::mutex> lock(_requestMutex);
        _link.sendKeepAlive();
    }
}

void Stream::_run()
{
    GLOG("goggles stream started");
    {
        std::lock_guard<std::mutex> lock(_requestMutex);
        _link.sendRegistration();
    }
    std::vector<uint8_t> buf(kReadSize);
    while (!_stop) {
        const ssize_t n = ::read(_fd, buf.data(), buf.size());
        if (_stop) {
            break;
        }
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            _setError(std::string("USB read: ") + std::strerror(errno));
            _failed = true;
            break;
        }
        if (n == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            continue;
        }
        _bytesIn += uint64_t(n);
        _link.feed(buf.data(), size_t(n));
        if (_units.hevcSeen()) {
            _hevc = true;
        }
        _drain();
    }
    _closeCodec();
    GLOG("goggles stream ended");
    _done = true;
}

void Stream::_onAccessUnit(const std::vector<uint8_t> &au, bool keyframe)
{
    if (keyframe) {
        ++_keyframes;
    }
    if (_units.sps().empty() || _units.pps().empty()) {
        return; // the decoder needs the parameter sets first
    }
    // Start (and restart after a lost picture) on an IDR: P-frames on an empty reference are green garbage
    if (_waitKey) {
        if (_waitKeySince == 0) {
            _waitKeySince = nowUs();
        }
        if (!keyframe && nowUs() - _waitKeySince < kKeyWaitUs) {
            ++_skipped;
            return;
        }
        _waitKey = false;
        _waitKeySince = 0;
    }
    if (_restartCodec) {
        _restartCodec = false;
        _closeCodec();
        _waitKey = true;
    }
    if (_codec && _units.sps() != _configuredSps) {
        GLOG("new SPS: restarting the decoder");
        _closeCodec();
    }
    if (!_codec && !_configure()) {
        return;
    }
    AMediaCodec *codec = _codec->codec;
    _drain();
    const ssize_t idx = AMediaCodec_dequeueInputBuffer(codec, kInputWaitUs);
    if (idx < 0) {
        ++_dropped; // decoder full: drop this picture and the ones that refer to it
        _waitKey = true;
        _drain();
        return;
    }
    size_t capacity = 0;
    uint8_t *in = AMediaCodec_getInputBuffer(codec, size_t(idx), &capacity);
    if (!in || capacity < au.size()) {
        ++_dropped;
        _waitKey = true;
        (void) AMediaCodec_queueInputBuffer(codec, size_t(idx), 0, 0, nowUs(), 0);
        return;
    }
    std::memcpy(in, au.data(), au.size());
    int64_t pts = nowUs();
    if (pts <= _pts) {
        pts = _pts + 1;
    }
    _pts = pts;
    if (AMediaCodec_queueInputBuffer(codec, size_t(idx), 0, au.size(), uint64_t(pts), 0) != AMEDIA_OK) {
        ++_decodeErrors;
    }
    _drain();
}

bool Stream::_configure()
{
    int w = 0;
    int h = 0;
    if (!spsPictureSize(_units.sps(), w, h)) {
        if (++_decodeErrors % 30 == 1) {
            _setError("SPS не розібрано");
        }
        return false;
    }
    auto c = std::make_unique<Codec>();
    c->width = w;
    c->height = h;

    ANativeWindow *window = nullptr;
    if (_useSurface) {
    if (AImageReader_new(w, h, AIMAGE_FORMAT_YUV_420_888, kMaxImages, &c->reader) != AMEDIA_OK || !c->reader) {
        _setError("AImageReader не створено");
        return false;
    }
    AImageReader_ImageListener listener {};
    listener.context = this;
    listener.onImageAvailable = [](void *context, AImageReader *reader) {
        Stream *self = static_cast<Stream *>(context);
        AImage *image = nullptr;
        if (AImageReader_acquireLatestImage(reader, &image) != AMEDIA_OK || !image) {
            return;
        }
        int32_t width = 0;
        int32_t height = 0;
        (void) AImage_getWidth(image, &width);
        (void) AImage_getHeight(image, &height);
        AImageCropRect crop {};
        if (AImage_getCropRect(image, &crop) == AMEDIA_OK && crop.right > crop.left && crop.bottom > crop.top) {
            width = std::min(width, crop.right - crop.left);
            height = std::min(height, crop.bottom - crop.top);
        }
        Picture p;
        p.width = width;
        p.height = height;
        uint8_t *data[3] = {};
        int len[3] = {};
        int32_t rowStride[3] = {};
        int32_t pixelStride[3] = {};
        bool ok = true;
        for (int i = 0; i < 3; ++i) {
            ok = ok && AImage_getPlaneData(image, i, &data[i], &len[i]) == AMEDIA_OK
                 && AImage_getPlaneRowStride(image, i, &rowStride[i]) == AMEDIA_OK
                 && AImage_getPlanePixelStride(image, i, &pixelStride[i]) == AMEDIA_OK;
        }
        if (ok && width > 0 && height > 0) {
            p.y = data[0];
            p.u = data[1];
            p.v = data[2];
            p.yStride = rowStride[0];
            p.uvStride = rowStride[1];
            p.uvPixelStride = pixelStride[1];
            ++self->_pictures;
            std::lock_guard<std::mutex> lock(self->_mutex);
            if (self->_handler) {
                self->_handler(p);
            }
        }
        AImage_delete(image);
    };
    if (AImageReader_setImageListener(c->reader, &listener) != AMEDIA_OK) {
        _setError("AImageReader: listener");
        AImageReader_delete(c->reader);
        return false;
    }
    if (AImageReader_getWindow(c->reader, &window) != AMEDIA_OK || !window) {
        _setError("AImageReader: window");
        AImageReader_delete(c->reader);
        return false;
    }
    } // _useSurface

    c->codec = AMediaCodec_createDecoderByType("video/avc");
    if (!c->codec) {
        _setError("немає апаратного декодера H.264");
        if (c->reader) {
            AImageReader_delete(c->reader);
        }
        return false;
    }

    // Low-latency hints first (Android 11+ and the vendors' own keys); without them if the decoder objects
    bool configured = false;
    for (int attempt = 0; attempt < 2 && !configured; ++attempt) {
        AMediaFormat *format = AMediaFormat_new();
        AMediaFormat_setString(format, AMEDIAFORMAT_KEY_MIME, "video/avc");
        AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_WIDTH, w);
        AMediaFormat_setInt32(format, AMEDIAFORMAT_KEY_HEIGHT, h);
        AMediaFormat_setBuffer(format, "csd-0", const_cast<uint8_t *>(_units.sps().data()), _units.sps().size());
        AMediaFormat_setBuffer(format, "csd-1", const_cast<uint8_t *>(_units.pps().data()), _units.pps().size());
        if (attempt == 0) {
            AMediaFormat_setInt32(format, "low-latency", 1);
            AMediaFormat_setInt32(format, "priority", 0);
            AMediaFormat_setInt32(format, "vendor.qti-ext-dec-low-latency.enable", 1);
            AMediaFormat_setInt32(format, "vendor.rtc-ext-dec-low-latency.enable", 1);
            AMediaFormat_setInt32(format, "vendor.low-latency.enable", 1);
        }
        configured = AMediaCodec_configure(c->codec, format, window, nullptr, 0) == AMEDIA_OK
                     && AMediaCodec_start(c->codec) == AMEDIA_OK;
        AMediaFormat_delete(format);
        if (!configured) {
            GWARN("decoder configure failed (attempt %d)", attempt + 1);
            (void) AMediaCodec_stop(c->codec);
        }
    }
    if (!configured) {
        _setError("декодер H.264 не запустився");
        AMediaCodec_delete(c->codec);
        if (c->reader) {
            AImageReader_delete(c->reader);
        }
        return false;
    }
    GLOG("decoder started %dx%d, output %s", w, h, _useSurface ? "image reader" : "byte buffers");
    _width = w;
    _height = h;
    _configuredSps = _units.sps();
    _codec = std::move(c);
    return true;
}

void Stream::_drain()
{
    if (!_codec) {
        return;
    }
    for (int guard = 0; guard < 16; ++guard) {
        AMediaCodecBufferInfo info {};
        const ssize_t out = AMediaCodec_dequeueOutputBuffer(_codec->codec, &info, 0);
        if (out >= 0) {
            const bool surface = _codec->reader != nullptr;
            if (!surface && !_restartCodec) {
                _emitBuffer(size_t(out), info);
            }
            // Surface mode renders into the image reader: onImageAvailable takes it from there
            (void) AMediaCodec_releaseOutputBuffer(_codec->codec, size_t(out), surface);
            continue;
        }
        if (out == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
            if (!_codec->reader) {
                _readOutputFormat();
            }
            continue;
        }
        if (out == AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) {
            continue;
        }
        break; // AMEDIACODEC_INFO_TRY_AGAIN_LATER or an error
    }
}

// Byte-buffer mode: where the planes are, as the decoder says
void Stream::_readOutputFormat()
{
    AMediaFormat *f = AMediaCodec_getOutputFormat(_codec->codec);
    if (!f) {
        return;
    }
    Codec &c = *_codec;
    int32_t v = 0;
    if (AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_COLOR_FORMAT, &v)) c.color = v;
    if (AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_WIDTH, &v) && v > 0) c.width = v;
    if (AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_HEIGHT, &v) && v > 0) c.height = v;
    if (AMediaFormat_getInt32(f, "stride", &v)) c.stride = v;
    if (AMediaFormat_getInt32(f, "slice-height", &v)) c.sliceHeight = v;
    if (AMediaFormat_getInt32(f, "crop-left", &v)) c.cropLeft = v;
    if (AMediaFormat_getInt32(f, "crop-top", &v)) c.cropTop = v;
    if (AMediaFormat_getInt32(f, "crop-right", &v)) c.cropRight = v;
    if (AMediaFormat_getInt32(f, "crop-bottom", &v)) c.cropBottom = v;
    GLOG("decoder output: %s", AMediaFormat_toString(f));
    AMediaFormat_delete(f);
    _colorFormat = c.color;

    switch (c.color) {
    case kColorPlanar: case kColorPackedPlanar:
    case kColorSemiPlanar: case kColorPackedSemiPlanar:
    case kColorQcomSemiPlanar: case kColorQcomSemiPlanar32m: case kColorFlexible:
        break;
    default:
        // Tiled or private layout: let the image reader convert it
        _setError("вихід декодера 0x" + [](int32_t x) { char b[16]; snprintf(b, sizeof(b), "%X", unsigned(x)); return std::string(b); }(c.color)
                  + " — перемикаюсь на ImageReader");
        _useSurface = true;
        _restartCodec = true;
        break;
    }
}

void Stream::_emitBuffer(size_t index, const AMediaCodecBufferInfo &info)
{
    const Codec &c = *_codec;
    if (c.color < 0) {
        return; // the format has not been announced yet
    }
    size_t size = 0;
    uint8_t *buf = AMediaCodec_getOutputBuffer(c.codec, index, &size);
    if (!buf || info.size <= 0 || size_t(info.offset) + size_t(info.size) > size) {
        return;
    }
    const uint8_t *base = buf + info.offset;
    const size_t avail = size_t(info.size);
    const int w = c.cropRight >= 0 ? c.cropRight - c.cropLeft + 1 : c.width;
    const int h = c.cropBottom >= 0 ? c.cropBottom - c.cropTop + 1 : c.height;
    int32_t stride = c.stride > 0 ? c.stride : c.width;
    int32_t slice = c.sliceHeight > 0 ? c.sliceHeight : c.height;
    if (c.color == kColorQcomSemiPlanar32m) {
        stride = std::max(stride, alignUp(c.width, 128));
        slice = std::max(slice, alignUp(c.height, 32));
    }
    if (w <= 0 || h <= 0 || stride < w || slice < h) {
        return;
    }
    Picture p;
    p.width = w;
    p.height = h;
    p.yStride = stride;
    p.y = base + size_t(c.cropTop) * size_t(stride) + size_t(c.cropLeft);
    const uint8_t *chroma = base + size_t(stride) * size_t(slice);
    const bool planar = c.color == kColorPlanar || c.color == kColorPackedPlanar;
    if (planar) {
        const size_t uvStride = size_t(stride) / 2;
        const size_t uvPlane = uvStride * size_t(slice / 2);
        if (size_t(stride) * size_t(slice) + 2 * uvPlane > avail) {
            return;
        }
        const size_t off = size_t(c.cropTop / 2) * uvStride + size_t(c.cropLeft / 2);
        p.u = chroma + off;
        p.v = chroma + uvPlane + off;
        p.uvStride = int(uvStride);
        p.uvPixelStride = 1;
    } else {
        if (size_t(stride) * size_t(slice) + size_t(stride) * size_t((h + 1) / 2) > avail + size_t(stride)) {
            return; // the last chroma row may lack its padding
        }
        p.u = chroma + size_t(c.cropTop / 2) * size_t(stride) + size_t(c.cropLeft & ~1);
        p.v = p.u + 1;
        p.uvStride = stride;
        p.uvPixelStride = 2;
    }
    ++_pictures;
    std::lock_guard<std::mutex> lock(_mutex);
    if (_handler) {
        _handler(p);
    }
}

void Stream::_closeCodec()
{
    if (!_codec) {
        return;
    }
    if (_codec->codec) {
        (void) AMediaCodec_stop(_codec->codec);
        AMediaCodec_delete(_codec->codec);
    }
    if (_codec->reader) {
        AImageReader_delete(_codec->reader); // waits for a listener call in progress
    }
    _codec.reset();
    _configuredSps.clear();
}

} // namespace StabKGoggles
