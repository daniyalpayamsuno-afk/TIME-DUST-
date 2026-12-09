#include "../Source/Engine.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
int failures = 0;

void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (! ok)
        ++failures;
}

std::vector<float> testSignal (int numSamples)
{
    std::vector<float> s ((size_t) numSamples);
    for (int n = 0; n < numSamples; ++n)
        s[(size_t) n] = 0.5f * std::sin ((float) n * 0.1f)
                      + 0.2f * std::sin ((float) n * 0.013f)
                      + 0.1f * std::sin ((float) n * 0.71f);
    return s;
}

/** AGE = 0 must be a bit-exact, unity-gain delayed copy of the input. */
bool delayedIdentity (double sr)
{
    TapeEngine e;
    e.prepare (sr);

    if (e.getLatencySamples() != (int) std::lround (sr * 0.018))
        return false;

    const auto in = testSignal (4000);
    std::vector<float> out (in.size());

    for (size_t n = 0; n < in.size(); ++n)
    {
        e.tick (0.0f);
        out[n] = e.process (0, in[n], 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 1.0f, 1.0f);
    }

    const size_t lat = (size_t) e.getLatencySamples();

    for (size_t n = lat + 1; n < in.size(); ++n)
        if (std::fabs (out[n] - in[n - lat]) > 1.0e-6f)
            return false;

    return true;
}

/** MIX = 0 must bypass the wet path bit-exactly, even with extreme ageing. */
bool zeroMixBypass (double sr)
{
    TapeEngine e;
    e.prepare (sr);

    const auto in = testSignal (3000);
    std::vector<float> out (in.size());

    for (size_t n = 0; n < in.size(); ++n)
    {
        e.tick (1.0f);
        out[n] = e.process (0, in[n], 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.5f);
    }

    const size_t lat = (size_t) e.getLatencySamples();

    for (size_t n = lat + 1; n < in.size(); ++n)
        if (std::fabs (out[n] - 0.5f * in[n - lat]) > 1.0e-6f)
            return false;

    return true;
}

/** Every parameter combination at its worst must stay finite and bounded. */
bool finiteAndBounded (double sr)
{
    const float pairs[][8] = {
        { 1, 1, 1, 1, 1, 1, 1, 4.0f },
        { 1, 1, 1, 1, 1, -1, 1, 4.0f },
        { 1, 0, 0, 1, 0, 0, 1, 1.0f },
        { 0.5f, 1, 1, 1, 1, 1, 1, 2.0f },
        { 1, 1, 1, 1, 0, 0, 1, 0.25f },
    };

    for (const auto& p : pairs)
    {
        for (int mode = 0; mode < 2; ++mode)
        {
            TapeEngine e;
            e.prepare (sr);
            const auto in = testSignal ((int) (sr * 2.0));

            for (size_t n = 0; n < in.size(); ++n)
            {
                e.tick (mode == 0 ? 0.0f : 1.0f);
                for (int c = 0; c < 2; ++c)
                {
                    const float y = e.process (c, in[n], p[0], p[1], p[2], p[3], p[4], p[5], p[7]);
                    if (! std::isfinite (y) || std::fabs (y) > 8.0f)
                        return false;
                }
            }
        }
    }

    return true;
}

/** A NaN on the input must not poison the recursive state forever. */
bool recoversFromNonFiniteInput (double sr)
{
    TapeEngine e;
    e.prepare (sr);
    const float nan = std::numeric_limits<float>::quiet_NaN();

    for (int n = 0; n < 256; ++n)
    {
        e.tick (1.0f);
        e.process (0, nan, 1, 1, 1, 1, 0, 1, 1);
        e.process (1, std::numeric_limits<float>::infinity(), 1, 1, 1, 1, 0, 1, 1);
    }

    float last = 0.0f;
    for (int n = 0; n < 4096; ++n)
    {
        e.tick (1.0f);
        last = e.process (0, 0.0f, 1, 1, 1, 1, 0, 1, 1);
        if (! std::isfinite (last))
            return false;
    }

    return std::fabs (last) < 1.0f;
}

/** reset() must leave the engine silent (no stale feedback tails). */
bool resetSilencesEngine (double sr)
{
    TapeEngine e;
    e.prepare (sr);

    for (int n = 0; n < (int) (sr * 0.5); ++n)
    {
        e.tick (1.0f);
        e.process (0, std::sin ((float) n * 0.2f) * 0.8f, 1, 1, 1, 1, 0, 1, 1);
        e.process (1, std::sin ((float) n * 0.3f) * 0.8f, 1, 1, 1, 1, 0, 1, 1);
    }

    e.reset();

    // No DUST means no hiss, so a cleared engine must output pure silence.
    for (int n = 0; n < 512; ++n)
    {
        e.tick (1.0f);
        if (std::fabs (e.process (0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f)) > 1.0e-9f)
            return false;
        if (std::fabs (e.process (1, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f)) > 1.0e-9f)
            return false;
    }

    return true;
}

/** Same input -> same output (the RNG is deterministic and per-channel). */
bool deterministic (double sr)
{
    TapeEngine a, b;
    a.prepare (sr);
    b.prepare (sr);
    const auto in = testSignal (20000);

    for (size_t n = 0; n < in.size(); ++n)
    {
        a.tick (0.7f);
        b.tick (0.7f);
        for (int c = 0; c < 2; ++c)
        {
            const float ya = a.process (c, in[n], 0.8f, 0.8f, 0.8f, 0.8f, 0.2f, 1.0f, 1.0f);
            const float yb = b.process (c, in[n], 0.8f, 0.8f, 0.8f, 0.8f, 0.2f, 1.0f, 1.0f);
            if (ya != yb)
                return false;
        }
    }

    return true;
}

/** The saturator/filter chain must not add DC offset at extreme warmth. */
bool noDcOffset (double sr)
{
    TapeEngine e;
    e.prepare (sr);
    double sum = 0.0;
    int count = 0;

    for (int n = 0; n < (int) (sr * 2.0); ++n)
    {
        e.tick (1.0f);
        const bool measure = n > (int) (sr * 1.5);
        for (int c = 0; c < 2; ++c)
        {
            const float y = e.process (c, 0.25f, 0.0f, 0.2f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f);
            if (measure)
            {
                sum += (double) y;
                ++count;
            }
        }
    }

    return count > 0 && std::fabs (sum / (double) count) < 0.005;
}

/** Channels must not leak into each other. */
bool channelIsolation (double sr)
{
    TapeEngine e;
    e.prepare (sr);

    for (int n = 0; n < 4000; ++n)
    {
        e.tick (0.9f);
        const float left = e.process (0, std::sin ((float) n * 0.05f), 0.5f, 0.5f, 0.5f, 0.5f, 0, 1, 1);
        const float right = e.process (1, 0.0f, 0.5f, 0.5f, 0.5f, 0.5f, 0, 1, 1);
        if (n > e.getLatencySamples() + 2 && std::fabs (right) > 0.05f)
            return false;
        if (! std::isfinite (left))
            return false;
    }

    return true;
}

/** High LOSS must actually produce audible level drops. */
bool dropoutsAreAudible (double sr)
{
    TapeEngine e;
    e.prepare (sr);

    float minRms = 1.0e9f, maxRms = 0.0f;
    float window = 0.0f;
    int count = 0;

    for (int n = 0; n < (int) (sr * 8.0); ++n)
    {
        e.tick (1.0f);
        const float y = e.process (0, std::sin ((float) n * 0.05f) * 0.5f,
                                   0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f);
        window += y * y;
        if (++count == 512)
        {
            const float rms = std::sqrt (window / (float) count);
            minRms = std::min (minRms, rms);
            maxRms = std::max (maxRms, rms);
            window = 0.0f;
            count = 0;
        }
    }

    return maxRms > 0.1f && minRms < 0.6f * maxRms;
}
} // namespace

int main()
{
    for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
    {
        char name[128];

        std::snprintf (name, sizeof (name), "delayed identity @ %.0f Hz", sr);
        check (delayedIdentity (sr), name);

        std::snprintf (name, sizeof (name), "zero-mix bypass @ %.0f Hz", sr);
        check (zeroMixBypass (sr), name);

        std::snprintf (name, sizeof (name), "finite and bounded @ %.0f Hz", sr);
        check (finiteAndBounded (sr), name);

        std::snprintf (name, sizeof (name), "recovers from NaN/Inf input @ %.0f Hz", sr);
        check (recoversFromNonFiniteInput (sr), name);

        std::snprintf (name, sizeof (name), "reset() silences engine @ %.0f Hz", sr);
        check (resetSilencesEngine (sr), name);

        std::snprintf (name, sizeof (name), "deterministic output @ %.0f Hz", sr);
        check (deterministic (sr), name);

        std::snprintf (name, sizeof (name), "no DC offset @ %.0f Hz", sr);
        check (noDcOffset (sr), name);

        std::snprintf (name, sizeof (name), "channel isolation @ %.0f Hz", sr);
        check (channelIsolation (sr), name);

        std::snprintf (name, sizeof (name), "dropouts are audible @ %.0f Hz", sr);
        check (dropoutsAreAudible (sr), name);
    }

    if (failures != 0)
    {
        std::printf ("\n%d check(s) failed\n", failures);
        return 1;
    }

    std::printf ("\nAll DSP checks passed\n");
    return 0;
}
