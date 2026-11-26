#include "RtcmFramer.h"

using namespace master_frame;

bool RtcmFramer::push(uint8_t byte)
{
    if (receivedBytes == 0 && byte != kPreamble) return false;         // still searching for a frame start

    frameBuffer[receivedBytes++] = byte;

    if (receivedBytes == kHeaderLen) {                                 // header complete: validate and read length
        if (frameBuffer[1] & kReservedMask) {                        // reserved bits must be 0, so this was not a real preamble
            receivedBytes = 0;
            return false;
        }
        expectedFrameLength = kHeaderLen + getbitu(frameBuffer, 14, 10) + kCrcLen;    // 10-bit length field (RTKLIB bit reader)
    }

    if (receivedBytes <= kHeaderLen || receivedBytes < expectedFrameLength) return false;  // frame not complete yet

    receivedBytes = 0;                                                 // next byte starts a new search

    uint32_t calculatedCrc = rtk_crc24q(frameBuffer, expectedFrameLength - kCrcLen);  // CRC over header + payload (RTKLIB)
    uint32_t receivedCrc = getbitu(frameBuffer, (expectedFrameLength - kCrcLen) * 8, 24);
    if (calculatedCrc != receivedCrc) {
        ++crcErrorCount;
        return false;
    }
    return true;
}

uint16_t RtcmFramer::messageType() const
{
    if (payloadLength() < 2) return 0;                       // too short to hold a message number
    return static_cast<uint16_t>(getbitu(payload(), 0, subframe::kMessageTypeBits));
}

