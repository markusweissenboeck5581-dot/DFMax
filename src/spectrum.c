/* SPDX-License-Identifier: LicenseRef-AllRightsReserved-NonCommercial */
#include "spectrum.h"
#include "pico.h"
#include <math.h>
#include <stdatomic.h>
#include <string.h>

/* One contiguous DAC-rate snapshot. Extra samples cover the FIR transients
 * of the decimators. No audio buffer is borrowed or modified. */
#define MAX_DECIM 8u
#define CAPACITY ((SPECTRUM_N + 64u) * MAX_DECIM)
#define FRAME_US 66667u
#define TAU 6.2831853071795864769f
enum { STOPPED, FILLING, READY };
static _Atomic unsigned state;
static bool enabled;
static unsigned factor, needed, filled, fft_size;
static uint32_t rate;
static int32_t samples[2][CAPACITY];
static uint64_t next_us, last_us, hold_until[SPECTRUM_BANDS];
static spectrum_levels_t levels;
static unsigned edge[SPECTRUM_BANDS+1u];

typedef struct { float re, im; } pair_t;
#define MAX_FFT (2u * SPECTRUM_N)
static pair_t work[MAX_FFT], twiddle[MAX_FFT/2u];
static bool tables_ready;

/* The IRQ is the only writer during FILLING. READY hands ownership to
 * the foreground. Late frames skip capture instead of delaying audio. */
void __not_in_flash_func(spectrum_capture)(const int32_t *l, const int32_t *r, uint32_t n) {
    if (atomic_load_explicit(&state, memory_order_acquire) != FILLING) return;
    unsigned pos = filled;
    if (n > needed - pos) n = needed - pos;
    /* Volatile stores prevent loop-to-memcpy/memset calls into flash. */
    volatile int32_t *dl = samples[0] + pos, *dr = samples[1] + pos;
    if (l && r) {
        for (unsigned i = 0; i < n; ++i) {
            dl[i] = l[i];
            dr[i] = r[i];
        }
    } else {
        for (unsigned i = 0; i < n; ++i) dl[i] = dr[i] = 0;
    }
    filled = pos + n;
    if (filled == needed) atomic_store_explicit(&state, READY, memory_order_release);
}

static void arm(void) {
    filled = 0;
    if (enabled && rate) atomic_store_explicit(&state, FILLING, memory_order_release);
}

static void reset_levels(void) {
    next_us = last_us = 0;
    memset(hold_until, 0, sizeof(hold_until));
    for (unsigned i = 0; i < SPECTRUM_BANDS; ++i)
        levels.db[i] = levels.peak[i] = SPECTRUM_FLOOR_DB;
    levels.rms[0] = levels.rms[1] = SPECTRUM_FLOOR_DB;
}

void spectrum_configure(uint32_t input_hz, unsigned osr) {
    atomic_store_explicit(&state, STOPPED, memory_order_release);
    const bool valid_rate = input_hz == 44100u || input_hz == 48000u ||
                            input_hz == 88200u || input_hz == 96000u ||
                            input_hz == 176400u || input_hz == 192000u;
    rate = valid_rate && (osr == 1 || osr == 2 || osr == 4 || osr == 8) &&
           input_hz * osr <= 384000u ? input_hz : 0;
    /* Retain 2x when available so the decimator transition is above
     * input Nyquist. Double the transform length to keep the same bins. */
    factor = osr > 1 ? osr/2 : 1;
    fft_size = osr > 1 ? MAX_FFT : SPECTRUM_N;
    needed = rate ? osr * (SPECTRUM_N + 64u) : 0;
    levels.nyquist_hz = rate/2;
    memset(levels.tick_band, 0, sizeof levels.tick_band);
    reset_levels();
    arm();
}

void spectrum_enable(bool on) {
    if (on == enabled) return;
    atomic_store_explicit(&state, STOPPED, memory_order_release);
    enabled = on;
    reset_levels();
    arm();
}

/* Symmetric half-band FIRs. Blackman-windowed sinc, odd taps zero
 * except the 0.5 centre, side sums normalized to 0.25 each. The wider
 * transition is sufficient above 96 kHz. Never fold shaped HF noise
 * straight into the displayed audio band by just skipping samples. */
static const float early[8] = {
    2.945012668e-19f, 4.103266766e-4f, -2.230306205e-3f, 7.100922993e-3f,
    -1.791719660e-2f, 4.010778965e-2f, -9.010775783e-2f, 3.126362213e-1f,
};
static const float final_stage[24] = {
    9.398804392e-20f, 1.145059900e-5f, -4.883865831e-5f, 1.187098241e-4f,
    -2.305359940e-4f, 3.969920458e-4f, -6.341697311e-4f, 9.617598546e-4f,
    -1.403259536e-3f, 1.986297445e-3f, -2.743223731e-3f, 3.712197174e-3f,
    -4.939148345e-3f, 6.481262919e-3f, -8.413141048e-3f, 1.083783907e-2f,
    -1.390731002e-2f, 1.786227130e-2f, -2.311606588e-2f, 3.045071201e-2f,
    -4.154917160e-2f, 6.080474585e-2f, -1.043667099e-1f, 3.177273364e-1f,
};

static unsigned halve(int32_t *a, unsigned count, const float *c, unsigned pairs) {
    const unsigned mid = 2u*pairs - 1u;
    const unsigned out = (count - 2u*mid + 1u) / 2u;
    for (unsigned i = 0; i < out; ++i) {
        const int32_t *p = a + 2u*i;
        float sum = 0.5f * p[mid];
        for (unsigned j = 0; j < pairs; ++j)
            sum += c[j] * (float)(p[2u*j] + p[2u*mid-2u*j]);
        a[i] = (int32_t)roundf(sum);
    }
    return out;
}

static void init_tables(void) {
    if (tables_ready) return;
    for (unsigned i = 0; i < MAX_FFT/2u; ++i) {
        float t = TAU * i / MAX_FFT;
        twiddle[i] = (pair_t){cosf(t), -sinf(t)};
    }
    tables_ready = true;
}

static void band_edges(void) {
    /* Log-spaced edges, with at least one real bin in each bass band. */
    edge[0] = 1;
    for (unsigned b = 1; b < SPECTRUM_BANDS; ++b) {
        float hz = 20.0f * powf(levels.nyquist_hz / 20.0f, (float)b/SPECTRUM_BANDS);
        unsigned k = (unsigned)ceilf(hz * SPECTRUM_N / rate);
        edge[b] = k > edge[b-1] ? k : edge[b-1]+1u;
    }
    edge[SPECTRUM_BANDS] = SPECTRUM_N/2u + 1u; /* include Fs/2 */
    for (unsigned i = 0, hz = 100; i < 3; ++i, hz *= 10) {
        unsigned k = (hz*SPECTRUM_N + rate/2u)/rate;
        unsigned b = 0;
        while (b+1u < SPECTRUM_BANDS && edge[b+1u] <= k) ++b;
        levels.tick_band[i] = b;
    }
}

/* Radix-2 FFT of L+iR. Summing the powers of bins k and N-k
 * cancels cross terms, including for opposite-polarity channels. */
static void fft(void) {
    for (unsigned width = 2; width <= fft_size; width *= 2) {
        unsigned half = width/2, step = MAX_FFT/width;
        for (unsigned base = 0; base < fft_size; base += width) {
            for (unsigned j = 0; j < half; ++j) {
                pair_t a = work[base+j], b = work[base+j+half], w = twiddle[j*step];
                float re = w.re*b.re - w.im*b.im, im = w.im*b.re + w.re*b.im;
                work[base+j] = (pair_t){a.re+re, a.im+im};
                work[base+j+half] = (pair_t){a.re-re, a.im-im};
            }
        }
    }
}

static float db(float power) {
    if (power <= 1e-8f) return SPECTRUM_FLOOR_DB;
    return power >= 1.0f ? 0.0f : 10.0f*log10f(power);
}

static float power(pair_t z) { return z.re*z.re + z.im*z.im; }

bool spectrum_poll(uint64_t now_us) {
    if (!enabled || now_us < next_us ||
        atomic_load_explicit(&state, memory_order_acquire) != READY) return false;
    next_us = now_us + FRAME_US;
    init_tables();
    if (!last_us) band_edges();
    const float fall = last_us ? 20.0f * (float)(now_us-last_us) / 1e6f : 80.0f;
    last_us = now_us;
    for (unsigned ch = 0; ch < 2; ++ch) {
        unsigned count = needed;
        for (unsigned d = factor; d > 1; d /= 2)
            count = halve(samples[ch], count, d == 2 ? final_stage : early, d == 2 ? 24 : 8);
    }

    /* Signed 24-bit DAC samples, post volume, dither and noise shaping. */
    float mean[2] = {0}, squares[2] = {0};
    for (unsigned ch = 0; ch < 2; ++ch) {
        for (unsigned i = 0; i < fft_size; ++i) {
            float x = samples[ch][i] * (1.0f / 8388608.0f);
            mean[ch] += x;
            squares[ch] += x*x;
        }
        mean[ch] /= fft_size;
        levels.rms[ch] = fmaxf(db(squares[ch]/fft_size), levels.rms[ch]-fall);
    }
    unsigned rev = 0;
    for (unsigned i = 0; i < fft_size; ++i) {
        unsigned t = fft_size == MAX_FFT ? i : 2u*i;
        float cosine = t < MAX_FFT/2u ? twiddle[t].re : -twiddle[t-MAX_FFT/2u].re;
        float hann = 0.5f * (1.0f-cosine);
        work[rev].re = hann * (samples[0][i]*(1.0f/8388608.0f) - mean[0]);
        work[rev].im = hann * (samples[1][i]*(1.0f/8388608.0f) - mean[1]);
        unsigned bit = fft_size/2u;
        while (bit && (rev & bit)) { rev ^= bit; bit >>= 1; }
        rev ^= bit;
    }
    arm();
    fft();
    for (unsigned b = 0; b < SPECTRUM_BANDS; ++b) {
        float p = 0.0f;
        for (unsigned k = edge[b]; k < edge[b+1]; ++k) {
            /* At 1x the Nyquist bin is its own conjugate partner. */
            float pair = (k == fft_size/2u) ? 0.5f * power(work[k])
                : power(work[k]) + power(work[fft_size-k]);
            p = fmaxf(p, pair);
        }
        /* Peak bin with Hann coherent gain and stereo mean power. */
        float v = db(p * (4.0f / (fft_size*fft_size)));
        levels.db[b] = fmaxf(v, levels.db[b]-fall);
        if (v >= levels.peak[b]) {
            levels.peak[b] = v;
            hold_until[b] = now_us + 500000u;
        } else if (now_us > hold_until[b]) {
            levels.peak[b] = fmaxf(levels.db[b], levels.peak[b]-fall);
        }
    }
    return true;
}

const spectrum_levels_t *spectrum_levels(void) { return &levels; }
