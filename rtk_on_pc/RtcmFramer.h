#pragma once

#include <cstdint>

#include "GnssTypes.h"

class RtcmFramer {
public:
    bool push(uint8_t byte);
    const uint8_t* frame() const { return frameBuffer; }
    uint16_t frameLength() const { return expectedFrameLength; }
    const uint8_t* payload() const { return frameBuffer + master_frame::kHeaderLen; }
    uint16_t payloadLength() const { return expectedFrameLength - master_frame::kHeaderLen - master_frame::kCrcLen; }
    uint16_t messageType() const;

    uint32_t crcErrors() const { return crcErrorCount; }

private:
    uint8_t  frameBuffer[master_frame::kMaxFrameLen] = {};
    uint16_t receivedBytes = 0;
    uint16_t expectedFrameLength = 0;
    uint32_t crcErrorCount = 0;
};

