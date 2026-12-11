#include <unity.h>
#include <string.h>
#include <CardValue.h>

void setUp(void) {}
void tearDown(void) {}

void test_round_trip(void) {
    uint8_t blk[48];
    TEST_ASSERT_TRUE(encodeCardValue("EMP-0042", 8, blk));
    TEST_ASSERT_EQUAL_HEX8(0xA5, blk[0]);
    TEST_ASSERT_EQUAL(8, blk[1]);
    char out[CARD_VALUE_MAX + 1]; size_t len = 0;
    TEST_ASSERT_TRUE(decodeCardValue(blk, out, &len));
    TEST_ASSERT_EQUAL(8, len);
    TEST_ASSERT_EQUAL_STRING("EMP-0042", out);
}

void test_padding_is_zero(void) {
    uint8_t blk[48]; memset(blk, 0xEE, sizeof blk);
    TEST_ASSERT_TRUE(encodeCardValue("ab", 2, blk));
    for (int i = 4; i < 48; i++) TEST_ASSERT_EQUAL_HEX8(0x00, blk[i]);
}

void test_length_limit(void) {
    char s[48]; memset(s, 'x', sizeof s);
    TEST_ASSERT_TRUE(validateCardValue(s, 46));
    TEST_ASSERT_FALSE(validateCardValue(s, 47));
    uint8_t blk[48];
    TEST_ASSERT_FALSE(encodeCardValue(s, 47, blk));
}

void test_empty_value_valid(void) {
    TEST_ASSERT_TRUE(validateCardValue("", 0));
}

void test_rejects_control_and_non_ascii(void) {
    TEST_ASSERT_FALSE(validateCardValue("a\n", 2));
    TEST_ASSERT_FALSE(validateCardValue("a\t", 2));
    TEST_ASSERT_FALSE(validateCardValue("\xC3\xA9", 2));
    TEST_ASSERT_FALSE(validateCardValue("\x7F", 1));
    TEST_ASSERT_TRUE(validateCardValue(" ~", 2));
}

void test_decode_blank_card(void) {
    uint8_t blk[48] = {0};
    char out[CARD_VALUE_MAX + 1]; size_t len;
    TEST_ASSERT_FALSE(decodeCardValue(blk, out, &len));
}

void test_decode_bad_length(void) {
    uint8_t blk[48] = {0xA5, 47};
    char out[CARD_VALUE_MAX + 1]; size_t len;
    TEST_ASSERT_FALSE(decodeCardValue(blk, out, &len));
}

void test_decode_non_printable_payload(void) {
    uint8_t blk[48] = {0xA5, 2, 'a', 0x01};
    char out[CARD_VALUE_MAX + 1]; size_t len;
    TEST_ASSERT_FALSE(decodeCardValue(blk, out, &len));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_round_trip);
    RUN_TEST(test_padding_is_zero);
    RUN_TEST(test_length_limit);
    RUN_TEST(test_empty_value_valid);
    RUN_TEST(test_rejects_control_and_non_ascii);
    RUN_TEST(test_decode_blank_card);
    RUN_TEST(test_decode_bad_length);
    RUN_TEST(test_decode_non_printable_payload);
    return UNITY_END();
}
