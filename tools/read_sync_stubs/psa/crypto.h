// 宿主指纹走系统 SHA-256；不会代替设备的配对协议。/ Use native SHA-256 for the host fingerprint test, not as a pairing implementation.
#pragma once
#include <stdint.h>
#ifdef __APPLE__
#define COMMON_DIGEST_FOR_OPENSSL
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif
#define PSA_HASH_OPERATION_INIT { 0 }
#define PSA_ALG_SHA_256 1
#define PSA_SUCCESS 0
typedef SHA256_CTX psa_hash_operation_t;
static inline int psa_crypto_init(void) {
    return 0;
}
static inline int psa_hash_setup(psa_hash_operation_t* op, int alg) {
    return alg == 1 && SHA256_Init(op) ? 0 : -1;
}
static inline int psa_hash_update(psa_hash_operation_t* op, const void* p, size_t n) {
    return SHA256_Update(op, p, n) ? 0 : -1;
}
static inline int psa_hash_finish(psa_hash_operation_t* op, uint8_t* out, size_t cap, size_t* len) {
    *len = 32;
    return cap >= 32 && SHA256_Final(out, op) ? 0 : -1;
}
static inline void psa_hash_abort(psa_hash_operation_t* op) {
    (void)op;
}
