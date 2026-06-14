#include <unity.h>
#include <string.h>
#include <UidFormat.h>

void setUp(void) {}
void tearDown(void) {}

void test_all_zero(void) {
    uint8_t uid[4] = {0x00, 0x00, 0x00, 0x00};
    char out[11];
    formatDecimal10(uid, out);
    TEST_ASSERT_EQUAL_STRING("0000000000", out);
}

void test_example_uid(void) {
    // bytes 04 A3 B2 C1 -> little-endian 0xC1B2A304
    uint8_t uid[4] = {0x04, 0xA3, 0xB2, 0xC1};
    char out[11];
    formatDecimal10(uid, out);
    TEST_ASSERT_EQUAL_STRING("3249709828", out);
}

void test_reference_example(void) {
    // Python reference: "025B2704" -> 04 27 5B 02 -> 69688066
    uint8_t uid[4] = {0x02, 0x5B, 0x27, 0x04};
    char out[11];
    formatDecimal10(uid, out);
    TEST_ASSERT_EQUAL_STRING("0069688066", out);
}

void test_all_ff(void) {
    uint8_t uid[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    char out[11];
    formatDecimal10(uid, out);
    TEST_ASSERT_EQUAL_STRING("4294967295", out);
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_all_zero);
    RUN_TEST(test_example_uid);
    RUN_TEST(test_reference_example);
    RUN_TEST(test_all_ff);
    return UNITY_END();
}
