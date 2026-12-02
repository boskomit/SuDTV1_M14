# Deliverable manifest

M14 v1.0.0 — editorial revision, 2 December 2026 (approved requirement baseline of 28 November 2026).

- `M14-formal-specification-v1.0.0.pdf`: consolidated academic specification, including 12 vector architectural figures and the six retained interaction/state diagrams.
- `../requirements/05-technical-requirements.md`: shortened technical narrative, retaining all 35 IDs, traceability and acceptance criteria. `../requirements/technical-baseline-reference.md` preserves the exact original normative implementation contracts.
- `../requirements/04-non-functional-requirements.md`: shortened introduction only; the 33 requirements are unchanged.
- `../design/diagrams/architecture/`: twelve SVG sources. The existing Mermaid UML sources are unchanged.
- `M14-coding-agent-handoff-v1.0.0.zip`: historical approved baseline snapshot, unchanged; it is not the editorial PDF package. Use the current modular specification and the original technical baseline reference for development.

Rebuild the editorial PDF from the repository root with Python 3, Node.js, DejaVu Sans fonts and WeasyPrint's system dependencies installed:

```sh
python3 -m pip install -r specification/deliverables/build-requirements.txt
python3 specification/deliverables/build-polished.py
```

`node specification/deliverables/build-formal.mjs` also invokes the editorial build; with an explicit output path it produces the legacy-layout intermediate used to retain UML drawings.

The editorial edition contains the approved verification plan, not a report of current execution. No implementation changes or test results are claimed by this revision.
