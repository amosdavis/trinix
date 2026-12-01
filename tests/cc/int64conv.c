/* 64-bit values above a word's range: conversion to 32 bits and to
 * smaller types, and literals of 2^63 and above */
#include "t.h"
#include <stdint.h>

#define CONST64(n) n ## ULL
#define STR(x) #x
static const uint64_t K[3] = { CONST64(0x428a2f98d728ae22), CONST64(0xe9b5dba58189dbbc), CONST64(18446744073709551615) };

static void pu(char *label, unsigned long v) { show(label, (long)v); }

int main(void)
{
    uint64_t d0 = 9007199254740991ULL * 3 + 12345;
    uint64_t l1 = 9223372036854775808ULL;
    uint64_t l2 = 0x8000000000000000ULL;
    uint64_t l3 = 18446744073709551615ULL;
    uint64_t l4 = 18446744073709551615u;
    uint64_t l5 = 0xFFFFFFFFFFFFFFFF;
    uint64_t big = 0xFFFFFFFFFFFFFFFFULL;
    int64_t neg = -(int64_t)9007199254740993LL;
    uint32_t x = (uint32_t)d0;
    pu("u32", x);
    pu("u32b", (uint32_t)(l1 + 5));
    pu("u32c", (uint32_t)(big >> 1));
    pu("u32d", (uint32_t)(big - 7));
    pu("u32neg", (uint32_t)neg);
    pu("u16", (uint16_t)d0);
    pu("u8", (uint8_t)(d0 >> 3));
    show("i32", (int32_t)(uint32_t)d0);
    uint32_t y = d0;
    pu("assign", y);
    pu("l1", (uint32_t)(l1 >> 32));
    pu("l2", (uint32_t)(l2 >> 40));
    pu("l3", (uint32_t)(l3 % 1000000));
    pu("l4", (uint32_t)(l4 >> 33));
    pu("l5", (uint32_t)l5);
    uint64_t prod = (uint64_t)4000000000u * 4000000000u;
    pu("prod_lo", (uint32_t)prod);
    pu("prod_hi", (uint32_t)(prod >> 32));
    for (int i = 0; i < 3; i++) { pu("k_lo", (uint32_t)K[i]); pu("k_hi", (uint32_t)(K[i] >> 32)); }
    pstr(STR(0x1fULL)); putchar('\n');
    return 0;
}
