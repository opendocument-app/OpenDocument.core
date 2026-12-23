from pathlib import Path

from conan import ConanFile
from conan.tools.build import check_min_cppstd
from conan.tools.cmake import CMakeToolchain, CMakeDeps, CMake
from conan.tools.files import copy


class OpenDocumentCoreConan(ConanFile):
    name = "odrcore"
    version = ""
    url = "https://github.com/opendocument-app/OpenDocument.core"
    homepage = "https://opendocument.app/"
    description = "C++ library that translates office documents to HTML"
    topics = "open document", "openoffice xml", "open document reader"
    license = "MPL-2.0"

    settings = "os", "arch", "compiler", "build_type"
    options = {
        "shared": [True, False],
        "fPIC": [True, False],
        "with_http_server": [True, False],
        "with_cli": [True, False],
        "with_python": [True, False],
        "with_jni": [True, False],
        "with_apple": [True, False],
        "with_wasm": [True, False],
    }
    default_options = {
        "shared": False,
        "fPIC": True,
        "with_http_server": True,
        "with_cli": True,
        "with_python": False,
        "with_jni": False,
        "with_apple": False,
        "with_wasm": False,
        # paired with PUGIXML_COMPACT in CMakeLists.txt: no prebuilt library
        # to mismatch against the node layout the define changes
        "pugixml/*:header_only": True,
        # only what `crypto_util.cpp` uses. Each algorithm lists its CPU
        # variants; configure drops the ones the target cannot run.
        "botan/*:enable_modules": ",".join([
            "aes", "aes_hwaes", "aes_vaes", "aes_vperm",
            "blowfish", "des", "rc4",
            "cbc", "cfb", "gcm", "ghash_cpu", "ghash_vperm", "ghash_avx512_clmul",
            "md5",
            "sha1", "sha1_armv8", "sha1_avx2", "sha1_simd", "sha1_x86",
            "sha2_32", "sha2_32_armv8", "sha2_32_avx2", "sha2_32_simd", "sha2_32_x86",
            "sha2_64", "sha2_64_armv8", "sha2_64_avx2", "sha2_64_avx512", "sha2_64_x86",
            "hmac", "pbkdf2",
            "argon2", "argon2_simd64", "argon2_simd4x64", "argon2_avx512",
            "base64", "hex",
        ]),
        # only the rar, tar and gzip readers are linked: zlib for gzip, and
        # without it libarchive would run an external `gzip`
        "libarchive/*:with_acl": False,
        "libarchive/*:with_iconv": False,
        "libarchive/*:with_zlib": True,
        # decoding and encoding use the libjpeg API, not turbojpeg
        "libjpeg-turbo/*:turbojpeg": False,
        "libjpeg-turbo/*:libjpeg7_compatibility": False,
        "libjpeg-turbo/*:libjpeg8_compatibility": False,
        "libjpeg-turbo/*:arithmetic_encoder": False,
    }

    exports_sources = ["LICENSE", "apple/*", "cli/*", "cmake/*", "frontend/*", "jni/*", "python/*", "resources/dist/*", "wasm/*", "src/*", "CMakeLists.txt"]

    def config_options(self):
        if self.settings.os == "Windows":
            del self.options.fPIC

    def requirements(self):
        self.requires("pugixml/1.15")
        self.requires("botan/3.14.1")
        self.requires("fmt/11.2.0")
        self.requires("libarchive/3.8.7")
        self.requires("libjpeg-turbo/3.2.1")
        self.requires("md4c/0.5.2")
        self.requires("miniz/3.1.1")
        self.requires("nlohmann_json/3.12.0")
        self.requires("openjpeg/2.5.4")
        self.requires("utfcpp/4.0.9")
        if self.options.get_safe("with_http_server", False):
            self.requires("cpp-httplib/0.47.0")
        if self.options.get_safe("with_python", False):
            self.requires("pybind11/2.13.6")

    def build_requirements(self):
        self.test_requires("gtest/1.14.0")

    def validate_build(self):
        if self.settings.get_safe("compiler.cppstd"):
            check_min_cppstd(self, 23)

    def configure(self):
        if self.options.shared:
            self.options.rm_safe("fPIC")

    def generate(self):
        tc = CMakeToolchain(self)
        tc.variables["CMAKE_PROJECT_VERSION"] = self.version
        tc.variables["ODR_TEST"] = False
        tc.variables["ODR_WITH_HTTP_SERVER"] = self.options.get_safe("with_http_server", False)
        tc.variables["ODR_CLI"] = self.options.get_safe("with_cli", True)
        tc.variables["ODR_PYTHON"] = self.options.get_safe("with_python", False)
        tc.variables["ODR_JNI"] = self.options.get_safe("with_jni", False)
        tc.variables["ODR_APPLE"] = self.options.get_safe("with_apple", False)
        tc.variables["ODR_WASM"] = self.options.get_safe("with_wasm", False)

        tc.generate()

        deps = CMakeDeps(self)
        deps.generate()

    def build(self):
        cmake = CMake(self)
        cmake.configure()
        cmake.build()

    def package(self):
        copy(self, "LICENSE", self.source_folder, str(Path(self.package_folder) / "licenses"))
        cmake = CMake(self)
        cmake.install()

    def package_info(self):
        self.cpp_info.libs = ["odr"]
        # the installed internal headers expose pugixml types, whose layout
        # PUGIXML_COMPACT changes
        self.cpp_info.defines = ["PUGIXML_COMPACT"]
