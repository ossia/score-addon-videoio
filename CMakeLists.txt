project(score_addon_videoio LANGUAGES CXX)

score_common_setup()

if(NOT TARGET score_plugin_gfx)
  message(STATUS "score-addon-videoio: requires score_plugin_gfx, skipping")
  return()
endif()

find_package(${QT_VERSION} REQUIRED COMPONENTS Core Gui Widgets)

# ---------------------------------------------------------------------------
# Vendor SDK detection. Each vendor is independently optional and gated by a
# SCORE_HAS_<VENDOR> compile definition; the unified Direct Video I/O device
# hardcodes the compiled-in set (no registry).
# ---------------------------------------------------------------------------
set(VIDEOIO_SRCS
  "${CMAKE_CURRENT_SOURCE_DIR}/score_addon_videoio.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/VideoIOSettings.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/VideoOutput.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/VideoInput.cpp"
)
set(VIDEOIO_HDRS
  "${CMAKE_CURRENT_SOURCE_DIR}/score_addon_videoio.hpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/VideoIOSettings.hpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/VideoIOCaps.hpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/VideoOutput.hpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/VideoInput.hpp"
  # NOTE: the shared, vendor-neutral NVIDIA-DVP shim templates now live in
  # score-plugin-gfx (Gfx/Graph/interop/Dvp{Capture,Output}{Gl,D3D11}.hpp +
  # DmaLockPolicy.hpp); AJA/DeckLink consume them from there.
)
set(VIDEOIO_GEN_SRCS "")
set(VIDEOIO_DEFS "")
set(VIDEOIO_INCS "")

# --- AJA -------------------------------------------------------------------
# Vendored libajantv2 SDK (git submodule, built as a static lib). Merged in
# from the now-deprecated score-addon-aja; the device/GPU code is relocated
# verbatim. Independently optional: gated on the submodule being checked out.
set(VIDEOIO_AJA_SDK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/libajantv2"
    CACHE PATH "AJA SDK root directory")
# Presence of the submodule is not sufficient: the vendored SDK does not
# cross-compile everywhere (on aarch64/Tegra with a C++23 libc++ its
# ENDIAN_32NtoH and `endian` clash with std::endian), and a checkout that
# happens to include it must still be buildable there.
#
# It also refuses outright to configure off its own list: libajantv2's
# aja_ntv2_log_build_info (cmake/Helpers.cmake) accepts Windows, Darwin, Linux
# and BareMetal and calls FATAL_ERROR on anything else, so a FreeBSD configure
# dies with "Unsupported platform: FreeBSD" before score is built at all. The
# default therefore follows the SDK's own list; supported platforms are
# unchanged and it can still be forced either way.
if(CMAKE_SYSTEM_NAME STREQUAL "Windows"
   OR CMAKE_SYSTEM_NAME STREQUAL "Darwin"
   OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(VIDEOIO_AJA_DEFAULT ON)
else()
  set(VIDEOIO_AJA_DEFAULT OFF)
endif()
# The vendored SDK used to abort an Apple configure when the sysroot did not
# name a version -- unset, or the unversioned .../SDKs/MacOSX.sdk that current
# Xcode ships. Fixed in the SDK itself (libajantv2 8bf4028e35: the version is
# only reported, so it is parsed only when present), so no guard is needed here
# and AJA stays available on macOS.
option(VIDEOIO_ENABLE_AJA "Build the vendored AJA SDK and the AJA backend"
       ${VIDEOIO_AJA_DEFAULT})
if(VIDEOIO_ENABLE_AJA AND EXISTS "${VIDEOIO_AJA_SDK_ROOT}/ajantv2/includes/ntv2card.h")
  # Build the vendored AJA SDK as a static lib named `ajantv2`. Guarded so it
  # coexists with a still-present (deprecated) score-addon-aja in the same tree.
  if(NOT TARGET ajantv2)
    set(AJANTV2_BUILD_SHARED        OFF CACHE BOOL "" FORCE)
    set(AJANTV2_DISABLE_DEMOS       ON  CACHE BOOL "" FORCE)
    set(AJANTV2_DISABLE_TOOLS       ON  CACHE BOOL "" FORCE)
    set(AJANTV2_DISABLE_PLUGIN_LOAD ON  CACHE BOOL "" FORCE)
    set(AJANTV2_DISABLE_TESTS       ON  CACHE BOOL "" FORCE)
    if(COMMAND score_register_license)
      score_register_license("AJA NTV2 SDK" URL "https://github.com/aja-video/libajantv2" FILES "${VIDEOIO_AJA_SDK_ROOT}/LICENSE")
    endif()
    # The SDK is not unity-safe: ntv2anc.cpp and ntv2aux.cpp each define
    # kNumDIDRegisters and extractorInitParamsTable at file scope, and
    # extractorInitParamsTable is a different struct type in each, so merging
    # them into one translation unit is a redefinition. ntv2regvpid.cpp
    # collides the same way on gChannelToSDIInput3GStatusRegNum. block() keeps
    # the setting on the SDK's own targets, which read it as they are created,
    # and leaves the rest of the build unity as configured.
    block()
      set(CMAKE_UNITY_BUILD OFF)
      add_subdirectory("${VIDEOIO_AJA_SDK_ROOT}"
                       "${CMAKE_CURRENT_BINARY_DIR}/libajantv2"
                       EXCLUDE_FROM_ALL)
    endblock()
    # The SDK declares its per-config options (-O0 -Wall in RelWithDebInfo /
    # Debug) PUBLIC, so they propagate to every consumer and clash with the
    # consumers' own flags (clang rejects a PCH built at a different -O level).
    # Keep them for the SDK's own objects only.
    set_target_properties(ajantv2 PROPERTIES INTERFACE_COMPILE_OPTIONS "")
  endif()

  list(APPEND VIDEOIO_HDRS
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AJACaptureSession.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaCaptureExternalInput.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AJAInput.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AJAInputNode.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AJAOutput.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AJAOutputNode.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaFormatMap.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaOutputBackend.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaDmaLock.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaPinnedBufferPool.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaDmaLockPolicy.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaDvpEncoder.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaCpuCapture.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaRdmaCaptureD3D11.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaRdmaCaptureGL.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaRdmaCaptureVulkan.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaRdmaOutputD3D11.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaRdmaOutputD3D12.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaRdmaOutputGL.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaRdmaOutputVulkan.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaWireEncoder.hpp")
  list(APPEND VIDEOIO_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AJACaptureSession.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AJAInput.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AJAInputNode.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AJAOutput.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AJAOutputNode.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/AJA/AjaOutputBackend.cpp")
  list(APPEND VIDEOIO_INCS
    "${VIDEOIO_AJA_SDK_ROOT}/ajantv2/includes"
    "${VIDEOIO_AJA_SDK_ROOT}")
  list(APPEND VIDEOIO_DEFS SCORE_HAS_AJA=1 SCORE_HAS_AJA_CUDA_BRIDGE=1)
  set(VIDEOIO_HAS_AJA TRUE)
  message(STATUS "score-addon-videoio: AJA enabled (SDK: ${VIDEOIO_AJA_SDK_ROOT})")
else()
  message(STATUS "score-addon-videoio: AJA disabled (submodule 3rdparty/libajantv2 not checked out)")
endif()

# --- V4L2 (Linux, kernel API only: no SDK, no library to find) --------------
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  list(APPEND VIDEOIO_HDRS
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2Session.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2Colorimetry.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2CpuCapture.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2InputBackend.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2CaptureNode.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2Controls.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2ControlTree.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2SyncRig.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2GbmAllocator.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2NvBufAllocator.hpp")
  list(APPEND VIDEOIO_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2Session.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2InputBackend.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2CaptureNode.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2Controls.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2ControlTree.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2SyncRig.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2GbmAllocator.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/v4l2/V4L2NvBufAllocator.cpp")
  list(APPEND VIDEOIO_DEFS SCORE_HAS_V4L2=1)
  set(VIDEOIO_HAS_V4L2 TRUE)
  message(STATUS "score-addon-videoio: V4L2 enabled")
endif()

# --- NVIDIA Argus (Tegra camera ISP) ----------------------------------------
# Detection mirrors cds-camera-software/cmake/JetsonPlatform.cmake, which is
# the working in-house recipe: the headers ship in the tegra-mmapi sysroot
# component, not on the board. Note it pulls in EGL -- Argus can only be handed
# application buffers as EGLImages (BUFFER_TYPE_EGL_IMAGE is the only buffer
# type it defines), so EGL is needed even when QRhi is on Vulkan.
set(JETSON_MMAPI_ROOT "${CMAKE_SYSROOT}/usr/src/jetson_multimedia_api"
    CACHE PATH "Root of the Jetson Multimedia API tree")
find_library(ARGUS_LIBRARY
  NAMES nvargus_socketclient nvargus
  PATHS "${CMAKE_SYSROOT}/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}/nvidia"
        "${CMAKE_SYSROOT}/usr/lib/aarch64-linux-gnu/nvidia"
        "${CMAKE_SYSROOT}/usr/lib")
# Two layouts in the wild, and only checking one silently compiles the backend
# out with a "not found" line nobody reads:
#  * JetPack on-device / SDK tree: <root>/argus/include/Argus/Argus.h
#  * Yocto sysroot (tegra-mmapi):  <sysroot>/usr/include/Argus/Argus.h
set(ARGUS_INCLUDE_DIRS "")
if(EXISTS "${JETSON_MMAPI_ROOT}/argus/include/Argus/Argus.h")
  set(ARGUS_INCLUDE_DIRS "${JETSON_MMAPI_ROOT}/argus/include" "${JETSON_MMAPI_ROOT}/include")
elseif(EXISTS "${CMAKE_SYSROOT}/usr/include/Argus/Argus.h")
  # Already on the default include path; no -I needed, but record that it was
  # found so the branch below is taken.
  set(ARGUS_INCLUDE_DIRS "${CMAKE_SYSROOT}/usr/include")
endif()
if(ARGUS_LIBRARY AND ARGUS_INCLUDE_DIRS)
  list(APPEND VIDEOIO_HDRS
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusSettings.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusRuntime.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusRuntimeInternal.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusSession.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusSyncRig.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusInputBackend.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusCaptureNode.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusControlTree.hpp")
  list(APPEND VIDEOIO_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusRuntime.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusSession.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusSyncRig.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusInputBackend.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusCaptureNode.cpp")
  list(APPEND VIDEOIO_DEFS SCORE_HAS_ARGUS=1)
  list(APPEND VIDEOIO_INCS ${ARGUS_INCLUDE_DIRS})
  set(VIDEOIO_HAS_ARGUS TRUE)
  message(STATUS "score-addon-videoio: NVIDIA Argus enabled (${ARGUS_LIBRARY})")
else()
  # Still compile the runtime shim so argusCompiledIn() exists everywhere and
  # the difference between "no Tegra" and "daemon down" stays reportable.
  # Without the Argus headers only the runtime + session stubs build: the
  # backend and node pull in the capture ladder and would be dead weight, and
  # argusCompiledIn() is what callers use to tell "no Tegra" from "daemon down".
  list(APPEND VIDEOIO_HDRS
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusSettings.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusRuntime.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusSession.hpp")
  list(APPEND VIDEOIO_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusRuntime.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/argus/ArgusSession.cpp")
  message(STATUS "score-addon-videoio: NVIDIA Argus not found; stub only")
endif()

# --- Blackmagic DeckLink -----------------------------------------------------
# Windows + clang64: the SDK ships only .idl (MS MIDL input); we generate the
# COM C++ header + IID source with MinGW's widl at build time.
set(DECKLINK_SDK_ROOT "c:/dev/blackmagic-sdk" CACHE PATH "Blackmagic DeckLink SDK root")
find_program(WIDL_EXECUTABLE widl)
if(WIN32 AND WIDL_EXECUTABLE AND EXISTS "${DECKLINK_SDK_ROOT}/Win/include/DeckLinkAPI.idl")
  set(DL_IDL_DIR "${DECKLINK_SDK_ROOT}/Win/include")
  set(DL_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/decklink_gen")
  file(GLOB DL_IDLS "${DL_IDL_DIR}/*.idl")
  add_custom_command(
    OUTPUT "${DL_GEN_DIR}/DeckLinkAPI_h.h" "${DL_GEN_DIR}/DeckLinkAPI_i.c"
    COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/cmake/gen_decklink_headers.sh"
            "${DL_IDL_DIR}" "${DL_GEN_DIR}" "${WIDL_EXECUTABLE}"
    DEPENDS ${DL_IDLS}
    COMMENT "score-addon-videoio: generating DeckLink COM headers via widl"
    VERBATIM)

  list(APPEND VIDEOIO_HDRS
    "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLink.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkComPtr.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkFormats.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkDevices.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkOutputBackend.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkCpuCapture.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkInputBackend.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkModeMap.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkNode.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkCaptureNode.hpp")
  list(APPEND VIDEOIO_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkDevices.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkOutputBackend.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkInputBackend.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkNode.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkCaptureNode.cpp")
  list(APPEND VIDEOIO_GEN_SRCS "${DL_GEN_DIR}/DeckLinkAPI_i.c")
  list(APPEND VIDEOIO_INCS "${DL_GEN_DIR}")
  list(APPEND VIDEOIO_DEFS SCORE_HAS_DECKLINK=1)
  set(VIDEOIO_HAS_DECKLINK TRUE)
  message(STATUS "score-addon-videoio: DeckLink enabled (widl: ${WIDL_EXECUTABLE})")
else()
  # Linux: the SDK ships ready C++ headers (DeckLinkAPI.h) and a dispatch TU
  # that dlopens Desktop Video's libDeckLinkAPI.so at runtime — no codegen, no
  # link-time dependency. Arch's decklink-sdk installs both to /usr/include.
  find_path(DECKLINK_LINUX_INCLUDE_DIR DeckLinkAPI.h
    PATHS "${DECKLINK_SDK_ROOT}/Linux/include" /usr/include /usr/local/include)
  if(UNIX AND NOT APPLE
     AND DECKLINK_LINUX_INCLUDE_DIR
     AND EXISTS "${DECKLINK_LINUX_INCLUDE_DIR}/DeckLinkAPIDispatch.cpp")
    list(APPEND VIDEOIO_HDRS
      "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLink.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkComPtr.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkFormats.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkDevices.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkOutputBackend.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkCpuCapture.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkInputBackend.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkModeMap.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkNode.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkCaptureNode.hpp")
    list(APPEND VIDEOIO_SRCS
      "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkDevices.cpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkOutputBackend.cpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkInputBackend.cpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkNode.cpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/decklink/DeckLinkCaptureNode.cpp")
    # The dispatch stub is SDK C++ (dlopen + symbol table); keep it out of the
    # PCH like the generated COM TU on Windows.
    list(APPEND VIDEOIO_GEN_SRCS "${DECKLINK_LINUX_INCLUDE_DIR}/DeckLinkAPIDispatch.cpp")
    list(APPEND VIDEOIO_INCS "${DECKLINK_LINUX_INCLUDE_DIR}")
    list(APPEND VIDEOIO_DEFS SCORE_HAS_DECKLINK=1)
    set(VIDEOIO_HAS_DECKLINK TRUE)
    message(STATUS "score-addon-videoio: DeckLink enabled (Linux SDK: ${DECKLINK_LINUX_INCLUDE_DIR})")
  else()
    message(STATUS "score-addon-videoio: DeckLink disabled (need WIN32+widl+SDK or Linux decklink-sdk headers)")
  endif()
endif()

# --- DELTACAST VideoMaster ---------------------------------------------------
# Plain C headers + import lib (no codegen). Host-staged v1; RDMA (Seam B) later.
set(DELTACAST_SDK_ROOT "c:/dev/deltacast/videomaster" CACHE PATH "DELTACAST VideoMaster SDK root")
if(WIN32 AND EXISTS "${DELTACAST_SDK_ROOT}/resources/include/VideoMasterHD_Core.h"
   AND EXISTS "${DELTACAST_SDK_ROOT}/resources/lib/VideoMasterHD.lib")
  list(APPEND VIDEOIO_HDRS
    "${CMAKE_CURRENT_SOURCE_DIR}/deltacast/Deltacast.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/deltacast/DeltacastFormats.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/deltacast/DeltacastDevices.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/deltacast/DeltacastCpuCapture.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/deltacast/DeltacastRdmaCapture.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/deltacast/DeltacastRdmaOutput.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/deltacast/DeltacastOutputBackend.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/deltacast/DeltacastInputBackend.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/deltacast/DeltacastNode.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/deltacast/DeltacastCaptureNode.hpp")
  list(APPEND VIDEOIO_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/deltacast/DeltacastDevices.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/deltacast/DeltacastOutputBackend.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/deltacast/DeltacastInputBackend.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/deltacast/DeltacastNode.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/deltacast/DeltacastCaptureNode.cpp")
  list(APPEND VIDEOIO_INCS "${DELTACAST_SDK_ROOT}/resources/include")
  list(APPEND VIDEOIO_DEFS SCORE_HAS_DELTACAST=1)
  set(VIDEOIO_DELTACAST_LIB "${DELTACAST_SDK_ROOT}/resources/lib/VideoMasterHD.lib")
  set(VIDEOIO_DELTACAST_DLL "${DELTACAST_SDK_ROOT}/resources/lib/VideoMasterHD.dll")
  set(VIDEOIO_HAS_DELTACAST TRUE)
  message(STATUS "score-addon-videoio: DELTACAST enabled (SDK: ${DELTACAST_SDK_ROOT})")
else()
  message(STATUS "score-addon-videoio: DELTACAST disabled (need WIN32 + VideoMaster SDK)")
endif()

# --- Bluefish444 BlueVelvetC -------------------------------------------------
# Plain C headers + import lib (no codegen). Host-staged v1; BlueGpuDirect later.
set(BLUEFISH_SDK_ROOT "c:/dev/bluefish444" CACHE PATH "Bluefish444 SDK root")
if(WIN32 AND EXISTS "${BLUEFISH_SDK_ROOT}/inc/BlueVelvetC.h"
   AND EXISTS "${BLUEFISH_SDK_ROOT}/lib/win/BlueVelvetC64.lib")
  list(APPEND VIDEOIO_HDRS
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/Bluefish.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishFormats.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishDevices.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishCpuCapture.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishOutputBackend.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishInputBackend.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishNode.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishCaptureNode.hpp")
  list(APPEND VIDEOIO_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishDevices.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishOutputBackend.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishInputBackend.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishNode.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishCaptureNode.cpp")
  list(APPEND VIDEOIO_INCS "${BLUEFISH_SDK_ROOT}/inc")
  list(APPEND VIDEOIO_DEFS SCORE_HAS_BLUEFISH=1)
  set(VIDEOIO_BLUEFISH_LIB "${BLUEFISH_SDK_ROOT}/lib/win/BlueVelvetC64.lib")
  set(VIDEOIO_BLUEFISH_DLL "${BLUEFISH_SDK_ROOT}/driver/Release/BlueVelvetC64.dll")
  set(VIDEOIO_HAS_BLUEFISH TRUE)
  message(STATUS "score-addon-videoio: Bluefish444 enabled (SDK: ${BLUEFISH_SDK_ROOT})")
else()
  message(STATUS "score-addon-videoio: Bluefish444 disabled (need WIN32 + BlueVelvetC SDK)")
endif()

# --- Magewell Pro Capture (LibMWCapture) -------------------------------------
# Plain C API + import lib (no codegen). Capture-only: Magewell PCIe cards have
# no playout, so there is only an input backend, host-staged (no GPU-direct).
set(MAGEWELL_SDK_ROOT "c:/dev/magewell/SDKv3" CACHE PATH "Magewell MWCapture SDK root")
if(WIN32 AND EXISTS "${MAGEWELL_SDK_ROOT}/Include/LibMWCapture/MWCapture.h"
   AND EXISTS "${MAGEWELL_SDK_ROOT}/Lib/x64/LibMWCapture.lib")
  list(APPEND VIDEOIO_HDRS
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/Magewell.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellFormats.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellDevices.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellCpuCapture.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellInputBackend.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellCaptureNode.hpp")
  list(APPEND VIDEOIO_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellDevices.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellInputBackend.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellCaptureNode.cpp")
  list(APPEND VIDEOIO_INCS
    "${MAGEWELL_SDK_ROOT}/Include"
    "${MAGEWELL_SDK_ROOT}/Include/LibMWCapture")
  list(APPEND VIDEOIO_DEFS SCORE_HAS_MAGEWELL=1)
  set(VIDEOIO_MAGEWELL_LIB "${MAGEWELL_SDK_ROOT}/Lib/x64/LibMWCapture.lib")
  # LibMWCapture.lib is an import lib; the runtime DLL ships under the Python
  # example bindings (no DLL under Lib/x64). Copy it post-build if present.
  set(VIDEOIO_MAGEWELL_DLL
    "${MAGEWELL_SDK_ROOT}/Examples/Python/AVCapturePY/mwcapture/bin/x64/LibMWCapture.dll")
  set(VIDEOIO_HAS_MAGEWELL TRUE)
  message(STATUS "score-addon-videoio: Magewell enabled (SDK: ${MAGEWELL_SDK_ROOT})")
elseif(UNIX AND NOT APPLE
       AND EXISTS "${MAGEWELL_SDK_ROOT}/Include/LibMWCapture/MWCapture.h"
       AND EXISTS "${MAGEWELL_SDK_ROOT}/Lib/x64/libMWCapture.a")
  # Linux MWCapture SDK: identical C API + static lib; events go through the
  # SDK's own MWCreateEvent/MWWaitEvent (see magewell/Magewell.hpp).
  list(APPEND VIDEOIO_HDRS
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/Magewell.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellFormats.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellDevices.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellCpuCapture.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellInputBackend.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellCaptureNode.hpp")
  list(APPEND VIDEOIO_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellDevices.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellInputBackend.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellCaptureNode.cpp")
  list(APPEND VIDEOIO_INCS
    "${MAGEWELL_SDK_ROOT}/Include"
    "${MAGEWELL_SDK_ROOT}/Include/LibMWCapture")
  list(APPEND VIDEOIO_DEFS SCORE_HAS_MAGEWELL=1)
  set(VIDEOIO_MAGEWELL_LIB "${MAGEWELL_SDK_ROOT}/Lib/x64/libMWCapture.a")
  set(VIDEOIO_HAS_MAGEWELL TRUE)
  message(STATUS "score-addon-videoio: Magewell enabled (Linux SDK: ${MAGEWELL_SDK_ROOT})")
else()
  message(STATUS "score-addon-videoio: Magewell disabled (need LibMWCapture SDK)")
endif()

# ---------------------------------------------------------------------------
add_library(${PROJECT_NAME}
  ${VIDEOIO_SRCS} ${VIDEOIO_HDRS} ${VIDEOIO_GEN_SRCS})

# The generated DeckLinkAPI_i.c is C with COM GUIDs; compile as-is (no PCH).
if(VIDEOIO_GEN_SRCS)
  set_source_files_properties(${VIDEOIO_GEN_SRCS} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
endif()

target_include_directories(${PROJECT_NAME}
  PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" ${VIDEOIO_INCS})

target_link_libraries(${PROJECT_NAME}
  PUBLIC
    ${QT_PREFIX}::Core ${QT_PREFIX}::Gui ${QT_PREFIX}::Widgets
    score_lib_base score_lib_device
    score_plugin_deviceexplorer score_lib_process
    score_lib_state score_lib_inspector
    score_plugin_gfx
    score_plugin_media)

if(VIDEOIO_DEFS)
  target_compile_definitions(${PROJECT_NAME} PRIVATE ${VIDEOIO_DEFS})
endif()

# The timecode of SDI frames as a sync endpoint, when score has the sync plug-in
if(TARGET score_plugin_sync)
  target_sources(${PROJECT_NAME} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/VideoIOSync.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/VideoIOSync.cpp")
  target_link_libraries(${PROJECT_NAME} PRIVATE score_plugin_sync)
  target_compile_definitions(${PROJECT_NAME} PRIVATE SCORE_ADDON_VIDEOIO_SYNC)
endif()

# --- NVIDIA DVP bridge (vendor-neutral) -------------------------------------
# DVP is not AJA-specific: DeckLink's GPU download rung uses it too. Linking it
# inside the AJA block meant a DeckLink-only build silently lost DVP, because
# the source-side gate was never defined. SCORE_HAS_AJA_DVP_BRIDGE is kept for
# the AJA sources that already spell it that way.
if(TARGET score_nv_dvp_bridge)
  target_link_libraries(${PROJECT_NAME} PRIVATE score_nv_dvp_bridge)
  target_compile_definitions(${PROJECT_NAME} PRIVATE
    SCORE_HAS_VIDEOIO_DVP=1
    SCORE_HAS_AJA_DVP_BRIDGE=1)
  message(STATUS "score-addon-videoio: linking score_nv_dvp_bridge")

  if(WIN32 AND SCORE_NV_DVP_DLL AND EXISTS "${SCORE_NV_DVP_DLL}")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${SCORE_NV_DVP_DLL}"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/dvp.dll"
      COMMENT "Copying dvp.dll alongside ${PROJECT_NAME}")
  endif()
endif()

# --- Argus link --------------------------------------------------------------
if(VIDEOIO_HAS_ARGUS)
  target_link_libraries(${PROJECT_NAME} PRIVATE "${ARGUS_LIBRARY}")
  # The buffer pool is NvBufSurface, which lives in its own library: libnvargus
  # provides the camera API and none of NvBufSurfaceAllocate/Map/FromFd.
  find_library(ARGUS_NVBUFSURFACE_LIBRARY
    NAMES nvbufsurface
    PATHS "${CMAKE_SYSROOT}/usr/lib/${CMAKE_LIBRARY_ARCHITECTURE}/nvidia"
          "${CMAKE_SYSROOT}/usr/lib/aarch64-linux-gnu/nvidia"
          "${CMAKE_SYSROOT}/usr/lib")
  if(ARGUS_NVBUFSURFACE_LIBRARY)
    target_link_libraries(${PROJECT_NAME} PRIVATE "${ARGUS_NVBUFSURFACE_LIBRARY}")
  else()
    message(WARNING "score-addon-videoio: libnvbufsurface not found; the Argus "
                    "buffer pool will not link")
  endif()
  # Argus hands out buffers only as EGLImages, so EGL is required on the Argus
  # path regardless of which QRhi backend is in use.
  find_library(ARGUS_EGL_LIBRARY NAMES EGL)
  if(ARGUS_EGL_LIBRARY)
    target_link_libraries(${PROJECT_NAME} PRIVATE "${ARGUS_EGL_LIBRARY}")
  endif()
endif()

# --- AJA link ----------------------------------------------------------------
if(VIDEOIO_HAS_AJA)
  target_link_libraries(${PROJECT_NAME} PRIVATE ajantv2)
endif()

# --- DELTACAST link ----------------------------------------------------------
if(VIDEOIO_HAS_DELTACAST)
  target_link_libraries(${PROJECT_NAME} PRIVATE "${VIDEOIO_DELTACAST_LIB}")
  if(WIN32 AND EXISTS "${VIDEOIO_DELTACAST_DLL}")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${VIDEOIO_DELTACAST_DLL}"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/VideoMasterHD.dll"
      COMMENT "Copying VideoMasterHD.dll alongside ${PROJECT_NAME}")
  endif()
endif()

# --- Bluefish444 link --------------------------------------------------------
if(VIDEOIO_HAS_BLUEFISH)
  target_link_libraries(${PROJECT_NAME} PRIVATE "${VIDEOIO_BLUEFISH_LIB}")

  # BlueVelvetC.h uses MSVC __declspec(dllimport, deprecated(...)) which clang
  # only accepts with -fdeclspec; that flag is incompatible with score's shared
  # PCH (built without it). Confine both to the bluefish/*.cpp TUs (the only ones
  # that pull in the SDK) — the neutral wiring stays PCH-clean and SDK-free.
  set(VIDEOIO_BLUEFISH_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishDevices.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishOutputBackend.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishInputBackend.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishNode.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bluefish/BluefishCaptureNode.cpp")
  set_source_files_properties(${VIDEOIO_BLUEFISH_SRCS} PROPERTIES
    SKIP_PRECOMPILE_HEADERS ON)
  if(NOT MSVC)
    set_source_files_properties(${VIDEOIO_BLUEFISH_SRCS} PROPERTIES
      COMPILE_OPTIONS -fdeclspec)
  endif()
  if(WIN32 AND EXISTS "${VIDEOIO_BLUEFISH_DLL}")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${VIDEOIO_BLUEFISH_DLL}"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/BlueVelvetC64.dll"
      COMMENT "Copying BlueVelvetC64.dll alongside ${PROJECT_NAME}")
  endif()
endif()

# --- Magewell link -----------------------------------------------------------
if(VIDEOIO_HAS_MAGEWELL)
  target_link_libraries(${PROJECT_NAME} PRIVATE "${VIDEOIO_MAGEWELL_LIB}")
  if(UNIX AND NOT APPLE)
    # Per the Linux SDK examples: MWCapture drives /dev udev enumeration and
    # the capture cards' ALSA audio endpoints from the static lib.
    find_package(Threads REQUIRED)
    target_link_libraries(${PROJECT_NAME} PRIVATE
      Threads::Threads ${CMAKE_DL_LIBS} udev asound)
  endif()

  # MWCapture.h pulls in <Windows.h>/<ks.h>/<ksmedia.h>; it compiles cleanly
  # under clang64 without -fdeclspec (LIBMWCAPTURE_API stays empty since we do
  # not define LIBMWCAPTURE_DLL, so no __declspec(dllimport)). Keep the SDK TUs
  # out of score's shared PCH to avoid Windows-header/PCH ordering surprises,
  # confined to magewell/*.cpp — the neutral wiring stays PCH-clean and SDK-free.
  set(VIDEOIO_MAGEWELL_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellDevices.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellInputBackend.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/magewell/MagewellCaptureNode.cpp")
  set_source_files_properties(${VIDEOIO_MAGEWELL_SRCS} PROPERTIES
    SKIP_PRECOMPILE_HEADERS ON)

  if(WIN32 AND EXISTS "${VIDEOIO_MAGEWELL_DLL}")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${VIDEOIO_MAGEWELL_DLL}"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/LibMWCapture.dll"
      COMMENT "Copying LibMWCapture.dll alongside ${PROJECT_NAME}")
  endif()
endif()

setup_score_plugin(${PROJECT_NAME})

# --- AJA card-to-card round-trip test harness (opt-in) ----------------------
# Relocated from score-addon-aja; off by default since it needs the full plugin
# set + real hardware. Drives the real output path and CPU-staging capture.
option(SCORE_VIDEOIO_BUILD_TESTS "Build the Direct Video I/O (AJA) test harness" OFF)
if(SCORE_VIDEOIO_BUILD_TESTS AND VIDEOIO_HAS_AJA)
  # Personality inspector/switcher: pure ajantv2, no score/Qt dependency, so it
  # stays usable when the graph stack is mid-rebuild.
  add_executable(AJAPersonality tests/AJAPersonality.cpp)
  target_include_directories(AJAPersonality PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${VIDEOIO_AJA_SDK_ROOT}/ajantv2/includes"
    "${VIDEOIO_AJA_SDK_ROOT}")
  target_link_libraries(AJAPersonality PRIVATE ajantv2)

  add_executable(AJARoundtrip tests/AJARoundtrip.cpp)
  target_include_directories(AJARoundtrip PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}"
    "${VIDEOIO_AJA_SDK_ROOT}/ajantv2/includes"
    "${VIDEOIO_AJA_SDK_ROOT}")
  target_link_libraries(AJARoundtrip PRIVATE
    ${PROJECT_NAME} ajantv2
    ${QT_PREFIX}::Core ${QT_PREFIX}::Gui ${QT_PREFIX}::Widgets)

  if(SCORE_STATIC_PLUGINS)
    target_link_libraries(AJARoundtrip PRIVATE ${SCORE_PLUGINS_LIST})
  endif()

  target_compile_definitions(AJARoundtrip PRIVATE SCORE_HAS_AJA=1)
  target_compile_definitions(AJARoundtrip PRIVATE SCORE_HAS_AJA_CUDA_BRIDGE=1)

  # SDK-only (no score/Qt) reproducer for the ARGB->SDI black-output issue.
  add_executable(aja_rgb_repro tests/aja_rgb_repro.cpp)
  target_include_directories(aja_rgb_repro PRIVATE
    "${VIDEOIO_AJA_SDK_ROOT}/ajantv2/includes" "${VIDEOIO_AJA_SDK_ROOT}")
  target_link_libraries(aja_rgb_repro PRIVATE ajantv2)

  # SDK-only HDMI monitor-output validation probe. The Kona 5 has no HDMI
  # input on any personality, so this validates the TX side per mode
  # (framestore -> HDMI out routing + live NTV2HDMIOutputStatus readback);
  # --force-hpd brings the TX up without an EDID sink.
  add_executable(aja_hdmi_out_probe tests/AJAHdmiOutProbe.cpp)
  target_include_directories(aja_hdmi_out_probe PRIVATE
    "${VIDEOIO_AJA_SDK_ROOT}/ajantv2/includes" "${VIDEOIO_AJA_SDK_ROOT}")
  target_link_libraries(aja_hdmi_out_probe PRIVATE ajantv2)
endif()

# --- DeckLink single-card loopback round-trip harness (opt-in) ---------------
if(SCORE_VIDEOIO_BUILD_TESTS AND VIDEOIO_HAS_DECKLINK)
  add_executable(DecklinkRoundtrip tests/DecklinkRoundtrip.cpp)
  target_include_directories(DecklinkRoundtrip PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}"
    ${VIDEOIO_INCS})
  target_link_libraries(DecklinkRoundtrip PRIVATE
    ${PROJECT_NAME}
    ${QT_PREFIX}::Core ${QT_PREFIX}::Gui ${QT_PREFIX}::Widgets)
  if(SCORE_STATIC_PLUGINS)
    target_link_libraries(DecklinkRoundtrip PRIVATE ${SCORE_PLUGINS_LIST})
  endif()
endif()

# --- Magewell live-capture validation (opt-in) --------------------------------
if(SCORE_VIDEOIO_BUILD_TESTS AND VIDEOIO_HAS_MAGEWELL)
  add_executable(MagewellCaptureTest tests/MagewellCaptureTest.cpp)
  target_include_directories(MagewellCaptureTest PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}"
    ${VIDEOIO_INCS})
  target_link_libraries(MagewellCaptureTest PRIVATE
    ${PROJECT_NAME}
    ${QT_PREFIX}::Core ${QT_PREFIX}::Gui ${QT_PREFIX}::Widgets)
  if(SCORE_STATIC_PLUGINS)
    target_link_libraries(MagewellCaptureTest PRIVATE ${SCORE_PLUGINS_LIST})
  endif()
endif()

if(SCORE_TESTING AND VIDEOIO_HAS_V4L2 AND TARGET avutil AND COMMAND score_add_test)
  score_add_test(test_videoio_v4l2_colorimetry
    STANDALONE
    SOURCES tests/V4L2ColorimetryTest.cpp)
  target_include_directories(test_videoio_v4l2_colorimetry PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(test_videoio_v4l2_colorimetry PRIVATE avutil)
endif()

if(SCORE_TESTING AND TARGET avutil AND COMMAND score_add_test)
  score_add_test(test_videoio_aja_pinned_buffer_pool
    STANDALONE
    SOURCES tests/AJAPinnedBufferPoolTest.cpp)
  target_include_directories(test_videoio_aja_pinned_buffer_pool PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(test_videoio_aja_pinned_buffer_pool PRIVATE avutil)
endif()

# --- V4L2 capture validation (Linux) ------------------------------------------
# The kernel cells need neither GPU nor display; the --api renderer cells drive
# the full node/graph path, which is why the addon itself is linked in.
if(SCORE_VIDEOIO_BUILD_TESTS AND VIDEOIO_HAS_V4L2)
  add_executable(V4L2CaptureTest
    tests/V4L2CaptureTest.cpp
    tests/V4L2DonorAllocator.cpp)
  target_include_directories(V4L2CaptureTest PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}"
    ${VIDEOIO_INCS})
  target_link_libraries(V4L2CaptureTest PRIVATE
    ${PROJECT_NAME}
    ${QT_PREFIX}::Core ${QT_PREFIX}::Gui ${QT_PREFIX}::Widgets)
  if(SCORE_STATIC_PLUGINS)
    target_link_libraries(V4L2CaptureTest PRIVATE ${SCORE_PLUGINS_LIST})
  endif()

  # Controls need no GPU, no display and no streaming: they run against
  # whatever cameras the machine has.
  add_executable(V4L2ControlsTest tests/V4L2ControlsTest.cpp)
  target_include_directories(V4L2ControlsTest PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}"
    ${VIDEOIO_INCS})
  target_link_libraries(V4L2ControlsTest PRIVATE
    ${PROJECT_NAME}
    ${QT_PREFIX}::Core ${QT_PREFIX}::Gui ${QT_PREFIX}::Widgets)
  if(SCORE_STATIC_PLUGINS)
    target_link_libraries(V4L2ControlsTest PRIVATE ${SCORE_PLUGINS_LIST})
  endif()

  # Both binaries return 77 when the machine has no capture device.
  add_test(NAME test_videoio_v4l2_controls COMMAND V4L2ControlsTest)
  set_tests_properties(test_videoio_v4l2_controls PROPERTIES
    SKIP_RETURN_CODE 77
    TIMEOUT 300
    RUN_SERIAL TRUE
    LABELS "videoio;v4l2")

  # The capture cells take a device exclusively.
  add_test(NAME test_videoio_v4l2_capture COMMAND V4L2CaptureTest)
  set_tests_properties(test_videoio_v4l2_capture PROPERTIES
    SKIP_RETURN_CODE 77
    TIMEOUT 900
    RUN_SERIAL TRUE
    LABELS "videoio;v4l2")
endif()
