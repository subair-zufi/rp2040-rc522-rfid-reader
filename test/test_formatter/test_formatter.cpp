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
    uint8_t uid[4] = {0x04, 0xA3, 0xB2, 0xC1}; // big-endian 0x04A3B2C1
    char out[11];
    formatDecimal10(uid, out);
    TEST_ASSERT_EQUAL_STRING("0077836993", out);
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
    RUN_TEST(test_all_ff);
    return UNITY_END();
}
