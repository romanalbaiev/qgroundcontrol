#pragma once

#include "GogglesLink.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

struct AMediaCodecBufferInfo;

/// Android only (NDK, no Qt): live video from DJI Goggles 2 on the USB accessory descriptor that
/// UsbManager.openAccessory() gave us. A reader thread speaks StabKGoggles::Link, cuts the H.264
/// into pictures and decodes them with the hardware decoder (AMediaCodec) into an AImageReader;
/// each picture comes out as YUV 4:2:0 planes through onPicture, on a thread of the image reader.
namespace StabKGoggles {

struct Picture
{
    int width = 0;
    int height = 0;
    const uint8_t *y = nullptr;
    const uint8_t *u = nullptr;
    const uint8_t *v = nullptr;
    int yStride = 0;
    int uvStride = 0;
    int uvPixelStride = 1;   ///< 2: U and V interleaved (NV12 when v == u + 1, NV21 when u == v + 1)
};

class Stream
{
public:
    /// fd stays owned by the caller (the ParcelFileDescriptor) and must stay open until stop() returns
    static std::shared_ptr<Stream> start(int fd);
    ~Stream();

    /// Ends the thread; does not wait longer than about a second if the descriptor keeps read() blocked
    void stop();

    /// Called on an image-reader thread; the planes are valid only during the call
    void setPictureHandler(std::function<void(const Picture &)> handler);

    /// From the GUI's once-a-second tick: answers the registration timing (keep-alive while no ping)
    void tick();

    // Status, read from any thread
    bool failed() const { return _failed; }
    std::string error() const;
    uint64_t bytesIn() const { return _bytesIn; }
    uint32_t pictures() const { return _pictures; }      ///< decoded
    uint32_t decodeErrors() const { return _decodeErrors; }
    bool hevc() const { return _hevc; }
    uint32_t keyframes() const { return _keyframes; }   ///< IDR pictures seen
    uint32_t skipped() const { return _skipped; }       ///< not decoded while waiting for an IDR
    uint32_t dropped() const { return _dropped; }       ///< decoder had no room
    int colorFormat() const { return _colorFormat; }    ///< byte-buffer output layout, -1 unknown
    bool imageReader() const { return _useSurface; }
    int width() const { return _width; }
    int height() const { return _height; }
    const Link &link() const { return _link; }

private:
    Stream() = default;
    struct Codec;

    void _run();
    void _send(const std::vector<uint8_t> &bytes);
    void _onAccessUnit(const std::vector<uint8_t> &au, bool keyframe);
    bool _configure();
    void _drain();
    void _readOutputFormat();
    void _emitBuffer(size_t index, const AMediaCodecBufferInfo &info);
    void _closeCodec();
    void _setError(const std::string &e);

    int _fd = -1;
    std::weak_ptr<Stream> _self;
    std::atomic<bool> _stop { false };
    std::atomic<bool> _done { false };
    std::atomic<bool> _failed { false };
    std::atomic<uint64_t> _bytesIn { 0 };
    std::atomic<uint32_t> _pictures { 0 };
    std::atomic<uint32_t> _decodeErrors { 0 };
    std::atomic<bool> _hevc { false };
    std::atomic<int> _width { 0 };
    std::atomic<int> _height { 0 };
    std::atomic<uint32_t> _lastHeartbeats { 0 };
    std::atomic<uint32_t> _keyframes { 0 };
    std::atomic<uint32_t> _skipped { 0 };
    std::atomic<uint32_t> _dropped { 0 };
    std::atomic<int> _colorFormat { -1 };
    std::atomic<bool> _useSurface { false };   ///< false: byte buffers (first try); true: AImageReader
    bool _restartCodec = false;
    bool _waitKey = true;
    int64_t _waitKeySince = 0;
    int _ticksWithoutPing = 0;
    bool _registered = false;

    mutable std::mutex _mutex;   ///< _error, _handler
    std::string _error;
    std::function<void(const Picture &)> _handler;
    std::mutex _writeMutex;
    std::mutex _requestMutex;    ///< Link requests (sequence numbers) from the reader thread and tick()

    Link _link;
    AccessUnits _units;
    std::vector<uint8_t> _configuredSps;
    std::unique_ptr<Codec> _codec;
    int64_t _pts = 0;
};

} // namespace StabKGoggles
