#include <unity.h>
#include <string.h>
#include <Protocol.h>

void setUp(void) {}
void tearDown(void) {}

void test_hello_trims_cr(void) {
    char line[] = "@HELLO\r\n";
    Parsed p = parseCommand(line);
    TEST_ASSERT_EQUAL(Cmd::Hello, p.cmd);
    TEST_ASSERT_EQUAL(0, p.arg1Len);
}

void test_auth_two_args(void) {
    char line[] = "@AUTH 8899aabbccddeeff A553FED6";
    Parsed p = parseCommand(line);
    TEST_ASSERT_EQUAL(Cmd::Auth, p.cmd);
    TEST_ASSERT_EQUAL(16, p.arg1Len);
    TEST_ASSERT_EQUAL_STRING_LEN("8899aabbccddeeff", p.arg1, 16);
    TEST_ASSERT_EQUAL(8, p.arg2Len);
    TEST_ASSERT_EQUAL_STRING_LEN("A553FED6", p.arg2, 8);
}

void test_mode_value(void) {
    char line[] = "@MODE value";
    Parsed p = parseCommand(line);
    TEST_ASSERT_EQUAL(Cmd::Mode, p.cmd);
    TEST_ASSERT_EQUAL_STRING_LEN("value", p.arg1, 5);
}

void test_write_empty_arg(void) {
    char line[] = "@WRITE ";
    Parsed p = parseCommand(line);
    TEST_ASSERT_EQUAL(Cmd::Write, p.cmd);
    TEST_ASSERT_EQUAL(0, p.arg1Len);
}

void test_other_commands(void) {
    char a[] = "@PROV ab", b[] = "@GET", c[] = "@READ", d[] = "@WRITE 41";
    TEST_ASSERT_EQUAL(Cmd::Prov, parseCommand(a).cmd);
    TEST_ASSERT_EQUAL(Cmd::Get, parseCommand(b).cmd);
    TEST_ASSERT_EQUAL(Cmd::Read, parseCommand(c).cmd);
    TEST_ASSERT_EQUAL(Cmd::Write, parseCommand(d).cmd);
}

void test_no_at_is_unknown(void) {
    char line[] = "HELLO";
    TEST_ASSERT_EQUAL(Cmd::Unknown, parseCommand(line).cmd);
    char line2[] = "@HELLOX";
    TEST_ASSERT_EQUAL(Cmd::Unknown, parseCommand(line2).cmd);
}

void test_hex_decode_mixed_case(void) {
    uint8_t out[4];
    TEST_ASSERT_EQUAL(2, hexDecode("0aFF", 4, out, sizeof out));
    TEST_ASSERT_EQUAL_HEX8(0x0a, out[0]);
    TEST_ASSERT_EQUAL_HEX8(0xff, out[1]);
}

void test_hex_decode_errors(void) {
    uint8_t out[1];
    TEST_ASSERT_EQUAL(-1, hexDecode("abc", 3, out, 1));   // odd
    TEST_ASSERT_EQUAL(-1, hexDecode("zz", 2, out, 1));    // bad char
    TEST_ASSERT_EQUAL(-1, hexDecode("0102", 4, out, 1));  // overflow
}

void test_hex_encode_lowercase(void) {
    const uint8_t in[3] = {0x00, 0xAB, 0x7f};
    char out[7];
    hexEncode(in, 3, out);
    TEST_ASSERT_EQUAL_STRING("00ab7f", out);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_hello_trims_cr);
    RUN_TEST(test_auth_two_args);
    RUN_TEST(test_mode_value);
    RUN_TEST(test_write_empty_arg);
    RUN_TEST(test_other_commands);
    RUN_TEST(test_no_at_is_unknown);
    RUN_TEST(test_hex_decode_mixed_case);
    RUN_TEST(test_hex_decode_errors);
    RUN_TEST(test_hex_encode_lowercase);
    return UNITY_END();
}
