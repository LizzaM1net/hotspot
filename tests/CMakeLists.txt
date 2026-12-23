set(CACHE{CMAKE_CTEST_ARGUMENTS} VALUE "--output-on-failure")

find_package(Catch2 3 QUIET)
if(NOT TARGET Catch2::Catch2WithMain)
    include(FetchContent)
    FetchContent_Declare(
        Catch2
        URL https://github.com/catchorg/Catch2/archive/refs/tags/v3.8.1.tar.gz
        URL_HASH SHA256=18b3f70ac80fccc340d8c6ff0f339b2ae64944782f8d2fca2bd705cf47cadb79
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(Catch2)
endif()

add_executable(test_hproto test_hproto.cpp)
target_link_libraries(test_hproto PRIVATE hproto Catch2::Catch2WithMain)
add_test(NAME hproto COMMAND test_hproto)

add_executable(test_hvariant test_hvariant.cpp)
target_link_libraries(test_hvariant PRIVATE hproto Catch2::Catch2WithMain)
add_test(NAME hvariant COMMAND test_hvariant)

add_executable(test_reflection test_reflection.cpp)
target_link_libraries(test_reflection PRIVATE hproto Catch2::Catch2WithMain)
add_test(NAME reflection COMMAND test_reflection)

add_executable(test_hbuffer test_hbuffer.cpp)
target_link_libraries(test_hbuffer PRIVATE hproto Catch2::Catch2WithMain)
add_test(NAME hbuffer COMMAND test_hbuffer)

add_executable(test_udp test_udp.cpp)
target_link_libraries(test_udp PRIVATE hproto Catch2::Catch2WithMain)
add_test(NAME udp COMMAND test_udp)
set_tests_properties(udp PROPERTIES TIMEOUT 10)

add_executable(test_dtls test_dtls.cpp)
target_link_libraries(test_dtls PRIVATE hproto Catch2::Catch2WithMain)
target_compile_definitions(test_dtls PRIVATE
    HOTSPOT_SERVER_CERT="${CMAKE_SOURCE_DIR}/certs/server-cert.pem"
    HOTSPOT_SERVER_KEY="${CMAKE_SOURCE_DIR}/certs/server-key.pem"
)
add_test(NAME dtls COMMAND test_dtls)
set_tests_properties(dtls PROPERTIES TIMEOUT 15)

add_executable(test_htls test_htls.cpp)
target_link_libraries(test_htls PRIVATE hproto Catch2::Catch2WithMain)
target_compile_definitions(test_htls PRIVATE
    HOTSPOT_SERVER_CERT="${CMAKE_SOURCE_DIR}/certs/server-cert.pem"
    HOTSPOT_SERVER_KEY="${CMAKE_SOURCE_DIR}/certs/server-key.pem"
)
add_test(NAME htls COMMAND test_htls)
set_tests_properties(htls PROPERTIES TIMEOUT 15)
