from conan import ConanFile
from conan.tools.cmake import CMakeToolchain, CMakeDeps


class SocketCanGWConan(ConanFile):
    name = "SocketCanGW"
    version = "0.1"
    settings = "os", "compiler", "build_type", "arch"

    def requirements(self):
        self.requires("grpc/1.69.0")
        # Do NOT add protobuf here — gRPC pulls it in transitively.

    def generate(self):
        tc = CMakeToolchain(self)
        tc.generate()
        CMakeDeps(self).generate()
