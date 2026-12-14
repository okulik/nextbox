/* SPDX-License-Identifier: GPL-3.0-only */
/* esx_fake: a fake card behind esx_call (platform/next/common/esx.h) for the host tests of files.c, open.c and
 * saveas.c. The card has folders and files with long names (compared without case, as esxDOS does), a free-space
 * limit, the folder listing in the order the entries were made (F_OPENDIR, which answers ESX_ENOTDIR for a folder
 * that is not there, as NextZXOS does; F_READDIR: attr, the name and its NUL, time, date, size; esx_fake_date), M_GETDATE (esx_fake_clock), and a failure injected at the Nth call. On the host a pointer does not fit the 16-bit IX or
 * DE, so the code under test passes esx_host_ptr(p) there and the fake looks it up. */
#ifndef ESX_FAKE_H
#define ESX_FAKE_H
#include <stdint.h>
#include "esx.h"

/* An empty card: only the root C:/ */
void esx_fake_reset(void);
/* A folder (its parent must be there) */
void esx_fake_mkdir(const char *path);
/* A file with these bytes, made or replaced (its folder must be there) */
void esx_fake_put(const char *path, const uint8_t *data, uint32_t len);
/* 1 and the bytes of the file (valid until the next call that changes the card), or 0 when there is none */
uint8_t esx_fake_get(const char *path, const uint8_t **data, uint32_t *len);
uint8_t esx_fake_exists(const char *path);
/* Call n (1 = the first call after this) fails with err, once; 0 clears it */
void esx_fake_fail_at(uint16_t n, uint8_t err);
/* The FAT date and time the listing gives for a file (F_READDIR; 0 and 0 by default) */
void esx_fake_date(const char *path, uint16_t date, uint16_t time);
/* M_GETDATE answers with a clock when on; off (the default, as the KS3): carry, no clock */
void esx_fake_clock(uint8_t on);
/* The bytes the files may hold at most in all (the default is plenty) */
void esx_fake_space(uint32_t bytes);
/* Calls since the reset: all of them, and of one function code */
extern uint16_t esx_fake_calls;
uint16_t esx_fake_count(uint8_t fn);
/* The files open now (file and folder handles) */
uint8_t esx_fake_open_handles(void);

/* The token for a pointer in IX or DE (a small table, reused round) */
uint16_t esx_host_ptr(const void *p);

/* A fake clock in place of the CTC ticks files.c times its calls with: esx_host_clk reads it; a call of fn moves it
 * by the ticks esx_fake_cost gave fn (0 by default, and after a reset), esx_fake_tick by n */
uint16_t esx_host_clk(void);
void esx_fake_cost(uint8_t fn, uint16_t ticks);
void esx_fake_tick(uint16_t n);

#endif
