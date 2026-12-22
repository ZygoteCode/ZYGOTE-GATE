#pragma once

#include "DSP/Core/DelayLine.h"
#include "DSP/Core/OnePole.h"
#include "DSP/SignalAnalysis/SignalAnalysis.h"

#include <array>
#include <limits>

namespace zygote::dsp
{
/** Windowed minimum of a level sequence decimated to 10 ms blocks (block minimum first, then a
    running minimum over the window; implemented as a running maximum of negated values). */
class WindowedMinimum
{
public:
    void prepare (double fs, double maxWindowS)
    {
        decimation = std::max (1, (int) std::lround (0.010 * fs));
        maxBlocks = std::max (2, (int) std::lround (maxWindowS / 0.010));
        runningMax.prepare (maxBlocks);
        reset();
    }

    void setWindow (double windowS) noexcept { runningMax.setWindow (std::clamp ((int) std::lround (windowS / 0.010), 1, maxBlocks)); }

    void reset (double initialDb = 0.0) noexcept
    {
        runningMax.reset();
        current = initialDb;
        blockMin = std::numeric_limits<double>::max();
        count = 0;
        first = true;
    }

    /** Returns true when a new block value entered the window. */
    bool push (double levelDb) noexcept
    {
        blockMin = std::min (blockMin, levelDb);
        if (++count < decimation)
            return false;
        current = -runningMax.process (-blockMin);
        blockMin = std::numeric_limits<double>::max();
        count = 0;
        first = false;
        return true;
    }

    [[nodiscard]] double value() const noexcept { return current; }
    [[nodiscard]] bool hasValue() const noexcept { return ! first; }

private:
    SlidingMax runningMax;
    int decimation = 480, maxBlocks = 300, count = 0;
    double current = 0.0, blockMin = 0.0;
    bool first = true;
};

/** B. Signal State Memory (docs/DSP_MATHEMATICS.md section 5): the shared, multi-timescale state
    every engine reads. Updated once per sample from the shared analysis features.

      floor F     Dynamic Floor Management estimate (6.3): windowed minimum of L_st over W seconds
                  plus a bias correction, followed with limited rise/fall rates; the rise is frozen
                  in proportion to activity evidence, and F never comes closer than D_A dB to the
                  median active level. Modes: Auto, Hold (frozen), Manual (user value).
      bandFloor   the same windowed minimum per analysis band (no slew): "local spectral" reference
      active      voice/signal activity with hysteresis (on: L_st > F + 9 dB, off after 200 ms
                  below F + 6 dB, ITU-T P.56-style hangover)
      activeLevel median of L_st while active (quantile tracker, 10 ms updates)
      evidence    activity evidence in [0, 1], the larger of
                    modulated  S(L_st - F; 6, 12) x S(mod; 1, 2.5)  (speech, rhythmic music)
                    tonal      S(L_st - F; 6, 12) x S(h; 0.35, 0.5) x (1 - S(T_stat; 1.5, 3 s))
                  where h is the harmonicity (4.4: noise <= 0.27, chords >= 0.5, voices and solo
                  instruments 0.8-0.99, measured) and T_stat the time the level has stayed
                  stationary (2 s standard deviation of the 10 ms level below 1 dB). Sustained
                  singing and legato music (little syllabic modulation, clearly tonal, changing)
                  freeze the rise; a new steady noise source is acquired, and so is a steady hum or
                  buzz once it has been stationary for a few seconds. The program level A is learned
                  from modulated activity or from tonal activity that is still changing (T_stat <
                  0.5 s), so a steady hum never becomes 'program'.
      tail        tail confidence in [0, 1]: decaying (slope < -decayMin) and above the floor,
                  S(L_st - F; 3, 9); smoothed 20 ms
      confidence  of the floor estimate: S(near-floor time fraction over ~3 s; 0.03, 0.15) x S(A - F; 8, 20)
      onsetRate   leaky count of onsets (tau 1 s), events per second */
class SignalMemory
{
public:
    // The windowed minimum of a fluctuating level reads low by about k x sigma, where sigma is the
    // standard deviation of the short-term level in pauses (minimum-statistics bias); measured and
    // calibrated in Analysis/Reports/M12_REPORT.md.
    static constexpr double kBiasPerSigma = 2.5;
    static constexpr double kMinFloorDb = -110.0;

    struct Settings
    {
        double windowS = 3.0;
        double riseDbPerS = 4.0;
        double fallDbPerS = 20.0;
        double belowActiveDb = 15.0;
        double decayMinDbPerS = 12.0;
        FloorMode mode = FloorMode::Auto;
        double manualFloorDb = -70.0;
    };

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        dt = 1.0 / fs;
        window.prepare (fs, 6.0);
        for (auto& b : bandWindows)
            b.prepare (fs, 6.0);
        hangoverSamples = (long) std::lround (0.200 * fs);
        ltDecimation = std::max (1, (int) std::lround (0.010 * fs));
        acquisitionSamples = (long) std::lround (1.0 * fs);
        startupSamples = (long) std::lround (0.050 * fs);
        settleSamples = (long) std::lround (0.300 * fs);
        aStat = onePoleCoefficient (2.0, fs);
        aTail = onePoleCoefficient (0.020, fs);
        aNear = onePoleCoefficient (3.0, fs);
        aOnset = onePoleCoefficient (1.0, fs);
        reset();
    }

    void reset() noexcept
    {
        window.reset (-90.0);
        for (auto& b : bandWindows)
            b.reset (-90.0);
        floorDb = -90.0;
        bandFloorDb = { -90.0, -90.0, -90.0 };
        active = false;
        hang = 0;
        activeLevelDb = -40.0;
        activeSeen = false;
        evidenceValue = 0.0;
        tailValue = 0.0;
        nearFraction = 0.0;
        onsetAcc = 0.0;
        prevOnset = false;
        samples = 0;
        activeRun = inactiveRun = 0;
        blocksSinceProgram = 0;
        programSeconds = 0.0;
        tonalSeconds = 0.0;
        pauseMean = -90.0;
        pauseSquare = 8100.0;
        pauseSeen = false;
        biasDb = 0.5;
        appliedWindowS = -1.0;
        ltRing.fill (0.0);
        ltPos = ltCount = ltFilled = 0;
        ltAcc = ltSum = ltSquare = 0.0;
        ltSigma = 0.0;
        stationarySeconds = 0.0;
    }

    void process (const SharedAnalysis::Features& f, const Settings& s) noexcept
    {
        ++samples;
        const double lst = f.shortTermDb;

        // --- activity with hysteresis and hangover ---------------------------------------------
        if (lst > floorDb + 9.0 && lst > -80.0)
        {
            active = true;
            hang = hangoverSamples;
        }
        else if (lst < floorDb + 6.0)
        {
            if (hang > 0)
                --hang;
            else
                active = false;
        }
        else if (active)
        {
            hang = hangoverSamples;
        }
        activeRun = active ? activeRun + 1 : 0;
        inactiveRun = active ? 0 : inactiveRun + 1;

        // Level fluctuation inside pauses (>= 300 ms into a pause): drives the bias correction.
        if (! active && inactiveRun > settleSamples && lst > kMinFloorDb)
        {
            if (! pauseSeen)
            {
                pauseMean = lst; // start from the first pause value: no start-up transient in the variance
                pauseSquare = lst * lst;
                pauseSeen = true;
            }
            pauseMean = lst + aStat * (pauseMean - lst);
            pauseSquare = lst * lst + aStat * (pauseSquare - lst * lst);
            // the bias changes only with the pause statistics (0.5 dB until a pause is seen)
            const double sigma = std::sqrt (std::max (0.0, pauseSquare - pauseMean * pauseMean));
            biasDb = std::clamp (kBiasPerSigma * sigma, 0.5, 4.0);
        }

        // Long-term stationarity: standard deviation of the 10 ms mean level over 2 s, and how long
        // it has stayed below 1 dB (hysteresis 1 / 1.5 dB).
        ltAcc += lst;
        if (++ltCount >= ltDecimation)
        {
            const double m = ltAcc / ltCount;
            ltAcc = 0.0;
            ltCount = 0;
            const double old = ltRing[(std::size_t) ltPos];
            ltRing[(std::size_t) ltPos] = m;
            ltPos = (ltPos + 1) % kLtBlocks;
            if (ltFilled < kLtBlocks)
            {
                ++ltFilled;
                ltSum += m;
                ltSquare += m * m;
            }
            else
            {
                ltSum += m - old;
                ltSquare += m * m - old * old;
            }
            if (ltPos == 0) // exact recomputation once per cycle: no drift of the running sums
            {
                ltSum = ltSquare = 0.0;
                for (double v : ltRing)
                {
                    ltSum += v;
                    ltSquare += v * v;
                }
            }
            const double mean = ltSum / ltFilled;
            ltSigma = std::sqrt (std::max (0.0, ltSquare / ltFilled - mean * mean));
            if (ltSigma < 1.0)
                stationarySeconds += 0.010;
            else if (ltSigma > 1.5)
                stationarySeconds = 0.0;
        }

        // Activity evidence: clearly above the floor AND modulated like speech, or tonal and
        // changing like singing or music. A steady signal (new noise source, and after a few
        // seconds also a steady hum) does not freeze the floor, so it is acquired.
        const bool modulated = f.modulationDb > 1.5;
        const double above = smoothstep (lst - floorDb, 6.0, 12.0);
        const double tonalEvidence = above * smoothstep (f.harmonicity, 0.35, 0.5) * (1.0 - smoothstep (stationarySeconds, 1.5, 3.0));
        const bool tonal = f.harmonicity > 0.42 && stationarySeconds < 0.5; // tonal AND changing
        evidenceValue = std::max (above * smoothstep (f.modulationDb, 1.0, 2.5), tonalEvidence);

        // --- Dynamic Floor Management -----------------------------------------------------------
        // Acquisition (first second): short window and fast rates; the first 50 ms (start-up of
        // the 20 ms level smoother from silence) never enter the window.
        const bool acquiring = samples < acquisitionSamples;
        const double windowS = acquiring ? 0.4 : s.windowS;
        if (windowS != appliedWindowS)
        {
            appliedWindowS = windowS;
            window.setWindow (windowS);
            for (auto& b : bandWindows)
                b.setWindow (windowS);
        }
        bool block = false;
        if (samples > startupSamples)
        {
            block = window.push (std::max (lst, kMinFloorDb));
            for (int b = 0; b < 3; ++b)
                if (bandWindows[(std::size_t) b].push (std::max (f.bandDb[(std::size_t) b], kMinFloorDb)))
                    bandFloorDb[(std::size_t) b] = bandWindows[(std::size_t) b].value() + biasDb;
        }

        if (block)
        {
            // Program confidence: seconds of modulated activity clearly above the floor, leaky
            // (tau 5 s). The program level only caps the floor after >= 1 s of such evidence.
            programSeconds *= 0.998; // 10 ms blocks: tau = 5 s
            tonalSeconds *= 0.998;
            const bool clear = active && ! acquiring && lst > floorDb + 12.0;
            const bool modulatedLike = clear && modulated, tonalLike = clear && tonal;
            if (modulatedLike)
                programSeconds += 0.010;
            if (tonalLike)
                tonalSeconds += 0.010;
            // Tonal-only evidence needs 3 s: the onset step of a steady hum keeps the 2 s level
            // deviation high for 2 s and must not teach the hum as program.
            if ((modulatedLike && programSeconds > 1.0) || (tonalLike && tonalSeconds > 3.0))
            {
                // Median of the program level (quantile tracker, 0.25 dB steps every 10 ms); only
                // modulated activity clearly above the floor counts, never the start-up phase, so
                // stationary noise cannot become "program" and cap the floor estimate.
                if (! activeSeen)
                {
                    activeLevelDb = lst;
                    activeSeen = true;
                }
                activeLevelDb += (lst > activeLevelDb) ? 0.25 : -0.25;
                blocksSinceProgram = 0;
            }
            else if (++blocksSinceProgram > 1000)
            {
                activeSeen = false; // no program for 10 s: the cap would be stale
            }
        }

        switch (s.mode)
        {
            case FloorMode::Manual:
                floorDb = std::clamp (s.manualFloorDb, kMinFloorDb, 0.0);
                break;
            case FloorMode::Hold:
                break;
            case FloorMode::Auto:
            {
                if (window.hasValue())
                {
                    double target = window.value() + biasDb;
                    if (activeSeen)
                        target = std::min (target, activeLevelDb - s.belowActiveDb);
                    const double boost = acquiring ? 10.0 : 1.0;
                    const double up = boost * s.riseDbPerS * dt * (1.0 - evidenceValue);
                    const double down = boost * s.fallDbPerS * dt;
                    floorDb += std::clamp (target - floorDb, -down, up);
                }
                floorDb = std::clamp (floorDb, kMinFloorDb, -10.0);
                break;
            }
            case FloorMode::Count:
                break;
        }

        // --- tail confidence, floor confidence, onsets ------------------------------------------
        const bool decaying = f.decayDbPerS < -s.decayMinDbPerS;
        const double tailNow = decaying ? smoothstep (lst - floorDb, 3.0, 9.0) : 0.0;
        tailValue = tailNow + aTail * (tailValue - tailNow);

        const double near = (lst < floorDb + 3.0) ? 1.0 : 0.0;
        nearFraction = near + aNear * (nearFraction - near);

        const bool onset = f.onsetDb > 9.0 && lst > floorDb + 12.0;
        onsetAcc = onsetAcc * aOnset + ((onset && ! prevOnset) ? 1.0 : 0.0);
        prevOnset = onset;
    }

    [[nodiscard]] double floor() const noexcept { return floorDb; }
    [[nodiscard]] double bandFloor (int b) const noexcept { return bandFloorDb[(std::size_t) b]; }
    [[nodiscard]] bool isActive() const noexcept { return active; }
    [[nodiscard]] double activeLevel() const noexcept { return activeLevelDb; }
    [[nodiscard]] double evidence() const noexcept { return evidenceValue; }
    [[nodiscard]] double tail() const noexcept { return tailValue; }
    [[nodiscard]] double confidence() const noexcept
    {
        return smoothstep (nearFraction, 0.03, 0.15) * smoothstep (activeLevelDb - floorDb, 8.0, 20.0);
    }
    [[nodiscard]] double onsetRate() const noexcept { return onsetAcc * (1.0 - aOnset) * fs; }
    /** True while the floor estimate is still being acquired: the first 3 s, or until a pause has
        been observed while the confidence is still near 0 (the user interface shows "learning"). */
    [[nodiscard]] bool isLearning() const noexcept { return samples < (long) (3.0 * fs) || (! pauseSeen && confidence() < 0.05); }
    [[nodiscard]] double activeSeconds() const noexcept { return (double) activeRun / fs; }
    /** Seconds the level has been stationary (2 s standard deviation below 1 dB). */
    [[nodiscard]] double stationaryTime() const noexcept { return stationarySeconds; }
    [[nodiscard]] double inactiveSeconds() const noexcept { return (double) inactiveRun / fs; }

    /** Largest excess of a band over its own floor (dB): the "local spectral" signal-to-floor cue. */
    [[nodiscard]] double bandSnrDb (const SharedAnalysis::Features& f) const noexcept
    {
        double m = -120.0;
        for (int b = 0; b < 3; ++b)
            m = std::max (m, f.bandDb[(std::size_t) b] - bandFloorDb[(std::size_t) b]);
        return m;
    }

private:
    double fs = 48000.0, dt = 1.0 / 48000.0;
    WindowedMinimum window;
    std::array<WindowedMinimum, 3> bandWindows;
    double floorDb = -90.0;
    std::array<double, 3> bandFloorDb { -90.0, -90.0, -90.0 };
    bool active = false, activeSeen = false, prevOnset = false;
    long hang = 0, hangoverSamples = 0, acquisitionSamples = 0, startupSamples = 0, samples = 0, activeRun = 0, inactiveRun = 0;
    double activeLevelDb = -40.0, evidenceValue = 0.0, tailValue = 0.0, nearFraction = 0.0, onsetAcc = 0.0;
    long blocksSinceProgram = 0, settleSamples = 0;
    double programSeconds = 0.0, tonalSeconds = 0.0, pauseMean = -90.0, pauseSquare = 8100.0, biasDb = 0.5, aStat = 0.0;
    bool pauseSeen = false;
    double appliedWindowS = -1.0;
    // long-term stationarity (2 s of 10 ms block means)
    static constexpr int kLtBlocks = 200;
    std::array<double, kLtBlocks> ltRing {};
    int ltPos = 0, ltCount = 0, ltFilled = 0, ltDecimation = 480;
    double ltAcc = 0.0, ltSum = 0.0, ltSquare = 0.0, ltSigma = 0.0, stationarySeconds = 0.0;
    double aTail = 0.0, aNear = 0.0, aOnset = 0.0;
};

} // namespace zygote::dsp
