/* SPDX-License-Identifier: GPL-3.0-only */
/* nxb_render FILE SECONDS: SLOOP's own host build plays a .nxb song (spec 10.5) in song mode for SECONDS and prints
 * the hash of what it hears, hash=<16 hex digits>: FNV-1a 64 over the samples as the DAC gets them (int16, clamped),
 * each as a u16, L R interleaved.
 *
 * The judge of the milestone 4 acceptance test (spec 13; pi/tests/test_files.c test_accept_host_build, and T16 on a
 * file from the card). Built as SLOOP builds its tests/song_audio_test.c, from the submodule's sources only: hostsim.c
 * (the DSP, the sequencer, arranger.c with FELUCCA_ARRANGER), project.c's host part and arranger_scene.c. Nothing of
 * firmware/sloop/pi/src: the chunks are read here, the projects by SLOOP's own proj_import, the loop applied by SLOOP's
 * proj_apply as project.c project_apply applies it.
 * Exit 0 ok, 1 usage or the file unreadable, 2 not a song this build plays (the reason on stderr). */
#define FELUCCA_ARRANGER 1
#define main hostsim_main
#include "hostsim.c"
#undef main
#define PROJ_HOST 1
static const uint8_t TRK_DEF[NPART][2] = {{0, 0}, {1, 0}, {4, 5}};       /* ui.c:581, the parts' power-on sounds */
static uint32_t trk_def_engine(uint32_t i) { return i < NPART ? TRK_DEF[i][0] : 0u; }   /* ui.c:582 */
#include "project.c"
static struct { uint8_t force; } ui;           /* the FM-1's screen and editor flags: written, never read here */
static uint8_t sync_reload;
#include "arranger_scene.c"

static uint8_t file[1u << 16];
static project_t loop_p;

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t crc32_ieee(const uint8_t *p, uint32_t n)   /* IEEE 802.3, reflected, bit by bit */
{
    uint32_t c = 0xFFFFFFFFu, i, k;
    for (i = 0; i < n; i++) {
        c ^= p[i];
        for (k = 0; k < 8u; k++)
            c = c & 1u ? (c >> 1) ^ 0xEDB88320u : c >> 1;
    }
    return c ^ 0xFFFFFFFFu;
}
static int bad(const char *why)
{
    fprintf(stderr, "nxb_render: %s\n", why);
    return 2;
}

/* project.c:650 project_apply: the loop into the working project, the transport stopped, everything released. Its
 * apply_preset_to and set_engine_of are UI code: they are only for a format 1 project's parts and parts on an engine
 * this build lacks, which a .nxb made by this SLOOP never holds: such a file is refused. */
static int project_apply(const project_t *p)
{
    uint32_t k;
    for (k = 0; k < NPART; k++)
        if (p->t[k].preset == 0xFFu || p->t[k].engine >= NENGINES)
            return 0;
    transport_req = 2;
    panic_req = (1u << NTRK) - 1u;
    drum_mute = 0;
    for (k = 0; k < NTRK; k++)
        ex_off[k] = 0;
    proj_apply(p, 1);
    song.sel = (uint8_t)(p->sel < NTRK ? p->sel : 0u);
    sync_reload = 1;
    ui.force = 1;
    return 1;
}

int main(int argc, char **argv)
{
    uint32_t i, k, n, off, secs, have = 0;
    uint64_t h = 1469598103934665603ULL;
    int32_t out[CTL * 2];
    FILE *f;
    if (argc != 3 || (secs = (uint32_t)atoi(argv[2])) < 1u || secs > 600u) {
        fprintf(stderr, "usage: nxb_render FILE SECONDS (1..600)\n");
        return 1;
    }
    if (!(f = fopen(argv[1], "rb"))) {
        perror(argv[1]);
        return 1;
    }
    n = (uint32_t)fread(file, 1, sizeof file, f);
    fclose(f);

    /* power-on as SLOOP's host adapter has it (firmware/host/preview.c preview_init): the defaults, no MIDI clock, the
     * master at unity, empty patterns, the drum synth kits, the FM6 bank */
    for (i = 0; i < G_COUNT; i++)
        song.g[i] = GP[i].def;
    song.g[G_SYNC] = 0;
    song.master_q12 = 4096;
    for (k = 0; k < NTRK; k++) {
        for (i = 0; i < P_COUNT; i++)
            trk[k].p[i] = TP[i].def;
        steps_clear(&trk[k]);
    }
    dsu_defaults();
    fm6_init();

    /* the chunks: NXB1 first (fmt 1), CRC  last, SONG, LOOP and SECA..SECD read, any other skipped */
    if (n < 24u || memcmp(file, "NXB1", 4) || rd32(file + 4) != 16u)
        return bad("not a .nxb (no NXB1 first)");
    if (file[8] != 1u)
        return bad("fmt is not 1");
    for (off = 24u;;) {
        uint32_t len, at = off + 8u;
        if (at > n || (len = rd32(file + off + 4)) > n - at)
            return bad("a chunk past the end (no CRC  at the end)");
        if (!memcmp(file + off, "CRC ", 4)) {
            if (len != 4u || at + 4u != n || rd32(file + at) != crc32_ieee(file, off))
                return bad("bad CRC");
            break;
        }
        if (!memcmp(file + off, "SONG", 4)) {
            if (len != sizeof arrangement)
                return bad("SONG is not an arr_config_t");
            memcpy(&arrangement, file + at, sizeof arrangement);
            have |= 1u;
        } else if (!memcmp(file + off, "LOOP", 4)) {
            if (!proj_import(&loop_p, file + at, (int)len))
                return bad("LOOP: proj_import refuses it");
            have |= 2u;
        } else if (!memcmp(file + off, "SEC", 3) && file[off + 3] >= 'A' && file[off + 3] <= 'D') {
            if (!proj_import(&proj_slot[file[off + 3] - 'A'], file + at, (int)len))
                return bad("SECx: proj_import refuses it");
        }
        off = at + len;
    }
    if (have != 3u)
        return bad("no SONG or no LOOP");
    if (!project_apply(&loop_p))
        return bad("LOOP: a format 1 part or an engine this build lacks");

    /* song mode, PLAY: SLOOP's audio loop (preview_render: the FM6 patch poll, then the block) */
    arrangement_enabled = 1;
    transport_req = 1;
    for (n = 0; n < FS * secs; n += CTL) {
        fm6_poll();
        mix_block(out, CTL);
        for (i = 0; i < CTL * 2u; i++) {
            h ^= (uint16_t)(int16_t)clamp(out[i], -32768, 32767);
            h *= 1099511628211ULL;
        }
    }
    printf("hash=%016llx\n", (unsigned long long)h);
    return 0;
}
