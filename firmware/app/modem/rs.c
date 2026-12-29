/*
 * Reed-Solomon codec over GF(2^8) for FX.25 (0x11D, FCR=1, prim=1).
 */
#include "rs.h"

#include <string.h>

static const uint8_t gf_exp[512] = {
      1,   2,   4,   8,  16,  32,  64, 128,  29,  58, 116, 232, 205, 135,  19,  38,
     76, 152,  45,  90, 180, 117, 234, 201, 143,   3,   6,  12,  24,  48,  96, 192,
    157,  39,  78, 156,  37,  74, 148,  53, 106, 212, 181, 119, 238, 193, 159,  35,
     70, 140,   5,  10,  20,  40,  80, 160,  93, 186, 105, 210, 185, 111, 222, 161,
     95, 190,  97, 194, 153,  47,  94, 188, 101, 202, 137,  15,  30,  60, 120, 240,
    253, 231, 211, 187, 107, 214, 177, 127, 254, 225, 223, 163,  91, 182, 113, 226,
    217, 175,  67, 134,  17,  34,  68, 136,  13,  26,  52, 104, 208, 189, 103, 206,
    129,  31,  62, 124, 248, 237, 199, 147,  59, 118, 236, 197, 151,  51, 102, 204,
    133,  23,  46,  92, 184, 109, 218, 169,  79, 158,  33,  66, 132,  21,  42,  84,
    168,  77, 154,  41,  82, 164,  85, 170,  73, 146,  57, 114, 228, 213, 183, 115,
    230, 209, 191,  99, 198, 145,  63, 126, 252, 229, 215, 179, 123, 246, 241, 255,
    227, 219, 171,  75, 150,  49,  98, 196, 149,  55, 110, 220, 165,  87, 174,  65,
    130,  25,  50, 100, 200, 141,   7,  14,  28,  56, 112, 224, 221, 167,  83, 166,
     81, 162,  89, 178, 121, 242, 249, 239, 195, 155,  43,  86, 172,  69, 138,   9,
     18,  36,  72, 144,  61, 122, 244, 245, 247, 243, 251, 235, 203, 139,  11,  22,
     44,  88, 176, 125, 250, 233, 207, 131,  27,  54, 108, 216, 173,  71, 142,   1,
      2,   4,   8,  16,  32,  64, 128,  29,  58, 116, 232, 205, 135,  19,  38,  76,
    152,  45,  90, 180, 117, 234, 201, 143,   3,   6,  12,  24,  48,  96, 192, 157,
     39,  78, 156,  37,  74, 148,  53, 106, 212, 181, 119, 238, 193, 159,  35,  70,
    140,   5,  10,  20,  40,  80, 160,  93, 186, 105, 210, 185, 111, 222, 161,  95,
    190,  97, 194, 153,  47,  94, 188, 101, 202, 137,  15,  30,  60, 120, 240, 253,
    231, 211, 187, 107, 214, 177, 127, 254, 225, 223, 163,  91, 182, 113, 226, 217,
    175,  67, 134,  17,  34,  68, 136,  13,  26,  52, 104, 208, 189, 103, 206, 129,
     31,  62, 124, 248, 237, 199, 147,  59, 118, 236, 197, 151,  51, 102, 204, 133,
     23,  46,  92, 184, 109, 218, 169,  79, 158,  33,  66, 132,  21,  42,  84, 168,
     77, 154,  41,  82, 164,  85, 170,  73, 146,  57, 114, 228, 213, 183, 115, 230,
    209, 191,  99, 198, 145,  63, 126, 252, 229, 215, 179, 123, 246, 241, 255, 227,
    219, 171,  75, 150,  49,  98, 196, 149,  55, 110, 220, 165,  87, 174,  65, 130,
     25,  50, 100, 200, 141,   7,  14,  28,  56, 112, 224, 221, 167,  83, 166,  81,
    162,  89, 178, 121, 242, 249, 239, 195, 155,  43,  86, 172,  69, 138,   9,  18,
     36,  72, 144,  61, 122, 244, 245, 247, 243, 251, 235, 203, 139,  11,  22,  44,
     88, 176, 125, 250, 233, 207, 131,  27,  54, 108, 216, 173,  71, 142,   1,   2,
};

static const uint8_t gf_log[256] = {
      0,   0,   1,  25,   2,  50,  26, 198,   3, 223,  51, 238,  27, 104, 199,  75,
      4, 100, 224,  14,  52, 141, 239, 129,  28, 193, 105, 248, 200,   8,  76, 113,
      5, 138, 101,  47, 225,  36,  15,  33,  53, 147, 142, 218, 240,  18, 130,  69,
     29, 181, 194, 125, 106,  39, 249, 185, 201, 154,   9, 120,  77, 228, 114, 166,
      6, 191, 139,  98, 102, 221,  48, 253, 226, 152,  37, 179,  16, 145,  34, 136,
     54, 208, 148, 206, 143, 150, 219, 189, 241, 210,  19,  92, 131,  56,  70,  64,
     30,  66, 182, 163, 195,  72, 126, 110, 107,  58,  40,  84, 250, 133, 186,  61,
    202,  94, 155, 159,  10,  21, 121,  43,  78, 212, 229, 172, 115, 243, 167,  87,
      7, 112, 192, 247, 140, 128,  99,  13, 103,  74, 222, 237,  49, 197, 254,  24,
    227, 165, 153, 119,  38, 184, 180, 124,  17,  68, 146, 217,  35,  32, 137,  46,
     55,  63, 209,  91, 149, 188, 207, 205, 144, 135, 151, 178, 220, 252, 190,  97,
    242,  86, 211, 171,  20,  42,  93, 158, 132,  60,  57,  83,  71, 109,  65, 162,
     31,  45,  67, 216, 183, 123, 164, 118, 196,  23,  73, 236, 127,  12, 111, 246,
    108, 161,  59,  82,  41, 157,  85, 170, 251,  96, 134, 177, 187, 204,  62,  90,
    203,  89,  95, 176, 156, 169, 160,  81,  11, 245,  22, 235, 122, 117,  44, 215,
     79, 174, 213, 233, 230, 231, 173, 232, 116, 214, 244, 234, 168,  80,  88, 175,
};

/* Monic generator polynomials g(x) = prod_{i=1}^{nroots}(x - alpha^i),
 * stored as coefficients of x^(nroots-1) down to x^0. */
static const uint8_t rs_gen16[16] = {
    118,  52, 103,  31, 104, 126, 187, 232,  17,  56, 183,  49, 100,  81,  44,  79,
};

static const uint8_t rs_gen32[32] = {
    232,  29, 189,  50, 142, 246, 232,  15,  43,  82, 164, 238,   1, 158,  13, 119,
    158, 224, 134, 227, 210, 163,  50, 107,  40,  27, 104, 253,  24, 239, 216,  45,
};

static const uint8_t rs_gen64[64] = {
    159,  40, 171, 135, 205, 198,  63, 186,  60,  23, 136, 169, 174,  43, 112,  38,
    155, 217, 230, 229, 132,  70,  85,  60,  55, 147,  72,  44, 105,  80, 227, 165,
     88, 149,  71, 233, 212, 142,  46, 127,  36, 165, 223, 149,  44,  88, 123, 156,
    157,  31,  85, 230,  25,  48, 181, 127,  64,  47, 139,  70, 201,  43, 117, 106,
};

static inline uint8_t gf_mul(uint8_t a, uint8_t b)
{
    if (a == 0u || b == 0u) {
        return 0u;
    }
    return gf_exp[(unsigned)gf_log[a] + (unsigned)gf_log[b]];
}

static inline uint8_t gf_div(uint8_t a, uint8_t b)
{
    if (a == 0u) {
        return 0u;
    }
    return gf_exp[(unsigned)gf_log[a] + 255u - (unsigned)gf_log[b]];
}

static const uint8_t *get_gen(size_t nroots)
{
    if (nroots == 16u) {
        return rs_gen16;
    }
    if (nroots == 32u) {
        return rs_gen32;
    }
    if (nroots == 64u) {
        return rs_gen64;
    }
    return NULL;
}

void rs_encode(const uint8_t *data, size_t k, size_t nroots, uint8_t *parity)
{
    const uint8_t *gen = get_gen(nroots);
    if (gen == NULL || k + nroots > RS_MAX_N) {
        return;
    }
    memset(parity, 0, nroots);
    size_t pad = RS_MAX_N - (k + nroots);
    for (size_t i = 0; i < k + pad; i++) {
        uint8_t b = (i < k) ? data[i] : 0u;
        uint8_t fb = b ^ parity[0];
        memmove(parity, parity + 1u, nroots - 1u);
        parity[nroots - 1u] = 0u;
        if (fb != 0u) {
            uint8_t lfb = gf_log[fb];
            for (size_t j = 0; j < nroots; j++) {
                uint8_t g = gen[j];
                if (g != 0u) {
                    parity[j] ^= gf_exp[(unsigned)lfb + (unsigned)gf_log[g]];
                }
            }
        }
    }
}

/* Evaluate syndrome of FX.25 shortened codeword: [data(k)][0 * pad][parity(nroots)]. */
static uint8_t eval_syndrome(const uint8_t *cw, size_t n, size_t nroots, unsigned root_exp)
{
    size_t k = n - nroots;
    size_t pad = RS_MAX_N - n;
    uint8_t r = cw[0];
    for (size_t j = 1; j < k; j++) {
        r = cw[j] ^ (r == 0u ? 0u : gf_exp[(unsigned)gf_log[r] + root_exp]);
    }
    for (size_t j = 0; j < pad; j++) {
        r = (r == 0u ? 0u : gf_exp[(unsigned)gf_log[r] + root_exp]);
    }
    for (size_t j = k; j < n; j++) {
        r = cw[j] ^ (r == 0u ? 0u : gf_exp[(unsigned)gf_log[r] + root_exp]);
    }
    return r;
}

int rs_decode(uint8_t *cw, size_t n, size_t nroots, rs_scratch_t *s)
{
    if (get_gen(nroots) == NULL || n <= nroots || n > RS_MAX_N || s == NULL) {
        return -1;
    }

    size_t k = n - nroots;
    size_t pad = RS_MAX_N - n;

    /* 1. Compute syndromes S_i = cw(alpha^(1+i)); fast exit if all zero. */
    uint8_t syn_or = 0u;
    for (size_t i = 0; i < nroots; i++) {
        uint8_t v = eval_syndrome(cw, n, nroots, (unsigned)(i + 1u));
        s->syn[i] = v;
        syn_or |= v;
    }
    if (syn_or == 0u) {
        return 0;
    }

    /* 2. Berlekamp-Massey algorithm for error locator polynomial lambda(x). */
    memset(s->lambda, 0, nroots + 1u);
    memset(s->b, 0, nroots + 1u);
    s->lambda[0] = 1u;
    s->b[0] = 1u;
    size_t l = 0u;
    size_t m = 1u;
    uint8_t bd = 1u;

    for (size_t r = 0; r < nroots; r++) {
        uint8_t d = s->syn[r];
        for (size_t i = 1; i <= l; i++) {
            d ^= gf_mul(s->lambda[i], s->syn[r - i]);
        }
        if (d == 0u) {
            m++;
        } else {
            memcpy(s->t, s->lambda, nroots + 1u);
            uint8_t coef = gf_div(d, bd);
            for (size_t i = 0; i <= nroots - m; i++) {
                if (s->b[i] != 0u) {
                    s->lambda[i + m] ^= gf_mul(coef, s->b[i]);
                }
            }
            if (2u * l <= r) {
                l = r + 1u - l;
                memcpy(s->b, s->t, nroots + 1u);
                bd = d;
                m = 1u;
            } else {
                m++;
            }
        }
    }

    if (l == 0u || l > nroots / 2u) {
        return -1;
    }

    /* 3. Chien search over valid codeword positions 0..n-1 only.
     * Roots falling in virtual zero-padding fail the nerr == l check. */
    size_t nerr = 0u;
    for (size_t pos = 0; pos < n; pos++) {
        size_t full_pos = (pos < k) ? pos : (pos + pad);
        unsigned p = (unsigned)(RS_MAX_N - 1u - full_pos);
        unsigned inv_x = (255u - p) % 255u; /* log(X_k^-1) */
        uint8_t sum = s->lambda[0];
        unsigned log_pow = 0u;
        for (size_t i = 1; i <= l; i++) {
            log_pow += inv_x;
            if (log_pow >= 255u) {
                log_pow -= 255u;
            }
            if (s->lambda[i] != 0u) {
                sum ^= gf_exp[(unsigned)gf_log[s->lambda[i]] + log_pow];
            }
        }
        if (sum == 0u) {
            if (nerr >= nroots) {
                return -1;
            }
            s->err_pos[nerr++] = (uint8_t)pos;
        }
    }
    if (nerr != l) {
        return -1;
    }

    /* 4. Error evaluator polynomial omega(x) = (syn(x) * lambda(x)) mod x^nroots. */
    for (size_t i = 0; i < nroots; i++) {
        uint8_t v = 0u;
        size_t jmax = i < l ? i : l;
        for (size_t j = 0; j <= jmax; j++) {
            v ^= gf_mul(s->syn[i - j], s->lambda[j]);
        }
        s->omega[i] = v;
    }

    /* 5. Forney magnitudes (for FCR=1, e_k = omega(X_k^-1) / lambda'(X_k^-1)). */
    for (size_t idx = 0; idx < nerr; idx++) {
        size_t pos = s->err_pos[idx];
        size_t full_pos = (pos < k) ? pos : (pos + pad);
        unsigned p = (unsigned)(RS_MAX_N - 1u - full_pos);
        unsigned inv_x = (255u - p) % 255u;

        uint8_t num = s->omega[0];
        unsigned log_pow = 0u;
        for (size_t i = 1; i < nroots; i++) {
            log_pow += inv_x;
            if (log_pow >= 255u) {
                log_pow -= 255u;
            }
            if (s->omega[i] != 0u) {
                num ^= gf_exp[(unsigned)gf_log[s->omega[i]] + log_pow];
            }
        }

        /* Formal derivative in GF(2^8): odd terms only. */
        uint8_t den = 0u;
        unsigned inv_x2 = (2u * inv_x) % 255u;
        log_pow = 0u;
        for (size_t i = 1; i <= l; i += 2u) {
            if (s->lambda[i] != 0u) {
                den ^= gf_exp[(unsigned)gf_log[s->lambda[i]] + log_pow];
            }
            log_pow += inv_x2;
            if (log_pow >= 255u) {
                log_pow -= 255u;
            }
        }
        if (den == 0u) {
            return -1;
        }
        s->err_mag[idx] = gf_div(num, den);
    }

    /* 6. Verify error vector cancels every syndrome before mutating cw. */
    for (size_t i = 0; i < nroots; i++) {
        unsigned root_exp = (unsigned)(i + 1u);
        uint8_t acc = s->syn[i];
        for (size_t idx = 0; idx < nerr; idx++) {
            uint8_t em = s->err_mag[idx];
            if (em != 0u) {
                size_t pos = s->err_pos[idx];
                size_t full_pos = (pos < k) ? pos : (pos + pad);
                unsigned p = (unsigned)(RS_MAX_N - 1u - full_pos);
                unsigned e = (p * root_exp) % 255u;
                acc ^= gf_exp[(unsigned)gf_log[em] + e];
            }
        }
        if (acc != 0u) {
            return -1;
        }
    }

    for (size_t idx = 0; idx < nerr; idx++) {
        cw[s->err_pos[idx]] ^= s->err_mag[idx];
    }
    return (int)nerr;
}
