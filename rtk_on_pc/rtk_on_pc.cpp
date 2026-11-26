// rtk_on_pc.cpp
// Build sanity check: verifies that rtk_on_pc compiles and links against RTKLIB
// with the RTKLIB settings from CMakeLists.txt.

#include <cstdio>

#include "GnssTypes.h"
#include "rtklib.h"

static rtcm_t g_rtcm;   // ~450 KB, must not live on the stack

int main()
{
    if (!init_rtcm(&g_rtcm)) {
        std::printf("init_rtcm failed\n");
        return 1;
    }

    std::printf("RTKLIB %s %s\n", VER_RTKLIB, PATCH_LEVEL);
    std::printf("MAXSAT=%d NFREQ=%d sizeof(rtcm_t)=%zu\n", MAXSAT, NFREQ, sizeof(rtcm_t));
    std::printf("Enabled systems mask=0x%02X (GPS=%d, Galileo=%d)\n",
                GnssSystem::Gps | GnssSystem::Galileo,
                isEnabled(GnssSystem::Gps),
                isEnabled(GnssSystem::Galileo));

    free_rtcm(&g_rtcm);
    return 0;
}
