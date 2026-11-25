// Nintendo DSP-ADPCM (GC/Wii "DSPADPCM") decoder and a sequential sample reader for wave channels
// (ADPCM, PCM16 big-endian, PCM8), with loop handling as the DSP does it.
#pragma once
#include <cstdint>

#include "snd_format.h"

namespace swvsnd {

// Decodes `count` samples starting at sample `start` of a DSP-ADPCM stream (frames of 8 bytes: one
// predictor/scale byte and 14 4-bit samples). `hist1`/`hist2` are the two previous output samples and are
// updated. Returns the number of samples written.
// `round` adds the DSP's 0x400 rounding term before the >> 11 (as the hardware, Dolphin, vgmstream and
// Nintendo's DSPADPCM tool do); false truncates like FFmpeg's adpcm_thp (only for comparison tests).
int DspAdpcmDecode(const uint8_t* data, const int16_t coef[16], uint32_t start, int count, int16_t* hist1,
                   int16_t* hist2, int16_t* out, bool round = true);

// Sequential reader of one wave channel. Produces samples in order; at the loop end it jumps to the loop
// start (restoring the ADPCM history from the loop context), or produces zeros once the data has ended.
struct ChannelReader {
    const WaveDesc* wave = nullptr;
    const WaveChannel* ch = nullptr;
    uint32_t pos = 0;  // next sample to decode
    int16_t h1 = 0, h2 = 0;
    bool ended = false;
    bool round = true;

    void Start(const WaveDesc* w, int channel, uint32_t startSample);
    // Fills `n` samples into out; returns the number of real (non-padding) samples produced.
    int Read(int16_t* out, int n);
};

}  // namespace swvsnd
