#include <unity.h>
#include <AsciiHid.h>

void setUp(void) {}
void tearDown(void) {}

static void expectKey(char c, uint8_t code, bool shift) {
    uint8_t k = 0; bool s = !shift;
    TEST_ASSERT_TRUE_MESSAGE(asciiToHid(c, &k, &s), "mapping missing");
    TEST_ASSERT_EQUAL_HEX8(code, k);
    TEST_ASSERT_EQUAL(shift, s);
}

void test_letters(void) {
    expectKey('a', 0x04, false);
    expectKey('z', 0x1D, false);
    expectKey('A', 0x04, true);
    expectKey('Z', 0x1D, true);
}

void test_digits(void) {
    expectKey('1', 0x1E, false);
    expectKey('9', 0x26, false);
    expectKey('0', 0x27, false);
}

void test_punctuation(void) {
    expectKey(' ', 0x2C, false);
    expectKey('!', 0x1E, true);
    expectKey('@', 0x1F, true);
    expectKey('-', 0x2D, false);
    expectKey('_', 0x2D, true);
    expectKey('~', 0x35, true);
    expectKey('/', 0x38, false);
    expectKey('?', 0x38, true);
    expectKey('"', 0x34, true);
}

void test_every_printable_maps(void) {
    for (char c = 0x20; c <= 0x7E; c++) {
        uint8_t k; bool s;
        TEST_ASSERT_TRUE(asciiToHid(c, &k, &s));
    }
}

void test_non_printable_rejected(void) {
    uint8_t k; bool s;
    TEST_ASSERT_FALSE(asciiToHid('\n', &k, &s));
    TEST_ASSERT_FALSE(asciiToHid((char)0x7F, &k, &s));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_letters);
    RUN_TEST(test_digits);
    RUN_TEST(test_punctuation);
    RUN_TEST(test_every_printable_maps);
    RUN_TEST(test_non_printable_rejected);
    return UNITY_END();
}
