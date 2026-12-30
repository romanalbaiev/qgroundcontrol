#include "GogglesLink.h"

#include <algorithm>
#include <cstring>

namespace StabKGoggles {

namespace {

constexpr uint8_t kCmdGeneral = 0x00;
constexpr uint8_t kCmdIdentity = 0x81;
constexpr uint8_t kCmdIdentityAck = 0x82;
constexpr uint8_t kCmdLink = 0x88;
constexpr uint8_t kCmdTopic = 0x99;
constexpr uint8_t kOpHeartbeat = 0x19;
constexpr uint8_t kOpHeartbeatAck = 0x1a;

constexpr size_t kLogicLinkHeader = 8;
constexpr size_t kDumlOverhead = 13;            ///< 11-byte header + CRC-16
constexpr size_t kMaxLogicLinkPayload = 1 << 20; ///< more means we lost the framing
constexpr size_t kMaxBuffered = 4 << 20;

// DJI Fly's app version as the goggles were shown it (YStreamer; the length counts a NUL that is not sent)
constexpr char kAppVersion[] = "1.21.1";

uint16_t le16(const uint8_t *p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t le32(const uint8_t *p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }

} // namespace

uint8_t crc8(const uint8_t *data, size_t size)
{
    unsigned c = 0x77;
    for (size_t i = 0; i < size; ++i) {
        c ^= data[i];
        for (int k = 0; k < 8; ++k) {
            c = (c & 1) ? (c >> 1) ^ 0x8C : (c >> 1);
        }
    }
    return uint8_t(c);
}

uint16_t crc16(const uint8_t *data, size_t size)
{
    unsigned c = 0x3692;
    for (size_t i = 0; i < size; ++i) {
        c ^= data[i];
        for (int k = 0; k < 8; ++k) {
            c = (c & 1) ? (c >> 1) ^ 0x8408 : (c >> 1);
        }
    }
    return uint16_t(c);
}

std::vector<uint8_t> dumlPacket(uint8_t dst, uint16_t seq, uint8_t flags, uint8_t cmdSet, uint8_t cmdId,
                                const uint8_t *payload, size_t size, uint8_t src)
{
    const size_t dumlSize = kDumlOverhead + size;
    std::vector<uint8_t> out;
    out.reserve(kLogicLinkHeader + dumlSize);
    out.push_back(0x55);
    out.push_back(0xCC);
    out.push_back(uint8_t(kPortToGoggles & 0xFF));
    out.push_back(uint8_t(kPortToGoggles >> 8));
    out.push_back(uint8_t(dumlSize & 0xFF));
    out.push_back(uint8_t((dumlSize >> 8) & 0xFF));
    out.push_back(0);
    out.push_back(0);

    const size_t start = out.size();
    out.push_back(0x55);
    out.push_back(uint8_t(dumlSize & 0xFF));
    out.push_back(uint8_t(((dumlSize >> 8) & 0x03) | (1 << 2))); // 10-bit length, version 1
    out.push_back(crc8(out.data() + start, 3));
    out.push_back(src);
    out.push_back(dst);
    out.push_back(uint8_t(seq & 0xFF));
    out.push_back(uint8_t(seq >> 8));
    out.push_back(flags);
    out.push_back(cmdSet);
    out.push_back(cmdId);
    if (size > 0 && payload) {
        out.insert(out.end(), payload, payload + size);
    }
    const uint16_t c = crc16(out.data() + start, out.size() - start);
    out.push_back(uint8_t(c & 0xFF));
    out.push_back(uint8_t(c >> 8));
    return out;
}

bool parseDuml(const uint8_t *data, size_t size, Duml &out)
{
    if (size < kDumlOverhead || data[0] != 0x55) {
        return false;
    }
    const size_t length = size_t(data[1]) | (size_t(data[2] & 0x03) << 8);
    if (length != size || (data[2] >> 2) != 1 || crc8(data, 3) != data[3]) {
        return false;
    }
    if (crc16(data, size - 2) != le16(data + size - 2)) {
        return false;
    }
    out.src = data[4];
    out.dst = data[5];
    out.seq = le16(data + 6);
    out.flags = data[8];
    out.cmdSet = data[9];
    out.cmdId = data[10];
    out.payload = data + 11;
    out.size = size - kDumlOverhead;
    return true;
}

// ---- Link -------------------------------------------------------------------------------------------

void Link::reset()
{
    _buf.clear();
    videoBytes = 0;
    otherBytes = 0;
    dumlFrames = 0;
    heartbeats = 0;
    badFrames = 0;
    linkQuality = -1;
    gogglesBattery = -1;
    std::lock_guard<std::mutex> lock(_productsMutex);
    _products.clear();
}

std::string Link::products() const
{
    std::lock_guard<std::mutex> lock(_productsMutex);
    std::string all;
    for (const std::string &p : _products) {
        if (!all.empty()) {
            all += ", ";
        }
        all += p;
    }
    return all;
}

void Link::feed(const uint8_t *data, size_t size)
{
    if (_buf.size() + size > kMaxBuffered) {
        _buf.clear(); // nothing but garbage without headers: start over
    }
    _buf.insert(_buf.end(), data, data + size);

    size_t i = 0;
    while (i + kLogicLinkHeader <= _buf.size()) {
        const uint8_t *h = _buf.data() + i;
        if (h[0] != 0x55 || h[1] != 0xCC) {
            ++i;
            continue;
        }
        const uint16_t port = le16(h + 2);
        const uint32_t length = le32(h + 4);
        if (length > kMaxLogicLinkPayload) {
            ++badFrames;
            ++i;
            continue;
        }
        if (i + kLogicLinkHeader + length > _buf.size()) {
            break; // wait for the rest
        }
        const uint8_t *in = h + kLogicLinkHeader;
        if (port == kPortVideo || port == kPortVideoB) {
            const uint8_t *video = in;
            size_t videoSize = length;
            // Sometimes the video sits in a DUML frame: its header says so (length and header CRC)
            if (length >= kDumlOverhead && in[0] == 0x55 && (size_t(in[1]) | (size_t(in[2] & 0x03) << 8)) == length
                && crc8(in, 3) == in[3]) {
                video = in + 11;
                videoSize = length - kDumlOverhead;
            }
            videoBytes += videoSize;
            if (videoSize > 0 && onVideo) {
                onVideo(video, videoSize);
            }
        } else {
            otherBytes += length;
            Duml d;
            if (parseDuml(in, length, d)) {
                ++dumlFrames;
                _onDuml(d);
            } else if (length >= kDumlOverhead && in[0] == 0x55) {
                ++badFrames;
            }
        }
        i += kLogicLinkHeader + length;
    }
    if (i > 0) {
        _buf.erase(_buf.begin(), _buf.begin() + std::ptrdiff_t(i));
    }
}

void Link::_onDuml(const Duml &d)
{
    if (d.src == kAppAddress) {
        return; // our own words coming back
    }
    const bool response = (d.flags & kFlagResponse) != 0;
    const bool wantsAnswer = !response && ((d.flags >> 5) & 0x03) != 0;
    static const uint8_t ok[1] = { 0 };

    // Telemetry the goggles push anyway
    if (d.cmdSet == 0x06 && d.cmdId == 0x1E && d.size > 4) {
        gogglesBattery = d.payload[4];
    } else if (d.cmdSet == 0x09 && d.cmdId == 0x08 && d.src == 0x0E && d.size > 0) {
        linkQuality = d.payload[0] & 0x7F;
    } else if (d.cmdSet == kCmdGeneral && (d.cmdId == kCmdIdentity || d.cmdId == kCmdIdentityAck)) {
        _noteProduct(d.payload, d.size);
    }

    if (d.cmdSet != kCmdGeneral) {
        if (wantsAnswer) {
            _reply(d, ok, sizeof(ok));
        }
        return;
    }
    if (response) {
        return;
    }
    const bool heartbeat = d.cmdId == kCmdLink && d.size >= 1 && d.payload[0] == kOpHeartbeat;
    if (heartbeat) {
        ++heartbeats;
    }
    if (!wantsAnswer) {
        return;
    }
    if (d.cmdId == kCmdIdentity) {
        // 49 bytes: status, "APP" in a 32-byte name, our host id, then the 8 bytes the goggles sent at 40
        uint8_t r[49] = {};
        std::memcpy(r + 1, "APP", 3);
        r[34] = kAppAddress;
        if (d.size >= 48) {
            std::memcpy(r + 41, d.payload + 40, 8);
        } else {
            r[41] = 0x05;
            r[42] = 0x1C;
        }
        _reply(d, r, sizeof(r));
    } else if (heartbeat) {
        static const uint8_t ack[5] = { kOpHeartbeatAck, 0, 0, 0, 0 };
        _reply(d, ack, sizeof(ack));
    } else {
        _reply(d, ok, sizeof(ok));
    }
}

void Link::_noteProduct(const uint8_t *payload, size_t size)
{
    // The product code sits in the first 32 bytes, as text ("ZV900" goggles, "WM1695" O3 air unit)
    const size_t end = std::min<size_t>(size, 33);
    size_t s = 0;
    while (s < end && !(payload[s] >= '0' && payload[s] <= 'Z')) {
        ++s;
    }
    size_t e = s;
    while (e < end && payload[e] >= 0x21 && payload[e] < 0x7F) {
        ++e;
    }
    if (e - s < 3) {
        return;
    }
    const std::string code(reinterpret_cast<const char *>(payload + s), e - s);
    if (code == "APP") {
        return;
    }
    std::lock_guard<std::mutex> lock(_productsMutex);
    if (std::find(_products.begin(), _products.end(), code) == _products.end() && _products.size() < 4) {
        _products.push_back(code);
    }
}

void Link::_reply(const Duml &d, const uint8_t *payload, size_t size)
{
    if (send) {
        send(dumlPacket(d.src, d.seq, kFlagResponse, d.cmdSet, d.cmdId, payload, size));
    }
}

void Link::_request(uint8_t dst, uint8_t cmdId, const uint8_t *payload, size_t size)
{
    if (send) {
        send(dumlPacket(dst, _seq++, kFlagRequest, kCmdGeneral, cmdId, payload, size));
    }
}

void Link::sendRegistration()
{
    // Subscribe to "camcap_common" like DJI Fly
    std::vector<uint8_t> topic { 0x02, 0x02, 0x00, 0x00, 0xd5, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x13, 0x00 };
    static const char name[] = "camcap_common";
    topic.push_back(uint8_t(sizeof(name) - 1));
    topic.push_back(0x00);
    topic.insert(topic.end(), name, name + sizeof(name) - 1);
    topic.insert(topic.end(), 4, 0x00);
    _request(kTopicHost, kCmdTopic, topic.data(), topic.size());

    sendKeepAlive();

    std::vector<uint8_t> version { 0x1d, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x01 };
    const size_t len = sizeof(kAppVersion) - 1;
    version.push_back(uint8_t(len + 1));
    version.push_back(0x00);
    version.insert(version.end(), kAppVersion, kAppVersion + len);
    _request(kRegistrar, kCmdLink, version.data(), version.size());
}

void Link::sendKeepAlive()
{
    // Register a V1 app device: add, type 3 / subtype 2, name "APP", host id 2
    static const uint8_t reg[14] = { 0x17, 0x00, 0x00, 0x23, 0x00, 'A', 'P', 'P', 0, 0, 0, 0, 0, kAppAddress };
    _request(kRegistrar, kCmdLink, reg, sizeof(reg));
}

// ---- SPS ----------------------------------------------------------------------------------------

namespace {

class BitReader
{
public:
    explicit BitReader(std::vector<uint8_t> rbsp) : _d(std::move(rbsp)) {}
    bool ok() const { return !_over; }
    uint32_t bit()
    {
        if (_pos >= _d.size() * 8) {
            _over = true;
            return 0;
        }
        const uint32_t b = (_d[_pos / 8] >> (7 - _pos % 8)) & 1;
        ++_pos;
        return b;
    }
    uint32_t bits(int n)
    {
        uint32_t v = 0;
        for (int i = 0; i < n; ++i) {
            v = (v << 1) | bit();
        }
        return v;
    }
    uint32_t ue()
    {
        int zeros = 0;
        while (bit() == 0) {
            if (++zeros > 31 || _over) {
                _over = true;
                return 0;
            }
        }
        return ((1u << zeros) - 1) + bits(zeros);
    }
    int32_t se()
    {
        const uint32_t k = ue();
        return (k & 1) ? int32_t((k + 1) / 2) : -int32_t(k / 2);
    }

private:
    std::vector<uint8_t> _d;
    size_t _pos = 0;
    bool _over = false;
};

void skipScalingList(BitReader &r, int size)
{
    int last = 8;
    int next = 8;
    for (int j = 0; j < size; ++j) {
        if (next != 0) {
            next = (last + r.se() + 256) % 256;
        }
        last = next == 0 ? last : next;
    }
}

} // namespace

bool spsPictureSize(const std::vector<uint8_t> &sps, int &width, int &height)
{
    size_t start = 0;
    while (start + 2 < sps.size() && !(sps[start] == 0 && sps[start + 1] == 0 && sps[start + 2] == 1)) {
        if (sps[start] != 0) {
            break; // no start code
        }
        ++start;
    }
    if (start + 2 < sps.size() && sps[start] == 0 && sps[start + 1] == 0 && sps[start + 2] == 1) {
        start += 3;
    } else {
        start = 0;
    }
    if (start >= sps.size() || (sps[start] & 0x1F) != 7) {
        return false;
    }
    // Drop emulation prevention bytes (00 00 03)
    std::vector<uint8_t> rbsp;
    rbsp.reserve(sps.size());
    int zeros = 0;
    for (size_t i = start + 1; i < sps.size(); ++i) {
        if (zeros >= 2 && sps[i] == 3) {
            zeros = 0;
            continue;
        }
        zeros = sps[i] == 0 ? zeros + 1 : 0;
        rbsp.push_back(sps[i]);
    }
    BitReader r(std::move(rbsp));
    const uint32_t profile = r.bits(8);
    (void) r.bits(16); // constraint flags, level
    (void) r.ue();     // sps id
    uint32_t chroma = 1;
    if (profile == 100 || profile == 110 || profile == 122 || profile == 244 || profile == 44 || profile == 83
        || profile == 86 || profile == 118 || profile == 128 || profile == 138 || profile == 139 || profile == 134
        || profile == 135) {
        chroma = r.ue();
        if (chroma == 3) {
            (void) r.bit(); // separate colour planes
        }
        (void) r.ue(); // bit depth luma
        (void) r.ue(); // bit depth chroma
        (void) r.bit(); // qpprime_y_zero_transform_bypass
        if (r.bit()) {  // seq_scaling_matrix_present
            for (int i = 0; i < (chroma != 3 ? 8 : 12); ++i) {
                if (r.bit()) {
                    skipScalingList(r, i < 6 ? 16 : 64);
                }
            }
        }
    }
    (void) r.ue(); // log2_max_frame_num
    const uint32_t pocType = r.ue();
    if (pocType == 0) {
        (void) r.ue();
    } else if (pocType == 1) {
        (void) r.bit();
        (void) r.se();
        (void) r.se();
        const uint32_t cycle = r.ue();
        for (uint32_t i = 0; i < cycle && i < 256; ++i) {
            (void) r.se();
        }
    }
    (void) r.ue(); // max_num_ref_frames
    (void) r.bit(); // gaps
    const uint32_t mbW = r.ue() + 1;
    const uint32_t mapH = r.ue() + 1;
    const uint32_t frameMbsOnly = r.bit();
    if (!frameMbsOnly) {
        (void) r.bit(); // mb_adaptive_frame_field
    }
    (void) r.bit(); // direct_8x8_inference
    uint32_t cropL = 0, cropR = 0, cropT = 0, cropB = 0;
    if (r.bit()) {
        cropL = r.ue();
        cropR = r.ue();
        cropT = r.ue();
        cropB = r.ue();
    }
    if (!r.ok()) {
        return false;
    }
    const uint32_t cropUnitX = (chroma == 1 || chroma == 2) ? 2 : 1;
    const uint32_t cropUnitY = (chroma == 1 ? 2 : 1) * (2 - frameMbsOnly);
    const int64_t w = int64_t(mbW) * 16 - int64_t(cropUnitX) * (cropL + cropR);
    const int64_t h = int64_t(mapH) * 16 * (2 - frameMbsOnly) - int64_t(cropUnitY) * (cropT + cropB);
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) {
        return false;
    }
    width = int(w);
    height = int(h);
    return true;
}

// ---- AccessUnits --------------------------------------------------------------------------------

void AccessUnits::reset()
{
    _pending.clear();
    _synced = false;
    _headerSeen = false;
    _au.clear();
    _auHasSlice = false;
    _auKey = false;
    _sps.clear();
    _pps.clear();
    _hevcSeen = false;
    _units = 0;
}

void AccessUnits::feed(const uint8_t *data, size_t size)
{
    _pending.insert(_pending.end(), data, data + size);

    // _pending is either before the first start code (discard up to it) or begins right after one
    size_t from = 0;
    for (;;) {
        size_t p = from;
        const size_t n = _pending.size();
        bool found = false;
        while (p + 3 <= n) {
            if (_pending[p + 2] > 1) {
                p += 3;
            } else if (_pending[p] == 0 && _pending[p + 1] == 0 && _pending[p + 2] == 1) {
                found = true;
                break;
            } else {
                ++p;
            }
        }
        if (!found) {
            break;
        }
        if (_synced) {
            size_t end = p;
            while (end > 0 && _pending[end - 1] == 0) {
                --end; // trailing zeros: the first byte of a 4-byte start code
            }
            if (end > 0) {
                _onNal(_pending.data(), end);
            }
        }
        _synced = true;
        _pending.erase(_pending.begin(), _pending.begin() + std::ptrdiff_t(p + 3));
        _headerSeen = false;
        _peekNextNal();
        from = 0;
    }
    if (_synced) {
        _peekNextNal();
    }
    if (!_synced && _pending.size() > 2) {
        _pending.erase(_pending.begin(), _pending.end() - 2);
    }
    if (_pending.size() > (8u << 20)) {
        _pending.clear(); // a NAL this big is not video: resync
        _synced = false;
    }
}

void AccessUnits::_onNal(const uint8_t *nal, size_t size)
{
    if (size < 1 || (nal[0] & 0x80)) {
        return; // forbidden bit: not H.264
    }
    const int type = nal[0] & 0x1F;
    if (type == 0 && size >= 2 && nal[0] == 0x40 && nal[1] == 0x01) {
        _hevcSeen = true; // H.265 VPS
        return;
    }
    static const uint8_t startCode[4] = { 0, 0, 0, 1 };
    switch (type) {
    case 6: case 7: case 8: case 9:
        if (_auHasSlice) {
            _flush();
        }
        if (type == 7) {
            _sps.assign(startCode, startCode + 4);
            _sps.insert(_sps.end(), nal, nal + size);
        } else if (type == 8) {
            _pps.assign(startCode, startCode + 4);
            _pps.insert(_pps.end(), nal, nal + size);
        }
        break;
    case 1: case 2: case 3: case 4: case 5:
        // first_mb_in_slice == 0 (ue(v) "1") opens a new picture
        if (_auHasSlice && size >= 2 && (nal[1] & 0x80)) {
            _flush();
        }
        _auHasSlice = true;
        _auKey = _auKey || type == 5;
        break;
    default:
        break;
    }
    _au.insert(_au.end(), startCode, startCode + 4);
    _au.insert(_au.end(), nal, nal + size);
}

// The header of the NAL that is still arriving already says whether a new picture begins: hand the
// finished one to the decoder now instead of after this whole NAL (a frame of latency less)
void AccessUnits::_peekNextNal()
{
    if (_headerSeen || _pending.size() < 2 || !_auHasSlice) {
        return;
    }
    _headerSeen = true;
    const int type = _pending[0] & 0x1F;
    const bool slice = type >= 1 && type <= 5;
    if ((type >= 6 && type <= 9) || (slice && (_pending[1] & 0x80))) {
        _flush();
    }
}

void AccessUnits::_flush()
{
    if (_auHasSlice && onAccessUnit) {
        ++_units;
        onAccessUnit(_au, _auKey);
    }
    _au.clear();
    _auHasSlice = false;
    _auKey = false;
}

} // namespace StabKGoggles
