#pragma once
// LaneDirIndex — the index math for Monsoon::editor.laneDir, in one place, so a headless test
// can drive it and a lint can check it.
//
// WHY THIS EXISTS (CA13, 2026-12-01). laneDir was float[96] addressed v*6 + lane while
// dotModular::NUM_STRANDS had gone to 7. Two defects came out of that one stale stride:
//
//   1. Lane 6 (LEGATO) resolved to [(v+1)*6] — the NEXT voice's lane-0 cell — and at v = 15 to
//      [96], one element past the array. The call sites guard the voice index, never the lane.
//   2. The dir-mod writer passed the POLY-BANK index (V2..V16 -> 0..14) into a store that had
//      already moved to voiceSlot rows (V1 -> 0, V2..V16 -> 1..15), so modulating V2's direction
//      wrote V1's row.
//
// Both were invisible because the arithmetic was spelled out at each use site. It is spelled
// once here now, and lint_store_axis_width checks the store against NUM_STRANDS.
//
// No migration from the old 96-entry layout: per CLAUDE.md, saved patches get no backward
// compatibility. An old patch's laneDir array is the wrong length, so it is ignored and the
// directions come up Forward.

#include "LaneMapping.hpp"
#include <cstddef>

namespace redDot {
namespace laneDir {

constexpr int kVoiceRows = 16;                       // row 0 = V1, rows 1..15 = V2..V16
constexpr int kLanes     = dotModular::NUM_STRANDS;  // 7
constexpr int kSize      = kVoiceRows * kLanes;      // 112

// The CURRENT layout. Same axis and stride as editor.spread[112] and every other per-lane store.
constexpr int index(int voiceSlot, int lane) { return voiceSlot * kLanes + lane; }

static_assert(kLanes == 7, "laneDir is on the 7-lane axis; NUM_STRANDS moved and this did not");
static_assert(kSize == 112, "16 voice rows x 7 lanes");
static_assert(index(15, kLanes - 1) == kSize - 1,
              "the last cell is the last element: the current stride does not overrun");
static_assert(index(0, kLanes - 1) != index(1, 0),
              "lane 6 must stay in its own row; at stride 6 it WAS the next row's lane 0");

}} // namespace redDot::laneDir
