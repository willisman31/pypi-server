/*
 * ps_sha256.c - SHA-256 (FIPS 180-4) and hex encoding.
 *
 * ps_u32 is at least 32 bits wide; every value is masked back to 32 bits
 * after arithmetic so the code is also correct where it is wider.
 */
#include <stdio.h>
#include <string.h>

#include "ps_sha256.h"

#define PS_SHA256_MASK 0xFFFFFFFFU
#define PS_SHA256_ROTR(x, n) ((((x) >> (n)) | ((x) << (32 - (n)))) & PS_SHA256_MASK)
#define PS_SHA256_FILE_CHUNK 16384

static const ps_u32 ps_sha256_k[64] = {
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
	0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
	0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
	0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
	0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
	0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
	0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
	0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

static void ps_sha256_compress(ps_u32 *state, const ps_u8 *block)
{
	ps_u32 w[64];
	ps_u32 a, b, c, d, e, f, g, h, s0, s1, t1, t2;
	unsigned int i;

	for(i = 0; i < 16; i++)
		w[i] = ((ps_u32)block[i * 4] << 24) |
			((ps_u32)block[i * 4 + 1] << 16) |
			((ps_u32)block[i * 4 + 2] << 8) |
			(ps_u32)block[i * 4 + 3];
	for(i = 16; i < 64; i++)
	{
		s0 = PS_SHA256_ROTR(w[i - 15], 7) ^ PS_SHA256_ROTR(w[i - 15], 18) ^ (w[i - 15] >> 3);
		s1 = PS_SHA256_ROTR(w[i - 2], 17) ^ PS_SHA256_ROTR(w[i - 2], 19) ^ (w[i - 2] >> 10);
		w[i] = (w[i - 16] + s0 + w[i - 7] + s1) & PS_SHA256_MASK;
	}
	a = state[0];
	b = state[1];
	c = state[2];
	d = state[3];
	e = state[4];
	f = state[5];
	g = state[6];
	h = state[7];
	for(i = 0; i < 64; i++)
	{
		s1 = PS_SHA256_ROTR(e, 6) ^ PS_SHA256_ROTR(e, 11) ^ PS_SHA256_ROTR(e, 25);
		t1 = (h + s1 + ((e & f) ^ (~e & g)) + ps_sha256_k[i] + w[i]) & PS_SHA256_MASK;
		s0 = PS_SHA256_ROTR(a, 2) ^ PS_SHA256_ROTR(a, 13) ^ PS_SHA256_ROTR(a, 22);
		t2 = (s0 + ((a & b) ^ (a & c) ^ (b & c))) & PS_SHA256_MASK;
		h = g;
		g = f;
		f = e;
		e = (d + t1) & PS_SHA256_MASK;
		d = c;
		c = b;
		b = a;
		a = (t1 + t2) & PS_SHA256_MASK;
	}
	state[0] = (state[0] + a) & PS_SHA256_MASK;
	state[1] = (state[1] + b) & PS_SHA256_MASK;
	state[2] = (state[2] + c) & PS_SHA256_MASK;
	state[3] = (state[3] + d) & PS_SHA256_MASK;
	state[4] = (state[4] + e) & PS_SHA256_MASK;
	state[5] = (state[5] + f) & PS_SHA256_MASK;
	state[6] = (state[6] + g) & PS_SHA256_MASK;
	state[7] = (state[7] + h) & PS_SHA256_MASK;
}

void ps_sha256_init(PsSha256 *context)
{
	context->state[0] = 0x6a09e667;
	context->state[1] = 0xbb67ae85;
	context->state[2] = 0x3c6ef372;
	context->state[3] = 0xa54ff53a;
	context->state[4] = 0x510e527f;
	context->state[5] = 0x9b05688c;
	context->state[6] = 0x1f83d9ab;
	context->state[7] = 0x5be0cd19;
	context->length = 0;
	context->block_used = 0;
}

void ps_sha256_update(PsSha256 *context, const void *data, size_t length)
{
	const ps_u8 *bytes;
	size_t take;

	bytes = (const ps_u8 *)data;
	context->length += length;
	while(length > 0)
	{
		if(context->block_used == 0 && length >= PS_SHA256_BLOCK_SIZE)
		{
			ps_sha256_compress(context->state, bytes);
			bytes += PS_SHA256_BLOCK_SIZE;
			length -= PS_SHA256_BLOCK_SIZE;
			continue;
		}
		take = PS_SHA256_BLOCK_SIZE - context->block_used;
		if(take > length)
			take = length;
		memcpy(context->block + context->block_used, bytes, take);
		context->block_used += (unsigned int)take;
		bytes += take;
		length -= take;
		if(context->block_used == PS_SHA256_BLOCK_SIZE)
		{
			ps_sha256_compress(context->state, context->block);
			context->block_used = 0;
		}
	}
}

void ps_sha256_final(PsSha256 *context, ps_u8 *digest)
{
	ps_u64 bits;
	unsigned int i;

	bits = context->length * 8;
	context->block[context->block_used++] = 0x80;
	if(context->block_used > PS_SHA256_BLOCK_SIZE - 8)
	{
		while(context->block_used < PS_SHA256_BLOCK_SIZE)
			context->block[context->block_used++] = 0;
		ps_sha256_compress(context->state, context->block);
		context->block_used = 0;
	}
	while(context->block_used < PS_SHA256_BLOCK_SIZE - 8)
		context->block[context->block_used++] = 0;
	for(i = 0; i < 8; i++)
		context->block[PS_SHA256_BLOCK_SIZE - 8 + i] = (ps_u8)((bits >> (56 - i * 8)) & 0xFF);
	ps_sha256_compress(context->state, context->block);
	context->block_used = 0;
	for(i = 0; i < 8; i++)
	{
		digest[i * 4] = (ps_u8)((context->state[i] >> 24) & 0xFF);
		digest[i * 4 + 1] = (ps_u8)((context->state[i] >> 16) & 0xFF);
		digest[i * 4 + 2] = (ps_u8)((context->state[i] >> 8) & 0xFF);
		digest[i * 4 + 3] = (ps_u8)(context->state[i] & 0xFF);
	}
}

void ps_hex_encode(const ps_u8 *data, size_t length, char *out)
{
	static const char digits[] = "0123456789abcdef";
	size_t i;

	for(i = 0; i < length; i++)
	{
		out[i * 2] = digits[(data[i] >> 4) & 0x0F];
		out[i * 2 + 1] = digits[data[i] & 0x0F];
	}
	out[length * 2] = '\0';
}

PsStatus ps_sha256_file(const char *path, char *hex, ps_u64 *size)
{
	ps_u8 chunk[PS_SHA256_FILE_CHUNK];
	ps_u8 digest[PS_SHA256_DIGEST_SIZE];
	PsSha256 context;
	FILE *file;
	size_t got;
	int failed;

	hex[0] = '\0';
	if(size != NULL)
		*size = 0;
	file = fopen(path, "rb");
	if(file == NULL)
		return PS_ERR_IO;
	ps_sha256_init(&context);
	for(;;)
	{
		got = fread(chunk, 1, PS_SHA256_FILE_CHUNK, file);
		if(got > 0)
			ps_sha256_update(&context, chunk, got);
		if(got < PS_SHA256_FILE_CHUNK)
			break;
	}
	failed = ferror(file);
	fclose(file);
	if(failed)
		return PS_ERR_IO;
	if(size != NULL)
		*size = context.length;
	ps_sha256_final(&context, digest);
	ps_hex_encode(digest, PS_SHA256_DIGEST_SIZE, hex);
	return PS_OK;
}
