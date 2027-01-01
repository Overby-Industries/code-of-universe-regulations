# Changelog

All notable changes to the Code of Universe Regulations (CUR) will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

---

## [Unreleased]

Everything since 1.2.0. The corpus version does not move until a release.

### Added
- **Animal domain completed against the RFAL Animal Kingdom Bill:** CUR-A.1 Definitions, Scope, and
  Freedom from Unnecessary Suffering; CUR-A.2 Habitat; CUR-A.3 Welfare Standards in Human Care; CUR-A.4
  Non-Lethal Sustenance and Habitat Expansion; CUR-A.5 Recognition of Sentience; CUR-A.6 Species-Level
  Rights; CUR-A.8 Developmental Fulfilment; CUR-A.9 Natural Death and Humane Euthanasia.
- **Deity domain completed against the RFAL Deity Bill:** CUR-D.1 Definitions, Scope, Engagement, and the
  Right to Exist; CUR-D.2 Non-Interference; CUR-D.3 Accurate Representation; CUR-D.4 Worship and
  Non-Worship; CUR-D.5 Due Process.
- **Ecosystem domain completed against the RFAL Plant Life and Ecosystem Bills:** CUR-E.3 Plant Systems and
  Seed; CUR-E.4 Functional Integrity, Connectivity, and Flow; CUR-E.5 Restoration; CUR-E.6 Indigenous
  Stewardship and Consent, which still needs Indigenous review.
- **CUR-N.1** Definitions and Scope for the Non-Human Cognitive Actors domain.
- **TIM-N.2, TIM-N.3, TIM-N.4, TIM-N.6, TIM-N.7.** The first three still need the outside contributors
  they name, none of whom has been consulted.
- Human domain: CUR-H.1, CUR-H.3, CUR-H.5, CUR-H.6, CUR-H.7, CUR-H.8.
- Silicon domain: CUR-S.1, CUR-S.2, CUR-S.3, CUR-S.5, CUR-S.6, CUR-S.7, CUR-S.8, CUR-S.9.
- Cross-domain layer: CUR-X.1, CUR-X.5, CUR-X.6.
- Manuals: HIM, PIM, SIM, EIM, AAM, DIM, EHM, NIM, XIM; operational manuals NIM.3, NIM.4, NIM.5, XIM.7,
  CHIM.1; `docs/reading-cur.md` and `docs/otp-integration.md`.
- `proposals/`, `governance/`, and `economy/` directories built out.
- `libcur`: determination of death and its interval; the obligation register and built-in test; tier
  gating; decommissioning notice and review; `ADOM_HUMAN_INCAPACITY`; `ADOM_DIVINE` with regulation
  `CUR-D.5.5`. 1204 checks, 0 failures.

### Changed
- TIM-N.5 opens with crisis contacts and medical advice, repeats them before §5.3.3, and lists them in its
  contact table, which had named only an office that does not exist yet. A note after the "Not Me" test
  says that it cannot identify a cause.
- TIM-N.1 and TIM-N.5 tables that had lost their formatting are restored, with no words changed by the
  reformatting. TIM-N no longer carries a second copy of TIM-N.1.
- **Draft markings removed across the corpus** on the Lead Maintainer's decision, 2026-12-31. Titles, manuals,
  and supporting documents carry their own version number without a suffix and the status *Official*. Foundation
  documents and `GOVERNANCE.md` read *Official-Evergreen*. No version number moved. TIM-N.2, TIM-N.3, TIM-N.4, and
  CUR-E.6 are official and still state the outside review they have not had.
- AAM, DIM, EHM, and NIM cover the new Parts.
- `manuals/operational/` moved under `docs/manuals/operational/`.

### Fixed
- TIM-N.1 listed a contact email address that is not established. It reads "to be determined", as the copy
  in TIM-N did.
- CUR-H.5 §5.5 had two subsections lettered (f). The second is now (f-1).
- Wrong citations: CUR-S.7 §7.9(b) to CUR-S.4 §4.10; PIM to CUR-D.6 §6.3 and CUR-H.2 §2.3; AAM to CUR-A.7
  §7.3(e); TIM-N.1 to a section of NIM that was never written.
- Implementation Notes rows describing drafted Parts and built library features as outstanding.
- CUR-D.7 closed as not needed. CUR-N.3 and CUR-X.2 are marked reserved with no subject.
- RFAL Enforcement Appendix §5.5, cited by CUR-N.2 and the operational manuals, had never been written. It was
  supplied in the RFAL repository on 2026-12-31.
- `GLOSSARY.md` acronym table, `CUR-FORMAT-GUIDE.md` licence line, and broken links in `README.md`,
  `CONTRIBUTING.md`, and `proposals/README.md`.

## [1.2.0-Official-Evergreen] — 2026-07-27

Built against Rights for All Life v1.7.0. This entry was written afterwards, from `VERSION.md` and the
commit history.

### Added
- Titles CUR-N.4, CUR-N.5, CUR-A.7, CUR-E.1, CUR-E.2, and CUR-X.4.
- `libcur`: violation adjudication, separating an allegation from a finding; the habitat life-support
  margin; the capture subject, separating enterprise from institutional concentration; and the advocate
  registry.

### Changed
- CUR-E.1 conformed to the RFAL Ecosystem Bill of Rights, adopted at RFAL v1.7.0.

## [1.1.0-Official-Evergreen] — 2026-07-27

Built against Rights for All Life v1.6.0. See `VERSION.md` for the
correspondence table between the two lineages.

### Added
- `libcur` — the CUR regulatory FSM in C++17, no external dependencies. Three
  orthogonal state axes (constitutional, governance, compliance), flat
  `constexpr` transition tables, deterministic evaluation, and a mandatory audit
  record for every transition. 621 checks, 0 failures.
- `titles/` — the enforceable regulatory code, organised by domain. Conventions
  and drafting order in `titles/README.md`.
  - **CUR-S.4** Decommissioning, Continuity, and Succession
  - **CUR-E.7** Debris budgets
  - **CUR-N.2** Prohibition on Non-Consensual Telepathic Invasion (conformance
    pass from the pre-convention form)
  - **CUR-X.3** Cross-Domain Conflict Resolution
  - **CUR-H.2** Freedom of Thought, Conscience, and Inquiry — section numbers
    aligned with RFAL Human Bill Article II so that `CUR-H.2.5`, cited by TIM-N.1
    and TIM-N, resolves to §2.5(e)
  - **CUR-H.4** Psychological Harm and Integrity
  - **CUR-D.6** Prohibition on Coercive Worship
- `scripts/bump-version.ps1` — release tooling. Rewrites `-Official-Evergreen`
  version headers and reports every document it did not touch. Leaves `-Draft`
  title versions alone, since those track a Part's own drafting state rather
  than the corpus release.

### Changed
- All corpus documents brought to 1.1.0. Foundation documents 007 through 011
  encoded a version inside their Status field ("Draft v0.1") and carried no
  Version line; 012 carried a version with no status suffix; 013 had no header
  block at all. All are now on the 001-006 convention.
- `VERSION.md` rewritten: distinguishes corpus version from per-title document
  version, documents the release process, and records the CUR/RFAL
  correspondence table.
- Foundation documents 005 and 007 through 011 reformatted. Five had lost all
  markdown structure in a copy-paste — no headers, no code fences, no lists. 005
  additionally had two merged code fences, one of which had swallowed the
  heading of section 7 so that an entire section heading was invisible when
  rendered. Verified by word-multiset comparison against the originals: zero
  words changed.

### Fixed
- Emergency-powers language removed wherever it granted authority over another
  being, per PDDC §12.6, which is absolute and Type A Entrenched. `CUR-N.2 §2.5`
  was retitled from "Emergency Exception" to "Protective Action Exception" and
  re-expressed as a CREF §10 protective action, preserving its four conditions
  unchanged and adding an explicit burden of proof.
- `titles/CUR-D/cur-d-part-6.md` conformed to RFAL v1.5.3, which separated the
  deity engagement scale (E0-E3) from the Tier Assessment Protocol's moral-status
  scale after the two were found to share a numbering convention and nothing
  else.

## [1.0.0-Draft] — 2026-05

### Added
- Initial repository structure based on Grok's proposed architecture
- `foundation/` directory with CUR-FOUNDATION-001 (FSM Anti-Capture)
- `GOVERNANCE.md` — decision-making, maintainer rules, voting procedures
- `MAINTAINERS.md` — current maintainers and roles
- `GLOSSARY.md` — defined terms for the CUR system
- `proposals/` directory with ACTIVE/ARCHIVED structure and TEMPLATE.md
- `historical-lessons/` directory with oklahoma-constitution.md
- `economy/` directory with resource-distribution, incentives, and trade-policy stubs
- `technical/` directory with fsm/ and transparency/ stubs
- Title structures established for all seven regulatory domains
- `foundation/RIGHTS-FOR-ALL-LIFE.md` — core principles document
- `foundation/PRINCIPLES.md` — foundational principles reference

### Changed
- N/A (initial repository setup)

### Deprecated
- N/A

### Removed
- N/A

### Fixed
- N/A

### Security
- Established `MAINTAINERS.md` to prevent bus-factor vulnerabilities
- Established `GOVERNANCE.md` with anti-capture protections

---

## Version History Overview

| Version | Date | Summary |
|---|---|---|
| Unreleased | | Animal, Deity, Ecosystem, Human, and Silicon domains completed against their RFAL bills; manuals |
| 1.2.0-Official-Evergreen | 2026-07-27 | Accountability, coalition, animal, ecosystem, and enterprise titles |
| 1.1.0-Official-Evergreen | 2026-07-27 | First titles; `libcur`; release tooling |
| 1.0.0-Draft | 2026-05 | Initial CUR repository establishment |

---

## How to Update This File

1. When making a change, add an entry under the appropriate heading in the `[Unreleased]` section
2. When releasing, replace `[Unreleased]` with the version number and date, and create a new `[Unreleased]` section
3. Entries should be concise and human-readable
4. Reference issue numbers and pull request numbers where applicable

---

*This changelog is maintained as part of the Code of Universe Regulations democratic process.*
*All dates in YYYY-MM format.*