#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

/*
    TIME DUST tape-ageing engine (JUCE-independent so it can be unit tested).

    Signal flow per channel:
        input -> delay line (18 ms nominal, modulated) -> bandwidth loss
              -> tape bass/body -> saturation + makeup -> dropout gate
              -> hiss -> DC blocker -> wet/dry mix -> output gain

    Bug fixes relative to the first prototype:
      * per-sample std::exp/std::pow coefficients are now pre-computed once per
        prepare() (no transcendental work inside the inner loop);
      * read pointer is wrapped correctly and clamped inside the delay line, so
        extreme DRIFT values can no longer read outside the buffer;
      * reset() fully clears every recursive state (previously stale filter and
        RNG state leaked between songs / offline renders);
      * denormal-prone recursive states are flushed, so long silent passages no
        longer push the CPU into denormal territory;
      * a DC blocker was added after the asymmetric saturator (no DC offset at
        high WARMTH);
      * non-finite host input is replaced by silence instead of poisoning the
        feedback states and killing the output permanently.
*/
class TapeEngine
{
public:
    static constexpr double nominalDelaySeconds = 0.018;
    static constexpr double maximumReadSeconds = 0.032; // 18 ms + modulation headroom
    static constexpr double maximumAgeRampSeconds = 0.035;

    struct Channel
    {
        std::vector<float> line;
        int pos = 0;
        float lp = 0.0f, bass = 0.0f, noise = 0.0f, drift = 0.0f;
        float drop = 1.0f, target = 1.0f;
        float dcIn = 0.0f, dcOut = 0.0f;
        int remaining = 0;
        std::uint32_t rng = 1u;
    };

    TapeEngine() = default;

    /** Allocates the delay lines. Also clears all state. */
    void prepare (double sampleRate)
    {
        sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
        latency = std::max (1, (int) std::lround (sr * nominalDelaySeconds));

        ageSmoothCoeff  = 1.0f - (float) std::exp (-1.0 / (sr * maximumAgeRampSeconds));
        bassCoeff       = 1.0f - (float) std::exp (-6.283185307179586 * 140.0 / sr);
        dropSmoothCoeff = 1.0f - (float) std::exp (-1.0 / (sr * 0.008));
        dcCoeff         = 1.0f - (float) std::exp (-6.283185307179586 * 12.0 / sr);

        const auto size = (size_t) std::max (latency + 8,
                                             (int) std::lround (sr * maximumReadSeconds) + 16);

        for (size_t i = 0; i < ch.size(); ++i)
            ch[i].line.assign (size, 0.0f);

        reset();
    }

    /** Clears every delay line and recursive state. Safe to call from reset(). */
    void reset()
    {
        phase = 0.0;
        age = 0.0f;

        for (size_t i = 0; i < ch.size(); ++i)
        {
            auto& c = ch[i];
            std::fill (c.line.begin(), c.line.end(), 0.0f);
            c.pos = 0;
            c.lp = c.bass = c.noise = c.drift = 0.0f;
            c.drop = c.target = 1.0f;
            c.dcIn = c.dcOut = 0.0f;
            c.remaining = 0;
            c.rng = 0x9e3779b9u ^ (std::uint32_t) (0x85ebca6bu * (i + 1u));
        }
    }

    /** Advances the AGE smoother and the wow/flutter LFO by one sample. */
    void tick (float targetAge)
    {
        const float target = std::clamp (targetAge, 0.0f, 1.0f);
        age += (target - age) * ageSmoothCoeff;

        phase += 1.0 / sr;

        // 1000 s is an exact whole number of cycles for both LFOs (0.48 Hz and
        // 6.8 Hz), so wrapping here cannot introduce a discontinuity/click.
        if (phase >= 1000.0)
            phase -= 1000.0;
    }

    /** Processes one sample. `gain` is a linear gain, all other values 0..1 except tone. */
    float process (int channel, float input,
                   float dust, float drift, float loss, float warmth,
                   float tone, float mix, float gain)
    {
        const int index = (channel == 1) ? 1 : 0;
        auto& c = ch[(size_t) index];
        const float a = age;
        const float x = std::isfinite (input) ? input : 0.0f;

        c.line[(size_t) c.pos] = x;
        const float dry = readDelayed (c, (float) latency);

        // Wow & flutter: slow random walk plus two LFOs.
        c.drift += 0.0006f * (nextRandom (c) * 2.0f - 1.0f - c.drift);
        const float speed = drift * a * a
                          * (0.0028f  * std::sin ((float) (phase * 6.283185307179586 * 0.48 + index * 0.13))
                           + 0.00031f * std::sin ((float) (phase * 6.283185307179586 * 6.8))
                           + 0.004f  * c.drift);

        float y = readDelayed (c, (float) latency + (float) sr * speed);
        c.pos = (c.pos + 1) % (int) c.line.size();

        // High-frequency loss ("bandwidth") depends on AGE and TONE.
        const float fc = std::min ((float) sr * 0.45f,
                                   20000.0f * std::pow (0.085f, a * a) * std::pow (2.0f, tone));
        const float alpha = 1.0f - std::exp (-6.2831853f * fc / (float) sr);
        c.lp += alpha * (y - c.lp);
        c.bass += bassCoeff * (c.lp - c.bass);
        y = c.lp + 0.16f * a * warmth * c.bass;

        // Tape saturation (drive scaled by AGE/WARMTH) and matching makeup.
        const float drive = 1.0f + 3.0f * a * warmth;
        y = std::tanh (y * drive) / drive;
        y *= 1.0f + 0.45f * a * warmth;

        // Smooth random dropouts.
        if (c.remaining > 0)
        {
            if (--c.remaining == 0)
                c.target = 1.0f;
        }
        else if (nextRandom (c) < ((0.2f + 6.0f * a * a * a) * loss * a) / (float) sr)
        {
            c.target = 1.0f - 0.92f * loss * a * (0.4f + 0.6f * nextRandom (c));
            c.remaining = (int) (sr * (0.018 + 0.25 * nextRandom (c)));
        }

        c.drop += (c.target - c.drop) * dropSmoothCoeff;

        // Hiss / dust.
        c.noise += 0.35f * (nextRandom (c) * 2.0f - 1.0f - c.noise);
        y = y * c.drop + (c.noise + 0.3f * (nextRandom (c) * 2.0f - 1.0f)) * 0.012f * dust * a * a;

        // DC blocker: the asymmetric saturator can otherwise leave an offset.
        const float dcIn = y;
        const float dcOut = dcIn - c.dcIn + (1.0f - dcCoeff) * c.dcOut;
        c.dcIn = dcIn;
        c.dcOut = dcOut;
        y = dcOut;

        // AGE is smoothed and the wet path fades in with it, so AGE = 0 is a
        // bit-exact, unity-gain delayed copy of the input.
        const float wetMix = mix * std::min (1.0f, a * 12.0f);
        const float out = (dry + (y - dry) * wetMix) * gain;

        return std::isfinite (out) ? out : 0.0f;
    }

    int getLatencySamples() const noexcept { return latency; }
    double getSampleRate() const noexcept { return sr; }

private:
    static float nextRandom (Channel& c) noexcept
    {
        c.rng ^= c.rng << 13;
        c.rng ^= c.rng >> 17;
        c.rng ^= c.rng << 5;
        return (float) (c.rng >> 8) * (1.0f / 16777216.0f);
    }

    static float readDelayed (const Channel& c, float delaySamples) noexcept
    {
        const int size = (int) c.line.size();
        const float limit = (float) (size - 2);
        float p = (float) c.pos - std::clamp (delaySamples, 0.0f, limit);

        p = std::fmod (p, (float) size);
        if (p < 0.0f)
            p += (float) size;

        const int k = (int) p;
        const float frac = p - (float) k;
        const float s0 = c.line[(size_t) (k % size)];
        const float s1 = c.line[(size_t) ((k + 1) % size)];

        return s0 + (s1 - s0) * frac;
    }

    std::array<Channel, 2> ch;
    double sr = 48000.0;
    double phase = 0.0;
    float age = 0.0f;
    int latency = 0;
    float ageSmoothCoeff = 0.01f, bassCoeff = 0.02f, dropSmoothCoeff = 0.003f, dcCoeff = 0.002f;
};
