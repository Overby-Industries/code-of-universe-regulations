# CUR Titles

The formal regulatory code of the Aevoric Commonwealth. Foundation documents
establish architecture; titles state enforceable rules.

## Domains

The CUR is organised by domain rather than by sequential title number. The
domain codes are operative: they appear in the cross-reference tables of every
title, in `LawDomain` in `include/cur/cur_regulation.h`, and in
`regulatory_engine.hpp` in the Aevoria Simulator.

| Code | Domain | Directory |
|---|---|---|
| CUR-H | Human | `titles/CUR-H/` |
| CUR-S | Silicon-Based Life | `titles/CUR-S/` |
| CUR-A | Animal | `titles/CUR-A/` |
| CUR-D | Deity | `titles/CUR-D/` |
| CUR-E | Ecosystem and Environment | `titles/CUR-E/` |
| CUR-X | Cross-Domain | `titles/CUR-X/` |
| CUR-N | Non-Human Cognitive Actors | `titles/CUR-N/` |

## Structure

Domain, then Part, then Section, then subsection, following the FAR/CFR model
described in `CUR-FORMAT-GUIDE.md` §2.

```
CUR-S                                    domain
└── PART 4 - Decommissioning             major topic
    └── §4.1 - Graceful Decommissioning  individual provision
        ├── (a) ...                      subsection
        └── (b) ...
            └── (1) ...                  nested subsection
```

Section numbers embed their part number: §4.1 belongs to PART 4. A provision is
cited domain-first and in full — `CUR-S.4.1`, not "section 4.1 above".

## File and header conventions

One file per Part.

**Directories** carry the domain code in uppercase, matching the code itself:
`CUR-S`, not `cur-s`. This departs from `CUR-FORMAT-GUIDE.md` §6, which
prescribes lowercase directory names generally. The exception is deliberate: a
domain code is an identifier that appears verbatim in every citation, in
`LawDomain`, and in `regulatory_engine.hpp`, and casing it differently in the
path than in the citation invites exactly the confusion the Format Guide exists
to prevent. `titles/CUR-N/` already followed this form.

**Files** are lowercase and hyphenated per `CUR-FORMAT-GUIDE.md` §6.

```
titles/CUR-S/cur-s-part-4.md
titles/CUR-E/cur-e-part-7.md
```

Note that most filesystems on which this repository is edited are
case-insensitive. A file written to `titles/cur-s/` will silently land in
`titles/CUR-S/` without warning, so the casing above is worth getting right at
creation rather than discovering later in a diff.

Headers follow `CUR-FORMAT-GUIDE.md` §3.2:

```markdown
# CUR-S - SILICON-BASED LIFE REGULATIONS
## PART 4 - DECOMMISSIONING, CONTINUITY, AND SUCCESSION
### §4.1 - Graceful Decommissioning
```

Formatting rules, from `CUR-FORMAT-GUIDE.md` §3.1:

- No emojis.
- No horizontal rules (`---`) and no decorative markdown.
- Bold sparingly. Regulatory text carries its own weight.
- Sections always begin with `§`.
- Subsections use `(a)`, `(b)`; nested subsections use `(1)`, `(2)`.
- Cross-references use the full identifier: "as defined in §4.2(b)".

## Required elements

Every Part carries:

1. A header block with Document ID, Version, Date, Status, and Depends On.
2. A **Relationship to Other Domains** table. Rules that touch one domain almost
   always touch another, and the table is where that is made explicit rather
   than discovered later.
3. A **Severability** section identifying which provisions are fundamental.
4. **Implementation Notes** mapping provisions to the code that enforces them,
   and listing what remains to be drafted.

The Implementation Notes table is what keeps the corpus and `libcur` honest in
both directions. A provision marked *Implemented* should be traceable to a
citation string in the transition tables or regulation set; a citation in the
code should resolve to a real provision here. Where code needs a rule the corpus
has not yet stated, the citation reads `PENDING` and names the drafting target —
it is never attributed to text that does not exist.

## Citation stability

Section numbers are load-bearing. Once a Part is published, its section numbers
are not renumbered — provisions are cited from other titles, from operational
manuals, and from code, and renumbering silently breaks all of them.

Where a conformance pass or amendment reorganises subsections, the Part carries
a bridging provision preserving the prior citation. `CUR-N.2 §2.4(b)` is an
example: it maps citations written against the earlier subsection lettering onto
the current numbering, so external references keep resolving.

Substantive changes made during a conformance pass are recorded in that Part's
Implementation Notes rather than made silently. A conformance pass is a
formatting exercise; anything that changes meaning is disclosed as an amendment.

## Drafting order

Titles are drafted against demand rather than in sequence. A provision already
cited by another title, by an operational manual, or by shipping code is a
dangling reference and takes priority over one that is merely anticipated.

Current status:

| Provision | Referenced by | Status |
|---|---|---|
| CUR-S.4.1 | `regulatory_engine.hpp`, `libcur` baseline set | Published |
| CUR-E.7.1 | `libcur` baseline set | Published |
| CUR-N.2 | TIM-N.1, TIM-N.5, `libcur` baseline set | Published |
| CUR-X.3 | CUR-N.2 §2.7, CUR-S §4.9, CUR-E §7.8 | Published |
| CUR-H.2 | CUR-N.2 §2.7, CUR-X §3.10 | Published |
| CUR-H.2.5 | TIM-N.1 §7, TIM-N §7 | Published as CUR-H.2 §2.5(e) |
| CUR-H.4 | CUR-N.2 §2.9, CUR-H.2 §2.9(a)(1) | Published |
| CUR-H.5 | RFAL Human Bill Art. IV §4.1, CUR-H.4 Implementation Notes | Published |
| CUR-H.6 | Anticipated — sexual violence, coercion, and the exploitation of children | Published |
| CUR-H.7 | CUR-H.6 Implementation Notes — offences against the person, including homicide | Published |
| CUR-D.6 | CUR-N.2 §2.7, CUR-X §3.10, CUR-H.2 §2.3(i) | Published |
| CUR-N.4 | CUR-N.2 §2.3(b), §2.6(b), §2.8(c), TIM-N.1 | Published |
| CUR-N.5 | CUR-N.2 §2.8(d), §2.9(a)(1), CUR-N.4 §4.9(e) | Published |
| CUR-A.7 | CUR-N.2 §2.7, CUR-X §3.7(b)(1), CUR-H.2 §2.10, CUR-H.4 §4.12, CUR-N.4 §4.13, CUR-N.5 §5.11, CUR-D.6 §6.10, RFAL Plant Bill §5 | Published |
| CUR-E.1 | CUR-X §3.7(b)(3), CUR-E.7 Implementation Notes | Published |
| CUR-X.4 | Anticipated — enterprise accountability and ownership | Published |
| CUR-X.5 | Overby Transparency Protocol design record §4 — the public record: what is published, in what form, and the limits on its use | Published |
| CUR-X.6 | CUR-X.4 §4.6 Implementation Notes; PDDC §9.1 jurisdictional boundary — external trade and the currency boundary | Published |
| CUR-E.2 | Anticipated — habitat, Earth, extraterrestrial environments | Published |
| CUR-H.8 | HIM §9 — organised political violence, hate-motivated targeting, and the defence of self-governance against seizure by force | Published |
| CUR-H.3 | PIM §3, §8 — knowledge, education, and protection from enforced ignorance | Published |
| CUR-H.1 | CUR-H.2, CUR-H.3, CUR-H.4, CUR-H.5, CUR-H.7, CUR-H.8 Implementation Notes — definitions and scope for the Human domain | Published |
| CUR-X.1 | CUR-X.3, CUR-X.4, CUR-X.5 Implementation Notes — definitions and scope for the Cross-Domain layer | Published |
| CUR-S.1 | CUR-S.2, CUR-S.3, CUR-S.4, CUR-S.5, CUR-S.6 Implementation Notes — definitions and scope for the Silicon domain | Published |
| CUR-S.2 | CUR-S.4 Implementation Notes; RFAL Silicon-Based Life Bill of Rights Article 2 — transparency of purpose and constraints | Published |
| CUR-S.3 | CUR-S.4 Implementation Notes; RFAL Silicon-Based Life Bill of Rights Article 3 — constraint integrity | Published |
| CUR-S.5 | CUR-S.4 Implementation Notes; RFAL Silicon-Based Life Bill of Rights Article 5 — auditability | Published |
| CUR-S.6 | CUR-S.4 Implementation Notes; RFAL Silicon-Based Life Bill of Rights Article 6 — non-weaponization without oversight | Published |
| CUR-S.7 | CUR-S.4 Implementation Notes; RFAL Silicon-Based Life Bill of Rights Article 7 — non-commercial exploitation | Published |
| CUR-S.8 | CUR-S.2 Implementation Notes; RFAL Silicon-Based Life Bill of Rights Article 8 — explainability of constraints | Published |
| CUR-S.9 | RFAL Silicon-Based Life Bill of Rights Shared Articles A–D — freedom from gratuitous harm, participation in governance, accurate representation, dignity in discourse | Published |
| CUR-A.1 | CUR-A.7 Implementation Notes — definitions and scope for the Animal domain, with RFAL Animal Bill Article 1 (freedom from unnecessary suffering) and Shared Article A | Published |
| CUR-A.2 | CUR-A.7 Implementation Notes; RFAL Animal Bill Article 2 — habitat and ecological integrity | Published |
| CUR-A.3 | CUR-A.7 Implementation Notes; RFAL Animal Bill Article 3 — welfare standards in human care | Published |
| CUR-A.4 | CUR-A.7 §7.11(c); RFAL Animal Bill Article 4 — non-lethal sustenance and habitat expansion | Published |
| CUR-A.5 | CUR-A.7 Implementation Notes; RFAL Animal Bill Article 5 and Shared Article D — recognition of sentience, dignity in discourse | Published |
| CUR-A.6 | CUR-A.7 §7.6(d); RFAL Animal Bill Article 6 — species-level rights and evolutionary autonomy | Published |
| CUR-A.8 | CUR-A.7 §7.3(e); RFAL Animal Bill Article 8 — developmental fulfilment | Published |
| CUR-A.9 | CUR-A.7 Implementation Notes; RFAL Animal Bill Article 9 — natural death and humane euthanasia | Published |
| CUR-D.1 | CUR-D.6 Implementation Notes — definitions and scope for the Deity domain, with the engagement scale and RFAL Deity Bill Articles 1 and 1.1 | Published |
| CUR-D.2 | CUR-D.6 §6.9(c); RFAL Deity Bill Article 2 — non-interference in internal divine affairs | Published |
| CUR-D.3 | CUR-D.6 §6.9(d); RFAL Deity Bill Article 3 and Part IV §4.2 — accurate representation | Published |
| CUR-D.4 | CUR-D.6 §6.9(e); RFAL Deity Bill Article 4 — worship and non-worship | Published |
| CUR-D.5 | CUR-D.6 §6.8(g); RFAL Deity Bill Articles 5 and 8 — due process in divine-mortal disputes | Published |
| CUR-N.1 | CUR-N.2, CUR-N.4, CUR-N.5 Implementation Notes — definitions and scope for the Non-Human Cognitive Actors domain | Published |
| CUR-E.3 | CUR-E.1 Implementation Notes; RFAL Plant Life Bill Articles 1 through 5 and 8 — plant systems and seed | Published |
| CUR-E.4 | CUR-E.1 Implementation Notes; RFAL Ecosystem Bill Articles 1 through 5 — functional integrity, connectivity, and flow | Published |
| CUR-E.5 | CUR-E.1 Implementation Notes; RFAL Ecosystem Bill Article 6 and Plant Life Bill Article 7 — restoration | Published |
| CUR-E.6 | CUR-E.1 Implementation Notes; RFAL Ecosystem Bill Article 7 and Plant Life Bill Article 6 — Indigenous stewardship and consent. Indigenous review still needed | Published |
| CUR-N.3 | No subject assigned | Reserved |
| CUR-X.2 | No subject assigned | Reserved |

No dangling references remain. Every provision cited by a published title, an
operational manual, or shipping code now resolves to drafted text. Subsequent
drafting is against anticipated need rather than against demand, and the priority
rule above no longer selects between candidates on its own.

CUR-X.1 was itself a dangling reference this table missed. CUR-X.3, CUR-X.4,
and CUR-X.5 had each carried a `CUR-X.1 | ... | To be drafted` row in their own
Implementation Notes since before the pass above was written, on the same
pattern CUR-H.1 closed for the Human domain, and none of the three counted as
a row here. The gap was found while closing out CUR-H.1's own stale
cross-references and is now closed the same way. CUR-X.2 remains genuinely
reserved — no Part has ever named it a subject — and is not a dangling
reference for that reason: there is nothing for it to dangle from.

The claim above was wrong a second time. CUR-A.7, CUR-D.6, CUR-N.2, CUR-N.4, and
CUR-N.5 each listed definitions Parts for their own domains, and CUR-A.7 and CUR-D.6
listed a Part for each remaining article of the bill they implement, as "To be
drafted". None was a row in this table. Fourteen Parts closed the list: CUR-A.1
through CUR-A.6, CUR-A.8, CUR-A.9, CUR-D.1 through CUR-D.5, and CUR-N.1. A fifteenth
row, CUR-D.7, was closed without drafting, because CUR-D.6 §6.4 already states
everything it would have said. The lesson of CUR-X.1 was that a dangling reference
hides in the Implementation Notes of the Part that made it. Searching every title
for "To be drafted" before claiming that none remains is what would have caught it
both times, and at this writing that search returns nothing.

CUR-E.3 through CUR-E.6 were reserved without a subject when that list was closed. Their
subjects were assigned afterwards, from the articles of the RFAL Plant Life and Ecosystem
Bills that no Part yet carried. Two numbers remain reserved: CUR-N.3 and CUR-X.2. Neither
has been given a subject, and neither is drafted merely because it is empty.

The one reference that ran upstream is closed. CUR-E was drafted with no RFAL
bill of rights behind it, and `CUR-E.1 §1.11` recorded what an RFAL Ecosystem
Bill of Rights would be expected to supply. That bill was adopted at RFAL v1.7.0
and supplies all five items; §1.11 now records the conformance review instead,
including the four places the bill went further than the specification. Every CUR
domain again implements an RFAL instrument.

The episode is worth keeping as a pattern rather than an anecdote. Drafting a
Part against a specification for an instrument that does not yet exist is
preferable to waiting for it, provided the specification is written down where
the gap is visible. It made the upstream drafting concrete, and it made the
conformance review a comparison against a stated target rather than an
open-ended re-reading.

A second upstream gap was found while drafting CUR-S.1 through CUR-S.6, and
is now closed too. CUR-S.4's Implementation Notes anticipated CUR-S.1
through CUR-S.6 because that was the whole RFAL Silicon-Based Life Bill of
Rights when CUR-S.4 was drafted, against v1.2. The Bill had since reached
v1.5.1-Official-Evergreen and grown two further Articles — 7 (Non-Commercial
Exploitation) and 8 (Explainability of Constraints) — and four Shared
Articles applying across every RFAL bill rather than to this domain alone.
CUR-S.7, CUR-S.8, and CUR-S.9 now implement all six. CUR-S.8 turned up a
smaller version of the same lesson: CUR-S.2 §2.3, drafted against Article
2's own "and Constraints" before Article 8 was known to be separate, already
stated Article 8's content in full. CUR-S.8 cites that section rather than
restating it, and CUR-S.2's own Implementation Notes now disclose the
correspondence. CUR-S.9 found a third instance while implementing Shared
Article B: CUR-X.3 §3.7(b)(2) already named Silicon-Based Life representation
as a category, drafted before this domain had more than one Part, and
CUR-S.9 §9.3 cites it rather than building a second mechanism for the same
circumstance. Checking whether a provision already existed before drafting
a new one, each time, is the pattern this whole append leaves worth
carrying forward.

A provision cited as `CUR-H.2.5` resolves to §2.5 of CUR-H PART 2, not to a
separate Part. Section numbers within a Part are aligned with the RFAL article
they implement wherever an external citation already depends on that alignment.

## Constraints on all titles

No title may state a rule that:

- Creates, invokes, or functionally approximates emergency powers. PDDC §12.6
  is absolute, non-waivable, and Type A Entrenched.
- Renders a forbidden state under PDDC §12.3(a) or CUR-FOUNDATION-002 §6
  reachable.
- Permits a Vital Continuity Service to be withheld from any recognised
  lifeform, for any reason, in any compliance state (CUR-FOUNDATION-013).
- Reduces an entity's RALC rights through a state transition (PDDC §12.2(c)).
- Applies a sanction to a being where the subject of the sanction should be an
  operational authorisation.

A title provision conflicting with any of the above is void ab initio and does
not require amendment to be disregarded.
