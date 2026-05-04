cmake_minimum_required(VERSION 3.22)
project(SocketCanGW VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ── External dependencies (Conan-managed) ─────────────────────────────────────
find_package(protobuf REQUIRED CONFIG)
find_package(gRPC     REQUIRED CONFIG)

# Conan places protobuf's generated headers in a non-system path.
# Prepend it so they take precedence over any system libprotobuf-dev headers.
include_directories(BEFORE "${protobuf_INCLUDE_DIRS_RELEASE}")

# ── vhal-core exported targets ────────────────────────────────────────────────
# socket-can-gw is a gRPC CLIENT of vhal-core: it calls SetValues to push CAN
# data into vhal-core's property store.  We consume the installed VehicleServer
# proto stubs that vhal-core's cmake --install placed in the staging area.
#
# The superbuild declares DEPENDS vhal-core so these files are guaranteed to
# exist before this CMakeLists.txt is configured.
#
# vhal-types-targets.cmake must be included FIRST: vhal-ipc-grpc-targets.cmake
# declares GRPCVehicleHardware which references vhal-types::VehicleHalUtils and
# vhal-types::IVehicleHardware.  CMake validates all declared target dependencies
# at include time, so those targets must already exist.
set(_VHAL_TYPES_TARGETS
    "${CMAKE_INSTALL_PREFIX}/lib/cmake/vhal-types/vhal-types-targets.cmake")
set(_VHAL_IPC_TARGETS
    "${CMAKE_INSTALL_PREFIX}/lib/cmake/vhal-ipc-grpc/vhal-ipc-grpc-targets.cmake")
foreach(_f IN ITEMS "${_VHAL_TYPES_TARGETS}" "${_VHAL_IPC_TARGETS}")
    if(NOT EXISTS "${_f}")
        message(FATAL_ERROR
            "vhal-core targets not found at:\n  ${_f}\n"
            "Build via the ic-rpi superbuild (build.sh) which builds vhal-core first.")
    endif()
    include("${_f}")
endforeach()

# ── Gateway library ───────────────────────────────────────────────────────────
add_library(gw_lib STATIC
    src/can_decoder.cc
    src/socket_can_iface.cc
    src/can_gateway.cc
    src/vhal_pusher.cc
)
target_include_directories(gw_lib PUBLIC
    src
    ${CMAKE_INSTALL_PREFIX}/include   # VehicleServer.pb.h, VehiclePropValue.pb.h, etc.
)
target_compile_options(gw_lib PRIVATE -Wall -Wextra -Werror)
target_link_libraries(gw_lib PUBLIC
    vhal-ipc-grpc::VehicleServerProtoStub
    gRPC::grpc++
)

# ── Executable ────────────────────────────────────────────────────────────────
add_executable(socket-can-gw src/main.cc)
target_compile_options(socket-can-gw PRIVATE -Wall -Wextra -Werror)
target_link_libraries(socket-can-gw PRIVATE gw_lib)

install(TARGETS socket-can-gw RUNTIME DESTINATION bin)
