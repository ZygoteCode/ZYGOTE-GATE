#pragma once

#include "DSP/Core/OnePole.h"

namespace zygote::dsp
{
/** C. Gate Engine with Vocal Tail Preservation (docs/DSP_MATHEMATICS.md section 5).

    State machine (one instance per channel, driven by link-blended detector levels):

        CLOSED --(L_open > T_ro)--> OPENING --(gain = 0 dB)--> OPEN --(L_close < T_c)--> HOLD
        HOLD --(L_close >= T_c)--> OPEN;  HOLD --(hold elapsed)--> TAIL if the tail rule holds, else CLOSING
        TAIL --(L_close >= T_c)--> OPEN;  TAIL --(rule fails or tail longer than tailMax)--> CLOSING
        CLOSING --(L_open > T_ro)--> OPENING;  CLOSING --(gain = -R_closed)--> CLOSED

    Thresholds: T_o (open), T_c = T_o - H (close). Gain ramps: opening S-shaped (smoothstep in linear
    amplitude) over the attack time (from the closed gain to unity); closing linear in dB over the
    release time (the release is the time to travel the whole range, independent of where it starts).

    Vocal Tail Preservation (amount P in [0, 1]); every rule reduces to a classic hysteresis gate
    at P = 0:
      tail rule   in HOLD/TAIL the gate stays open while L_close > T_tail and the level is still
                  decaying coherently (slope < -decayMin) or some band is >= 12 dB above its own
                  floor; T_tail = T_c - P max(0, T_c - (F + m_t)). A plateau (noise, room tone)
                  ends the tail, so a low T_tail never holds the gate open on noise.
      adaptive hold  hold_eff = hold + lookahead + P k_g g_med, g_med = median of the recent
                  inter-word gaps (< 0.35 s, bounded to 20-250 ms), learned from this signal: short gaps of the current
                  speaker are bridged instead of chopped.
      re-open window for 'w' after closing starts, the open threshold is lowered to
                  T_ro = max(T_o - P d_ro, F + m_t + 3): weak word-final consonants re-open.
      breath      in CLOSING/CLOSED the closed depth is relieved for breath-like content:
                  R_closed = R_eff (1 - B b), smoothed 20 ms, where the breath cue b (computed by the
                  analysis, section 4.3) needs a noise-like spectral balance (not voiced) clearly above
                  the floor on the RMS scale; noise peaks in pauses and soft voiced sounds get none.
      consonant   an onset of high-frequency energy (consonant cue c > 0.5, section 4.3) refreshes
                  the hold in HOLD/TAIL and re-opens the gate inside the re-open window, so weak
                  word-final fricatives and plosive bursts are not cut.
    Voice Focus (amount V in [0, 1], 0 = level only, the v0.2 gate): the thresholds follow the voice
    evidence v (section 4.5): T_o' = T_o - V R_v v + V U_v (1 - x), where x is the voice context
    (voicing within the last few hundred ms): voiced syllables below the threshold open the gate,
    non-voice events away from voicing need U_v dB more. The tail rule and the consonant rules
    need x >= 0.25 V: a click or a rustle after a phrase neither extends the tail nor the hold.
    Chatter: re-openings less than 100 ms after a closing started are counted with a 1 s leaky
    integrator (events per second); >= 3 means the gate is flapping on a level near the threshold.
    Floor target F_t (optional): R_eff = min(R, max(0, F - F_t)), i.e. noise is attenuated only
    down to the target level and not at all if it is already below it. */
class GateEngine
{
public:
    enum class State : int
    {
        Closed = 0,
        Opening,
        Open,
        Hold,
        Tail,
        Closing
    };

    struct Config
    {
        double thresholdDb = -50.0;
        double hysteresisDb = 6.0;
        double rangeDb = 40.0;
        double attackS = 0.001;
        double holdS = 0.06;
        double releaseS = 0.15;
        double floorTargetDb = -120.0; // <= -119.9: off
        double preservation = 0.5;
        double breath = 0.0;
        double lookaheadS = 0.0;
        // strategy
        double tailMarginDb = 6.0;
        double decayMinDbPerS = 12.0;
        double tailMaxS = 1.2;
        double reopenWindowS = 0.18;
        double reopenDropDb = 6.0;
        double gapHoldFactor = 1.2;
        // Voice Focus
        double voiceFocus = 0.0;
        double voiceReliefDb = 12.0;
        double voiceRaiseDb = 18.0;
        double voiceTailContext = 0.25; // context needed (at full focus) for the tail and consonant rules
    };

    struct Inputs
    {
        double openDb;       // detector level used for opening decisions
        double closeDb;      // detector level used for closing decisions
        double floorDb;      // shared noise-floor estimate
        double decayDbPerS;  // shared envelope slope
        double bandSnrDb;    // largest band excess over its floor
        double breathCue = 0.0;     // 0..1 breath-like content (section 4.3)
        double consonantCue = 0.0;  // 0..1 high-frequency onset (section 4.3)
        double voice = 0.0;         // 0..1 voice evidence (section 4.5)
        double voiceContext = 1.0;  // 0..1 voicing in the recent past
    };

    void prepare (double sampleRate) noexcept
    {
        fs = sampleRate;
        aRange = onePoleCoefficient (0.020, fs);
        aChatter = onePoleCoefficient (1.0, fs);
        reset();
    }

    void reset() noexcept
    {
        state = State::Closed;
        gainDb = -40.0;
        holdLeft = 0;
        holdTotal = 1;
        tailSamples = 0;
        sinceClose = 1 << 30;
        belowSamples = 0;
        gapMedianS = 0.12;
        rClosed = 40.0;
        ramping = false;
        rampStart = 0.0;
        rampPhase = 1.0;
        chatterRate = 0.0;
        initialised = false;
    }

    /** Per-sample update; returns the gate gain in dB (<= 0). */
    double process (const Inputs& in, const Config& c) noexcept
    {
        const double P = clamp01 (c.preservation);
        double tO = c.thresholdDb;
        if (c.voiceFocus > 0.0)
            tO += c.voiceFocus * (c.voiceRaiseDb * (1.0 - clamp01 (in.voiceContext)) - c.voiceReliefDb * clamp01 (in.voice));
        const double tC = tO - std::max (0.0, c.hysteresisDb);
        const double floor = in.floorDb;

        // Effective depth: floor target, then breath relief (smoothed).
        double rEff = std::max (0.0, c.rangeDb);
        if (c.floorTargetDb > -119.9)
            rEff = std::min (rEff, std::max (0.0, floor - c.floorTargetDb));
        const double relief = clamp01 (c.breath) * clamp01 (in.breathCue);
        const double rTarget = rEff * (1.0 - relief);
        if (! initialised)
        {
            rClosed = rTarget;
            gainDb = -rTarget;
            initialised = true;
        }
        rClosed = rTarget + aRange * (rClosed - rTarget);

        const double tTail = tC - P * std::max (0.0, tC - (floor + c.tailMarginDb));
        const bool reopenWindow = P > 0.0 && (state == State::Closing || state == State::Closed)
                                  && sinceClose < (long) (c.reopenWindowS * (0.5 + P) * fs);
        const double tReopen = reopenWindow ? std::max (tO - P * c.reopenDropDb, floor + c.tailMarginDb + 3.0) : tO;

        // With Voice Focus the tail rule and the consonant rules belong to speech: they need voicing
        // in the recent past (a click or a rustle after a phrase neither extends the tail nor
        // refreshes the hold).
        const bool nearVoice = c.voiceFocus <= 0.0 || in.voiceContext >= c.voiceTailContext * c.voiceFocus;
        const bool tailRule = P > 0.0 && in.closeDb > tTail && nearVoice
                              && (in.decayDbPerS < -c.decayMinDbPerS || in.bandSnrDb > 12.0);
        const bool consonant = P > 0.0 && in.consonantCue > 0.5 && nearVoice;
        chatterRate *= aChatter;

        switch (state)
        {
            case State::Closed:
            case State::Closing:
                ++sinceClose;
                if (in.openDb > tReopen || (reopenWindow && consonant))
                {
                    learnGap();
                    if (sinceClose < (long) (0.100 * fs))
                        chatterRate += 1.0; // one event; decays with tau 1 s, so the sum reads events/s
                    state = State::Opening;
                }
                break;
            case State::Opening:
                break; // completes on the gain ramp below
            case State::Open:
                if (in.closeDb < tC)
                    enterHold (c, P);
                break;
            case State::Hold:
                if (in.closeDb >= tC)
                {
                    learnGap();
                    state = State::Open;
                }
                else if (consonant)
                {
                    holdLeft = holdTotal; // a word-final consonant: keep the gate open through it
                }
                else if (--holdLeft <= 0)
                {
                    if (tailRule)
                    {
                        state = State::Tail;
                        tailSamples = 0;
                    }
                    else
                    {
                        startClosing();
                    }
                }
                break;
            case State::Tail:
                if (in.closeDb >= tC)
                {
                    learnGap();
                    state = State::Open;
                }
                else if (consonant)
                {
                    enterHold (c, P);
                }
                else if (! tailRule || ++tailSamples > (long) (c.tailMaxS * fs))
                {
                    startClosing();
                }
                break;
        }
        // Time spent below the close threshold (after the decisions, so a re-opening can learn it).
        belowSamples = (in.closeDb < tC) ? belowSamples + 1 : 0;

        // Gain ramps.
        if (state == State::Opening || state == State::Open || state == State::Hold || state == State::Tail)
        {
            if (gainDb < 0.0)
            {
                // S-shaped opening (smoothstep in linear amplitude): continuous gain AND slope at both
                // ends, so the opening splatters less than a linear or one-pole ramp of the same
                // duration. The attack is the time from the closed depth to unity; an opening that
                // starts from a partly open gain takes proportionally less time.
                const double gFloor = dbToAmplitude (-rClosed);
                if (! ramping)
                {
                    ramping = true;
                    rampStart = std::min (dbToAmplitude (gainDb), 1.0);
                    rampPhase = 0.0;
                }
                const double span = std::max (1.0e-9, 1.0 - rampStart);
                rampPhase += (1.0 - gFloor) / (span * std::max (1.0, c.attackS * fs));
                const double g = rampPhase >= 1.0 ? 1.0 : rampStart + span * smoothstep (rampPhase, 0.0, 1.0);
                gainDb = (g >= 1.0) ? 0.0 : amplitudeToDb (g);
            }
            if (gainDb >= 0.0)
                ramping = false;
            if (state == State::Opening && gainDb >= 0.0)
            {
                state = State::Open;
                if (in.closeDb < tC)
                    enterHold (c, P);
            }
        }
        else
        {
            ramping = false;
            const double slope = std::max (rEff, 1.0) / std::max (1.0, c.releaseS * fs);
            if (gainDb > -rClosed)
                gainDb = std::max (-rClosed, gainDb - slope);
            else
                gainDb = -rClosed; // depth relieved (breath, floor target): follow the smoothed depth
            if (state == State::Closing && gainDb <= -rClosed + 1.0e-9)
                state = State::Closed;
        }
        return gainDb;
    }

    [[nodiscard]] State getState() const noexcept { return state; }
    [[nodiscard]] double getGainDb() const noexcept { return gainDb; }
    [[nodiscard]] bool isPreservingTail() const noexcept { return state == State::Tail; }
    [[nodiscard]] bool isHolding() const noexcept { return state == State::Hold; }
    /** 0..1 progress of the current hold (0 when not holding). */
    [[nodiscard]] double holdProgress() const noexcept
    {
        return state == State::Hold ? 1.0 - (double) holdLeft / (double) std::max (1L, holdTotal) : 0.0;
    }
    [[nodiscard]] double learnedGapSeconds() const noexcept { return gapMedianS; }
    /** Short re-open cycles per second (leaky, tau 1 s); >= 3 indicates chattering. */
    [[nodiscard]] double chatter() const noexcept { return chatterRate; }

private:
    void enterHold (const Config& c, double P) noexcept
    {
        state = State::Hold;
        holdTotal = std::max (1L, (long) ((c.holdS + c.lookaheadS + P * c.gapHoldFactor * gapMedianS) * fs));
        holdLeft = holdTotal;
    }

    void startClosing() noexcept
    {
        state = State::Closing;
        sinceClose = 0;
    }

    /** Median tracker of inter-word gaps (< 0.35 s; phrase pauses are longer and must not be learned),
        5 ms steps, bounded to 20-250 ms. */
    void learnGap() noexcept
    {
        const double gap = (double) belowSamples / fs;
        if (gap > 0.005 && gap < 0.35)
            gapMedianS = std::clamp (gapMedianS + (gap > gapMedianS ? 0.005 : -0.005), 0.02, 0.25);
    }

    double fs = 48000.0, aRange = 0.0, aChatter = 0.0, chatterRate = 0.0;
    State state = State::Closed;
    double gainDb = -40.0, rClosed = 40.0, gapMedianS = 0.12, rampStart = 0.0, rampPhase = 1.0;
    bool ramping = false;
    long holdLeft = 0, holdTotal = 1, tailSamples = 0, sinceClose = 1 << 30, belowSamples = 0;
    bool initialised = false;
};

} // namespace zygote::dsp
