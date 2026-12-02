/* SPDX-License-Identifier: GPL-3.0-only */
/* /run/nextspi.lock: the SPI bus lock shared with AlpineNext (doorbell, nextspi, control panel) and our own
 * tools (pidbg.py, dzrp.py). flock(LOCK_EX | LOCK_NB) around each transaction, never longer: sloopd never
 * waits for it, it skips the poll instead. The file stays open between transactions (open() is not free). */
#ifndef SPILOCK_H
#define SPILOCK_H

#define SPILOCK_DEFAULT_PATH "/run/nextspi.lock"

void spilock_set_path(const char *p);   /* closes the old file; the tests use a temporary path */
int  spilock_try(void);                 /* 1 taken, 0 busy (or cannot open the file: reported once) */
void spilock_release(void);

#endif
