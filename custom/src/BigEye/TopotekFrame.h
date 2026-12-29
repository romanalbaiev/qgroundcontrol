#pragma once

#include <cstdint>
#include <string>

/// Building a Topotek command frame, with no Qt in sight so it can be tested on its own.
///
/// Every frame the camera takes has the same shape:
///
///     '#' h1 h2  src dst len ctrl id[3] data[len] crcHi crcLo
///
/// where h1 h2 is "TP" for the fixed-length form and "tp" for the one that carries more than
/// a byte or two of data, len is the data length as one hex character, ctrl is 'w' to write
/// and 'r' to read, and the checksum is the sum of every byte before it, high nibble first.
///
/// This lives apart from TopotekCamera because getting a frame wrong costs an evening on the
/// bench: the frames here are checked against the manufacturer's own examples in
/// custom/test/TopotekFrameTest.cc, which runs without Qt or a camera.
namespace Topotek {

/// Senders, as the protocol names them.
constexpr char SrcNetwork = 'P';        ///< a client on the camera's network
constexpr char SrcUart = 'U';           ///< a serial client; what the manufacturer's own
                                        ///< examples and ArduPilot driver use throughout

/// Destinations.
constexpr char DstSystem = 'D';         ///< the camera's system: capture, recording, palette
constexpr char DstGimbal = 'G';         ///< the gimbal
constexpr char DstLens = 'M';           ///< the lens: zoom, focus

inline char hexChar(std::uint8_t nibble)
{
    return (nibble <= 9) ? char('0' + nibble) : char('A' + nibble - 10);
}

/// A signed value as the protocol wants it: two hex characters of its byte, so -36 is "DC".
inline std::string hexByte(int value)
{
    const auto byte = static_cast<std::uint8_t>(value);
    return {hexChar((byte >> 4) & 0x0f), hexChar(byte & 0x0f)};
}

/// A signed angle in hundredths of a degree, four hex characters, high nibble first.
inline std::string hexAngle(int hundredths)
{
    const auto value = static_cast<std::uint16_t>(hundredths);
    return {hexChar((value >> 12) & 0x0f), hexChar((value >> 8) & 0x0f),
            hexChar((value >> 4) & 0x0f), hexChar(value & 0x0f)};
}

/// The whole frame, checksum included. lowerCase picks the "#tp" form over "#TP".
inline std::string frame(char src, char dst, bool write, const char *id, const std::string &data,
                         bool lowerCase = false)
{
    std::string out;
    out += '#';
    out += lowerCase ? 't' : 'T';
    out += lowerCase ? 'p' : 'P';
    out += src;
    out += dst;
    out += hexChar(static_cast<std::uint8_t>(data.size() & 0x0f));
    out += write ? 'w' : 'r';
    out += id[0];
    out += id[1];
    out += id[2];
    out += data;

    std::uint8_t crc = 0;
    for (const char byte : out) {
        crc = static_cast<std::uint8_t>(crc + static_cast<std::uint8_t>(byte));
    }
    out += hexChar((crc >> 4) & 0x0f);
    out += hexChar(crc & 0x0f);
    return out;
}

/// Degrees per second to the camera's own rate unit, from the manufacturer's ArduPilot driver.
constexpr double RateConversion = 1.220740379;
constexpr int RateMax = 99;

inline int rateValue(double degPerSec)
{
    const int value = static_cast<int>(degPerSec * RateConversion);
    return (value > RateMax) ? RateMax : ((value < -RateMax) ? -RateMax : value);
}

/// Both axes in one frame, the way the manufacturer's driver steers.
inline std::string rateFrame(double yawDegPerSec, double pitchDegPerSec, double rollDegPerSec = 0.0)
{
    const std::string data =
        hexByte(rateValue(yawDegPerSec)) + hexByte(rateValue(pitchDegPerSec)) + hexByte(rateValue(rollDegPerSec));
    return frame(SrcUart, DstGimbal, true, "YPR", data, true);
}

/// One axis to an absolute angle. id is "GIP" (pitch), "GAY" (yaw) or "GIR" (roll).
inline std::string angleFrame(const char *id, double degrees, int travelSpeed = RateMax)
{
    const std::string data =
        hexAngle(static_cast<int>(degrees * 100.0)) + hexByte(travelSpeed);
    return frame(SrcUart, DstGimbal, true, id, data, true);
}

} // namespace Topotek
