/* swv_cri codecs usable on their own (tools, tests, other subsystems): ADX decoder, AFS reader, SFD
 * (MPEG-1 program stream + ADX) decoder, and YUV->RGBA conversion. Host paths, not game paths. */
#ifndef SWV_CRI_CODEC_H
#define SWV_CRI_CODEC_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------- ADX */
typedef struct swv_adx_info {
    int data_offset;        /* first audio block */
    int encoding;           /* 3 = standard ADPCM (2: preset coefs, 4: exponential scale - unsupported) */
    int block_size;         /* bytes per channel block (18) */
    int bits;               /* 4 */
    int channels;           /* 1 or 2 */
    int sample_rate;
    uint32_t total_samples; /* per channel */
    int highpass;           /* cutoff in Hz, used for the prediction coefficients */
    int version;            /* 3 or 4 */
    int flags;              /* 0x08/0x09: encrypted (unsupported) */
    int loop_enabled;
    uint32_t loop_start;    /* samples */
    uint32_t loop_end;      /* samples (exclusive) */
    int coef[2];            /* prediction coefficients (12-bit fixed point) */
} swv_adx_info;

/* Parses an ADX header. Returns 1 on success, 0 if it is not a supported ADX, -1 if len is too short
 * (len must cover data_offset bytes; 2048 always suffices for files on this disc). */
int swv_adx_parse_header(const uint8_t *buf, size_t len, swv_adx_info *info);

typedef struct swv_adx swv_adx;
#define SWV_ADX_LOOP_NONE 0   /* play once */
#define SWV_ADX_LOOP_HEADER 1 /* honour the header's loop points (plays once if there are none) */
#define SWV_ADX_LOOP_FILE 2   /* header loop points, else restart the whole file */
swv_adx *swv_adx_open_file(const char *host_path, int loop_mode);
swv_adx *swv_adx_open_mem(const void *data, size_t size, int loop_mode); /* data must outlive the handle */
const swv_adx_info *swv_adx_get_info(const swv_adx *h);
/* Decodes up to `frames` frames of interleaved int16 PCM at the file's rate. Returns frames written;
 * 0 at the end (never 0 while looping). */
int swv_adx_read(swv_adx *h, int16_t *out, int frames);
uint64_t swv_adx_tell(const swv_adx *h); /* samples decoded so far, loops included */
void swv_adx_close(swv_adx *h);

/* ---------------------------------------------------------------- AFS */
typedef struct swv_afs swv_afs;
swv_afs *swv_afs_open(const char *host_path);
int swv_afs_count(const swv_afs *a);
/* name: 33 bytes (empty if the archive has no name table). mtime: "YYYY-MM-DD hh:mm:ss" or empty, 20 bytes.
 * Any out pointer may be NULL. Returns 1 if i is valid. */
int swv_afs_entry(const swv_afs *a, int i, uint32_t *offset, uint32_t *size, char *name, char *mtime);
/* Reads n bytes at off within entry i. Returns bytes read. */
uint32_t swv_afs_read(swv_afs *a, int i, uint32_t off, void *buf, uint32_t n);
void swv_afs_close(swv_afs *a);

/* ---------------------------------------------------------------- SFD */
typedef struct swv_yuv_frame {
    int width, height;            /* display size */
    const uint8_t *y, *cb, *cr;   /* planes (4:2:0) */
    int y_stride, c_stride;
    double time;                  /* seconds from the start of the stream */
    int index;                    /* 0-based picture number in display order */
} swv_yuv_frame;

typedef struct swv_sfd_info {
    int width, height;
    double fps;
    int has_video, has_audio;
    int audio_rate, audio_channels; /* of the selected ADX stream */
} swv_sfd_info;

typedef struct swv_sfd swv_sfd;
#define SWV_SFD_VIDEO 1
#define SWV_SFD_AUDIO 2
/* Opens an .sfd for sequential decoding; `streams` selects what is decoded (the other is skipped).
 * video_ch / audio_ch select 0xE0+ch / 0xC0+ch. */
swv_sfd *swv_sfd_open(const char *host_path, int streams, int video_ch, int audio_ch);
const swv_sfd_info *swv_sfd_get_info(const swv_sfd *s);
/* Next picture in display order; 0 at the end. The frame stays valid until the next call. */
int swv_sfd_next_frame(swv_sfd *s, swv_yuv_frame *out);
/* Audio PCM (interleaved, audio_channels wide); 0 at the end. */
int swv_sfd_read_audio(swv_sfd *s, int16_t *out, int frames);
void swv_sfd_close(swv_sfd *s);

/* Scans the beginning of an SFD (at least the first 64 KiB is best) for its video size, rate and audio.
 * Returns 1 if a video sequence header or an ADX audio header was found. */
int swv_sfd_probe(const uint8_t *buf, size_t len, swv_sfd_info *info);

/* ------------------------------------------------------- colour conversion (BT.601, limited range) */
/* Linear RGBA8, `pitch` bytes per row. */
void swv_yuv_to_rgba(const swv_yuv_frame *f, uint8_t *dst, int pitch, int dst_w, int dst_h);
/* GX_TF_RGBA8: 4x4 tiles of 64 bytes (16 A/R pairs, then 16 G/B pairs), tiles in row order, dst_w x dst_h
 * texels (rounded up to multiples of 4). Pixels outside the frame are transparent black. */
void swv_yuv_to_gx_rgba8(const swv_yuv_frame *f, uint8_t *dst, int dst_w, int dst_h);

#ifdef __cplusplus
}
#endif

#endif
