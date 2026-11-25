// cri_test: exercises swv_cri on real disc files. Outputs go wherever the caller says (keep them out of
// the repo). Subcommands:
//   adx2wav <in.adx> <out.wav> [loop_seconds]      decode (with loop points when loop_seconds > 0)
//   afs list <in.afs> [max]                         list entries
//   afs extract <in.afs> <index> <out>              extract one entry
//   sfd <in.sfd> <out_prefix> <nframes> [audio_seconds] [first_frame]
//                                                   N frames (from first_frame) as PPM + audio as WAV
//   adxt <disc_root> <game_path> <out.wav> <seconds> [loop]
//                                                   plays through ADXT_* and the mixer (48 kHz stereo)
//   adxf <disc_root> <game_path>                    reads through ADXF_* and compares with the host file
//   adxf-afs <disc_root> <afs_game_path> <file_id> <out>
//                                                   ADXF_LoadPartitionNw + ADXF_OpenAfs read
//   movie <disc_root> <game_path>[,<game_path>...] <out_prefix> <nframes> <seconds>
//                                                   (several paths: mwPlyEntryFname + mwPlyStartSeamless)
//                                                   plays through mwPly* like the game does: frames via
//                                                   mwPlyGetCurFrm + fn_80255344 (GX RGBA8 tiles, de-tiled
//                                                   to PPM), audio through the mixer to WAV
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>
#include <string>
#include <thread>
#include <vector>

#include "swv/cri.h"
#include "swv/cri_api.h"
#include "swv/cri_codec.h"

static void put_le32(FILE* f, uint32_t v) {
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    fwrite(b, 1, 4, f);
}
static void put_le16(FILE* f, uint16_t v) {
    uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)};
    fwrite(b, 1, 2, f);
}

struct Wav {
    FILE* f = nullptr;
    int nch = 0, rate = 0;
    uint32_t frames = 0;
    bool open(const char* path, int ch, int r) {
        f = fopen(path, "wb");
        if (!f) return false;
        nch = ch;
        rate = r;
        fwrite("RIFF\0\0\0\0WAVEfmt ", 1, 16, f);
        put_le32(f, 16);
        put_le16(f, 1);
        put_le16(f, (uint16_t)ch);
        put_le32(f, (uint32_t)r);
        put_le32(f, (uint32_t)(r * ch * 2));
        put_le16(f, (uint16_t)(ch * 2));
        put_le16(f, 16);
        fwrite("data\0\0\0\0", 1, 8, f);
        return true;
    }
    void write(const int16_t* pcm, int n) {
        fwrite(pcm, sizeof(int16_t) * nch, (size_t)n, f);  // host is little-endian
        frames += (uint32_t)n;
    }
    void close() {
        if (!f) return;
        uint32_t data = frames * (uint32_t)nch * 2;
        fseek(f, 4, SEEK_SET);
        put_le32(f, 36 + data);
        fseek(f, 40, SEEK_SET);
        put_le32(f, data);
        fclose(f);
        f = nullptr;
    }
};

static bool write_ppm(const char* path, const uint8_t* rgba, int w, int h, int pitch) {
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    std::vector<uint8_t> row((size_t)w * 3);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) memcpy(&row[(size_t)x * 3], rgba + (size_t)y * pitch + (size_t)x * 4, 3);
        fwrite(row.data(), 1, row.size(), f);
    }
    fclose(f);
    return true;
}

// GX RGBA8 tiles -> linear RGBA (to check the game-facing output)
static void gx_detile(const uint8_t* src, uint8_t* dst, int w, int h) {
    int tw = (w + 3) / 4;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const uint8_t* t = src + ((size_t)(y >> 2) * tw + (size_t)(x >> 2)) * 64;
            int i = ((y & 3) << 2) | (x & 3);
            uint8_t* p = dst + ((size_t)y * w + x) * 4;
            p[3] = t[i * 2];
            p[0] = t[i * 2 + 1];
            p[1] = t[32 + i * 2];
            p[2] = t[32 + i * 2 + 1];
        }
}

static int cmd_adx2wav(int argc, char** argv) {
    if (argc < 4) return 2;
    double loop_s = argc > 4 ? atof(argv[4]) : 0;
    swv_adx* a = swv_adx_open_file(argv[2], loop_s > 0 ? SWV_ADX_LOOP_HEADER : SWV_ADX_LOOP_NONE);
    if (!a) { fprintf(stderr, "cannot open/parse %s\n", argv[2]); return 1; }
    const swv_adx_info* in = swv_adx_get_info(a);
    printf("%s: v%d enc %d ch %d rate %d samples %u (%.2fs) cutoff %d coef %d/%d loop %d [%u,%u) data@0x%X\n",
           argv[2], in->version, in->encoding, in->channels, in->sample_rate, in->total_samples,
           (double)in->total_samples / in->sample_rate, in->highpass, in->coef[0], in->coef[1], in->loop_enabled,
           in->loop_start, in->loop_end, in->data_offset);
    Wav w;
    if (!w.open(argv[3], in->channels, in->sample_rate)) return 1;
    std::vector<int16_t> buf(4096 * 2);
    uint64_t limit = loop_s > 0 ? (uint64_t)(loop_s * in->sample_rate) : UINT64_MAX;
    uint64_t total = 0;
    for (;;) {
        int want = 4096;
        if (limit - total < (uint64_t)want) want = (int)(limit - total);
        if (want <= 0) break;
        int n = swv_adx_read(a, buf.data(), want);
        if (n <= 0) break;
        w.write(buf.data(), n);
        total += (uint64_t)n;
    }
    w.close();
    printf("wrote %llu frames\n", (unsigned long long)total);
    swv_adx_close(a);
    return 0;
}

static int cmd_afs(int argc, char** argv) {
    if (argc < 4) return 2;
    swv_afs* a = swv_afs_open(argv[3]);
    if (!a) { fprintf(stderr, "cannot open %s\n", argv[3]); return 1; }
    if (!strcmp(argv[2], "list")) {
        int n = swv_afs_count(a);
        int max = argc > 4 ? atoi(argv[4]) : n;
        printf("%s: %d entries\n", argv[3], n);
        uint64_t sum = 0;
        for (int i = 0; i < n; i++) {
            uint32_t off, size;
            char name[33], mt[20];
            swv_afs_entry(a, i, &off, &size, name, mt);
            sum += size;
            if (i < max) printf("%5d  off 0x%08X  size %8u  %-32s %s\n", i, off, size, name, mt);
        }
        printf("total payload %llu bytes\n", (unsigned long long)sum);
    } else if (!strcmp(argv[2], "extract") && argc >= 6) {
        int i = atoi(argv[4]);
        uint32_t size;
        if (!swv_afs_entry(a, i, nullptr, &size, nullptr, nullptr)) return 1;
        std::vector<uint8_t> b(size);
        uint32_t got = swv_afs_read(a, i, 0, b.data(), size);
        FILE* f = fopen(argv[5], "wb");
        if (!f) return 1;
        fwrite(b.data(), 1, got, f);
        fclose(f);
        printf("extracted entry %d: %u bytes\n", i, got);
    }
    swv_afs_close(a);
    return 0;
}

static int cmd_sfd(int argc, char** argv) {
    if (argc < 5) return 2;
    std::string prefix = argv[3];
    int nframes = atoi(argv[4]);
    double aud_s = argc > 5 ? atof(argv[5]) : 1e9;
    int first = argc > 6 ? atoi(argv[6]) : 0;
    swv_sfd* v = swv_sfd_open(argv[2], SWV_SFD_VIDEO, 0, 0);
    if (!v) { fprintf(stderr, "cannot open %s\n", argv[2]); return 1; }
    const swv_sfd_info* in = swv_sfd_get_info(v);
    printf("%s: video %d %dx%d %.3f fps, audio %d %d Hz %d ch\n", argv[2], in->has_video, in->width,
           in->height, in->fps, in->has_audio, in->audio_rate, in->audio_channels);
    swv_yuv_frame fr;
    int count = 0;
    std::vector<uint8_t> rgba;
    while (swv_sfd_next_frame(v, &fr)) {
        if (count >= first && count < first + nframes) {
            rgba.resize((size_t)fr.width * fr.height * 4);
            swv_yuv_to_rgba(&fr, rgba.data(), fr.width * 4, fr.width, fr.height);
            char path[1024];
            snprintf(path, sizeof path, "%s_%04d.ppm", prefix.c_str(), count);
            write_ppm(path, rgba.data(), fr.width, fr.height, fr.width * 4);
        }
        count++;
        if (nframes >= 0 && count >= first + nframes && aud_s < 1e8) break;  // quick mode
    }
    printf("decoded %d frames%s\n", count, (aud_s < 1e8) ? " (stopped early)" : " (whole stream)");
    swv_sfd_close(v);

    swv_sfd* a = swv_sfd_open(argv[2], SWV_SFD_AUDIO, 0, 0);
    in = swv_sfd_get_info(a);
    if (in->has_audio) {
        Wav w;
        w.open((prefix + ".wav").c_str(), in->audio_channels, in->audio_rate);
        std::vector<int16_t> buf(4096 * 2);
        uint64_t limit = aud_s < 1e8 ? (uint64_t)(aud_s * in->audio_rate) : UINT64_MAX, total = 0;
        int n;
        while (total < limit && (n = swv_sfd_read_audio(a, buf.data(), 4096)) > 0) {
            if ((uint64_t)n > limit - total) n = (int)(limit - total);
            w.write(buf.data(), n);
            total += (uint64_t)n;
        }
        w.close();
        printf("audio: %llu frames (%.2fs)\n", (unsigned long long)total, (double)total / in->audio_rate);
    }
    swv_sfd_close(a);
    return 0;
}

// ------------------------------------------------------------------- through the game-facing API
// The API tests run the server inline and advance a virtual clock by 10 ms per step, pulling 480 frames of
// audio per step, so they behave like real time regardless of how fast this machine is.
// CRI_TEST_THREADED=1 instead uses the server thread and real time (10 ms sleeps), like the game will.
static double g_vt = 0;
static double vclock() { return g_vt; }
static bool threaded_mode() { return getenv("CRI_TEST_THREADED") != nullptr; }
static void setup_mode() {
    swv_cri_set_threaded(threaded_mode() ? 1 : 0);
    if (!threaded_mode()) swv_cri_set_time_func(vclock);
}
static void step(int i) {
    if (threaded_mode()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } else {
        g_vt = i * 0.01;
        swv_cri_server_exec();
    }
}
static void pump_audio(Wav* w, int frames) {
    std::vector<int16_t> buf((size_t)frames * 2);
    swv_cri_audio_pull(buf.data(), frames);
    if (w) w->write(buf.data(), frames);
}

static int cmd_adxt(int argc, char** argv) {
    if (argc < 6) return 2;
    setup_mode();
    swv_cri_set_root(argv[2]);
    double secs = atof(argv[5]);
    int loop = argc > 6 ? atoi(argv[6]) : 0;
    ADXT_Init();
    static uint8_t work[0x40000];
    ADXT h = ADXT_Create(2, work, sizeof work);
    if (loop) ADXT_StartFnameRangeLp(h, argv[3]);
    else ADXT_StartFnameRange(h, argv[3]);
    ADXT_SetOutVol(h, 0);
    Wav w;
    w.open(argv[4], 2, 48000);
    int last = -1;
    for (int i = 0; i < (int)(secs * 100); i++) {  // 10 ms steps
        step(i);
        pump_audio(&w, 480);
        int st = ADXT_GetStat(h);
        if (st != last) {
            int32_t nc, ts;
            ADXT_GetTime(h, &nc, &ts);
            printf("t=%.2fs stat %d -> %d (time %d/%d)\n", i / 100.0, last, st, nc, ts);
            last = st;
        }
        if (st == ADXT_STAT_PLAYEND) break;
    }
    w.close();
    ADXT_Stop(h);
    ADXT_Destroy(h);
    ADXT_Finish();
    swv_cri_server_stop();
    return 0;
}

static int cmd_adxf(int argc, char** argv) {
    if (argc < 4) return 2;
    swv_cri_set_threaded(1);
    swv_cri_set_root(argv[2]);
    ADXT_Init();
    ADXF f = ADXF_Open(argv[3], nullptr);
    if (!f) { printf("ADXF_Open failed\n"); return 1; }
    int32_t nsct = ADXF_GetFsizeSct(f);
    printf("open %d, size %d sectors\n", fn_8022B43C(f), nsct);
    std::vector<uint8_t> a((size_t)nsct * 2048);
    // read in 32-sector requests like IzAdxFile_ReadStream, polling the status
    int32_t pos = 0, polls = 0;
    while (pos < nsct) {
        int32_t n = nsct - pos < 32 ? nsct - pos : 32;
        fn_8022BEFC(f, n, a.data() + (size_t)pos * 2048);
        int st;
        while ((st = ADXF_GetStat(f)) == ADXF_STAT_READING) polls++;
        if (st != ADXF_STAT_READEND) { printf("read error stat %d\n", st); return 1; }
        pos += n;
    }
    char host[1024];
    swv_cri_resolve_path(argv[3], host, sizeof host);
    FILE* hf = fopen(host, "rb");
    std::vector<uint8_t> b(a.size());
    size_t got = fread(b.data(), 1, b.size(), hf);
    fclose(hf);
    printf("ADXF read %d sectors (%d polls), host %zu bytes, %s\n", nsct, polls, got,
           memcmp(a.data(), b.data(), got) == 0 ? "MATCH" : "MISMATCH");
    // seek + read back sector 1
    if (nsct > 1) {
        ADXF_Seek(f, 1, 0);
        std::vector<uint8_t> c(2048);
        fn_8022BEFC(f, 1, c.data());
        while (ADXF_GetStat(f) == ADXF_STAT_READING) {}
        printf("seek+read sector 1: %s\n", memcmp(c.data(), b.data() + 2048, 2048) == 0 ? "MATCH" : "MISMATCH");
    }
    ADXF_Close(f);
    ADXT_Finish();
    swv_cri_server_stop();
    return 0;
}

static int cmd_adxf_afs(int argc, char** argv) {
    if (argc < 6) return 2;
    swv_cri_set_threaded(1);
    swv_cri_set_root(argv[2]);
    ADXT_Init();
    std::vector<uint8_t> ptinfo(0x10000);
    ADXF_LoadPartitionNw(3, argv[3], nullptr, ptinfo.data());
    int st;
    while ((st = ADXF_GetPtStat(3)) == ADXF_STAT_READING) {}
    printf("partition stat %d, %d files\n", st, ADXF_GetPtinfoSize(3));
    ADXF f = ADXF_OpenAfs(3, atoi(argv[4]));
    if (!f) { printf("ADXF_OpenAfs failed\n"); return 1; }
    int32_t nsct = ADXF_GetFsizeSct(f);
    std::vector<uint8_t> a((size_t)nsct * 2048);
    fn_8022BEFC(f, nsct, a.data());
    while ((st = ADXF_GetStat(f)) == ADXF_STAT_READING) {}
    printf("file %s: %d sectors, stat %d, header %02X%02X\n", argv[4], nsct, st, a[0], a[1]);
    FILE* o = fopen(argv[5], "wb");
    fwrite(a.data(), 1, a.size(), o);
    fclose(o);
    // and play it with ADXT_StartAfs (fn_8022FEF4) for one second, checking it decodes
    ADXF_Close(f);
    ADXT_Finish();
    swv_cri_server_stop();
    return 0;
}

static int cmd_movie(int argc, char** argv) {
    if (argc < 7) return 2;
    setup_mode();
    swv_cri_set_root(argv[2]);
    std::string prefix = argv[4];
    int nframes = atoi(argv[5]);
    double secs = atof(argv[6]);

    // like MlSfdSystem_ctor
    MWSFD_INIT_PRM ip;
    memset(&ip, 0, sizeof ip);
    ip.vfreq = 59.94f;
    ip.x04 = 1;
    ip.nfrm_pool = 2;
    mwPlyInitSfdFx(&ip);
    fn_80253774(1);

    // like MlSfdAnalyze + MlSfdControl_SetupCreateParam
    char host[1024];
    std::vector<std::string> paths;
    for (const char* p = argv[3];;) {
        const char* c = strchr(p, ',');
        paths.push_back(c ? std::string(p, c) : std::string(p));
        if (!c) break;
        p = c + 1;
    }
    if (!swv_cri_resolve_path(paths[0].c_str(), host, sizeof host)) { printf("not found\n"); return 1; }
    std::vector<uint8_t> head(0x10000);
    FILE* hf = fopen(host, "rb");
    size_t hn = fread(head.data(), 1, head.size(), hf);
    fclose(hf);
    MWSFD_HDRINF hi;
    mwPlyGetHdrInf(head.data(), (int32_t)hn, &hi);
    printf("hdrinf: valid %d mode %d %dx%d picrate %d afreq %d\n", hi.valid, hi.mode, hi.width, hi.height,
           hi.picrate, hi.afreq);
    MWSFD_CRPRM cp;
    memset(&cp, 0, sizeof cp);
    cp.mode = hi.mode;
    cp.max_bps = 0x2E000 * 8;
    cp.max_width = hi.width;
    cp.max_height = hi.height;
    cp.nfrm_pool_wk = 3;
    cp.nsec = 1;
    cp.compo = 0x11;
    cp.buffmt = 0;
    int32_t wk = mwPlyCalcWorkCprmSfd(&cp);
    std::vector<uint8_t> work((size_t)wk + 64);
    cp.work = work.data();
    cp.wksize = wk;
    MWPLY ply = fn_80250A2C(&cp);
    if (!ply) { printf("create failed\n"); return 1; }
    fn_802536D4(ply, 1.0f);
    mwPlySetAudioCh(ply, 0);
    mwPlySetVideoCh(ply, 0);
    if (paths.size() == 1) mwPlyStartFname(ply, argv[3]);
    else {
        for (auto& p : paths) mwPlyEntryFname(ply, p.c_str());
        mwPlySetLpFlg(ply, 0);
        mwPlyStartSeamless(ply);
        mwPlyReleaseSeamless(ply);
    }

    Wav w;
    w.open((prefix + ".wav").c_str(), 2, 48000);
    std::vector<uint8_t> tex(0x12C000), lin;
    MWS_FRM frm;
    int got = 0, last_stat = -1, last_no = -1, shown = 0;
    for (int i = 0; i < (int)(secs * 100); i++) {  // 10 ms steps; the game polls once per frame
        step(i);
        pump_audio(&w, 480);
        int st = fn_80253370(ply);
        if (st != last_stat) {
            int32_t tc, ts;
            mwPlyGetTime(ply, &tc, &ts);
            printf("t=%.2fs stat %d -> %d (time %d/%d)\n", i / 100.0, last_stat, st, tc, ts);
            last_stat = st;
        }
        if (st >= 3) break;
        if (getenv("CRI_TEST_VERBOSE") && i % 100 == 0) {
            int32_t tc, ts;
            mwPlyGetTime(ply, &tc, &ts);
            printf("  t=%.1fs clock %d ms, decoded %d, shown %d\n", i / 100.0, tc, mwPlyGetNumTotalFrm(ply), shown);
        }
        if (i % 2) continue;  // ~ every other 10 ms tick = 50 Hz polling
        memset(&frm, 0, sizeof frm);
        mwPlyGetCurFrm(ply, &frm);
        if (frm.bufadr) {
            if (frm.frmno != last_no) shown++;
            if (frm.frmno < last_no) printf("frame number went backwards: %d after %d\n", frm.frmno, last_no);
            if (got < nframes && frm.frmno != last_no) {
                MWSFD_HDRINF ph;
                mwPlyGetPlayingHdrInf(ply, &ph);
                MWSFSFX_SetOutBufSize(ply, ph.width * 4, ph.height);
                memset(tex.data(), 0, tex.size());
                fn_80255344(ply, &frm, tex.data());
                lin.resize((size_t)ph.width * ph.height * 4);
                gx_detile(tex.data(), lin.data(), ph.width, ph.height);
                char path[1024];
                snprintf(path, sizeof path, "%s_%04d.ppm", prefix.c_str(), got);
                write_ppm(path, lin.data(), ph.width, ph.height, ph.width * 4);
                printf("frame %d: frmno %d time %d/%d %dx%d\n", got, frm.frmno, frm.time, frm.tunit, frm.width,
                       frm.height);
                got++;
            }
            last_no = frm.frmno;
            mwPlyRelCurFrm(ply);
        }
    }
    printf("distinct frames shown: %d\n", shown);
    w.close();
    fn_80252AF8(ply);
    mwSfdDestroy(ply);
    mwPlyFinishSfdFx();
    swv_cri_server_stop();
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: see the comment at the top of cri_test.cpp\n");
        return 2;
    }
    std::string c = argv[1];
    int r = 2;
    if (c == "adx2wav") r = cmd_adx2wav(argc, argv);
    else if (c == "afs") r = cmd_afs(argc, argv);
    else if (c == "sfd") r = cmd_sfd(argc, argv);
    else if (c == "adxt") r = cmd_adxt(argc, argv);
    else if (c == "adxf") r = cmd_adxf(argc, argv);
    else if (c == "adxf-afs") r = cmd_adxf_afs(argc, argv);
    else if (c == "movie") r = cmd_movie(argc, argv);
    if (r == 2) fprintf(stderr, "bad arguments\n");
    return r;
}
