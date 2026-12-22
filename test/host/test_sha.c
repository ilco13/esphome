#include <string.h>
#include "test.h"
#include "sha256.h"

static void hex(const uint8_t *b, size_t n, char *out)
{
    for (size_t i = 0; i < n; i++) snprintf(out + 2 * i, 3, "%02x", b[i]);
}

static void test_sha256_vectors(void)
{
    uint8_t d[32];
    char h[65];
    sha256("abc", 3, d); hex(d, 32, h);
    CHECK(strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);
    sha256("", 0, d); hex(d, 32, h);
    CHECK(strcmp(h, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0);
    const char *m = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    sha256(m, strlen(m), d); hex(d, 32, h);
    CHECK(strcmp(h, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1") == 0);
}

static void test_hmac_rfc4231(void)
{
    uint8_t key[20], d[32];
    char h[65];
    memset(key, 0x0b, sizeof key);
    app_hmac_sha256(key, 20, (const uint8_t *)"Hi There", 8, d); hex(d, 32, h);
    CHECK(strcmp(h, "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7") == 0);
}

static void test_pbkdf2(void)
{
    uint8_t d[32];
    char h[65];
    app_pbkdf2_sha256((const uint8_t *)"password", 8, (const uint8_t *)"salt", 4, 1, d, 32); hex(d, 32, h);
    CHECK(strcmp(h, "120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b") == 0);
    app_pbkdf2_sha256((const uint8_t *)"password", 8, (const uint8_t *)"salt", 4, 4096, d, 32); hex(d, 32, h);
    CHECK(strcmp(h, "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a") == 0);
}

void run_sha_tests(void)
{
    RUN(test_sha256_vectors);
    RUN(test_hmac_rfc4231);
    RUN(test_pbkdf2);
}
