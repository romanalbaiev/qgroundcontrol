// Checks the frames we build against the manufacturer's own examples.
//
// Every expected string below is copied from something Topotek ships, not from our own code:
// the Python samples (pythonSampleCode), the commandTool installer's command table, and the
// ArduPilot Lua driver (mount-topotek-driver.lua). If a change here stops matching them, the
// camera would have stopped obeying us, and this says so in a second instead of an evening on
// the bench.
//
// Build and run with no Qt and no camera:
//
//     g++ -std=c++20 -I../src/BigEye -o /tmp/frametest TopotekFrameTest.cc && /tmp/frametest

#include "TopotekFrame.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(const std::string &what, const std::string &got, const std::string &want)
{
    if (got == want) {
        std::printf("  ok    %-34s %s\n", what.c_str(), got.c_str());
    } else {
        std::printf("  FAIL  %-34s got %s, want %s\n", what.c_str(), got.c_str(), want.c_str());
        ++failures;
    }
}

} // namespace

int main()
{
    using namespace Topotek;

    std::printf("Frames against Topotek's own examples\n\n");

    // ---- from pythonSampleCode/TopotekUdpControlDemo.py, byte for byte --------------------
    std::printf("Python samples (TopotekUdpControlDemo.py):\n");
    check("snap", frame(SrcUart, DstSystem, true, "CAP", "01"), "#TPUD2wCAP013E");
    check("record", frame(SrcUart, DstSystem, true, "REC", "0A"), "#TPUD2wREC0A54");
    check("gimbal up", frame(SrcUart, DstGimbal, true, "PTZ", "01"), "#TPUG2wPTZ016B");
    check("gimbal down", frame(SrcUart, DstGimbal, true, "PTZ", "02"), "#TPUG2wPTZ026C");
    check("gimbal left", frame(SrcUart, DstGimbal, true, "PTZ", "03"), "#TPUG2wPTZ036D");
    check("gimbal right", frame(SrcUart, DstGimbal, true, "PTZ", "04"), "#TPUG2wPTZ046E");
    check("gimbal stop", frame(SrcUart, DstGimbal, true, "PTZ", "00"), "#TPUG2wPTZ006A");
    check("gimbal home", frame(SrcUart, DstGimbal, true, "PTZ", "05"), "#TPUG2wPTZ056F");

    // ---- from mount-topotek-driver.lua, built from its byte arrays -----------------------
    // {35,84,80,85,68,50,119,73,77,71,48,65} = "#TPUD2wIMG0A", the pseudocolour command that
    // settled the IMG / IRC mix-up.
    std::printf("\nArduPilot driver (mount-topotek-driver.lua):\n");
    check("next palette", frame(SrcUart, DstSystem, true, "IMG", "0A").substr(0, 12),
          "#TPUD2wIMG0A");
    check("next pip mode", frame(SrcUart, DstSystem, true, "PIP", "0A").substr(0, 12),
          "#TPUD2wPIP0A");
    check("zoom stop", frame(SrcUart, DstLens, true, "ZMC", "00").substr(0, 12), "#TPUM2wZMC00");
    check("focus", frame(SrcUart, DstLens, true, "FCC", "00").substr(0, 12), "#TPUM2wFCC00");
    check("lrf on", frame(SrcUart, DstLens, true, "LRF", "03").substr(0, 12), "#TPUM2wLRF03");
    check("sd card query", frame(SrcUart, DstSystem, false, "SDC", "00").substr(0, 12),
          "#TPUD2rSDC00");
    check("lock mode", frame(SrcUart, DstGimbal, true, "PTZ", "07").substr(0, 12),
          "#TPUG2wPTZ07");

    // The driver's own frame shape for motion: lower-case header, sender U, length 6.
    // {35,116,112,85,71,54,119,...} = "#tpUG6w..."
    std::printf("\nMotion frames, shape as the driver builds them:\n");
    const std::string rate = rateFrame(0.0, 0.0, 0.0);
    check("rate header", rate.substr(0, 10), "#tpUG6wYPR");
    check("rate zero data", rate.substr(10, 6), "000000");
    check("angle header", angleFrame("GIP", 0.0).substr(0, 10), "#tpUG6wGIP");
    check("yaw angle header", angleFrame("GAY", 0.0).substr(0, 10), "#tpUG6wGAY");

    // ---- the numbers inside, against the driver's own arithmetic -------------------------
    // ANGULAR_VELOCITY_CONVERSION = 1.220740379, clamped to +-99.
    std::printf("\nRate conversion (driver: deg/s * 1.220740379, clamped to 99):\n");
    check("30 deg/s", hexByte(rateValue(30.0)), "24");       // floor(36.62) = 36 = 0x24
    check("-30 deg/s", hexByte(rateValue(-30.0)), "DC");     // -36 as a byte
    check("1000 deg/s clamps", hexByte(rateValue(1000.0)), "63");   // 99
    check("-1000 deg/s clamps", hexByte(rateValue(-1000.0)), "9D"); // -99
    check("0 deg/s", hexByte(rateValue(0.0)), "00");

    // Angles are hundredths of a degree, four hex characters, signed.
    std::printf("\nAngle encoding (hundredths of a degree, signed):\n");
    check("0 deg", hexAngle(0), "0000");
    check("45 deg", hexAngle(4500), "1194");
    check("-90 deg", hexAngle(-9000), "DCD8");
    check("-0.01 deg", hexAngle(-1), "FFFF");

    // ---- the checksum rule itself --------------------------------------------------------
    // Sum of every byte before it, low 8 bits, high nibble first. "#TPUG2wPTZ01" sums to 875,
    // and 875 & 0xFF = 107 = 0x6B, which is the "6B" the sample ends with.
    std::printf("\nChecksum rule:\n");
    {
        const std::string body = "#TPUG2wPTZ01";
        unsigned sum = 0;
        for (const char c : body) {
            sum += static_cast<unsigned char>(c);
        }
        char tail[3] = {hexChar((sum >> 4) & 0x0f), hexChar(sum & 0x0f), '\0'};
        check("sum of #TPUG2wPTZ01", tail, "6B");
    }

    std::printf("\n%s\n", failures == 0 ? "ALL FRAMES MATCH THE MANUFACTURER'S EXAMPLES"
                                        : "SOME FRAMES DO NOT MATCH - do not flash this");
    return failures == 0 ? 0 : 1;
}
