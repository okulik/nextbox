/* SPDX-License-Identifier: GPL-3.0-only */
/* SLOOP's regress (tests/regress.c, unchanged) with song mode built in, as the core builds it (FELUCCA_ARRANGER 1):
 * hostsim.c then includes arranger.c before seq.c, and seq.c calls project.c's host part and arranger_scene.c, which
 * follow, as SLOOP's tests/song_audio_test.c has them. From the submodule's sources only. `make sloop-golden-song`:
 * every golden render must still match (spec 8). */
#define FELUCCA_ARRANGER 1
#include "regress.c"
#define PROJ_HOST 1
static uint32_t trk_def_engine(uint32_t i) { return i < NPART ? i : 0; }   /* as tests/song_audio_test.c */
#include "project.c"
static struct { uint8_t force; } ui;
static uint8_t sync_reload;
#include "arranger_scene.c"
