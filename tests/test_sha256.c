/*
 * test_sha256.c - SHA-256 against the FIPS 180-4 / NIST example vectors.
 */
#include <string.h>

#include "test.h"
#include "../src/ps_sha256.h"

static void test_sha256_hex(const char *message, size_t length, const char *expected)
{
	ps_u8 digest[PS_SHA256_DIGEST_SIZE];
	char hex[PS_SHA256_HEX_SIZE];
	PsSha256 context;

	ps_sha256_init(&context);
	ps_sha256_update(&context, message, length);
	ps_sha256_final(&context, digest);
	ps_hex_encode(digest, PS_SHA256_DIGEST_SIZE, hex);
	TEST_STR(hex, expected);
}

static void test_vectors(void)
{
	const char *two_blocks;

	test_sha256_hex("", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
	test_sha256_hex("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	two_blocks = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
	test_sha256_hex(two_blocks, strlen(two_blocks), "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}

/* One million 'a's fed in uneven pieces, to exercise the block buffering. */
static void test_incremental(void)
{
	ps_u8 digest[PS_SHA256_DIGEST_SIZE];
	char hex[PS_SHA256_HEX_SIZE];
	char chunk[1000];
	PsSha256 context;
	size_t remaining, take, step;
	int i;

	for(i = 0; i < 1000; i++)
		chunk[i] = 'a';
	ps_sha256_init(&context);
	remaining = 1000000;
	step = 1;
	while(remaining > 0)
	{
		take = step < remaining ? step : remaining;
		ps_sha256_update(&context, chunk, take);
		remaining -= take;
		step = step * 7 % 997 + 1;
	}
	ps_sha256_final(&context, digest);
	ps_hex_encode(digest, PS_SHA256_DIGEST_SIZE, hex);
	TEST_STR(hex, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

/* Message lengths around the 55/56/64-byte padding boundaries. */
static void test_padding_boundaries(void)
{
	char message[64];
	int i;

	for(i = 0; i < 64; i++)
		message[i] = 'a';
	test_sha256_hex(message, 55, "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318");
	test_sha256_hex(message, 56, "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a");
	test_sha256_hex(message, 64, "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");
}

void test_suite_sha256(void)
{
	test_vectors();
	test_incremental();
	test_padding_boundaries();
}
