/* SPDX-License-Identifier: MIT */
/* The output pragmas of kbdtest, given to its link as -pragma-include:kbdtest/zpragma.inc (platform/mk/next.mk):
 * each file is compiled on its own (zcc -c), and a compile drops the pragma output lines of its source. */

/* The stack, below 0xC000: NextZXOS calls page RAM 7 into 0xC000-0xFFFF */
#pragma output REGISTER_SP = 0xBFE0
