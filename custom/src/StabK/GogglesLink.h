#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

/// The "phone" side of DJI Goggles 2 on their USB-C port, without any platform code: what DJI Fly
/// says to the goggles so they start sending the live H.264 video, and how that video comes back.
///
/// Protocol as documented by METASTREAMER (github.com/350d/metastreamer, docs/protocol.md, tested
/// on Goggles 2 ZV900 + O3 Air Unit), YStreamer and OpenSquirrel; this is our own implementation.
///
///  - Everything on the link sits in 8-byte LogicLink headers: 55 CC port:u16 length:u32 (LE).
///  - Video comes on ports 0x574A / 0x574B as H.264 Annex-B, sometimes inside a DUML frame.
///  - DUML v1 goes to the goggles on port 0x5749; we are address 0x02 ("the app").
///  - After registration the goggles ping once a second (00:88, payload 19 ...) and stop the
///    video after about five missed answers, so every ping is answered and the registration is
///    repeated while no ping comes.
namespace StabKGoggles {

constexpr uint8_t kAppAddress = 0x02;
constexpr uint8_t kRegistrar = 0x3C;
constexpr uint8_t kTopicHost = 0x28;
constexpr uint16_t kPortToGoggles = 0x5749;
constexpr uint16_t kPortVideo = 0x574A;
constexpr uint16_t kPortVideoB = 0x574B;
constexpr uint8_t kFlagRequest = 0x40;
constexpr uint8_t kFlagResponse = 0x80;

uint8_t crc8(const uint8_t *data, size_t size);
uint16_t crc16(const uint8_t *data, size_t size);

/// One DUML v1 frame, already wrapped in its LogicLink header for the goggles
std::vector<uint8_t> dumlPacket(uint8_t dst, uint16_t seq, uint8_t flags, uint8_t cmdSet, uint8_t cmdId,
                                const uint8_t *payload, size_t size, uint8_t src = kAppAddress);

struct Duml
{
    uint8_t src = 0;
    uint8_t dst = 0;
    uint16_t seq = 0;
    uint8_t flags = 0;
    uint8_t cmdSet = 0;
    uint8_t cmdId = 0;
    const uint8_t *payload = nullptr;
    size_t size = 0;
};

/// A complete DUML v1 frame with both CRCs right, or false
bool parseDuml(const uint8_t *data, size_t size, Duml &out);

/// Reads the bytes from the goggles, answers them, and hands the video on.
/// Not thread-safe except the counters: feed() and register*() from one thread (or under one lock).
class Link
{
public:
    /// Raw H.264 Annex-B bytes, in order, cut anywhere
    std::function<void(const uint8_t *, size_t)> onVideo;
    /// Bytes for the goggles (already framed)
    std::function<void(const std::vector<uint8_t> &)> send;

    void feed(const uint8_t *data, size_t size);
    void reset();

    /// What DJI Fly sends when it connects: topic subscription, "APP" registration, app version
    void sendRegistration();
    /// Just the registration, to keep the goggles' retry counter from running out
    void sendKeepAlive();

    // Read from any thread
    std::atomic<uint64_t> videoBytes { 0 };
    std::atomic<uint64_t> otherBytes { 0 };
    std::atomic<uint32_t> dumlFrames { 0 };
    std::atomic<uint32_t> heartbeats { 0 };     ///< pings from the goggles: they see us as the app
    std::atomic<uint32_t> badFrames { 0 };
    std::atomic<int> linkQuality { -1 };        ///< video link to the air unit, %
    std::atomic<int> gogglesBattery { -1 };     ///< %
    std::string products() const;               ///< "ZV900, WM1695" as the goggles report them

private:
    void _onDuml(const Duml &d);
    void _reply(const Duml &d, const uint8_t *payload, size_t size);
    void _request(uint8_t dst, uint8_t cmdId, const uint8_t *payload, size_t size);
    void _noteProduct(const uint8_t *payload, size_t size);

    std::vector<uint8_t> _buf;
    uint16_t _seq = 1;
    mutable std::mutex _productsMutex;
    std::vector<std::string> _products;
};

/// Picture size from an H.264 SPS (with or without start code), cropping applied
bool spsPictureSize(const std::vector<uint8_t> &sps, int &width, int &height);

/// Cuts an H.264 Annex-B byte stream into access units (one picture each) for a decoder that wants
/// whole pictures, and keeps the last SPS and PPS for its configuration.
class AccessUnits
{
public:
    /// AU in Annex-B form (start codes kept); keyframe when it holds an IDR slice
    std::function<void(const std::vector<uint8_t> &, bool keyframe)> onAccessUnit;

    void feed(const uint8_t *data, size_t size);
    void reset();

    const std::vector<uint8_t> &sps() const { return _sps; }   ///< with start code
    const std::vector<uint8_t> &pps() const { return _pps; }   ///< with start code
    bool hevcSeen() const { return _hevcSeen; }
    uint32_t units() const { return _units; }

private:
    void _onNal(const uint8_t *nal, size_t size);   ///< without start code
    void _peekNextNal();
    void _flush();

    std::vector<uint8_t> _pending;   ///< bytes not yet cut into NAL units
    bool _synced = false;            ///< a start code was seen: _pending begins with a NAL
    bool _headerSeen = false;        ///< the NAL now arriving was already checked for a new picture
    std::vector<uint8_t> _au;        ///< the picture being assembled
    bool _auHasSlice = false;
    bool _auKey = false;
    std::vector<uint8_t> _sps;
    std::vector<uint8_t> _pps;
    bool _hevcSeen = false;
    uint32_t _units = 0;
};

} // namespace StabKGoggles
