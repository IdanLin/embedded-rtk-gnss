# CMakeList.txt : CMake project for rtk_on_pc, include source and define
# project specific logic here.
#
cmake_minimum_required (VERSION 3.8)

# Enable Hot Reload for MSVC compilers if supported.
if (POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<IF:$<AND:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>,$<$<CONFIG:Debug,RelWithDebInfo>:EditAndContinue>,$<$<CONFIG:Debug,RelWithDebInfo>:ProgramDatabase>>")
endif()

project ("rtk_on_pc" C CXX)

# RTKLIB - minimal subset: RTCM decoding + RTK engine
set(RTKLIB_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/rtklib/src")
add_library(rtklib STATIC
  "${RTKLIB_SRC_DIR}/rtkcmn.c"
  "${RTKLIB_SRC_DIR}/rtcm.c"
  "${RTKLIB_SRC_DIR}/rtcm2.c"
  "${RTKLIB_SRC_DIR}/rtcm3.c"
  "${RTKLIB_SRC_DIR}/rtcm3e.c"
  "${RTKLIB_SRC_DIR}/rtkpos.c"
  "${RTKLIB_SRC_DIR}/pntpos.c"
  "${RTKLIB_SRC_DIR}/ephemeris.c"
  "${RTKLIB_SRC_DIR}/lambda.c"
  "${RTKLIB_SRC_DIR}/tides.c"
  "${RTKLIB_SRC_DIR}/ppp.c"
  "${RTKLIB_SRC_DIR}/ppp_ar.c"
  "${RTKLIB_SRC_DIR}/preceph.c"
  "${RTKLIB_SRC_DIR}/ionex.c"
  "${RTKLIB_SRC_DIR}/sbas.c"
)
target_include_directories(rtklib PUBLIC "${RTKLIB_SRC_DIR}")
# PUBLIC: these change RTKLIB struct sizes, so every user of rtklib gets the same values
target_compile_definitions(rtklib PUBLIC ENAGAL NFREQ=3)
if (WIN32)
  target_compile_definitions(rtklib PUBLIC WIN32 NOMINMAX _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
  target_link_libraries(rtklib PUBLIC winmm)
else()
  target_link_libraries(rtklib PUBLIC m pthread)
endif()
if (MSVC)
  target_compile_options(rtklib PRIVATE /wd4018 /wd4101 /wd4244 /wd4267 /wd4305 /wd4996)
endif()

# Add source to this project's executable.
add_executable (rtk_on_pc "rtk_on_pc.cpp" "GnssTypes.h" "RtcmFramer.cpp")
target_link_libraries(rtk_on_pc PRIVATE rtklib)

if (CMAKE_VERSION VERSION_GREATER 3.12)
  set_property(TARGET rtk_on_pc PROPERTY CXX_STANDARD 20)
endif()

# TODO: Add tests and install targets if needed.
