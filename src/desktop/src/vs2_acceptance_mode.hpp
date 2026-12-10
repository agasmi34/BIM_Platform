#pragma once

#include <string>

// src/desktop/src/vs2_acceptance_mode.hpp - the P1-VS2-T006 production
// acceptance mode of bim_desktop_spike (Implementation Brief BIM-IB-P1-VS2-T006
// sections 11-13).
//
//   bim_desktop_spike --vs2-acceptance <json-path>
//
// The mode is internal to the executable (it is not a BIM library contract). It
// drives the real production workflow - bim::desktop::Vs1Workflow with the
// production ElementId generator, bim::commands, bim::query, bim::document
// Save / Open, bim::presentation::BuildHostedWallMesh with the real geometry
// operations the final executable links, bim::viewport::ValidateMesh and the
// headless bim::viewport_bgfx::Renderer - through the fixed acceptance matrix
// A-N, and writes deterministic machine-readable evidence to exactly the
// caller-supplied path. It needs no Qt object and no display.

namespace bim::desktop {

struct Vs2AcceptanceOptions {
    // The exact path the JSON evidence is written to. Must not be empty.
    std::string jsonOutputPath;
};

// Runs the acceptance matrix and writes the evidence file. Returns 0 only when
// every case A-N passed and the evidence file was written; any case failure, an
// unwritable evidence path or a contained internal failure returns non-zero.
[[nodiscard]] int RunVs2AcceptanceMode(const Vs2AcceptanceOptions& options);

} // namespace bim::desktop
