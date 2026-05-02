cmake_minimum_required(VERSION 3.22)
project(SocketCanGW VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ── Dependencies (Conan-managed) ──────────────────────────────────────────────
find_package(protobuf REQUIRED CONFIG)
find_package(gRPC     REQUIRED CONFIG)

# Conan's build modules locate protoc and grpc_cpp_plugin via find_program(),
# which hits any system-installed binary in PATH before the Conan-managed one.
# Use the package-folder variables set by CMakeDeps to bypass this.
set(PROTOC_EXE      "${protobuf_PACKAGE_FOLDER_RELEASE}/bin/protoc")
set(GRPC_CPP_PLUGIN "${grpc_PACKAGE_FOLDER_RELEASE}/bin/grpc_cpp_plugin")

# If system libprotobuf-dev is installed, its /usr/include headers would be
# found before the Conan ones (which arrive as -isystem), causing version
# mismatch errors in generated pb.h. Prepend Conan's path as a -I flag.
include_directories(BEFORE "${protobuf_INCLUDE_DIRS_RELEASE}")

# ── Proto code generation ─────────────────────────────────────────────────────
set(PROTO_FILE    ${CMAKE_SOURCE_DIR}/proto/ClusterUiBasic.proto)
set(PROTO_GEN_DIR ${CMAKE_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${PROTO_GEN_DIR})

set(PB_CC      ${PROTO_GEN_DIR}/ClusterUiBasic.pb.cc)
set(PB_H       ${PROTO_GEN_DIR}/ClusterUiBasic.pb.h)
set(GRPC_PB_CC ${PROTO_GEN_DIR}/ClusterUiBasic.grpc.pb.cc)
set(GRPC_PB_H  ${PROTO_GEN_DIR}/ClusterUiBasic.grpc.pb.h)

add_custom_command(
    OUTPUT  ${PB_CC} ${PB_H} ${GRPC_PB_CC} ${GRPC_PB_H}
    COMMAND ${PROTOC_EXE}
            --proto_path=${CMAKE_SOURCE_DIR}/proto
            --cpp_out=${PROTO_GEN_DIR}
            --grpc_out=${PROTO_GEN_DIR}
            --plugin=protoc-gen-grpc=${GRPC_CPP_PLUGIN}
            ${PROTO_FILE}
    DEPENDS ${PROTO_FILE}
    COMMENT "Generating protobuf/gRPC C++ from ClusterUiBasic.proto"
)

add_library(cluster_ui_basic_proto STATIC ${PB_CC} ${GRPC_PB_CC})
target_include_directories(cluster_ui_basic_proto PUBLIC
    $<BUILD_INTERFACE:${PROTO_GEN_DIR}>
)
target_link_libraries(cluster_ui_basic_proto PUBLIC
    protobuf::libprotobuf
    gRPC::grpc++
)
target_compile_options(cluster_ui_basic_proto PRIVATE -Wno-unused-parameter)

# ── Gateway library ───────────────────────────────────────────────────────────
add_library(gw_lib STATIC
    src/can_decoder.cc
    src/socket_can_iface.cc
    src/can_gateway.cc
    src/grpc_service.cc
)
target_include_directories(gw_lib PUBLIC src)
target_compile_options(gw_lib PRIVATE -Wall -Wextra -Werror)
target_link_libraries(gw_lib PUBLIC
    cluster_ui_basic_proto
    gRPC::grpc++
)

# ── Executable ────────────────────────────────────────────────────────────────
add_executable(socket_can_gw src/main.cc)
target_compile_options(socket_can_gw PRIVATE -Wall -Wextra -Werror)
target_link_libraries(socket_can_gw PRIVATE
    gw_lib
    gRPC::grpc++
)
