#pragma once

#include <cstdint>
#include "rtklib.h"

// ---------------------------------------------------------------------------
// Satellite systems (bitmask, same values as RTKLIB SYS_*)
// ---------------------------------------------------------------------------
enum class GnssSystem : uint8_t {
    None    = 0x00,
    Gps     = SYS_GPS,
    Sbas    = SYS_SBS,
    Glonass = SYS_GLO,
    Galileo = SYS_GAL,
    Qzss    = SYS_QZS,
    BeiDou  = SYS_CMP,
    NavIc   = SYS_IRN
};

constexpr uint8_t toMask(GnssSystem s) { return static_cast<uint8_t>(s); }

constexpr uint8_t operator|(GnssSystem a, GnssSystem b) { return toMask(a) | toMask(b); }

constexpr bool isEnabled(GnssSystem s) { return ((GnssSystem::Gps | GnssSystem::Galileo) & toMask(s)) != 0; }

// ---------------------------------------------------------------------------
// Data stream origin (same values as RTKLIB obsd_t.rcv)
// ---------------------------------------------------------------------------
enum class StreamSource : uint8_t {
    Rover = 1,  // GNSS receiver on our board
    Base  = 2,  // Reference station via NTRIP
};

// ---------------------------------------------------------------------------
// MasterFrame = RTCM3 transport frame
//   | preamble 8 | reserved 6 | length 10 | payload (Subframe) | CRC-24Q 24 |
// ---------------------------------------------------------------------------
namespace master_frame {
constexpr uint8_t  kPreamble      = 0xD3;
constexpr uint16_t kHeaderLen     = 3;      // preamble + reserved + length (bytes)
constexpr uint16_t kCrcLen        = 3;      // CRC-24Q (bytes)
constexpr uint16_t kMaxPayloadLen = 1023;   // 10-bit length field
constexpr uint16_t kMaxFrameLen   = kHeaderLen + kMaxPayloadLen + kCrcLen;  // 1029
constexpr uint8_t  kReservedMask  = 0xFC;   // upper 6 bits of byte 1 must be 0
}  // namespace master_frame

enum class FrameStatus : uint8_t {
    Ok,
    CrcError,
    LengthError,     // reserved bits not zero or length out of range
};

// ---------------------------------------------------------------------------
// Subframe = RTCM3 message inside the MasterFrame payload.
// The message number is the first 12 bits of the payload (DF002).
// ---------------------------------------------------------------------------
namespace subframe {
constexpr uint8_t kMessageTypeBits = 12;    // DF002
}  // namespace subframe

enum class RtcmMessageType : uint16_t {
    Unknown              = 0,     // not recognized / not supported

    // Station / antenna
    StationArp           = 1005,  // base station ECEF position (X, Y, Z)
    StationArpHeight     = 1006,  // 1005 + antenna height
    AntennaReceiverDesc  = 1033,  // antenna + receiver names (ignored)

    // Ephemeris (one satellite per message)
    GpsEphemeris         = 1019,  // GPS orbit + clock parameters
    GalileoFnavEphemeris = 1045,  // Galileo F/NAV orbit + clock (not used)
    GalileoInavEphemeris = 1046,  // Galileo I/NAV orbit + clock

    // GPS MSM (all GPS satellites of one epoch)
    GpsMsm4              = 1074,  // pseudorange, phase, lock time, CNR
    GpsMsm5              = 1075,  // MSM4 + Doppler
    GpsMsm6              = 1076,  // MSM4, high resolution
    GpsMsm7              = 1077,  // MSM5, high resolution (receiver output)

    // Galileo MSM (all Galileo satellites of one epoch)
    GalileoMsm4          = 1094,  // pseudorange, phase, lock time, CNR
    GalileoMsm5          = 1095,  // MSM4 + Doppler
    GalileoMsm6          = 1096,  // MSM4, high resolution
    GalileoMsm7          = 1097,  // MSM5, high resolution (receiver output)
};

// ---------------------------------------------------------------------------
// MSM helpers
// MSM numbers are 10x1 + level: GPS 1071-1077, GLONASS 1081-1087,
// Galileo 1091-1097, SBAS 1101-1107, QZSS 1111-1117, BeiDou 1121-1127,
// NavIC 1131-1137.
// ---------------------------------------------------------------------------
enum class MsmLevel : uint8_t {
    None = 0,
    Msm1 = 1,  // not decoded (encode-only in RTKLIB, lacks phase)
    Msm2 = 2,
    Msm3 = 3,
    Msm4 = 4,  // pseudorange, phase, lock time, CNR
    Msm5 = 5,  // MSM4 + Doppler
    Msm6 = 6,  // MSM4, extended resolution
    Msm7 = 7,  // MSM5, extended resolution
};

constexpr bool isMsm(uint16_t type) {
    return type >= 1071 && type <= 1137 && (type % 10) >= 1 && (type % 10) <= 7;
}

constexpr MsmLevel msmLevel(uint16_t type) {
    return isMsm(type) ? static_cast<MsmLevel>(type % 10) : MsmLevel::None;
}

constexpr GnssSystem msmSystem(uint16_t type) {
    if (!isMsm(type)) return GnssSystem::None;
    switch ((type - 1071) / 10) {
        case 0:  return GnssSystem::Gps;
        case 1:  return GnssSystem::Glonass;
        case 2:  return GnssSystem::Galileo;
        case 3:  return GnssSystem::Sbas;
        case 4:  return GnssSystem::Qzss;
        case 5:  return GnssSystem::BeiDou;
        case 6:  return GnssSystem::NavIc;
        default: return GnssSystem::None;
    }
}

