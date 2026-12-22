#pragma once

#include "DSP/Core/DelayLine.h"
#include "DSP/Core/OnePole.h"
#include "DSP/Filters/Polyphase.h"
#include "DSP/Filters/Svf.h"

#include <array>
#include <vector>

namespace zygote::dsp
{
/** A. Signal Analysis Engine (docs/DSP_MATHEMATICS.md section 4).

    Per-channel level detectors (4.1). All levels are in dBFS on the AES17 scale: a full-scale sine
    reads 0 dB on every detector, so thresholds mean the same thing in Peak, RMS and Hybrid modes
    for steady tones.
      peak fast  e = max(|s|, a_f e)      instantaneous attack, release tau_f (opening decisions)
      peak slow  e = max(|s|, a_s e)      release tau_s >= tau_f (Hybrid closing: rides through the
                                          valleys of low-frequency waveforms and tremolo)
      rms        e = 2 s^2 + a_r (e - 2 s^2)   mean square, AES17 scaling (factor 2) */
class LevelDetector
{
public:
    void setTimes (double peakFastReleaseS, double peakSlowReleaseS, double rmsS, double fs) noexcept
    {
        aFast = onePoleCoefficient (peakFastReleaseS, fs);
        aSlow = onePoleCoefficient (peakSlowReleaseS, fs);
        aRms  = onePoleCoefficient (rmsS, fs);
    }

    void reset() noexcept { pkFast = pkSlow = ms = 0.0; }

    void process (double s) noexcept
    {
        const double a = std::abs (s);
        pkFast = std::max (a, aFast * pkFast);
        pkSlow = std::max (a, aSlow * pkSlow);
        const double p = 2.0 * s * s;
        ms = p + aRms * (ms - p);
    }

    [[nodiscard]] double peakFastDb() const noexcept { return amplitudeToDb (pkFast); }
    [[nodiscard]] double peakSlowDb() const noexcept { return amplitudeToDb (pkSlow); }
    [[nodiscard]] double rmsDb() const noexcept { return powerToDb (ms); }
    // linear values (the dB conversions are monotonic: the largest dB value of several detectors is
    // the conversion of their largest linear value, computed with one logarithm)
    [[nodiscard]] double peakFast() const noexcept { return pkFast; }
    [[nodiscard]] double peakSlow() const noexcept { return pkSlow; }
    [[nodiscard]] double meanSquare() const noexcept { return ms; }

private:
    double aFast = 0.0, aSlow = 0.0, aRms = 0.0;
    double pkFast = 0.0, pkSlow = 0.0, ms = 0.0;
};

/** Shared (linked) features computed once per sample on the detection signal (4.2):
      L_st      short-term level, 20 ms mean square (floor tracking, activity)
      onset     L(2 ms) - L(30 ms): positive slope of the envelope (transients)
      decay     slope of L_st over 20 ms, dB/s, smoothed 10 ms (word endings, tails)
      modulation mean |L_st - L_100ms| over 250 ms, dB (syllabic modulation vs stationary noise)
      bands     L_LF (< 250 Hz), L_MID (~400-2500 Hz), L_HF (> 4 kHz), 20 ms mean square
      hfOnset   L_HF(2 ms) - L_HF(30 ms): onsets of high-frequency energy (fricatives, plosive bursts)
      tilt      L_HF - L_MID: spectral balance; voiced speech about -20 to -35 dB (steep formant
                roll-off), breaths about -12 to -3 dB (broadband noise), fricatives >= 0 dB
      harmonicity  h in [0, 1] (4.4): largest normalised autocorrelation of the mid band over the
                lags of 80-800 Hz, on a ~6 kHz boxcar-decimated copy, 25 ms window, every 10 ms,
                smoothed 50 ms. Sung or played tones and voiced speech read 0.6-0.95, broadband
                noise below 0.2: the floor tracker uses it to tell sustained tonal program from a
                new stationary noise source.
      voicing   the same autocorrelation smoothed 15 ms instead of 50 ms: follows the voicing of
                syllables (Voice Focus, 4.5).
    Cost: 3 SVFs and ~12 one-poles per sample, plus ~70 short dot products every 10 ms. No FFT. */
class SharedAnalysis
{
public:
    struct Features
    {
        double shortTermDb, onsetDb, decayDbPerS, modulationDb;
        std::array<double, 3> bandDb;
        double hfOnsetDb, tiltDb;
        double harmonicity;
        double voicing;
    };

    /** The band levels, the HF onset and the tilt are converted to dB every kSpectralInterval
        samples (their powers are smoothed every sample; the slowest relevant change, the 2 ms HF
        onset, is far longer than the interval). Cuts 5 logarithms per sample. */
    static constexpr int kSpectralInterval = 8;

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        aSt = onePoleCoefficient (0.020, fs);
        aFast = onePoleCoefficient (0.002, fs);
        aSlow = onePoleCoefficient (0.030, fs);
        aSlope = onePoleCoefficient (0.010, fs);
        aSlow100 = onePoleCoefficient (0.100, fs);
        aMod = onePoleCoefficient (0.250, fs);
        warmupSamples = (long) std::lround (0.100 * fs);
        slopeDelay = std::max (1, (int) std::lround (0.020 * fs));
        levelHistory.prepare (slopeDelay);
        lf.setParameters (250.0, 0.7071067811865476, fs);
        mid.setParameters (1000.0, 0.5, fs);
        hf.setParameters (4000.0, 0.7071067811865476, fs);
        // harmonicity: decimate to ~6 kHz, 25 ms window (a multiple of 8 for the SIMD dot), lags
        // of 80-800 Hz
        decim = std::max (1, (int) std::lround (fs / 6000.0));
        const double rate = fs / decim;
        acWindow = ((int) std::lround (0.025 * rate) + 7) & ~7;
        lagMin = std::max (2, (int) std::floor (rate / 800.0));
        lagMax = std::max (lagMin + 1, (int) std::ceil (rate / 80.0));
        acLength = acWindow + lagMax + 8;
        acHistory.assign ((std::size_t) (2 * acLength), 0.0f);
        acEvery = std::max (1, (int) std::lround (0.010 * rate));
        aHarm = onePoleCoefficient (0.050, rate / acEvery); // 50 ms at the update rate (~100 Hz)
        aVoicing = onePoleCoefficient (0.015, rate / acEvery);
        reset();
    }

    void reset() noexcept
    {
        st = fast = slow = 0.0;
        slope = 0.0;
        level100 = -120.0;
        modulation = 0.0;
        samples = 0;
        bands = { 0.0, 0.0, 0.0 };
        hfFast = hfSlow = 0.0;
        spectralCounter = kSpectralInterval - 1; // first sample computes the dB values
        std::fill (acHistory.begin(), acHistory.end(), 0.0f);
        acPos = 0;
        decimAcc = 0.0;
        decimCount = acCount = 0;
        harmonicity = 0.0;
        f.harmonicity = 0.0;
        voicing = 0.0;
        f.voicing = 0.0;
        f.bandDb = { -120.0, -120.0, -120.0 };
        f.hfOnsetDb = 0.0;
        f.tiltDb = 0.0;
        levelHistory.reset();
        lf.reset();
        mid.reset();
        hf.reset();
        for (int i = 0; i <= slopeDelay; ++i)
            levelHistory.push (-120.0);
    }

    /** power: linked detection power (AES17 scale, i.e. 2 s^2); mono: mid signal for the bands. */
    const Features& process (double power, double mono) noexcept
    {
        st = power + aSt * (st - power);
        fast = power + aFast * (fast - power);
        slow = power + aSlow * (slow - power);
        f.shortTermDb = powerToDb (st);
        f.onsetDb = 10.0 * std::log10 (std::max (fast, kMinPower) / std::max (slow, kMinPower)); // = L(2 ms) - L(30 ms)

        levelHistory.push (f.shortTermDb);
        const double rawSlope = (f.shortTermDb - levelHistory.read (slopeDelay)) / (slopeDelay / fs);
        slope = rawSlope + aSlope * (slope - rawSlope);
        f.decayDbPerS = slope;

        // Modulation depth: mean |L_st - L_100ms| over 250 ms. Syllabic modulation (about 2-8 Hz)
        // keeps it high; stationary noise keeps it near 0; a level step raises it only briefly.
        // During the first 100 ms (start-up of the 20 ms smoother) the reference tracks exactly.
        if (++samples <= warmupSamples)
        {
            level100 = f.shortTermDb;
            modulation = 0.0;
        }
        else
        {
            level100 = f.shortTermDb + aSlow100 * (level100 - f.shortTermDb);
            const double dev = std::abs (f.shortTermDb - level100);
            modulation = dev + aMod * (modulation - dev);
        }
        f.modulationDb = modulation;

        const double b0 = lf.process (mono).lp;
        const double b1 = mid.process (mono).bpNormalised;
        const double b2 = hf.process (mono).hp;
        const double in[3] = { 2.0 * b0 * b0, 2.0 * b1 * b1, 2.0 * b2 * b2 };
        for (int b = 0; b < 3; ++b)
            bands[(std::size_t) b] = in[b] + aSt * (bands[(std::size_t) b] - in[b]);
        hfFast = in[2] + aFast * (hfFast - in[2]);
        hfSlow = in[2] + aSlow * (hfSlow - in[2]);
        // harmonicity of the mid band (boxcar decimation, autocorrelation every ~10 ms)
        decimAcc += b1;
        if (++decimCount >= decim)
        {
            pushDecimated ((float) (decimAcc / decim));
            decimAcc = 0.0;
            decimCount = 0;
            if (++acCount >= acEvery)
            {
                acCount = 0;
                const double raw = updateHarmonicity();
                harmonicity = raw + aHarm * (harmonicity - raw);
                f.harmonicity = clamp01 (harmonicity);
                voicing = raw + aVoicing * (voicing - raw);
                f.voicing = clamp01 (voicing);
            }
        }
        if (++spectralCounter >= kSpectralInterval)
        {
            spectralCounter = 0;
            for (int b = 0; b < 3; ++b)
                f.bandDb[(std::size_t) b] = powerToDb (bands[(std::size_t) b]);
            f.hfOnsetDb = 10.0 * std::log10 (std::max (hfFast, kMinPower) / std::max (hfSlow, kMinPower));
            f.tiltDb = f.bandDb[2] - f.bandDb[1];
        }
        return f;
    }

    [[nodiscard]] const Features& features() const noexcept { return f; }

private:
    void pushDecimated (float v) noexcept
    {
        acPos = (acPos == 0) ? acLength - 1 : acPos - 1;
        acHistory[(std::size_t) acPos] = v;
        acHistory[(std::size_t) (acPos + acLength)] = v; // mirrored: contiguous windows
    }

    /** Largest normalised autocorrelation over the lag range (0 for silence). */
    double updateHarmonicity() noexcept
    {
        const float* x = acHistory.data() + acPos; // x[0] = newest
        const double e0 = PolyphaseInterpolatorF::dot (x, x, acWindow);
        if (e0 < 1.0e-10 * acWindow)
            return 0.0;
        double eLag = PolyphaseInterpolatorF::dot (x + lagMin, x + lagMin, acWindow);
        double best = 0.0;
        for (int lag = lagMin; lag <= lagMax; ++lag)
        {
            const double r = PolyphaseInterpolatorF::dot (x, x + lag, acWindow);
            if (r > 0.0 && eLag > 0.0)
                best = std::max (best, r / std::sqrt (e0 * eLag));
            // slide the energy of the lagged window by one sample
            const double out = x[lag], in = x[lag + acWindow];
            eLag += in * in - out * out;
        }
        return best;
    }

    double fs = 48000.0;
    double aSt = 0.0, aFast = 0.0, aSlow = 0.0, aSlope = 0.0, aSlow100 = 0.0, aMod = 0.0;
    double st = 0.0, fast = 0.0, slow = 0.0, slope = 0.0, level100 = -120.0, modulation = 0.0;
    long samples = 0, warmupSamples = 0;
    std::array<double, 3> bands { 0.0, 0.0, 0.0 };
    double hfFast = 0.0, hfSlow = 0.0;
    int spectralCounter = 0;
    // harmonicity
    std::vector<float> acHistory = std::vector<float> (64, 0.0f);
    int decim = 8, acWindow = 152, lagMin = 7, lagMax = 75, acLength = 235, acEvery = 60;
    int acPos = 0, decimCount = 0, acCount = 0;
    double decimAcc = 0.0, harmonicity = 0.0, aHarm = 0.0, voicing = 0.0, aVoicing = 0.0;
    int slopeDelay = 1;
    DelayLine levelHistory;
    Svf lf, mid, hf;
    Features f {};
};

} // namespace zygote::dsp
