find_package(wolfssl CONFIG QUIET)

if(NOT TARGET wolfssl::wolfssl)
    include(FetchContent)

    set(_hotspot_build_shared_libs "${BUILD_SHARED_LIBS}")
    set(BUILD_SHARED_LIBS OFF)

    set(WOLFSSL_DTLS yes CACHE STRING "" FORCE)
    set(WOLFSSL_DTLS13 yes CACHE STRING "" FORCE)
    set(WOLFSSL_DTLS_MTU yes CACHE STRING "" FORCE)
    set(WOLFSSL_KEYGEN yes CACHE STRING "" FORCE)
    set(WOLFSSL_CERTGEN yes CACHE STRING "" FORCE)
    set(WOLFSSL_OPENSSLEXTRA yes CACHE STRING "" FORCE)
    set(WOLFSSL_EXAMPLES no CACHE STRING "" FORCE)
    set(WOLFSSL_CRYPT_TESTS no CACHE STRING "" FORCE)
    set(WOLFSSL_INSTALL no CACHE STRING "" FORCE)

    FetchContent_Declare(
        wolfssl
        URL https://github.com/wolfSSL/wolfssl/archive/refs/tags/v5.9.4-stable.tar.gz
        URL_HASH SHA256=7256bfc89b183a75183806c7debfa203443873b0b4a562e1b80d68e01b45ac57
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(wolfssl)

    set(BUILD_SHARED_LIBS "${_hotspot_build_shared_libs}")
endif()

if(NOT TARGET wolfssl::wolfssl)
    message(FATAL_ERROR "wolfSSL was not found and could not be built")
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
    hsocket.h
    hsocket.cpp
    hudpchannel.h
    hudpchannel.cpp
    dtlschannel.h
    dtlschannel.cpp
    htcpchannel.h
    htcpchannel.cpp
    htlschannel.h
    htlschannel.cpp
)

target_link_libraries(hproto PUBLIC wolfssl::wolfssl)
if(WIN32)
    target_link_libraries(hproto PUBLIC ws2_32)
endif()

target_include_directories(hproto
    PUBLIC .
)
