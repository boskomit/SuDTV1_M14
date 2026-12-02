# Changelog

## v1.0.0 — Editorial revision (2026-12-02)
- Shortened TR statements and NFR introduction for readability; preserved all IDs, traceability and acceptance criteria.
- Retained the original TR as a normative reference and all approved US, HLR, FR and test documents unchanged.
- Integrated twelve vector architecture diagrams, retained the six original interaction/state diagrams, and rebuilt the consolidated PDF with a contents page and consistent layout.
- No implementation changes or new execution results.

## 0.1 — HLR draft
- Recorded seven team-provided user stories in English.
- Added proposed HLRs with source traceability and verification intents.
- Recorded unresolved scope questions.
- No FR, NFR, TR, design or test specifications created.

Rollback: retain approved snapshots in Git and tag them after team approval. No Git repository or tags have been created in this archive.

## 0.2 — HLR revision
- Recorded team answers to OQ-01–OQ-06.
- Updated US-02, US-04, US-05, US-06 and HLR-03, HLR-05, HLR-06, HLR-07, HLR-09, HLR-11.
- Retained stable IDs. Previous draft 0.1 remains unchanged for snapshot rollback.
- No lower-level requirements created.

## 0.2.0 — Approved HLR baseline
- Team selected option B for OQ-07 and approved all 11 HLRs without further objections.
- Updated US-04, HLR-05 and its verification intent; OQ-08 remains deferred.
- No FR/NFR or lower-level requirements created.

## 0.3.0-dev.1 — Complete FR draft
- Applied FR pilot feedback and resolved OQ-09 through OQ-16 at functional level.
- Decomposed all 11 HLRs into 62 proposed FRs; retained original pilot IDs FR-05.01–05.05.
- Recorded remaining functional questions OQ-17–OQ-35 and retained OQ-08.
- No HLR wording changed; no NFR, TR, design or test cases authored.

## 0.3.0-dev.2 — FR review revision
- Incorporated team answers OQ-17–OQ-35, including cyclic scheduled broadcasting, keyboard mapping subset, refresh intervals and independent parser evidence.
- Expanded to 75 draft FRs with stable existing IDs; remaining ambiguities recorded as OQ-22 and OQ-36–OQ-42.
- No NFR or TR authored; HLR baseline unchanged.

## 0.3.0-fr — Approved functional baseline (2026-11-28)
- Applied OQ-22 and OQ-36–OQ-42 resolutions and selected Hybrid RTSP + server-side media seeking after instructor consultation.
- Finalized all 75 FRs with unchanged identifiers and HLR traceability; sorted requirements within each HLR.
- Updated project context, agent instructions and open/deferred decision records. No NFR or TR authored; HLR baseline unchanged.
- Implementation and target platform/library feasibility remain unverified. Combined FR/NFR baseline and PR remain pending NFR review.

## 0.3.0-nfr-dev.1 — Complete NFR draft
- Added 33 proposed NFRs with HLR/FR traceability, reference conditions, measurement conventions and explicit acceptance criteria.
- Recorded review questions OQ-43–OQ-52; preserved approved US/HLR/FR unchanged. No TR/design/test cases authored.

## 0.3.0 — Approved FR/NFR baseline
- Resolved OQ-43–OQ-52. Approved all 33 NFRs, clarified live vs rewind quality switching across US-05, HLR-06, FR-06.03/06.06 and NFR-10/13, and clarified cached EPG coverage.
- Corrected latency acceptance wording to count all eligible attempts, not just successful ones, as already approved in OQ-43.
- Preserved all requirement identifiers; implementation feasibility and actual test results remain unverified. TR not started.

## 0.4.0-dev.1 — Complete TR draft
- Added 35 technical requirements covering environment, C++ middleware, TIF/JNI, REST/cache, cyclic timeline, RTSP/RTP head-end, seek index, GStreamer, own parser, rendering position, concurrency, recovery and verification gates.
- Recorded OQ-53–55; no US/HLR/FR/NFR wording modified. No implementation, detailed design or test cases authored.

## 0.4.0 — Approved TR baseline
- Applied OQ-53–56; selected custom Kotlin TIF app, new RTSP presentations, language-independent REST contract with Python primary/C++ alternative.
- Aligned HLR-11, FR-11.09 and NFR-30 with approved application selection; preserved all IDs and functional behavior.
- Instructor confirmation of REST server language and runtime feasibility remain pending. No implementation, design or test cases authored.

## 0.5.0 — Design Specification
- Added component contracts, timeline/state/threading design, REST and streaming contracts and nine Mermaid diagrams.

## 0.6.0 — Test Specification
- Added 28 planned tests, execution runbook, result template and 161-ID traceability matrix. All NOT EXECUTED.

## 1.0.0 — Final documentation package
- Added implementation handoff and roadmap, consolidated formal PDF and modular archive. No implementation or executed verification claimed. REST language selection remains conditional.
