// The GBA's sound hardware as the game uses it: two square channels, the wave channel, noise, and the two
// Direct Sound FIFOs with their timers. The game's driver writes plain register memory; trigger bits are
// consumed here once per frame, right after the driver has run.
#include <string.h>

#include "apu.h"
#include "gba_mem.h"
#include "port.h"

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int16_t s16;
typedef int32_t s32;

#define IO16(a) (*(volatile u16 *)(gbaIo + (a)))
#define OVERSAMPLE 4
#define PSG_RATE (APU_RATE * OVERSAMPLE) // 131072 Hz

struct Square {
    bool on;
    u32 phase, freq, timer;
    int vol, envPeriod, envTimer, length;
    bool envUp, useLength;
    int sweepPeriod, sweepTimer, sweepShift, sweepFreq;
    bool sweepDown, sweepOn;
};

static struct Square sSq[2];
static struct {
    bool on;
    u32 pos, timer, freq;
    int length;
    bool useLength;
    u8 ram[2][16];
} sWave;
static struct {
    bool on;
    u32 lfsr, timer;
    int vol, envPeriod, envTimer, length;
    bool envUp, useLength;
} sNoise;

static struct {
    signed char ring[32];
    int head, count;
    const signed char *dma;
    u32 frac;
    int sample;
} sFifo[2];

static u32 sSeqClock; // 512 Hz frame sequencer phase
static u32 sSeqStep;

void apu_reset(void) {
    memset(sSq, 0, sizeof(sSq));
    memset(&sWave, 0, sizeof(sWave));
    memset(&sNoise, 0, sizeof(sNoise));
    memset(sFifo, 0, sizeof(sFifo));
    sSeqClock = sSeqStep = 0;
}

void port_fifo_reset(int channel) {
    sFifo[channel].head = sFifo[channel].count = 0;
}

void port_fifo_push(int channel, const void *samples, int bytes) {
    const signed char *s = samples;
    while (bytes-- > 0 && sFifo[channel].count < 32) {
        sFifo[channel].ring[(sFifo[channel].head + sFifo[channel].count) & 31] = *s++;
        sFifo[channel].count++;
    }
}

void port_fifo_dma_start(int channel, const void *src) { sFifo[channel].dma = src; }
void port_fifo_dma_stop(int channel) { sFifo[channel].dma = NULL; }

static void square_trigger(struct Square *s, u32 cnt, u32 freqReg, u32 sweep) {
    s->on = (cnt & 0xF800) != 0;
    s->freq = freqReg & 0x7FF;
    s->vol = cnt >> 12;
    s->envUp = cnt & 0x800;
    s->envPeriod = s->envTimer = (cnt >> 8) & 7;
    s->length = 64 - (cnt & 63);
    s->useLength = freqReg & 0x4000;
    s->sweepShift = sweep & 7;
    s->sweepDown = sweep & 8;
    s->sweepPeriod = (sweep >> 4) & 7;
    s->sweepTimer = s->sweepPeriod ? s->sweepPeriod : 8;
    s->sweepFreq = s->freq;
    s->sweepOn = s->sweepPeriod || s->sweepShift;
}

// Picks up what the sound driver wrote since the last frame.
static void latch_registers(void) {
    u32 v;

    v = IO16(0x64);
    if (v & 0x8000) {
        square_trigger(&sSq[0], IO16(0x62), v, IO16(0x60));
        IO16(0x64) = v & 0x7FFF;
    } else if (!sSq[0].sweepOn) {
        sSq[0].freq = v & 0x7FF;
    }
    if (!(IO16(0x62) & 0xF800))
        sSq[0].on = false;
    v = IO16(0x6C);
    if (v & 0x8000) {
        square_trigger(&sSq[1], IO16(0x68), v, 0);
        IO16(0x6C) = v & 0x7FFF;
    } else {
        sSq[1].freq = v & 0x7FF;
    }
    if (!(IO16(0x68) & 0xF800))
        sSq[1].on = false;

    v = IO16(0x74);
    if (v & 0x8000) {
        sWave.on = true;
        sWave.pos = 0;
        sWave.length = 256 - (IO16(0x72) & 0xFF);
        sWave.useLength = v & 0x4000;
        IO16(0x74) = v & 0x7FFF;
    }
    sWave.freq = v & 0x7FF;
    if (!(IO16(0x70) & 0x80))
        sWave.on = false;

    v = IO16(0x7C);
    if (v & 0x8000) {
        u32 cnt = IO16(0x78);
        sNoise.on = (cnt & 0xF800) != 0;
        sNoise.vol = cnt >> 12;
        sNoise.envUp = cnt & 0x800;
        sNoise.envPeriod = sNoise.envTimer = (cnt >> 8) & 7;
        sNoise.length = 64 - (cnt & 63);
        sNoise.useLength = v & 0x4000;
        sNoise.lfsr = (v & 8) ? 0x7F : 0x7FFF;
        IO16(0x7C) = v & 0x7FFF;
    }
    if (!(IO16(0x78) & 0xF800))
        sNoise.on = false;
}

static void envelope(int *vol, int *timer, int period, bool up) {
    if (period && --*timer <= 0) {
        *timer = period;
        if (up && *vol < 15)
            ++*vol;
        else if (!up && *vol > 0)
            --*vol;
    }
}

static void sequencer_step(void) {
    sSeqStep = (sSeqStep + 1) & 7;
    if (!(sSeqStep & 1)) {
        int i;
        for (i = 0; i < 2; i++)
            if (sSq[i].useLength && sSq[i].length && --sSq[i].length == 0)
                sSq[i].on = false;
        if (sWave.useLength && sWave.length && --sWave.length == 0)
            sWave.on = false;
        if (sNoise.useLength && sNoise.length && --sNoise.length == 0)
            sNoise.on = false;
    }
    if (sSeqStep == 2 || sSeqStep == 6) {
        struct Square *s = &sSq[0];
        if (s->sweepOn && s->sweepPeriod && --s->sweepTimer <= 0) {
            int d = s->sweepFreq >> s->sweepShift, f = s->sweepDown ? s->sweepFreq - d : s->sweepFreq + d;
            s->sweepTimer = s->sweepPeriod;
            if (f > 0x7FF) {
                s->on = false;
            } else if (s->sweepShift && f >= 0) {
                s->sweepFreq = s->freq = f;
            }
        }
    }
    if (sSeqStep == 7) {
        envelope(&sSq[0].vol, &sSq[0].envTimer, sSq[0].envPeriod, sSq[0].envUp);
        envelope(&sSq[1].vol, &sSq[1].envTimer, sSq[1].envPeriod, sSq[1].envUp);
        envelope(&sNoise.vol, &sNoise.envTimer, sNoise.envPeriod, sNoise.envUp);
    }
}

static const u8 sDuty[4] = {0x01, 0x03, 0x0F, 0x3F}; // 12.5, 25, 50, 75 %

static inline int square_out(struct Square *s, u32 duty) {
    // The phase advances 131072 / (2048 - freq) duty cycles a second: 8 steps per cycle.
    u32 period = 2048 - s->freq;
    if (!s->on)
        return 0;
    s->timer += 8;
    while (s->timer >= period) {
        s->timer -= period;
        s->phase = (s->phase + 1) & 7;
    }
    return ((sDuty[duty] >> s->phase) & 1) ? s->vol : -s->vol;
}

static inline int wave_out(void) {
    static const u8 shift[4] = {4, 0, 1, 2};
    u32 cnt = IO16(0x70), vol = IO16(0x72), period = 2048 - sWave.freq;
    const u8 *ram = gbaIo + 0x90;
    int s;
    if (!sWave.on)
        return 0;
    sWave.timer += 16; // 2097152 / (2048 - freq) samples a second
    while (sWave.timer >= period) {
        sWave.timer -= period;
        sWave.pos = (sWave.pos + 1) & 31;
    }
    (void)cnt;
    s = ram[sWave.pos >> 1];
    s = (sWave.pos & 1) ? s & 15 : s >> 4;
    s = s * 2 - 15;
    if (vol & 0x8000)
        return s * 3 / 4;
    return shift[(vol >> 13) & 3] == 4 ? 0 : s >> shift[(vol >> 13) & 3];
}

static inline int noise_out(void) {
    // 524288 / r / 2^(s+1) steps a second, r = 0 counting as 0.5; in units of a PSG step (131072 Hz).
    u32 v = IO16(0x7C), r = v & 7, div = (r ? r * 2 : 1) << ((v >> 4) & 15);
    if (!sNoise.on)
        return 0;
    sNoise.timer += 4;
    while (sNoise.timer >= div) {
        u32 bit = sNoise.lfsr & 1;
        sNoise.timer -= div;
        sNoise.lfsr >>= 1;
        if (bit)
            sNoise.lfsr ^= (v & 8) ? 0x60 : 0x6000;
    }
    return (sNoise.lfsr & 1) ? sNoise.vol : -sNoise.vol;
}

static inline void fifo_step(int ch) {
    u32 reload = IO16(0x100 + ch * 4), ctl = IO16(0x102 + ch * 4);
    u32 period = 0x10000 - reload; // CPU cycles per sample
    if (!(ctl & 0x80))
        return;
    sFifo[ch].frac += 16777216 / APU_RATE;
    while (sFifo[ch].frac >= period) {
        sFifo[ch].frac -= period;
        if (sFifo[ch].count) {
            sFifo[ch].sample = sFifo[ch].ring[sFifo[ch].head];
            sFifo[ch].head = (sFifo[ch].head + 1) & 31;
            sFifo[ch].count--;
        }
        if (sFifo[ch].count <= 16 && sFifo[ch].dma) {
            const signed char *src = sFifo[ch].dma;
            sFifo[ch].dma += 16;
            port_fifo_push(ch, src, 16);
            gApuFifoIrq[ch]();
            // The handler may have changed the rate or stopped the channel.
            ctl = IO16(0x102 + ch * 4);
            period = 0x10000 - IO16(0x100 + ch * 4);
            if (!(ctl & 0x80))
                return;
        }
    }
}

void apu_render(int16_t *out, int frames) {
    static const int psgShift[4] = {2, 1, 0, 0};
    bool enabled = IO16(0x84) & 0x80;
    int f, i;

    // Off only during a reset, while the game has no sound work memory: samples must not ask it for more.
    if (!enabled)
        memset(sFifo, 0, sizeof(sFifo));
    latch_registers();
    for (f = 0; f < frames; f++) {
        u32 cntL = IO16(0x80), cntH = IO16(0x82), right = cntL >> 8, left = cntL >> 12;
        int ch[4] = {0, 0, 0, 0}, l = 0, r = 0;

        for (i = 0; i < OVERSAMPLE; i++) {
            ch[0] += square_out(&sSq[0], (IO16(0x62) >> 6) & 3);
            ch[1] += square_out(&sSq[1], (IO16(0x68) >> 6) & 3);
            ch[2] += wave_out();
            ch[3] += noise_out();
        }
        sSeqClock += 512;
        if (sSeqClock >= APU_RATE) {
            sSeqClock -= APU_RATE;
            sequencer_step();
        }
        for (i = 0; i < 4; i++) {
            if (left & (1 << i))
                l += ch[i];
            if (right & (1 << i))
                r += ch[i];
        }
        // Full scale: 4 channels * 15 * OVERSAMPLE * 8 -> about a quarter of the output range at 100 %.
        l = (l * (int)(((cntL >> 4) & 7) + 1) * 4) >> psgShift[cntH & 3];
        r = (r * (int)((cntL & 7) + 1) * 4) >> psgShift[cntH & 3];
        for (i = 0; i < 2; i++) {
            int s;
            fifo_step(i);
            s = sFifo[i].sample * ((cntH & (4 << i)) ? 64 : 32);
            if (cntH & (0x200 << (i * 4)))
                l += s;
            if (cntH & (0x100 << (i * 4)))
                r += s;
        }
        if (!enabled)
            l = r = 0;
        l = l * 5 / 4;
        r = r * 5 / 4;
        out[f * 2] = l > 32767 ? 32767 : l < -32768 ? -32768 : l;
        out[f * 2 + 1] = r > 32767 ? 32767 : r < -32768 ? -32768 : r;
    }
    IO16(0x84) = (IO16(0x84) & 0x80) | sSq[0].on | sSq[1].on << 1 | sWave.on << 2 | sNoise.on << 3;
}
