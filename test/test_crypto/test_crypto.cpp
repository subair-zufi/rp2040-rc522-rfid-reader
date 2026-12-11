#include <unity.h>
#include <string.h>
#include <Sha256Hmac.h>
#include <Protocol.h>

void setUp(void) {}
void tearDown(void) {}

static void assertHex(const char* expected, const uint8_t d[32]) {
    char got[65];
    hexEncode(d, 32, got);
    TEST_ASSERT_EQUAL_STRING(expected, got);
}

void test_sha256_abc(void) {
    uint8_t d[32];
    sha256((const uint8_t*)"abc", 3, d);
    assertHex("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", d);
}

void test_hmac_rfc4231_case1(void) {
    uint8_t key[20]; memset(key, 0x0b, sizeof key);
    uint8_t d[32];
    hmacSha256(key, 20, (const uint8_t*)"Hi There", 8, d);
    assertHex("b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7", d);
}

void test_hmac_rfc4231_case2(void) {
    const char* msg = "what do ya want for nothing?";
    uint8_t d[32];
    hmacSha256((const uint8_t*)"Jefe", 4, (const uint8_t*)msg, strlen(msg), d);
    assertHex("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", d);
}

void test_hmac_long_key(void) {
    uint8_t key[131]; memset(key, 0xaa, sizeof key);
    const char* msg = "Test Using Larger Than Block-Size Key - Hash Key First";
    uint8_t d[32];
    hmacSha256(key, 131, (const uint8_t*)msg, strlen(msg), d);
    assertHex("60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54", d);
}

void test_shared_device_key_vector(void) {
    uint8_t master[32]; for (int i = 0; i < 32; i++) master[i] = (uint8_t)i;
    const uint8_t chip[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    uint8_t k[32];
    hmacSha256(master, 32, chip, 8, k);
    assertHex("5ea9633fb4bd1788197520638af1f7a6f31ebe0ab983ff0f1f20db34c8b804b0", k);
}

void test_const_time_eq(void) {
    uint8_t a[4] = {1, 2, 3, 4}, b[4] = {1, 2, 3, 4}, c[4] = {1, 2, 3, 5};
    TEST_ASSERT_TRUE(constTimeEq(a, b, 4));
    TEST_ASSERT_FALSE(constTimeEq(a, c, 4));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_sha256_abc);
    RUN_TEST(test_hmac_rfc4231_case1);
    RUN_TEST(test_hmac_rfc4231_case2);
    RUN_TEST(test_hmac_long_key);
    RUN_TEST(test_shared_device_key_vector);
    RUN_TEST(test_const_time_eq);
    return UNITY_END();
}
