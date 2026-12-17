find_package(PkgConfig REQUIRED)
pkg_check_modules(WOLFSSL REQUIRED IMPORTED_TARGET wolfssl)

add_executable(hdtlsrelay main.cpp)
target_link_libraries(hdtlsrelay PRIVATE hproto PkgConfig::WOLFSSL)
