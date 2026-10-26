#include <catch2/catch_test_macros.hpp>

#include <hbuffer.h>
#include <hlog.h>

TEST_CASE("hproto_write serializes std::string correctly", "[hproto]") {
    hLog() << "Testing std::string serializes";
    std::string string = "abc 123";
    const unsigned char stringExpected[] = {
        0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x61, 0x62, 0x63, 0x20, 0x31, 0x32, 0x33
    };
    char stringReal[hproto_size(string)];
    hproto_write(string, stringReal);
    REQUIRE(sizeof(stringReal) == sizeof(stringExpected));
    REQUIRE(memcmp(stringReal, stringExpected, sizeof(stringReal)) == 0);
}

TEST_CASE("hproto_write deserializes std::string correctly", "[hproto]") {
    hLog() << "Testing std::string deserializes";
    const unsigned char stringData[] = {
        0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x61, 0x62, 0x63, 0x20, 0x31, 0x32, 0x33
    };

    std::string string = hproto_read<std::string>((char*)stringData);
    REQUIRE(hproto_size(string) == sizeof(stringData));
    REQUIRE(string == "abc 123");
}
