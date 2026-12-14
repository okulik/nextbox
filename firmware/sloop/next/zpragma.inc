/* SPDX-License-Identifier: GPL-3.0-only */
/* The output pragmas of nextbox, given to its link as -pragma-include:zpragma.inc (next/Makefile): each file is
 * compiled on its own (zcc -c), and a compile drops the pragma output lines of its source. */

/* The stack: bank 5 between the tilemap and the tile definitions (docs/next-memory.md) */
#pragma output REGISTER_SP = 0x6000
#pragma output CLIB_MALLOC_HEAP_SIZE = 0
#pragma output CLIB_STDIO_HEAP_SIZE = 0
/* The shared page (shared.h): PAGE_56 at org 0x0000, as MMU slot 0 sees it */
#pragma output CRT_ORG_PAGE_56 = 0x380000
