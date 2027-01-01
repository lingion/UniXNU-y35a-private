/* SPDX-License-Identifier: BSD-2-Clause */
/* v144 draft: read-only SDCC2 (TF slot, sdhc2) GPIO38 card-detect sampler.
 * Pure C11/C++17, header-only. No write callback, no MMIO write, no card
 * command, no power or clock request, no IRQ. The only I/O is the caller's
 * single 32-bit read of the TLMM GPIO_IN_OUT word that holds GPIO38; bit 0
 * of that word is the pin level.
 * DT source: cd-gpios <0x48 0x26 0x01> in dtb10.dts:5498. Phandle 0x48 is
 * msm_gpio, 0x26 is GPIO 38, flag 0x01 is GPIO_ACTIVE_LOW. Active low: level
 * 0 means a card is inserted, level 1 means absent.
 * Default-off: with Y35A_SDCC2_GPIO38_CD_ENABLE 0 every call returns
 * CLOSED without invoking the read callback. The TLMM register address is
 * supplied by the platform caller and is not defined here. verified stays 0:
 * the register address, pin level and polarity are UNVERIFIED on silicon.
 */
#ifndef Y35A_SDCC2_GPIO38_CD_RO_V144_H
#define Y35A_SDCC2_GPIO38_CD_RO_V144_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef Y35A_SDCC2_GPIO38_CD_ENABLE
#define Y35A_SDCC2_GPIO38_CD_ENABLE 0
#endif
#if Y35A_SDCC2_GPIO38_CD_ENABLE != 0 && Y35A_SDCC2_GPIO38_CD_ENABLE != 1
#error Y35A_SDCC2_GPIO38_CD_ENABLE_must_be_zero_or_one
#endif

#define Y35A_SDCC2_GPIO38_CD_GPIO UINT32_C(0x26)
#define Y35A_SDCC2_GPIO38_CD_DT_PHANDLE UINT32_C(0x48)
#define Y35A_SDCC2_GPIO38_CD_DT_FLAGS UINT32_C(0x01)
#define Y35A_SDCC2_GPIO38_CD_ACTIVE_LOW UINT32_C(1)
#define Y35A_SDCC2_GPIO38_CD_IN_BIT UINT32_C(0)
#define Y35A_SDCC2_GPIO38_CD_VERIFIED UINT32_C(0)

enum y35a_sdcc2_gpio38_cd_status {
    Y35A_SDCC2_GPIO38_CD_OK = 0,
    Y35A_SDCC2_GPIO38_CD_CLOSED = -3801,
    Y35A_SDCC2_GPIO38_CD_BAD_ARGUMENT = -3802,
    Y35A_SDCC2_GPIO38_CD_READ_ERROR = -3803
};

enum y35a_sdcc2_gpio38_card {
    Y35A_SDCC2_GPIO38_CARD_ABSENT = 0,
    Y35A_SDCC2_GPIO38_CARD_PRESENT = 1
};

typedef int (*y35a_sdcc2_gpio38_in_read_fn)(void *ctx, uint32_t *in_out_word);

static inline int y35a_sdcc2_gpio38_cd_sample(
    y35a_sdcc2_gpio38_in_read_fn read, void *ctx, int *card)
{
    if (card == NULL) return Y35A_SDCC2_GPIO38_CD_BAD_ARGUMENT;
    *card = Y35A_SDCC2_GPIO38_CARD_ABSENT;
#if Y35A_SDCC2_GPIO38_CD_ENABLE == 0
    (void)read;
    (void)ctx;
    return Y35A_SDCC2_GPIO38_CD_CLOSED;
#else
    {
        uint32_t word = 0u;
        uint32_t level;
        if (read == NULL) return Y35A_SDCC2_GPIO38_CD_BAD_ARGUMENT;
        if (read(ctx, &word) != 0) return Y35A_SDCC2_GPIO38_CD_READ_ERROR;
        level = (word >> Y35A_SDCC2_GPIO38_CD_IN_BIT) & 1u;
        *card = (level == 0u) ? Y35A_SDCC2_GPIO38_CARD_PRESENT
                              : Y35A_SDCC2_GPIO38_CARD_ABSENT;
        return Y35A_SDCC2_GPIO38_CD_OK;
    }
#endif
}

#ifdef __cplusplus
}
#endif
#endif
