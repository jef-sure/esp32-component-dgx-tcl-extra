/* SHA-256, HMAC-SHA-256, a comparison that takes the same time whatever differs, and random bytes. */
#include <stdlib.h>

#include "esp_idf_version.h"
#include "esp_random.h"
#include "extra_crypto_tcl.h"
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
#include "psa/crypto.h"
#else
#include "mbedtls/md.h"
#include "mbedtls/sha256.h"
#endif

#define DIGEST_SIZE 32
#define RANDOM_MAX 4096

dgx_tcl_status_t dgx_tcl_crypto_sha256(dgx_tcl_call_t *call, dgx_tcl_bytes_t data)
{
    uint8_t digest[DIGEST_SIZE];
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
    size_t made;
    bool good = psa_crypto_init() == PSA_SUCCESS &&
        psa_hash_compute(PSA_ALG_SHA_256, data.data, data.len, digest, sizeof digest, &made) == PSA_SUCCESS;
#else
    bool good = mbedtls_sha256(data.data, data.len, digest, 0) == 0;
#endif
    return good ? dgx_tcl_return_bytes(call, digest, sizeof digest) : extra_error(call, ESP_FAIL);
}

dgx_tcl_status_t dgx_tcl_crypto_hmac(dgx_tcl_call_t *call, dgx_tcl_bytes_t key, dgx_tcl_bytes_t data)
{
    if (!key.len) return extra_error(call, ESP_ERR_INVALID_ARG);
    uint8_t digest[DIGEST_SIZE];
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(6, 0, 0)
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_HMAC);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&attributes, PSA_ALG_HMAC(PSA_ALG_SHA_256));
    psa_key_id_t id = 0;
    size_t made;
    bool good = psa_crypto_init() == PSA_SUCCESS && psa_import_key(&attributes, key.data, key.len, &id) == PSA_SUCCESS;
    if (good) {
        good = psa_mac_compute(id, PSA_ALG_HMAC(PSA_ALG_SHA_256), data.data, data.len, digest, sizeof digest, &made) == PSA_SUCCESS;
        psa_destroy_key(id);
    }
#else
    bool good = mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key.data, key.len, data.data, data.len, digest) == 0;
#endif
    return good ? dgx_tcl_return_bytes(call, digest, sizeof digest) : extra_error(call, ESP_FAIL);
}

dgx_tcl_status_t dgx_tcl_crypto_equal(dgx_tcl_call_t *call, dgx_tcl_bytes_t a, dgx_tcl_bytes_t b)
{
    if (a.len != b.len) return dgx_tcl_return_bool(call, false);
    /* volatile: the compiler must not stop at the first difference */
    volatile uint8_t difference = 0;
    for (size_t i = 0; i < a.len; ++i) difference |= a.data[i] ^ b.data[i];
    return dgx_tcl_return_bool(call, difference == 0);
}

dgx_tcl_status_t dgx_tcl_crypto_random(dgx_tcl_call_t *call, int32_t count)
{
    if (count <= 0 || count > RANDOM_MAX) return extra_error(call, ESP_ERR_INVALID_ARG);
    uint8_t *bytes = malloc(count);
    if (!bytes) return extra_error(call, ESP_ERR_NO_MEM);
    esp_fill_random(bytes, count);
    dgx_tcl_status_t status = dgx_tcl_return_bytes(call, bytes, count);
    free(bytes);
    return status;
}

dgx_tcl_status_t dgx_tcl_extra_crypto_init(dgx_tcl_t *tcl)
{
    return dgx_tcl_add_commands(tcl, &dgx_tcl_crypto_commands, NULL);
}
