// The GBA's sound hardware as the game uses it: two square channels, the wave channel, noise, and the two
// Direct Sound FIFOs with their timers. The game's driver writes plain register memory; trigger bits are
// consumed here once per frame, right after the driver has run. Until its next run only the FIFO interrupts change
// registers, and only those of the FIFOs.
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
#define STRETCH (APU_RATE / 512) // samples from one step of the frame sequencer to the next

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

// The channels between two steps of the sequencer, when nothing about them changes. Each sample is the sum of OVERSAMPLE
// steps; most of the time none of them reaches the end of the period.
struct Mix {
    int left, right; // masks: all bits or none
    int l[STRETCH], r[STRETCH];
};

static inline void put(struct Mix *mix, int i, int value) {
    mix->l[i] += value & mix->left;
    mix->r[i] += value & mix->right;
}

static void add_square(struct Mix *mix, struct Square *s, u32 duty, int count) {
    // The phase advances 131072 / (2048 - freq) duty cycles a second: 8 steps per cycle.
    u32 period = 2048 - s->freq, timer = s->timer, phase = s->phase, wave = sDuty[duty];
    int level = (wave >> phase) & 1 ? s->vol : -s->vol, i, k;

    if (!s->on)
        return;
    for (i = 0; i < count; i++) {
        int sum = 0;
        if (timer + 8 * OVERSAMPLE < period) {
            timer += 8 * OVERSAMPLE;
            put(mix, i, level * OVERSAMPLE);
            continue;
        }
        for (k = 0; k < OVERSAMPLE; k++) {
            timer += 8;
            while (timer >= period) {
                timer -= period;
                phase = (phase + 1) & 7;
            }
            sum += (wave >> phase) & 1 ? s->vol : -s->vol;
        }
        level = (wave >> phase) & 1 ? s->vol : -s->vol;
        put(mix, i, sum);
    }
    s->timer = timer;
    s->phase = phase;
}

static signed char sWaveLevels[32];

static void wave_levels(void) {
    static const u8 shift[4] = {4, 0, 1, 2};
    u32 vol = IO16(0x72);
    const u8 *ram = gbaIo + 0x90;
    int i;

    for (i = 0; i < 32; i++) {
        int s = ram[i >> 1];
        s = (i & 1) ? s & 15 : s >> 4;
        s = s * 2 - 15;
        if (vol & 0x8000)
            sWaveLevels[i] = s * 3 / 4;
        else
            sWaveLevels[i] = shift[(vol >> 13) & 3] == 4 ? 0 : s >> shift[(vol >> 13) & 3];
    }
}

static void add_wave(struct Mix *mix, int count) {
    u32 period = 2048 - sWave.freq, timer = sWave.timer, pos = sWave.pos;
    int i, k;

    if (!sWave.on)
        return;
    for (i = 0; i < count; i++) {
        int sum = 0;
        if (timer + 16 * OVERSAMPLE < period) {
            timer += 16 * OVERSAMPLE;
            put(mix, i, sWaveLevels[pos] * OVERSAMPLE);
            continue;
        }
        for (k = 0; k < OVERSAMPLE; k++) {
            timer += 16; // 2097152 / (2048 - freq) samples a second
            while (timer >= period) {
                timer -= period;
                pos = (pos + 1) & 31;
            }
            sum += sWaveLevels[pos];
        }
        put(mix, i, sum);
    }
    sWave.timer = timer;
    sWave.pos = pos;
}

static void add_noise(struct Mix *mix, int count) {
    // 524288 / r / 2^(s+1) steps a second, r = 0 counting as 0.5; in units of a PSG step (131072 Hz).
    u32 v = IO16(0x7C), r = v & 7, div = (r ? r * 2 : 1) << ((v >> 4) & 15), taps = (v & 8) ? 0x60 : 0x6000;
    u32 timer = sNoise.timer, lfsr = sNoise.lfsr;
    int i, k;

    if (!sNoise.on)
        return;
    for (i = 0; i < count; i++) {
        int sum = 0;
        if (timer + 4 * OVERSAMPLE < div) {
            timer += 4 * OVERSAMPLE;
            put(mix, i, ((lfsr & 1) ? sNoise.vol : -sNoise.vol) * OVERSAMPLE);
            continue;
        }
        for (k = 0; k < OVERSAMPLE; k++) {
            timer += 4;
            while (timer >= div) {
                u32 bit = lfsr & 1;
                timer -= div;
                lfsr >>= 1;
                if (bit)
                    lfsr ^= taps;
            }
            sum += (lfsr & 1) ? sNoise.vol : -sNoise.vol;
        }
        put(mix, i, sum);
    }
    sNoise.timer = timer;
    sNoise.lfsr = lfsr;
}

static u32 sPeriods[2]; // of the FIFOs: CPU cycles per sample, 0 = the timer stands still
static bool sFifoIrq;   // the FIFOs' registers may be different now

static void read_periods(void) {
    int ch;
    for (ch = 0; ch < 2; ch++)
        sPeriods[ch] = IO16(0x102 + ch * 4) & 0x80 ? 0x10000 - IO16(0x100 + ch * 4) : 0;
}

static inline void fifo_step(int ch) {
    if (!sPeriods[ch])
        return;
    sFifo[ch].frac += 16777216 / APU_RATE;
    while (sFifo[ch].frac >= sPeriods[ch]) {
        sFifo[ch].frac -= sPeriods[ch];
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
            sFifoIrq = true;
            read_periods();
            if (!sPeriods[ch])
                return;
        }
    }
}

struct FifoOut {
    int gain, left, right; // masks as above
};

static void read_outputs(struct FifoOut out[2]) {
    u32 cnt = IO16(0x82);
    int i;
    for (i = 0; i < 2; i++) {
        out[i].gain = (cnt & (4 << i)) ? 64 : 32;
        out[i].left = (cnt & (0x200 << (i * 4))) ? -1 : 0;
        out[i].right = (cnt & (0x100 << (i * 4))) ? -1 : 0;
    }
}

void apu_render(int16_t *out, int frames) {
    static const int psgShift[4] = {2, 1, 0, 0};
    static struct Mix mix;
    bool enabled = IO16(0x84) & 0x80;
    u32 cntL = IO16(0x80), duty[2] = {(IO16(0x62) >> 6) & 3, (IO16(0x68) >> 6) & 3};
    int volumeL = (((cntL >> 4) & 7) + 1) * 4, volumeR = ((cntL & 7) + 1) * 4, shift = psgShift[IO16(0x82) & 3];
    struct FifoOut fifo[2];
    int i, k, count;

    // Off only during a reset, while the game has no sound work memory: samples must not ask it for more.
    if (!enabled)
        memset(sFifo, 0, sizeof(sFifo));
    latch_registers();
    wave_levels();
    read_periods();
    read_outputs(fifo);
    for (; frames > 0; frames -= count) {
        count = (APU_RATE - sSeqClock + 511) / 512;
        if (count > frames)
            count = frames;
        memset(mix.l, 0, count * sizeof(int));
        memset(mix.r, 0, count * sizeof(int));
        for (i = 0; i < 4; i++) {
            mix.left = (cntL >> (12 + i)) & 1 ? -1 : 0;
            mix.right = (cntL >> (8 + i)) & 1 ? -1 : 0;
            if (i < 2)
                add_square(&mix, &sSq[i], duty[i], count);
            else if (i == 2)
                add_wave(&mix, count);
            else
                add_noise(&mix, count);
        }
        sSeqClock += count * 512;
        if (sSeqClock >= APU_RATE) {
            sSeqClock -= APU_RATE;
            sequencer_step();
        }
        for (k = 0; k < count; k++) {
            // Full scale: 4 channels * 15 * OVERSAMPLE * 8 -> about a quarter of the output range at 100 %.
            int l = (mix.l[k] * volumeL) >> shift, r = (mix.r[k] * volumeR) >> shift;
            for (i = 0; i < 2; i++) {
                int s;
                fifo_step(i);
                s = sFifo[i].sample * fifo[i].gain;
                l += s & fifo[i].left;
                r += s & fifo[i].right;
            }
            if (sFifoIrq) { // from the next sample on
                sFifoIrq = false;
                read_outputs(fifo);
                shift = psgShift[IO16(0x82) & 3];
            }
            if (!enabled)
                l = r = 0;
            l = l * 5 / 4;
            r = r * 5 / 4;
            *out++ = l > 32767 ? 32767 : l < -32768 ? -32768 : l;
            *out++ = r > 32767 ? 32767 : r < -32768 ? -32768 : r;
        }
    }
    IO16(0x84) = (IO16(0x84) & 0x80) | sSq[0].on | sSq[1].on << 1 | sWave.on << 2 | sNoise.on << 3;
}
