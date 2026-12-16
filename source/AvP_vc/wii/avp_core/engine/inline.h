#ifndef AVP_WII_ENGINE_INLINE_H
#define AVP_WII_ENGINE_INLINE_H

#include <limits.h>
#include <math.h>
#include <stdlib.h>

#include "platform.h"

_Static_assert(INT_MAX == INT32_MAX, "the original engine requires 32-bit int");

static inline int32_t avp_signed_word(uint32_t bits)
{
    return bits <= INT32_MAX ? (int32_t)bits : -1 - (int32_t)(UINT32_MAX - bits);
}

static inline uint64_t avp_wide_bits(const LONGLONGCH *word)
{
    return ((uint64_t)(uint32_t)word->hi32 << 32) | word->lo32;
}

static inline int64_t avp_wide_signed(const LONGLONGCH *word)
{
    return (int64_t)word->hi32 * INT64_C(4294967296) + word->lo32;
}

static inline void avp_store_wide(LONGLONGCH *word, uint64_t bits)
{
    word->lo32 = (uint32_t)bits;
    word->hi32 = avp_signed_word((uint32_t)(bits >> 32));
}

static inline void ADD_LL(const LONGLONGCH *a, const LONGLONGCH *b, LONGLONGCH *out)
{
    avp_store_wide(out, avp_wide_bits(a) + avp_wide_bits(b));
}

static inline void ADD_LL_PP(LONGLONGCH *a, const LONGLONGCH *b)
{
    ADD_LL(a, b, a);
}

static inline void SUB_LL(const LONGLONGCH *a, const LONGLONGCH *b, LONGLONGCH *out)
{
    avp_store_wide(out, avp_wide_bits(a) - avp_wide_bits(b));
}

static inline void SUB_LL_MM(LONGLONGCH *a, const LONGLONGCH *b)
{
    SUB_LL(a, b, a);
}

static inline void MUL_I_WIDE(int a, int b, LONGLONGCH *out)
{
    avp_store_wide(out, (uint64_t)((int64_t)a * b));
}

static inline int CMP_LL(const LONGLONGCH *a, const LONGLONGCH *b)
{
    /* Match the legacy condition codes after subtracting the two words. */
    uint64_t difference = avp_wide_bits(a) - avp_wide_bits(b);
    if (difference == 0)
        return 0;
    return difference >> 63 ? -1 : 1;
}

static inline void EQUALS_LL(LONGLONGCH *a, const LONGLONGCH *b)
{
    *a = *b;
}

static inline void NEG_LL(LONGLONGCH *a)
{
    avp_store_wide(a, 0 - avp_wide_bits(a));
}

static inline void ASR_LL(LONGLONGCH *a, int shift)
{
    if (shift <= 0)
        return;
    uint64_t sign = a->hi32 < 0 ? UINT64_MAX : 0;
    uint64_t bits = shift >= 64 ? sign : (avp_wide_bits(a) >> shift) | (sign << (64 - shift));
    avp_store_wide(a, bits);
}

static inline void IntToLL(LONGLONGCH *a, const int *b)
{
    avp_store_wide(a, (uint64_t)(int64_t)*b);
}

static inline int MUL_FIXED(int a, int b)
{
    return avp_signed_word((uint32_t)((uint64_t)((int64_t)a * b) >> 16));
}

static inline int avp_narrow_quotient(int64_t dividend, int divisor)
{
    if (divisor == 0 || (dividend == INT64_MIN && divisor == -1))
        abort();
    int64_t quotient = dividend / divisor;
    if (quotient < INT_MIN || quotient > INT_MAX)
        abort();
    return (int)quotient;
}

static inline int DIV_FIXED(int a, int b)
{
    return avp_narrow_quotient((int64_t)a * 65536, b);
}

static inline int NarrowDivide(const LONGLONGCH *a, int b)
{
    return avp_narrow_quotient(avp_wide_signed(a), b);
}

static inline int WideMulNarrowDiv(int a, int b, int c)
{
    return avp_narrow_quotient((int64_t)a * b, c);
}

static inline int avp_x87_round(float value)
{
    double rounded = nearbyint((double)value);
    return rounded >= INT_MIN && rounded <= INT_MAX ? (int)rounded : INT_MIN;
}

#define f2i(destination, value) ((destination) = avp_x87_round((float)(value)))
#define DIV_INT(a, b) ((a) / (b))
#define RotateVector(v, m) _RotateVector((v), (m))
#define RotateAndCopyVector(v, out, m) _RotateAndCopyVector((v), (out), (m))
#define DotProduct(a, b) _DotProduct((a), (b))
#define Dot(a, b) _DotProduct((a), (b))

#endif
