/* Force-included into every PS4 compile (ps4/ps4-openorbis.cmake).
 *
 * struct stat: OpenOrbis's <bits/alltypes.h> declares mode_t as 32 bits, the PS4 kernel (FreeBSD 9) uses 16, and the C
 * library hands the kernel's struct stat over unconverted - every member after st_mode lands 8 bytes off (st_size
 * reads st_blocks). Found by Ship of Harkinian's PS4 port (docs/TECHNICAL.md there); declaring it first fixes the
 * layout for everything compiled here. */
#ifndef PS4_FIXUPS_H
#define PS4_FIXUPS_H
#ifndef __DEFINED_mode_t
typedef unsigned short mode_t;
#define __DEFINED_mode_t
#endif
#endif
