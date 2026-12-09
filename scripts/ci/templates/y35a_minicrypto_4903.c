/*
 * Y35A minicrypto registration shell for XNU 4903 (Darwin 18).
 *
 * Derived from hakios-xnu-kernel crypto/mc_provider.c (MIT, commit
 * e72c3edd61e1fde30a1588fabdfb6c00b97b861e), which targets Darwin 27.
 * This shell is a 4903 adaptation, not a copy:
 *   - the 16 Darwin-27-only fields (random_*, digest_* KPI, hmac_* KPI)
 *     do not exist in 4903's struct crypto_functions and are removed;
 *   - STARTUP()/register_and_init_prng(cckprng) do not exist in 4903;
 *     registration is an explicit call from arm_init() after early_random()
 *     has seeded the built-in HMAC-DRBG, and ccrng draws from read_frandom();
 *   - the 17 fields hakios leaves NULL (XTS/GCM/RC4/blowfish/CAST/pad/RSA)
 *     are filled with explicit refusal descriptors instead, so an unchecked
 *     call fails closed rather than faulting on NULL.
 * Algorithm bodies (mc_digests.c, mc_aes.c) are vendored byte-exact.
 */
#if defined(XNU_NATIVE_MINICRYPTO) && XNU_NATIVE_MINICRYPTO

#include <mach/mach_types.h>
#include <kern/debug.h>
#include <libkern/crypto/register_crypto.h>
#include <libkern/section_keywords.h>
#include <corecrypto/cc.h>
#include <corecrypto/cc_error.h>
#include <corecrypto/ccdes.h>
#include <corecrypto/ccdigest.h>
#include <corecrypto/cchmac.h>
#include <corecrypto/ccrc4.h>
#include <corecrypto/ccrng.h>
#include <corecrypto/ccrsa.h>
#include <corecrypto/ccsha2.h>
#include <corecrypto/ccchacha20poly1305.h>
#include <string.h>

#include "minicrypto.h"

extern void read_frandom(void *buffer, u_int numBytes);
extern int printf(const char *format, ...) __printflike(1, 2);

/* ---------------------------------------------------- generic wrappers --- */

static void
y35a_mc_ccdigest_final(const struct ccdigest_info *di, ccdigest_ctx_t ctx, void *digest)
{
	di->final(di, ctx, digest);
}

static void
y35a_mc_ccdigest(const struct ccdigest_info *di, unsigned long len, const void *data, void *digest)
{
	mc_digest(di, len, data, digest);
}

/* ccrng handle: bytes from the built-in early HMAC-DRBG (seeded in arm_init
 * before this provider registers; patch 17 keeps read_random on the same
 * source while no cckprng provider exists in 4903). */
static int
y35a_mc_rng_generate(struct ccrng_state *rng __unused, size_t outlen, void *out)
{
	read_frandom(out, (u_int)outlen);
	return 0;
}

static const struct ccrng_state y35a_mc_rng_state = { .generate = y35a_mc_rng_generate };

static struct ccrng_state *
y35a_mc_ccrng(int *error)
{
	if (error != NULL) {
		*error = 0;
	}
	return __DECONST(struct ccrng_state *, &y35a_mc_rng_state);
}

/* ------------------------------------------------------- refusal stubs --- */
/* DES/3DES/ChaCha refusal pattern follows hakios mc_provider.c: every call
 * fails with CCMODE_NOT_SUPPORTED and zeroes what it would have written. */

#define Y35A_MC_REFUSED_CTX_SIZE 16

static int
y35a_mc_refused_ecb_init(const struct ccmode_ecb *ecb __unused, ccecb_ctx *ctx,
    size_t key_nbytes __unused, const void *key __unused)
{
	cc_clear(Y35A_MC_REFUSED_CTX_SIZE, ctx);
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_ecb(const ccecb_ctx *ctx __unused, size_t nblocks, const void *in __unused, void *out)
{
	cc_clear(nblocks * CCDES_BLOCK_SIZE, out);
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_cbc_init(const struct ccmode_cbc *cbc __unused, cccbc_ctx *ctx,
    size_t key_len __unused, const void *key __unused)
{
	cc_clear(Y35A_MC_REFUSED_CTX_SIZE, ctx);
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_cbc(const cccbc_ctx *ctx __unused, cccbc_iv *iv __unused,
    size_t nblocks, const void *in __unused, void *out)
{
	cc_clear(nblocks * CCDES_BLOCK_SIZE, out);
	return CCMODE_NOT_SUPPORTED;
}

static const struct ccmode_ecb y35a_mc_refused_des_ecb = {
	.size = Y35A_MC_REFUSED_CTX_SIZE,
	.block_size = CCDES_BLOCK_SIZE,
	.init = y35a_mc_refused_ecb_init,
	.ecb = y35a_mc_refused_ecb,
};

static const struct ccmode_cbc y35a_mc_refused_des_cbc = {
	.size = Y35A_MC_REFUSED_CTX_SIZE,
	.block_size = CCDES_BLOCK_SIZE,
	.init = y35a_mc_refused_cbc_init,
	.cbc = y35a_mc_refused_cbc,
};

static int
y35a_mc_refused_des_key_is_weak(void *key __unused, unsigned long length __unused)
{
	return 1;
}

static void
y35a_mc_refused_des_key_set_odd_parity(void *key __unused, unsigned long length __unused)
{
}

/* AES-XTS refusal (APFS encrypted volumes are out of scope for this boot). */
static int
y35a_mc_refused_xts_init(const struct ccmode_xts *xts __unused, ccxts_ctx *ctx,
    size_t key_nbytes __unused, const void *data_key __unused, const void *tweak_key __unused)
{
	cc_clear(Y35A_MC_REFUSED_CTX_SIZE, ctx);
	return CCMODE_NOT_SUPPORTED;
}

static void
y35a_mc_refused_xts_key_sched(const struct ccmode_xts *xts __unused, ccxts_ctx *ctx,
    size_t key_nbytes __unused, const void *data_key __unused, const void *tweak_key __unused)
{
	cc_clear(Y35A_MC_REFUSED_CTX_SIZE, ctx);
}

static int
y35a_mc_refused_xts_set_tweak(const ccxts_ctx *ctx __unused, ccxts_tweak *tweak, const void *iv __unused)
{
	cc_clear(Y35A_MC_REFUSED_CTX_SIZE, tweak);
	return CCMODE_NOT_SUPPORTED;
}

static void *
y35a_mc_refused_xts(const ccxts_ctx *ctx __unused, ccxts_tweak *tweak,
    size_t nblocks, const void *in __unused, void *out)
{
	cc_clear(nblocks * CCAES_BLOCK_SIZE, out);
	return tweak;
}

static const struct ccmode_xts y35a_mc_refused_xts_mode = {
	.size = Y35A_MC_REFUSED_CTX_SIZE,
	.tweak_size = Y35A_MC_REFUSED_CTX_SIZE,
	.block_size = CCAES_BLOCK_SIZE,
	.init = y35a_mc_refused_xts_init,
	.key_sched = y35a_mc_refused_xts_key_sched,
	.set_tweak = y35a_mc_refused_xts_set_tweak,
	.xts = y35a_mc_refused_xts,
};

/* AES-GCM refusal. */
static int
y35a_mc_refused_gcm_init(const struct ccmode_gcm *gcm __unused, ccgcm_ctx *ctx,
    size_t key_nbytes __unused, const void *key __unused)
{
	cc_clear(Y35A_MC_REFUSED_CTX_SIZE, ctx);
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_gcm_set_iv(ccgcm_ctx *ctx __unused, size_t iv_nbytes __unused, const void *iv __unused)
{
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_gcm_gmac(ccgcm_ctx *ctx __unused, size_t nbytes __unused, const void *in __unused)
{
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_gcm_crypt(ccgcm_ctx *ctx __unused, size_t nbytes, const void *in __unused, void *out)
{
	cc_clear(nbytes, out);
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_gcm_finalize(ccgcm_ctx *ctx __unused, size_t tag_nbytes, void *tag)
{
	cc_clear(tag_nbytes, tag);
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_gcm_reset(ccgcm_ctx *ctx __unused)
{
	return CCMODE_NOT_SUPPORTED;
}

static const struct ccmode_gcm y35a_mc_refused_gcm_encrypt = {
	.size = Y35A_MC_REFUSED_CTX_SIZE,
	.encdec = 1,
	.block_size = CCAES_BLOCK_SIZE,
	.init = y35a_mc_refused_gcm_init,
	.set_iv = y35a_mc_refused_gcm_set_iv,
	.gmac = y35a_mc_refused_gcm_gmac,
	.gcm = y35a_mc_refused_gcm_crypt,
	.finalize = y35a_mc_refused_gcm_finalize,
	.reset = y35a_mc_refused_gcm_reset,
};

static const struct ccmode_gcm y35a_mc_refused_gcm_decrypt = {
	.size = Y35A_MC_REFUSED_CTX_SIZE,
	.encdec = 0,
	.block_size = CCAES_BLOCK_SIZE,
	.init = y35a_mc_refused_gcm_init,
	.set_iv = y35a_mc_refused_gcm_set_iv,
	.gmac = y35a_mc_refused_gcm_gmac,
	.gcm = y35a_mc_refused_gcm_crypt,
	.finalize = y35a_mc_refused_gcm_finalize,
	.reset = y35a_mc_refused_gcm_reset,
};

static int
y35a_mc_refused_gcm_init_with_iv(const struct ccmode_gcm *mode __unused, ccgcm_ctx *ctx,
    size_t key_nbytes __unused, const void *key __unused, const void *iv __unused)
{
	cc_clear(Y35A_MC_REFUSED_CTX_SIZE, ctx);
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_gcm_inc_iv(const struct ccmode_gcm *mode __unused, ccgcm_ctx *ctx __unused, void *iv)
{
	cc_clear(CCAES_BLOCK_SIZE, iv);
	return CCMODE_NOT_SUPPORTED;
}

/* RC4: void-returning KPI, so refusal zeroes the output. */
static void
y35a_mc_refused_rc4_init(ccrc4_ctx *ctx, size_t key_len __unused, const void *key __unused)
{
	cc_clear(Y35A_MC_REFUSED_CTX_SIZE, ctx);
}

static void
y35a_mc_refused_rc4_crypt(ccrc4_ctx *ctx __unused, size_t nbytes, const void *in __unused, void *out)
{
	cc_clear(nbytes, out);
}

static const struct ccrc4_info y35a_mc_refused_rc4 = {
	.size = Y35A_MC_REFUSED_CTX_SIZE,
	.init = y35a_mc_refused_rc4_init,
	.crypt = y35a_mc_refused_rc4_crypt,
};

/* XTS/CTS3 padding helpers: void/size_t KPIs, refusal zeroes the output. */
static void
y35a_mc_refused_pad_xts(const struct ccmode_xts *xts __unused, ccxts_ctx *ctx __unused,
    unsigned long nbytes, const void *in __unused, void *out)
{
	cc_clear(nbytes, out);
}

static size_t
y35a_mc_refused_pad_cts3(const struct ccmode_cbc *cbc __unused, cccbc_ctx *cbc_key __unused,
    cccbc_iv *iv __unused, size_t nbytes, const void *in __unused, void *out)
{
	cc_clear(nbytes, out);
	return 0;
}

/* RSA refusal (signature verification is out of scope for this boot). */
static int
y35a_mc_refused_rsa_make_pub(ccrsa_pub_ctx_t pubk __unused,
    size_t exp_nbytes __unused, const uint8_t *exp __unused,
    size_t mod_nbytes __unused, const uint8_t *mod __unused)
{
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_rsa_verify(ccrsa_pub_ctx_t key __unused, const uint8_t *oid __unused,
    size_t digest_len __unused, const uint8_t *digest __unused,
    size_t sig_len __unused, const uint8_t *sig __unused, bool *valid)
{
	if (valid != NULL) {
		*valid = false;
	}
	return CCMODE_NOT_SUPPORTED;
}

/* ChaCha20-Poly1305 refusal (hakios pattern). */
static const struct ccchacha20poly1305_info *
y35a_mc_refused_chacha_info(void)
{
	return NULL;
}

static int
y35a_mc_refused_chacha_init(const struct ccchacha20poly1305_info *info __unused,
    ccchacha20poly1305_ctx *ctx, const uint8_t *key __unused)
{
	cc_clear(sizeof(*ctx), ctx);
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_chacha_reset(const struct ccchacha20poly1305_info *info __unused,
    ccchacha20poly1305_ctx *ctx __unused)
{
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_chacha_setnonce(const struct ccchacha20poly1305_info *info __unused,
    ccchacha20poly1305_ctx *ctx __unused, const uint8_t *nonce __unused)
{
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_chacha_incnonce(const struct ccchacha20poly1305_info *info __unused,
    ccchacha20poly1305_ctx *ctx __unused, uint8_t *nonce __unused)
{
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_chacha_aad(const struct ccchacha20poly1305_info *info __unused,
    ccchacha20poly1305_ctx *ctx __unused, size_t nbytes __unused, const void *aad __unused)
{
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_chacha_crypt(const struct ccchacha20poly1305_info *info __unused,
    ccchacha20poly1305_ctx *ctx __unused, size_t nbytes, const void *in __unused, void *out)
{
	cc_clear(nbytes, out);
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_chacha_finalize(const struct ccchacha20poly1305_info *info __unused,
    ccchacha20poly1305_ctx *ctx __unused, uint8_t *tag)
{
	cc_clear(CCCHACHA20POLY1305_TAG_NBYTES, tag);
	return CCMODE_NOT_SUPPORTED;
}

static int
y35a_mc_refused_chacha_verify(const struct ccchacha20poly1305_info *info __unused,
    ccchacha20poly1305_ctx *ctx __unused, const uint8_t *tag __unused)
{
	return CCMODE_NOT_SUPPORTED;
}

static const struct ccchacha20poly1305_fns y35a_mc_refused_chacha = {
	.info = y35a_mc_refused_chacha_info,
	.init = y35a_mc_refused_chacha_init,
	.reset = y35a_mc_refused_chacha_reset,
	.setnonce = y35a_mc_refused_chacha_setnonce,
	.incnonce = y35a_mc_refused_chacha_incnonce,
	.aad = y35a_mc_refused_chacha_aad,
	.encrypt = y35a_mc_refused_chacha_crypt,
	.finalize = y35a_mc_refused_chacha_finalize,
	.decrypt = y35a_mc_refused_chacha_crypt,
	.verify = y35a_mc_refused_chacha_verify,
};

/* --------------------------------------------------------- registration --- */

SECURITY_READ_ONLY_LATE(static struct crypto_functions) y35a_mc_funcs = {
	.ccdigest_init_fn = ccdigest_init,
	.ccdigest_update_fn = ccdigest_update,
	.ccdigest_final_fn = y35a_mc_ccdigest_final,
	.ccdigest_fn = y35a_mc_ccdigest,
	/* ccsha256_di has no static initializer: it is filled from the built-in
	 * ccsha256_di() accessor inside y35a_minicrypto_init() before registration
	 * (the table is writable; SECURITY_READ_ONLY_LATE is identity in 4903). */
	.ccmd5_di = &mc_md5_di,
	.ccsha1_di = &mc_sha1_di,
	.ccsha384_di = &mc_sha384_di,
	.ccsha512_di = &mc_sha512_di,

	.cchmac_init_fn = cchmac_init,
	.cchmac_update_fn = cchmac_update,
	.cchmac_final_fn = cchmac_final,
	.cchmac_fn = cchmac,

	.ccaes_ecb_encrypt = &mc_aes_ecb_encrypt,
	.ccaes_ecb_decrypt = &mc_aes_ecb_decrypt,
	.ccaes_cbc_encrypt = &mc_aes_cbc_encrypt,
	.ccaes_cbc_decrypt = &mc_aes_cbc_decrypt,
	.ccaes_ctr_crypt = &mc_aes_ctr_crypt,
	.ccaes_xts_encrypt = &y35a_mc_refused_xts_mode,
	.ccaes_xts_decrypt = &y35a_mc_refused_xts_mode,
	.ccaes_gcm_encrypt = &y35a_mc_refused_gcm_encrypt,
	.ccaes_gcm_decrypt = &y35a_mc_refused_gcm_decrypt,

	.ccgcm_init_with_iv_fn = y35a_mc_refused_gcm_init_with_iv,
	.ccgcm_inc_iv_fn = y35a_mc_refused_gcm_inc_iv,

	.ccchacha20poly1305_fns = &y35a_mc_refused_chacha,

	.ccdes_ecb_encrypt = &y35a_mc_refused_des_ecb,
	.ccdes_ecb_decrypt = &y35a_mc_refused_des_ecb,
	.ccdes_cbc_encrypt = &y35a_mc_refused_des_cbc,
	.ccdes_cbc_decrypt = &y35a_mc_refused_des_cbc,
	.cctdes_ecb_encrypt = &y35a_mc_refused_des_ecb,
	.cctdes_ecb_decrypt = &y35a_mc_refused_des_ecb,
	.cctdes_cbc_encrypt = &y35a_mc_refused_des_cbc,
	.cctdes_cbc_decrypt = &y35a_mc_refused_des_cbc,
	.ccrc4_info = &y35a_mc_refused_rc4,
	.ccblowfish_ecb_encrypt = &y35a_mc_refused_des_ecb,
	.ccblowfish_ecb_decrypt = &y35a_mc_refused_des_ecb,
	.cccast_ecb_encrypt = &y35a_mc_refused_des_ecb,
	.cccast_ecb_decrypt = &y35a_mc_refused_des_ecb,
	.ccdes_key_is_weak_fn = y35a_mc_refused_des_key_is_weak,
	.ccdes_key_set_odd_parity_fn = y35a_mc_refused_des_key_set_odd_parity,
	.ccpad_xts_encrypt_fn = y35a_mc_refused_pad_xts,
	.ccpad_xts_decrypt_fn = y35a_mc_refused_pad_xts,
	.ccpad_cts3_encrypt_fn = y35a_mc_refused_pad_cts3,
	.ccpad_cts3_decrypt_fn = y35a_mc_refused_pad_cts3,

	.ccrng_fn = y35a_mc_ccrng,

	.ccrsa_make_pub_fn = y35a_mc_refused_rsa_make_pub,
	.ccrsa_verify_pkcs1v15_fn = y35a_mc_refused_rsa_verify,
};

/*
 * Explicit registration, called from arm_init() after early_random() seeded
 * the built-in HMAC-DRBG and before machine_startup()/IOKit. 4903 has no
 * STARTUP() macro rank system; this is the deterministic equivalent.
 */
void
y35a_minicrypto_init(void)
{
	const char *failed = mc_digest_selftest();
	if (failed == NULL) {
		failed = mc_aes_selftest();
	}
	if (failed != NULL) {
		panic("minicrypto: %s self-test failed", failed);
	}

	y35a_mc_funcs.ccsha256_di = ccsha256_di();
	if (register_crypto_functions(&y35a_mc_funcs) != 0) {
		return; /* a real provider got there first */
	}
	printf("minicrypto: registered (md5, sha1, sha2, hmac, aes-ecb/cbc/ctr); "
	    "xts/gcm/rc4/blowfish/cast/rsa, des, 3des and chacha20-poly1305 refused\n");
}

#else
typedef int y35a_minicrypto_disabled_t;
#endif /* XNU_NATIVE_MINICRYPTO */
