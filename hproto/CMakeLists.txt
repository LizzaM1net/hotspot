find_package(PkgConfig REQUIRED)
pkg_check_modules(WOLFSSL REQUIRED IMPORTED_TARGET wolfssl)

add_library(hproto
    hlog.h
    hlog.cpp
    hbuffer.h
    hproto.h
    hproto_types.h
    hproto_router.h
    hproto_reflection.h
    hchannel.h
    hudpchannel.h
    hudpchannel.cpp
    dtlschannel.h
    dtlschannel.cpp
)

target_link_libraries(hproto PUBLIC PkgConfig::WOLFSSL)

target_include_directories(hproto
    PUBLIC .
)
