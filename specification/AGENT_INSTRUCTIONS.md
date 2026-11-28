# Agent instructions

This repository currently contains approved US, HLR, FR, NFR and TR requirements. Do not start implementation or invent design decisions. Hybrid RTSP + server-side media seeking is the approved direction; approved TR defines implementation direction; library compatibility remains for feasibility verification. Read the requirements, decision log and open questions before proposing changes. Preserve stable IDs and bidirectional traceability. Escalate ambiguities; do not treat deferred items as decisions. Follow the phase gates in the version history. Final deliverables: modular English handoff and a shorter unified human-readable PDF with architecture, signal path, metadata flow, sequence and state diagrams. Design and test specifications are separate. Tests must reference requirements; never claim execution without evidence.

Combined baseline 0.3.0 is approved. TR authoring requires the next phase gate. Live quality changes preserve live mode; rewind quality changes preserve historical position. Do not silently relax approved thresholds.

TR baseline 0.4.0 approved. Kotlin Android Views/XML with project-owned TvView/TvInputService is selected; C++ receiver middleware and streaming server mandatory. Python/FastAPI metadata server primary; C++ alternative under same REST contract if instructor requires it. Implement only one profile after language confirmation. Design phase requires next gate; feasibility checks are not completed results.

Design and verification phases are now authored under team delegation. Read handoff/00-START-HERE.md and implementation roadmap before coding. No actual tests or PoCs are executed. This is a specification delivery, not a claim of implementation completion. Preserve approved thresholds and protocol constraints.
