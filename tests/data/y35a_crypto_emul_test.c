/*
 * Host harness for osfmk/arm64/y35a_crypto_emul.h (native-y35a-a53-crypto-emul-v1).
 *
 *   clang -Wall -Wextra -Werror -fsanitize=address,undefined \
 *         -fno-sanitize-recover=all -I<dir containing arm64/y35a_crypto_emul.h> \
 *         y35a_crypto_emul_test.c -o t && ./t
 *
 * 1. decode of the 24 clang-assembled encodings + negatives
 * 2. FIPS-197 AES-128 (C.1), FIPS-180-4 SHA-1/SHA-256 ("abc"), NIST GCM test
 *    case 2 GHASH via PMULL/PMULL2, CRC-32 / CRC-32C check values
 * 3. >=1000 randomized algebraic cross-checks on every host, and a
 *    bit-for-bit differential against the CPU's own instructions when built
 *    for arm64 with the crypto/crc extensions (Apple Silicon).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arm64/y35a_crypto_emul.h>

static int failures;

#define CHECK(cond, ...) do { \
	if (!(cond)) { \
	        failures++; \
	        fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
	        fprintf(stderr, __VA_ARGS__); \
	        fputc('\n', stderr); \
	} \
} while (0)

/* ------------------------------------------------------------ decoding */
static const struct {
	uint32_t w;
	int op;
	const char *name;
} kOps[] = {
	{0x4e284887u, Y35A_CE_AESE, "aese v7.16b, v4.16b"},
	{0x4e285bc1u, Y35A_CE_AESD, "aesd v1.16b, v30.16b"},
	{0x4e286887u, Y35A_CE_AESMC, "aesmc v7.16b, v4.16b"},
	{0x4e28781fu, Y35A_CE_AESIMC, "aesimc v31.16b, v0.16b"},
	{0x0ef0e004u, Y35A_CE_PMULL, "pmull v4.1q, v0.1d, v16.1d"},
	{0x4ef1e07du, Y35A_CE_PMULL2, "pmull2 v29.1q, v3.2d, v17.2d"},
	{0x5e030041u, Y35A_CE_SHA1C, "sha1c q1, s2, v3.4s"},
	{0x5e0610a4u, Y35A_CE_SHA1P, "sha1p q4, s5, v6.4s"},
	{0x5e092107u, Y35A_CE_SHA1M, "sha1m q7, s8, v9.4s"},
	{0x5e28096au, Y35A_CE_SHA1H, "sha1h s10, s11"},
	{0x5e0e31acu, Y35A_CE_SHA1SU0, "sha1su0 v12.4s, v13.4s, v14.4s"},
	{0x5e281a0fu, Y35A_CE_SHA1SU1, "sha1su1 v15.4s, v16.4s"},
	{0x5e134251u, Y35A_CE_SHA256H, "sha256h q17, q18, v19.4s"},
	{0x5e1652b4u, Y35A_CE_SHA256H2, "sha256h2 q20, q21, v22.4s"},
	{0x5e282b17u, Y35A_CE_SHA256SU0, "sha256su0 v23.4s, v24.4s"},
	{0x5e1b6359u, Y35A_CE_SHA256SU1, "sha256su1 v25.4s, v26.4s, v27.4s"},
	{0x1ac24020u, Y35A_CE_CRC32B, "crc32b w0, w1, w2"},
	{0x1ac54483u, Y35A_CE_CRC32H, "crc32h w3, w4, w5"},
	{0x1ac848e6u, Y35A_CE_CRC32W, "crc32w w6, w7, w8"},
	{0x9acb4d49u, Y35A_CE_CRC32X, "crc32x w9, w10, x11"},
	{0x1ace51acu, Y35A_CE_CRC32CB, "crc32cb w12, w13, w14"},
	{0x1ad1560fu, Y35A_CE_CRC32CH, "crc32ch w15, w16, w17"},
	{0x1ad45a72u, Y35A_CE_CRC32CW, "crc32cw w18, w19, w20"},
	{0x9ad75ed5u, Y35A_CE_CRC32CX, "crc32cx w21, w22, x23"},
	/* negatives */
	{0x0e22e020u, Y35A_CE_NONE, "pmull v0.8h (size=00)"},
	{0x4e22e020u, Y35A_CE_NONE, "pmull2 v0.8h (size=00)"},
	{0x1ac20820u, Y35A_CE_NONE, "udiv"},
	{0x9ac22020u, Y35A_CE_NONE, "lslv"},
	{0x4ea28420u, Y35A_CE_NONE, "add v.4s"},
	{0xc81f7c41u, Y35A_CE_NONE, "stxr wzr"},
	{0xc85f7c41u, Y35A_CE_NONE, "ldxr"},
	{0xd65f03c0u, Y35A_CE_NONE, "ret"},
	{0x1ac24c20u, Y35A_CE_NONE, "crc32x with sf=0 (unallocated)"},
	{0x9ac24020u, Y35A_CE_NONE, "crc32b with sf=1 (unallocated)"},
	{0x5e007000u, Y35A_CE_NONE, "SHA 3-reg opc=7 (unallocated)"},
	{0x00000000u, Y35A_CE_NONE, "udf #0"},
};

static void
test_decode(const char *words_file)
{
	size_t i, n24 = 0;
	for (i = 0; i < sizeof(kOps) / sizeof(kOps[0]); i++) {
		int got = y35a_ce_decode(kOps[i].w);
		CHECK(got == kOps[i].op, "decode %08x (%s) = %d want %d", kOps[i].w, kOps[i].name, got, kOps[i].op);
		if (kOps[i].op != Y35A_CE_NONE) {
			n24++;
		}
	}
	CHECK(n24 == 24, "expected 24 positive encodings, have %zu", n24);
	/* Optional: words freshly assembled by clang, one hex word per line, in kOps order. */
	if (words_file != NULL) {
		FILE *f = fopen(words_file, "r");
		unsigned w;
		size_t k = 0;
		CHECK(f != NULL, "cannot open %s", words_file);
		if (f != NULL) {
			while (k < 24 && fscanf(f, "%x", &w) == 1) {
				CHECK((uint32_t)w == kOps[k].w, "clang word %zu = %08x, table %08x", k, w, kOps[k].w);
				CHECK(y35a_ce_decode((uint32_t)w) == kOps[k].op, "clang word %08x misdecoded", w);
				k++;
			}
			fclose(f);
			CHECK(k == 24, "read %zu clang words, want 24", k);
		}
	}
	/* No other class may decode as crypto: register fields must not matter. */
	{
		uint32_t r;
		for (r = 0; r < 32; r++) {
			CHECK(y35a_ce_decode(0x4e284800u | r | (r << 5)) == Y35A_CE_AESE, "aese reg %u", r);
		}
	}
}

/* ----------------------------------------------------------- helpers */
static void
load16(const uint8_t b[16], uint64_t v[2])
{
	y35a_ce_pack(b, v);
}

static void
store16(const uint64_t v[2], uint8_t b[16])
{
	y35a_ce_unpack(v, b);
}

static void
op3(int op, uint64_t d[2], const uint64_t n[2], const uint64_t m[2])
{
	y35a_ce_exec_vec(op, d, n, m);
}

static void
hex2bin(const char *h, uint8_t *out, size_t n)
{
	size_t i;
	for (i = 0; i < n; i++) {
		unsigned x;
		sscanf(h + 2 * i, "%2x", &x);
		out[i] = (uint8_t)x;
	}
}

/* ----------------------------------------------------------------- AES */
static void
aes128_expand(const uint8_t key[16], uint64_t rk[11][2])
{
	uint8_t w[176];
	uint8_t rc = 1;
	int i;
	memcpy(w, key, 16);
	for (i = 16; i < 176; i += 4) {
		uint8_t t[4] = {w[i - 4], w[i - 3], w[i - 2], w[i - 1]};
		if (i % 16 == 0) {
			uint8_t x = t[0];
			t[0] = (uint8_t)(y35a_ce_sbox[t[1]] ^ rc);
			t[1] = y35a_ce_sbox[t[2]];
			t[2] = y35a_ce_sbox[t[3]];
			t[3] = y35a_ce_sbox[x];
			rc = y35a_ce_xt(rc);
		}
		w[i] = (uint8_t)(w[i - 16] ^ t[0]);
		w[i + 1] = (uint8_t)(w[i - 15] ^ t[1]);
		w[i + 2] = (uint8_t)(w[i - 14] ^ t[2]);
		w[i + 3] = (uint8_t)(w[i - 13] ^ t[3]);
	}
	for (i = 0; i < 11; i++) {
		load16(w + 16 * i, rk[i]);
	}
}

static void
aes128_encrypt(uint64_t rk[11][2], const uint8_t in[16], uint8_t out[16])
{
	uint64_t s[2], z[2] = {0, 0};
	int r;
	load16(in, s);
	for (r = 0; r < 9; r++) {
		op3(Y35A_CE_AESE, s, rk[r], z);
		op3(Y35A_CE_AESMC, s, s, z);
	}
	op3(Y35A_CE_AESE, s, rk[9], z);
	s[0] ^= rk[10][0];
	s[1] ^= rk[10][1];
	store16(s, out);
}

static void
aes128_decrypt(uint64_t rk[11][2], const uint8_t in[16], uint8_t out[16])
{
	uint64_t s[2], k[2], z[2] = {0, 0};
	int r;
	load16(in, s);
	op3(Y35A_CE_AESD, s, rk[10], z);
	for (r = 9; r >= 1; r--) {
		op3(Y35A_CE_AESIMC, s, s, z);
		op3(Y35A_CE_AESIMC, k, rk[r], z);
		op3(Y35A_CE_AESD, s, k, z);
	}
	s[0] ^= rk[0][0];
	s[1] ^= rk[0][1];
	store16(s, out);
}

static void
test_aes(void)
{
	uint8_t key[16], pt[16], ct[16], exp[16], back[16];
	uint64_t rk[11][2];
	hex2bin("000102030405060708090a0b0c0d0e0f", key, 16);
	hex2bin("00112233445566778899aabbccddeeff", pt, 16);
	hex2bin("69c4e0d86a7b0430d8cdb78070b4c55a", exp, 16);
	aes128_expand(key, rk);
	aes128_encrypt(rk, pt, ct);
	CHECK(memcmp(ct, exp, 16) == 0, "FIPS-197 C.1 AES-128 encrypt");
	aes128_decrypt(rk, ct, back);
	CHECK(memcmp(back, pt, 16) == 0, "FIPS-197 C.1 AES-128 decrypt");
	/* FIPS-197 Appendix B */
	hex2bin("2b7e151628aed2a6abf7158809cf4f3c", key, 16);
	hex2bin("3243f6a8885a308d313198a2e0370734", pt, 16);
	hex2bin("3925841d02dc09fbdc118597196a0b32", exp, 16);
	aes128_expand(key, rk);
	aes128_encrypt(rk, pt, ct);
	CHECK(memcmp(ct, exp, 16) == 0, "FIPS-197 App. B AES-128 encrypt");
}

/* --------------------------------------------------------------- SHA-1 */
static void
pad_abc(uint8_t blk[64])
{
	memset(blk, 0, 64);
	blk[0] = 'a'; blk[1] = 'b'; blk[2] = 'c'; blk[3] = 0x80;
	blk[63] = 24;
}

static void
be_words(const uint8_t blk[64], uint64_t W[4][2])
{
	uint32_t w[4];
	int i, j;
	for (i = 0; i < 4; i++) {
		for (j = 0; j < 4; j++) {
			const uint8_t *p = blk + 16 * i + 4 * j;
			w[j] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
		}
		y35a_ce_v4(w, W[i]);
	}
}

static void
add_k(const uint64_t w[2], uint32_t k, uint64_t out[2])
{
	uint32_t a[4];
	int i;
	y35a_ce_w4(w, a);
	for (i = 0; i < 4; i++) {
		a[i] += k;
	}
	y35a_ce_v4(a, out);
}

static void
test_sha1(void)
{
	static const uint32_t K[4] = {0x5a827999u, 0x6ed9eba1u, 0x8f1bbcdcu, 0xca62c1d6u};
	static const uint32_t H0[5] = {0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u, 0xc3d2e1f0u};
	static const uint32_t EXP[5] = {0xa9993e36u, 0x4706816au, 0xba3e2571u, 0x7850c26cu, 0x9cd0d89du};
	uint8_t blk[64];
	uint64_t W[20][2], abcd[2], wk[2], ev[2], tmp[2], z[2] = {0, 0};
	uint32_t s[4], e = H0[4], enext;
	int g;

	pad_abc(blk);
	be_words(blk, W);
	for (g = 4; g < 20; g++) {
		uint64_t t[2] = {W[g - 4][0], W[g - 4][1]};
		op3(Y35A_CE_SHA1SU0, t, W[g - 3], W[g - 2]);
		op3(Y35A_CE_SHA1SU1, t, W[g - 1], z);
		W[g][0] = t[0];
		W[g][1] = t[1];
	}
	y35a_ce_v4(H0, abcd);
	for (g = 0; g < 20; g++) {
		int op = (g < 5) ? Y35A_CE_SHA1C : (g < 10) ? Y35A_CE_SHA1P : (g < 15) ? Y35A_CE_SHA1M : Y35A_CE_SHA1P;
		add_k(W[g], K[g / 5], wk);
		op3(Y35A_CE_SHA1H, tmp, abcd, z);
		enext = (uint32_t)tmp[0];
		ev[0] = e;
		ev[1] = 0;
		op3(op, abcd, ev, wk);
		e = enext;
	}
	y35a_ce_w4(abcd, s);
	CHECK(s[0] + H0[0] == EXP[0] && s[1] + H0[1] == EXP[1] && s[2] + H0[2] == EXP[2] &&
	    s[3] + H0[3] == EXP[3] && e + H0[4] == EXP[4], "FIPS-180-4 SHA-1(\"abc\")");
}

/* ------------------------------------------------------------- SHA-256 */
static const uint32_t K256[64] = {
	0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
	0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
	0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
	0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
	0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
	0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
	0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
	0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

static void
test_sha256(void)
{
	static const uint32_t H0[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
		                       0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
	static const uint32_t EXP[8] = {0xba7816bfu, 0x8f01cfeau, 0x414140deu, 0x5dae2223u,
		                        0xb00361a3u, 0x96177a9cu, 0xb410ff61u, 0xf20015adu};
	uint8_t blk[64];
	uint64_t W[16][2], s0[2], s1[2], tmp[2], wk[2], z[2] = {0, 0};
	uint32_t a[4], b[4], kk[4];
	int g, i, ok = 1;

	pad_abc(blk);
	be_words(blk, W);
	for (g = 4; g < 16; g++) {
		uint64_t t[2] = {W[g - 4][0], W[g - 4][1]};
		op3(Y35A_CE_SHA256SU0, t, W[g - 3], z);
		op3(Y35A_CE_SHA256SU1, t, W[g - 2], W[g - 1]);
		W[g][0] = t[0];
		W[g][1] = t[1];
	}
	y35a_ce_v4(H0, s0);
	y35a_ce_v4(H0 + 4, s1);
	for (g = 0; g < 16; g++) {
		uint32_t w[4];
		y35a_ce_w4(W[g], w);
		for (i = 0; i < 4; i++) {
			kk[i] = w[i] + K256[4 * g + i];
		}
		y35a_ce_v4(kk, wk);
		tmp[0] = s0[0];
		tmp[1] = s0[1];
		op3(Y35A_CE_SHA256H, s0, s1, wk);
		op3(Y35A_CE_SHA256H2, s1, tmp, wk);
	}
	y35a_ce_w4(s0, a);
	y35a_ce_w4(s1, b);
	for (i = 0; i < 4; i++) {
		ok &= (a[i] + H0[i] == EXP[i]) && (b[i] + H0[4 + i] == EXP[4 + i]);
	}
	CHECK(ok, "FIPS-180-4 SHA-256(\"abc\")");
}

/* ------------------------------------------------------ GHASH via PMULL */
static uint8_t
rbit8(uint8_t b)
{
	uint8_t r = 0;
	int i;
	for (i = 0; i < 8; i++) {
		r = (uint8_t)(r | (((b >> i) & 1u) << (7 - i)));
	}
	return r;
}

/* GCM block <-> reflected polynomial: bit i of v = coefficient of x^i. */
static void
gcm_to_poly(const uint8_t b[16], uint64_t v[2])
{
	uint8_t t[16];
	int i;
	for (i = 0; i < 16; i++) {
		t[i] = rbit8(b[i]);
	}
	load16(t, v);
}

static void
poly_to_gcm(const uint64_t v[2], uint8_t b[16])
{
	int i;
	store16(v, b);
	for (i = 0; i < 16; i++) {
		b[i] = rbit8(b[i]);
	}
}

static void
gf128_mul(const uint64_t x[2], const uint64_t h[2], uint64_t out[2])
{
	uint64_t p0[2], p1[2], p2[2], p3[2], z[4];
	uint64_t xs[2] = {x[1], x[0]};
	int i;

	op3(Y35A_CE_PMULL, p0, x, h);    /* lo*lo */
	op3(Y35A_CE_PMULL2, p1, x, h);   /* hi*hi */
	op3(Y35A_CE_PMULL, p2, xs, h);   /* hi*lo */
	op3(Y35A_CE_PMULL2, p3, xs, h);  /* lo*hi */
	z[0] = p0[0];
	z[1] = p0[1] ^ p2[0] ^ p3[0];
	z[2] = p1[0] ^ p2[1] ^ p3[1];
	z[3] = p1[1];
	for (i = 255; i >= 128; i--) {
		if ((z[i / 64] >> (i % 64)) & 1u) {
			int base = i - 128, k;
			static const int taps[5] = {128, 7, 2, 1, 0};
			for (k = 0; k < 5; k++) {
				int bit = base + taps[k];
				z[bit / 64] ^= 1ull << (bit % 64);
			}
		}
	}
	out[0] = z[0];
	out[1] = z[1];
}

static void
test_ghash(void)
{
	/* NIST GCM test case 2: K = 0^128, P = 0^128, IV = 0^96 */
	uint8_t key[16] = {0}, zero[16] = {0}, Hb[16], y1[16] = {0}, y0[16] = {0};
	uint8_t c[16], ek0[16], lenb[16] = {0}, tag[16], exp_h[16], exp_c[16], exp_tag[16];
	uint64_t rk[11][2], H[2], X[2] = {0, 0}, t[2];
	int i;

	aes128_expand(key, rk);
	aes128_encrypt(rk, zero, Hb);
	hex2bin("66e94bd4ef8a2c3b884cfa59ca342b2e", exp_h, 16);
	CHECK(memcmp(Hb, exp_h, 16) == 0, "GCM TC2 H");
	y1[15] = 2;
	aes128_encrypt(rk, y1, c);
	hex2bin("0388dace60b6a392f328c2b971b2fe78", exp_c, 16);
	CHECK(memcmp(c, exp_c, 16) == 0, "GCM TC2 C");
	gcm_to_poly(Hb, H);
	gcm_to_poly(c, t);
	X[0] ^= t[0]; X[1] ^= t[1];
	gf128_mul(X, H, X);
	lenb[15] = 0x80;                 /* len(C) = 128 bits */
	gcm_to_poly(lenb, t);
	X[0] ^= t[0]; X[1] ^= t[1];
	gf128_mul(X, H, X);
	y0[15] = 1;
	aes128_encrypt(rk, y0, ek0);
	poly_to_gcm(X, tag);
	for (i = 0; i < 16; i++) {
		tag[i] ^= ek0[i];
	}
	hex2bin("ab6e47d42cec13bdf53a67b21257bddf", exp_tag, 16);
	CHECK(memcmp(tag, exp_tag, 16) == 0, "NIST GCM TC2 tag via PMULL/PMULL2 GHASH");
}

/* --------------------------------------------------------------- CRC32 */
static uint32_t
crc_buf(int op1, const uint8_t *p, size_t n)
{
	uint32_t acc = 0xFFFFFFFFu;
	size_t i;
	for (i = 0; i < n; i++) {
		acc = y35a_ce_crc(op1, acc, p[i]);
	}
	return ~acc;
}

static void
test_crc(void)
{
	const uint8_t *s = (const uint8_t *)"123456789";
	uint64_t x;
	uint32_t a, b;
	CHECK(crc_buf(Y35A_CE_CRC32B, s, 9) == 0xCBF43926u, "CRC-32 check value");
	CHECK(crc_buf(Y35A_CE_CRC32CB, s, 9) == 0xE3069283u, "CRC-32C check value");
	/* wide forms equal byte-wise processing (little-endian) */
	memcpy(&x, s, 8);
	a = y35a_ce_crc(Y35A_CE_CRC32X, 0xFFFFFFFFu, x);
	a = ~y35a_ce_crc(Y35A_CE_CRC32B, a, s[8]);
	CHECK(a == 0xCBF43926u, "CRC32X+CRC32B check value");
	b = y35a_ce_crc(Y35A_CE_CRC32CW, 0xFFFFFFFFu, (uint64_t)s[0] | ((uint64_t)s[1] << 8) | ((uint64_t)s[2] << 16) | ((uint64_t)s[3] << 24));
	b = y35a_ce_crc(Y35A_CE_CRC32CH, b, (uint64_t)s[4] | ((uint64_t)s[5] << 8));
	b = y35a_ce_crc(Y35A_CE_CRC32CH, b, (uint64_t)s[6] | ((uint64_t)s[7] << 8));
	b = ~y35a_ce_crc(Y35A_CE_CRC32CB, b, s[8]);
	CHECK(b == 0xE3069283u, "CRC32CW/CH/CB check value");
}

/* ---------------------------------------------------- randomized checks */
static uint64_t rng = 0x9E3779B97F4A7C15ull;
static uint64_t
rnd(void)
{
	rng ^= rng << 13;
	rng ^= rng >> 7;
	rng ^= rng << 17;
	return rng;
}

#if defined(__aarch64__) && defined(__ARM_FEATURE_CRYPTO) && defined(__ARM_FEATURE_CRC32)
#include <arm_neon.h>
#include <arm_acle.h>
#define HW_DIFF 1
static uint8x16_t v2q(const uint64_t v[2]) { return vreinterpretq_u8_u64(vcombine_u64(vcreate_u64(v[0]), vcreate_u64(v[1]))); }
static void q2v(uint8x16_t q, uint64_t v[2]) { uint64x2_t u = vreinterpretq_u64_u8(q); v[0] = vgetq_lane_u64(u, 0); v[1] = vgetq_lane_u64(u, 1); }
static void
hw_exec(int op, uint64_t d[2], const uint64_t n[2], const uint64_t m[2])
{
	uint8x16_t D = v2q(d), N = v2q(n), M = v2q(m);
	uint32x4_t d4 = vreinterpretq_u32_u8(D), n4 = vreinterpretq_u32_u8(N), m4 = vreinterpretq_u32_u8(M);
	uint8x16_t R = D;
	switch (op) {
	case Y35A_CE_AESE: R = vaeseq_u8(D, N); break;
	case Y35A_CE_AESD: R = vaesdq_u8(D, N); break;
	case Y35A_CE_AESMC: R = vaesmcq_u8(N); break;
	case Y35A_CE_AESIMC: R = vaesimcq_u8(N); break;
	case Y35A_CE_PMULL: R = vreinterpretq_u8_p128(vmull_p64((poly64_t)n[0], (poly64_t)m[0])); break;
	case Y35A_CE_PMULL2: R = vreinterpretq_u8_p128(vmull_high_p64(vreinterpretq_p64_u8(N), vreinterpretq_p64_u8(M))); break;
	case Y35A_CE_SHA1C: R = vreinterpretq_u8_u32(vsha1cq_u32(d4, (uint32_t)n[0], m4)); break;
	case Y35A_CE_SHA1P: R = vreinterpretq_u8_u32(vsha1pq_u32(d4, (uint32_t)n[0], m4)); break;
	case Y35A_CE_SHA1M: R = vreinterpretq_u8_u32(vsha1mq_u32(d4, (uint32_t)n[0], m4)); break;
	case Y35A_CE_SHA1H: { uint64_t t[2] = {vsha1h_u32((uint32_t)n[0]), 0}; R = v2q(t); break; }
	case Y35A_CE_SHA1SU0: R = vreinterpretq_u8_u32(vsha1su0q_u32(d4, n4, m4)); break;
	case Y35A_CE_SHA1SU1: R = vreinterpretq_u8_u32(vsha1su1q_u32(d4, n4)); break;
	case Y35A_CE_SHA256H: R = vreinterpretq_u8_u32(vsha256hq_u32(d4, n4, m4)); break;
	case Y35A_CE_SHA256H2: R = vreinterpretq_u8_u32(vsha256h2q_u32(d4, n4, m4)); break;
	case Y35A_CE_SHA256SU0: R = vreinterpretq_u8_u32(vsha256su0q_u32(d4, n4)); break;
	case Y35A_CE_SHA256SU1: R = vreinterpretq_u8_u32(vsha256su1q_u32(d4, n4, m4)); break;
	default: break;
	}
	q2v(R, d);
}
static uint32_t
hw_crc(int op, uint32_t a, uint64_t v)
{
	switch (op) {
	case Y35A_CE_CRC32B: return __crc32b(a, (uint8_t)v);
	case Y35A_CE_CRC32H: return __crc32h(a, (uint16_t)v);
	case Y35A_CE_CRC32W: return __crc32w(a, (uint32_t)v);
	case Y35A_CE_CRC32X: return __crc32d(a, v);
	case Y35A_CE_CRC32CB: return __crc32cb(a, (uint8_t)v);
	case Y35A_CE_CRC32CH: return __crc32ch(a, (uint16_t)v);
	case Y35A_CE_CRC32CW: return __crc32cw(a, (uint32_t)v);
	default: return __crc32cd(a, v);
	}
}
#else
#define HW_DIFF 0
#endif

static void
test_random(int iters, unsigned long *hw_cases, unsigned long *hw_mismatch)
{
	int it, op;
	uint64_t z[2] = {0, 0};
	*hw_cases = 0;
	*hw_mismatch = 0;
	for (it = 0; it < iters; it++) {
		uint64_t a[2] = {rnd(), rnd()}, k[2] = {rnd(), rnd()}, t[2], u[2];
		uint64_t c[2] = {rnd(), rnd()}, p[2], q[2], r[2];

		/* AESMC / AESIMC are inverses */
		op3(Y35A_CE_AESMC, t, a, z);
		op3(Y35A_CE_AESIMC, u, t, z);
		CHECK(u[0] == a[0] && u[1] == a[1], "AESIMC(AESMC(x)) != x");
		/* AESD undoes AESE: AESD(AESE(x,k), 0) ^ k == x */
		t[0] = a[0]; t[1] = a[1];
		op3(Y35A_CE_AESE, t, k, z);
		op3(Y35A_CE_AESD, t, z, z);
		CHECK((t[0] ^ k[0]) == a[0] && (t[1] ^ k[1]) == a[1], "AESD(AESE) != id");
		/* PMULL distributes over XOR and PMULL2 == PMULL of high halves */
		{
			uint64_t s[2] = {a[0] ^ c[0], a[1] ^ c[1]}, ah[2] = {a[1], 0}, kh[2] = {k[1], 0};
			op3(Y35A_CE_PMULL, p, a, k);
			op3(Y35A_CE_PMULL, q, c, k);
			op3(Y35A_CE_PMULL, r, s, k);
			CHECK(r[0] == (p[0] ^ q[0]) && r[1] == (p[1] ^ q[1]), "PMULL linearity");
			op3(Y35A_CE_PMULL2, p, a, k);
			op3(Y35A_CE_PMULL, q, ah, kh);
			CHECK(p[0] == q[0] && p[1] == q[1], "PMULL2 != PMULL(hi)");
			op3(Y35A_CE_PMULL, p, a, k);
			op3(Y35A_CE_PMULL, q, k, a);
			CHECK(p[0] == q[0] && p[1] == q[1], "PMULL commutativity");
		}
		/* CRC32X == 8 x CRC32B, CRC32W == 2 x CRC32H, both polynomials */
		{
			uint32_t acc = (uint32_t)rnd(), b1 = acc, b2 = acc, h1 = acc, h2;
			uint64_t v = rnd();
			int i;
			for (i = 0; i < 8; i++) {
				b1 = y35a_ce_crc(Y35A_CE_CRC32B, b1, (uint8_t)(v >> (8 * i)));
				b2 = y35a_ce_crc(Y35A_CE_CRC32CB, b2, (uint8_t)(v >> (8 * i)));
			}
			CHECK(b1 == y35a_ce_crc(Y35A_CE_CRC32X, acc, v), "CRC32X");
			CHECK(b2 == y35a_ce_crc(Y35A_CE_CRC32CX, acc, v), "CRC32CX");
			h1 = y35a_ce_crc(Y35A_CE_CRC32H, h1, (uint16_t)v);
			h1 = y35a_ce_crc(Y35A_CE_CRC32H, h1, (uint16_t)(v >> 16));
			h2 = y35a_ce_crc(Y35A_CE_CRC32W, acc, v);
			CHECK(h1 == h2, "CRC32W");
		}
#if HW_DIFF
		for (op = Y35A_CE_AESE; op < Y35A_CE_COUNT; op++) {
			uint64_t d1[2] = {c[0], c[1]}, d2[2] = {c[0], c[1]};
			if (y35a_ce_is_crc(op)) {
				uint32_t acc = (uint32_t)rnd();
				uint64_t v = rnd();
				(*hw_cases)++;
				if (y35a_ce_crc(op, acc, v) != hw_crc(op, acc, v)) {
					(*hw_mismatch)++;
				}
				continue;
			}
			op3(op, d1, a, k);
			hw_exec(op, d2, a, k);
			(*hw_cases)++;
			if (d1[0] != d2[0] || d1[1] != d2[1]) {
				(*hw_mismatch)++;
				fprintf(stderr, "HW mismatch op=%d\n", op);
			}
		}
#else
		(void)op;
#endif
	}
}

int
main(int argc, char **argv)
{
	unsigned long hw_cases, hw_mismatch;
	int iters = 2000;

	test_decode(argc > 1 ? argv[1] : NULL);
	test_aes();
	test_sha1();
	test_sha256();
	test_ghash();
	test_crc();
	test_random(iters, &hw_cases, &hw_mismatch);
	printf("decode: 24 positive + %zu negative encodings\n", sizeof(kOps) / sizeof(kOps[0]) - 24);
	printf("vectors: FIPS-197 AES-128 x2, SHA-1 abc, SHA-256 abc, NIST GCM TC2 GHASH, CRC-32/CRC-32C\n");
	printf("random algebraic checks: %d iterations\n", iters);
	if (HW_DIFF) {
		printf("hardware differential: %lu cases, %lu mismatches\n", hw_cases, hw_mismatch);
		if (hw_mismatch != 0 || hw_cases < 1000) {
			failures++;
		}
	} else {
		printf("hardware differential: SKIPPED (host is not arm64 with crypto+crc)\n");
	}
	printf("%s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
	return failures ? 1 : 0;
}
