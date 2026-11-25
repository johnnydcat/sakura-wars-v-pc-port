#include "snd_adpcm.h"

namespace swvsnd {

static inline int16_t Clamp16(int32_t v) {
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return int16_t(v);
}

int DspAdpcmDecode(const uint8_t* data, const int16_t coef[16], uint32_t start, int count, int16_t* hist1,
                   int16_t* hist2, int16_t* out, bool round) {
    const int32_t bias = round ? 1024 : 0;
    int32_t h1 = *hist1, h2 = *hist2;
    uint32_t frame = start / 14;
    int idx = int(start % 14);
    int written = 0;
    while (written < count) {
        const uint8_t* f = data + size_t(frame) * 8;
        int ps = f[0];
        int scale = 1 << (ps & 0xF);
        int pred = (ps >> 4) & 7;
        int32_t c1 = coef[pred * 2], c2 = coef[pred * 2 + 1];
        for (; idx < 14 && written < count; idx++) {
            int byte = f[1 + idx / 2];
            int nib = (idx & 1) ? (byte & 0xF) : (byte >> 4);
            if (nib >= 8) nib -= 16;
            // (nibble * scale) << 11, plus the prediction, rounded, >> 11 (the DSP's ADPCM decoder)
            int32_t s = nib * scale * 2048 + bias + c1 * h1 + c2 * h2;
            int16_t v = Clamp16(s >> 11);
            h2 = h1;
            h1 = v;
            out[written++] = v;
        }
        idx = 0;
        frame++;
    }
    *hist1 = int16_t(h1);
    *hist2 = int16_t(h2);
    return written;
}

void ChannelReader::Start(const WaveDesc* w, int channel, uint32_t startSample) {
    wave = w;
    ch = &w->ch[channel < w->channels ? channel : 0];
    pos = 0;
    h1 = ch->yn1;
    h2 = ch->yn2;
    ended = false;
    if (startSample >= w->loopEnd) {
        ended = true;
        return;
    }
    if (startSample > 0 && w->format == WAVE_ADPCM) {
        // run the decoder up to the start offset to get the history
        int16_t tmp[256];
        while (pos < startSample) {
            int n = int(startSample - pos);
            if (n > 256) n = 256;
            DspAdpcmDecode(ch->data, ch->coef, pos, n, &h1, &h2, tmp, round);
            pos += n;
        }
    }
    pos = startSample;
}

int ChannelReader::Read(int16_t* out, int n) {
    int real = 0;
    int i = 0;
    while (i < n) {
        if (ended) {
            out[i++] = 0;
            continue;
        }
        if (pos >= wave->loopEnd) {
            if (wave->loop && wave->loopStart < wave->loopEnd) {
                pos = wave->loopStart;
                h1 = ch->loopYn1;
                h2 = ch->loopYn2;
            } else {
                ended = true;
                continue;
            }
        }
        int chunk = int(wave->loopEnd - pos);
        if (chunk > n - i) chunk = n - i;
        switch (wave->format) {
        case WAVE_ADPCM:
            DspAdpcmDecode(ch->data, ch->coef, pos, chunk, &h1, &h2, out + i, round);
            break;
        case WAVE_PCM16:
            for (int k = 0; k < chunk; k++) out[i + k] = int16_t(be16(ch->data + size_t(pos + k) * 2));
            break;
        default:
            for (int k = 0; k < chunk; k++) out[i + k] = int16_t(int8_t(ch->data[pos + k]) * 256);
            break;
        }
        pos += chunk;
        i += chunk;
        real += chunk;
    }
    return real;
}

}  // namespace swvsnd
