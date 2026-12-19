if(ANDROID)
    find_package(wolfssl REQUIRED CONFIG)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(WOLFSSL REQUIRED IMPORTED_TARGET wolfssl)
endif()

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

if(ANDROID)
    target_link_libraries(hproto PUBLIC wolfssl::wolfssl)
else()
    target_link_libraries(hproto PUBLIC PkgConfig::WOLFSSL)
endif()

target_include_directories(hproto
    PUBLIC .
)
