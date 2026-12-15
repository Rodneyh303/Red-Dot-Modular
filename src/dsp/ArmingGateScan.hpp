#pragma once
// ARMING GATES — the one edge detector for every gate that ARMS something.
//
// A gate that arms (a direction cycle, a delegation flip, a dice action, the reverse flip) is not
// a gate that plays. Nothing it does lands where it was detected: the value goes into a
// LatchedControl and commits at a musical boundary -- `laneFlipQuant`, Phrase by default, so "an
// armed flip cannot land mid-phrase" (SequencerEngine.cpp:542).
//
// Because of that, WHERE the edge is seen matters more than WHEN. Four families used to detect
// their own way:
//   G4 reverse      sample rate, in Monsoon::process, BEFORE the advance   -> lands on that wrap
//   Raffles dice    control rate, in Monsoon::process, AFTER the advance   -> waits a whole phrase
//   Macro dir-mod   sample rate, in the expander's own process, immediate  -> ordering undefined
//   East dir-mod    sample rate, counted, applied from the widget's step   -> frame-rate apply
// so a gate arriving on the sample a phrase wrapped got a different answer depending only on
// which jack it was patched to. Same rate would not have fixed it: a scan after the advance
// misses that wrap however often it runs.
//
// This core is the shared half: the edge detection itself, rack-free and testable. The scan runs
// in ONE place, before the advance, so every family gets the same answer -- a rise anywhere in
// phrase N, including its final sample, lands at the end of phrase N.
//
// IT COUNTS RATHER THAN ACTS, which is East's design generalised (it was the only family that
// did this). A counter survives a consumer that runs slower than the scan: two rises between
// consumptions are two cycles, not one. A sticky bool would silently collapse them, and at
// control rate with a frame-rate consumer that is a real case, not a theoretical one.
//
// The counters are uint8_t and the consumer diffs them UNSIGNED, so wrapping past 255 is correct
// rather than merely tolerated: (uint8_t)(n - seen) is the number of edges since the consumer
// last looked, for any n and seen, as long as fewer than 256 pile up.
#include <algorithm>
#include <array>
#include <cstdint>

namespace redDot {

// The widest polyphony Rack carries. A jack is scanned per channel: a direction cycle on voice 7
// is a different event from one on voice 3.
inline constexpr int kArmingMaxChannels = 16;

// One polyphonic arming jack's edge state. The audio thread is the sole writer; a consumer on
// another thread reads `edges` and diffs it against its own copy.
struct ArmingJack {
    // Channel count last seen. Consumers read this to apply the 1-channel broadcast convention:
    // a mono cable means "apply this everywhere", not "apply it to channel 0".
    uint8_t chans = 0;
    std::array<bool, kArmingMaxChannels>    prev{};    // Schmitt latch state, per channel
    std::array<uint8_t, kArmingMaxChannels> edges{};   // rising edges seen, per channel; wraps
};

// SCHMITT THRESHOLDS, not a single compare. A jack rises above kArmingGateHigh and must fall
// below kArmingGateLow before it can rise again. These are the values dsp::SchmittTrigger was
// already being called with for G4 and the Raffles gates -- a FIFTH divergence this scan turned
// up: those two families had hysteresis while Macro's dir-mod and East's dir/deleg used a bare
// `> 1.f`, so a gate hovering near 1 V chattered on two panels and not the other two.
inline constexpr float kArmingGateHigh = 1.f;
inline constexpr float kArmingGateLow  = 0.1f;

// Scan one jack. `channels` is 0 when the jack is unpatched, `volts` the channel voltages.
// Returns the number of rising edges counted by this call (0 when nothing rose).
//
// A DISCONNECT clears the per-channel history rather than leaving it high. Otherwise unpatching a
// cable while its gate was high, then repatching, would show no rise -- the jack would look stuck
// until something drove it low. The channel count is recorded either way.
inline int scanArmingJack(ArmingJack& j, int channels, const float* volts,
                          float high = kArmingGateHigh, float low = kArmingGateLow) {
    const int ch = (volts == nullptr) ? 0 : std::max(0, std::min(channels, kArmingMaxChannels));
    int rises = 0;
    for (int c = 0; c < ch; ++c) {
        const float v = volts[c];
        if (!j.prev[c]) {
            if (v > high) {
                j.prev[c] = true;
                ++j.edges[c];   // uint8_t: wraps, and the consumer's unsigned diff expects it to
                ++rises;
            }
        } else if (v < low) {
            j.prev[c] = false;  // re-armed; only now can it rise again
        }
    }
    // Channels that went away: forget their level, so a repatch reads as a fresh rise.
    for (int c = ch; c < kArmingMaxChannels; ++c) j.prev[c] = false;
    j.chans = (uint8_t)ch;
    return rises;
}

// How many edges have arrived on `channel` since `seen`, and advance `seen` past them. Unsigned
// by construction: `edges` wraps at 256 and this still returns the true count.
inline int takeArmingEdges(const ArmingJack& j, uint8_t& seen, int channel) {
    if (channel < 0 || channel >= kArmingMaxChannels) return 0;
    const uint8_t n = j.edges[(std::size_t)channel];
    const uint8_t d = (uint8_t)(n - seen);
    seen = n;
    return (int)d;
}

// Which counter a consumer should read for `channel`, honouring the broadcast convention: a
// 1-channel cable drives every target from counter 0, a poly cable is per-channel.
inline int armingSourceChannel(const ArmingJack& j, int channel) {
    return (j.chans == 1) ? 0 : channel;
}

}  // namespace redDot
