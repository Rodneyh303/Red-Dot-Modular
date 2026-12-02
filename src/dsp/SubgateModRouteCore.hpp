// SubgateModRouteCore — Rack-free "where does this mod jack's voltage land" core for
// the 8 subgate SG_MOD inputs on StraitsBase.
//
// WHAT THIS SOLVES. The per-voice subgate thresholds live on the 8 spawned subgate
// panels, and a spawned panel owns no ports — a port belongs to one Module. So the
// per-voice modulation plane (SubgateBank::ownDelta[VOICES][LEVELS][DECS]) was built,
// resolved and watchdogged but had NO writer at all: setSubgateOwnDelta had zero
// callers. The jacks that could feed it already exist on the BASE, one per
// (level, dec), and read channel 0 only.
//
// THE RULE (Rodney 2026-12-02, matching GROUP_PANEL_INVENTORY's stated convention
// for the Sands unification: "a MONO cable broadcasts ch0 to all, a POLY cable
// targets ch==voice"):
//
//   unconnected   -> nothing modulated
//   1 channel     -> the GLOBAL row, exactly as before. Every voice sees it, because
//                    resolve() adds globalDelta to every voice's own delta.
//   2+ channels   -> PER VOICE: channel c drives voice c. Voices past the channel
//                    count get NOTHING, not a broadcast of ch0.
//
// Why the tail is 0 and not ch0: Monsoon.cpp:362's quantiser-CV helper broadcasts
// (`ch < n ? ch : 0`) because a pitch every voice needs a value for. A modulation
// DELTA is different — a 2-channel cable means "I am modulating two voices", and
// silently shifting the other fourteen by channel 0 would be a surprise the player
// cannot see. Mono already covers "all voices, one value".
//
// The two cases are EXCLUSIVE and the caller publishes both planes, because
// subgateDisplayThreshold ADDS globalDelta + ownDelta (one authority, read by the
// engine through MonsoonModeController). Writing both from one jack would double the
// modulation; leaving the other stale would latch a value the cable no longer sends.
//
// Scale lives here so ±10V -> ±1 threshold is stated once.
#pragma once
#include <array>
#include <cstddef>
#include "SubgateKnobs.hpp"

namespace dotModular { namespace subgateMod {

inline constexpr float kVoltScale = 0.1f;   // ±10V -> ±1 threshold

// What one (level, dec) jack asks for this block. `perVoice` says which plane the
// caller should treat as live; the other is zeroed, never left stale.
struct Route {
    bool  perVoice = false;
    float global   = 0.f;                                  // used when !perVoice
    std::array<float, (std::size_t)SubgateKnobs::VOICES> own{};   // used when perVoice
};

// `volts` holds `channels` raw voltages from the jack (channels == 0 when nothing is
// patched). A channel count above VOICES is ignored past VOICES — Rack caps a cable
// at 16 and VOICES is 16, so this only guards against a future mismatch rather than
// anything reachable today.
inline Route routeSubgateMod(bool connected, int channels, const float* volts) {
    Route r;
    if (!connected || channels <= 0 || volts == nullptr) return r;   // all zero, global plane

    if (channels == 1) {
        r.perVoice = false;
        r.global   = volts[0] * kVoltScale;
        return r;
    }

    r.perVoice = true;
    const int n = (channels < SubgateKnobs::VOICES) ? channels : SubgateKnobs::VOICES;
    for (int v = 0; v < n; ++v)
        r.own[(std::size_t)v] = volts[v] * kVoltScale;
    // voices n..VOICES-1 stay 0 — see the note above on why the tail is not ch0
    return r;
}

}} // namespace dotModular::subgateMod
