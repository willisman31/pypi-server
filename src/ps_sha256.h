/*
 * ps_sha256.h - SHA-256 (FIPS 180-4) and hex encoding.
 *
 * SHA-256 is the hash the Simple API recommends for file URLs
 * ("#sha256=<hex>") and the one twine sends as sha256_digest.
 */
#ifndef PS_SHA256_H
#define PS_SHA256_H

#include "ps_base.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PS_SHA256_DIGEST_SIZE 32
#define PS_SHA256_BLOCK_SIZE 64
/* 64 hex digits plus '\0' */
#define PS_SHA256_HEX_SIZE 65

typedef struct{
	ps_u32 state[8];
	ps_u64 length;                      /* bytes hashed so far */
	ps_u8 block[PS_SHA256_BLOCK_SIZE];  /* pending partial block */
	unsigned int block_used;
}PsSha256;

extern void ps_sha256_init(PsSha256 *context);
extern void ps_sha256_update(PsSha256 *context, const void *data, size_t length);
/* Writes PS_SHA256_DIGEST_SIZE bytes. The context must be re-initialised
 * before reuse. */
extern void ps_sha256_final(PsSha256 *context, ps_u8 *digest);

/* Hashes a whole file, writing lowercase hex into hex[PS_SHA256_HEX_SIZE].
 * If `size` is not NULL it receives the number of bytes read, so the size
 * and digest always describe the same contents. */
extern PsStatus ps_sha256_file(const char *path, char *hex, ps_u64 *size);

/* Writes length * 2 lowercase hex digits and a '\0' into `out`. */
extern void ps_hex_encode(const ps_u8 *data, size_t length, char *out);

#ifdef __cplusplus
}
#endif

#endif
