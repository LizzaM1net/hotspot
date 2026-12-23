#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <hproto.h>
#include <hlog.h>
#include <vector>

struct SimpleStruct {
    int32_t a, b, c;
};

struct PaddedStruct {
    int32_t a;
    double b;
    int32_t c;
};

struct EmptyStruct {};

struct NestedStruct {
    SimpleStruct a;
    EmptyStruct b;
};

TEST_CASE("hproto_write serializes int correctly", "[hproto]") {
    hLog() << "Testing int serialize";
    int number = 10;
    const unsigned char numberExpected[] = {
        0x0A, 0x00, 0x00, 0x00,
    };
    char numberReal[hproto_size(number)];
    hproto_write(number, numberReal);
    REQUIRE(sizeof(numberReal) == sizeof(numberExpected));
    REQUIRE(memcmp(numberReal, numberExpected, sizeof(numberReal)) == 0);
}

TEST_CASE("hproto_read deserializes int correctly", "[hproto]") {
    hLog() << "Testing int deserialize";
    const unsigned char numberData[] = {
        0x0A, 0x00, 0x00, 0x00,
    };

    int number = hproto_read<int>((char *)numberData);
    REQUIRE(hproto_size(number) == sizeof(numberData));
    REQUIRE(number == 10);
}

TEST_CASE("hproto_write serializes double correctly", "[hproto]") {
    hLog() << "Testing double serialize";
    double number = 1.42;
    const unsigned char numberExpected[] = {
        0xB8, 0x1E, 0x85, 0xEB,
        0x51, 0xB8, 0xF6, 0x3F,
    };
    char numberReal[hproto_size(number)];
    hproto_write(number, numberReal);
    REQUIRE(sizeof(numberReal) == sizeof(numberExpected));
    REQUIRE(memcmp(numberReal, numberExpected, sizeof(numberReal)) == 0);
}

TEST_CASE("hproto_write deserializes double correctly", "[hproto]") {
    hLog() << "Testing double deserialize";
    const unsigned char numberData[] = {
        0xB8, 0x1E, 0x85, 0xEB,
        0x51, 0xB8, 0xF6, 0x3F,
    };

    double number = hproto_read<double>((char*)numberData);
    REQUIRE(hproto_size(number) == sizeof(numberData));
    REQUIRE(number == 1.42);
}

TEST_CASE("hproto_write serializes SimpleStruct correctly", "[hproto]") {
    hLog() << "Testing SimpleStruct serialize";
    SimpleStruct simpleObj{1, 2, 3};
    const unsigned char simpleExpected[] = {
        0x01, 0x00, 0x00, 0x00,
        0x02, 0x00, 0x00, 0x00,
        0x03, 0x00, 0x00, 0x00,
    };
    char simpleReal[hproto_size(simpleObj)];
    hproto_write(simpleObj, simpleReal);
    REQUIRE(sizeof(simpleReal) == sizeof(simpleExpected));
    REQUIRE(memcmp(simpleReal, simpleExpected, sizeof(simpleReal)) == 0);
}

TEST_CASE("hproto_write deserializes SimpleStruct correctly", "[hproto]") {
    hLog() << "Testing SimpleStruct deserialize";
    const unsigned char simpleData[] = {
        0x01, 0x00, 0x00, 0x00,
        0x02, 0x00, 0x00, 0x00,
        0x03, 0x00, 0x00, 0x00,
    };

    SimpleStruct simple = hproto_read<SimpleStruct>((char*)simpleData);
    REQUIRE(hproto_size(simple) == sizeof(simpleData));
    REQUIRE(simple.a == 1);
    REQUIRE(simple.b == 2);
    REQUIRE(simple.c == 3);
}

TEST_CASE("hproto_write serializes PaddedStruct correctly, zeroing padding", "[hproto]") {
    hLog() << "Testing PaddedStruct serialize";
    PaddedStruct paddedObj{1, 2.0, 3};
    const unsigned char paddedExpected[] = {
        0x01, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40,
        0x03, 0x00, 0x00, 0x00,
    };
    char paddedReal[hproto_size(paddedObj)];
    hproto_write(paddedObj, paddedReal);
    REQUIRE(sizeof(paddedReal) == sizeof(paddedExpected));
    REQUIRE(memcmp(paddedReal, paddedExpected, sizeof(paddedReal)) == 0);
}

TEST_CASE("hproto_write deserializes PaddedStruct correctly, zeroing padding", "[hproto]") {
    hLog() << "Testing PaddedStruct deserialize";
    const unsigned char paddedData[] = {
        0x01, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40,
        0x03, 0x00, 0x00, 0x00,
    };

    PaddedStruct padded = hproto_read<PaddedStruct>((char*)paddedData);
    REQUIRE(hproto_size(padded) == sizeof(paddedData));
    REQUIRE(padded.a == 1);
    REQUIRE(padded.b == 2.0);
    REQUIRE(padded.c == 3);
}

TEST_CASE("hproto_write serializes EmptyStruct correctly", "[hproto]") {
    hLog() << "Testing EmptyStruct serialize";
    EmptyStruct emptyObj;
    const unsigned char emptyExpected[] = {};
    char emptyReal[hproto_size(emptyObj)];
    hproto_write(emptyObj, emptyReal);
    REQUIRE(sizeof(emptyReal) == sizeof(emptyExpected));
    REQUIRE(memcmp(emptyReal, emptyExpected, sizeof(emptyReal)) == 0);
}

TEST_CASE("hproto_write deserializes EmptyStruct correctly", "[hproto]") {
    hLog() << "Testing EmptyStruct deserialize";
    const unsigned char emptyData[] = {};

    EmptyStruct empty = hproto_read<EmptyStruct>((char*)emptyData);
    REQUIRE(hproto_size(empty) == sizeof(emptyData));
}

TEST_CASE("hproto_write serializes NestedStruct correctly", "[hproto]") {
    hLog() << "Testing NestedStruct serialize";
    NestedStruct nestedObj{
        {3, 2, 1}
    };
    const unsigned char nestedExpected[] = {
        0x03, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00,
    };
    char nestedReal[hproto_size(nestedObj)];
    hproto_write(nestedObj, nestedReal);
    REQUIRE(sizeof(nestedReal) == sizeof(nestedExpected));
    REQUIRE(memcmp(nestedReal, nestedExpected, sizeof(nestedReal)) == 0);
}

TEST_CASE("hproto_write deserializes NestedStruct correctly", "[hproto]") {
    hLog() << "Testing NestedStruct deserialize";
    const unsigned char nestedData[] = {
        0x03, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00,
    };

    NestedStruct nested = hproto_read<NestedStruct>((char*)nestedData);
    REQUIRE(hproto_size(nested) == sizeof(nestedData));
    REQUIRE(nested.a.a == 3);
    REQUIRE(nested.a.b == 2);
    REQUIRE(nested.a.c == 1);
}

struct VectorStruct {
    int32_t tag;
    std::vector<int32_t> nums;
};

TEST_CASE("hproto_write serializes std::vector<int32_t> correctly", "[hproto]") {
    hLog() << "Testing std::vector<int32_t> serialize";
    std::vector<int32_t> nums{1, 2, 3};
    const unsigned char numsExpected[] = {
        0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00,
        0x02, 0x00, 0x00, 0x00,
        0x03, 0x00, 0x00, 0x00,
    };
    char numsReal[hproto_size(nums)];
    hproto_write(nums, numsReal);
    REQUIRE(sizeof(numsReal) == sizeof(numsExpected));
    REQUIRE(memcmp(numsReal, numsExpected, sizeof(numsReal)) == 0);
}

TEST_CASE("hproto_read deserializes std::vector<int32_t> correctly", "[hproto]") {
    hLog() << "Testing std::vector<int32_t> deserialize";
    const unsigned char numsData[] = {
        0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00,
        0x02, 0x00, 0x00, 0x00,
        0x03, 0x00, 0x00, 0x00,
    };

    std::vector<int32_t> nums = hproto_read<std::vector<int32_t>>((char*)numsData);
    REQUIRE(hproto_size(nums) == sizeof(numsData));
    REQUIRE(nums.size() == 3);
    REQUIRE(nums[0] == 1);
    REQUIRE(nums[1] == 2);
    REQUIRE(nums[2] == 3);
}

TEST_CASE("hproto_write serializes empty std::vector correctly", "[hproto]") {
    hLog() << "Testing empty std::vector serialize";
    std::vector<int32_t> empty;
    const unsigned char emptyExpected[] = {
        0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    };
    char emptyReal[hproto_size(empty)];
    hproto_write(empty, emptyReal);
    REQUIRE(sizeof(emptyReal) == sizeof(emptyExpected));
    REQUIRE(memcmp(emptyReal, emptyExpected, sizeof(emptyReal)) == 0);
}

TEST_CASE("hproto_read deserializes empty std::vector correctly", "[hproto]") {
    hLog() << "Testing empty std::vector deserialize";
    const unsigned char emptyData[] = {
        0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    };

    std::vector<int32_t> empty = hproto_read<std::vector<int32_t>>((char*)emptyData);
    REQUIRE(hproto_size(empty) == sizeof(emptyData));
    REQUIRE(empty.empty());
}

TEST_CASE("hproto_write serializes std::vector<SimpleStruct> correctly", "[hproto]") {
    hLog() << "Testing std::vector<SimpleStruct> serialize";
    std::vector<SimpleStruct> structs{{1, 2, 3}, {4, 5, 6}};
    const unsigned char structsExpected[] = {
        0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00,
        0x04, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00,
    };
    char structsReal[hproto_size(structs)];
    hproto_write(structs, structsReal);
    REQUIRE(sizeof(structsReal) == sizeof(structsExpected));
    REQUIRE(memcmp(structsReal, structsExpected, sizeof(structsReal)) == 0);
}

TEST_CASE("hproto_read deserializes std::vector<SimpleStruct> correctly", "[hproto]") {
    hLog() << "Testing std::vector<SimpleStruct> deserialize";
    const unsigned char structsData[] = {
        0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00,
        0x04, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00, 0x00,
    };

    std::vector<SimpleStruct> structs = hproto_read<std::vector<SimpleStruct>>((char*)structsData);
    REQUIRE(hproto_size(structs) == sizeof(structsData));
    REQUIRE(structs.size() == 2);
    REQUIRE(structs[0].a == 1);
    REQUIRE(structs[0].b == 2);
    REQUIRE(structs[0].c == 3);
    REQUIRE(structs[1].a == 4);
    REQUIRE(structs[1].b == 5);
    REQUIRE(structs[1].c == 6);
}

TEST_CASE("hproto_write serializes nested std::vector correctly", "[hproto]") {
    hLog() << "Testing nested std::vector serialize";
    std::vector<std::vector<int32_t>> nested{{1, 2}, {3}};
    const unsigned char nestedExpected[] = {
        0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x38, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
        0x03, 0x00, 0x00, 0x00,
    };
    char nestedReal[hproto_size(nested)];
    hproto_write(nested, nestedReal);
    REQUIRE(sizeof(nestedReal) == sizeof(nestedExpected));
    REQUIRE(memcmp(nestedReal, nestedExpected, sizeof(nestedReal)) == 0);
}

TEST_CASE("hproto_read deserializes nested std::vector correctly", "[hproto]") {
    hLog() << "Testing nested std::vector deserialize";
    const unsigned char nestedData[] = {
        0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x38, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
        0x03, 0x00, 0x00, 0x00,
    };

    std::vector<std::vector<int32_t>> nested = hproto_read<std::vector<std::vector<int32_t>>>((char*)nestedData);
    REQUIRE(hproto_size(nested) == sizeof(nestedData));
    REQUIRE(nested.size() == 2);
    REQUIRE(nested[0].size() == 2);
    REQUIRE(nested[0][0] == 1);
    REQUIRE(nested[0][1] == 2);
    REQUIRE(nested[1].size() == 1);
    REQUIRE(nested[1][0] == 3);
}

TEST_CASE("hproto_write serializes struct with std::vector field correctly", "[hproto]") {
    hLog() << "Testing VectorStruct serialize";
    VectorStruct vectorObj{7, {13, 42}};
    const unsigned char vectorExpected[] = {
        0x07, 0x00, 0x00, 0x00,
        0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x0D, 0x00, 0x00, 0x00,
        0x2A, 0x00, 0x00, 0x00,
    };
    char vectorReal[hproto_size(vectorObj)];
    hproto_write(vectorObj, vectorReal);
    REQUIRE(sizeof(vectorReal) == sizeof(vectorExpected));
    REQUIRE(memcmp(vectorReal, vectorExpected, sizeof(vectorReal)) == 0);
}

TEST_CASE("hproto_read deserializes struct with std::vector field correctly", "[hproto]") {
    hLog() << "Testing VectorStruct deserialize";
    const unsigned char vectorData[] = {
        0x07, 0x00, 0x00, 0x00,
        0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x0D, 0x00, 0x00, 0x00,
        0x2A, 0x00, 0x00, 0x00,
    };

    VectorStruct vectorObj = hproto_read<VectorStruct>((char*)vectorData);
    REQUIRE(hproto_size(vectorObj) == sizeof(vectorData));
    REQUIRE(vectorObj.tag == 7);
    REQUIRE(vectorObj.nums.size() == 2);
    REQUIRE(vectorObj.nums[0] == 13);
    REQUIRE(vectorObj.nums[1] == 42);
}
