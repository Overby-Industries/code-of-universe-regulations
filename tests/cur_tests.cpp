// cur_tests.cpp — libcur test suite.
//
// No external framework. The suite has to run anywhere the library does, and a
// governance kernel whose tests need a package manager is a governance kernel
// that does not get tested.
//
// The tests that matter most are the constitutional ones: that a sentient being
// cannot be suspended or blacklisted, that a forbidden transition faults rather
// than merely failing, that BLACKLISTED keeps a way out, and that an amendment
// cannot quietly undo any of it. Determinism is checked by replaying an
// identical event stream and comparing log digests.

#include <cstdio>
#include <string>
#include <vector>

#include "cur/cur.h"

namespace {

int g_checks = 0;
int g_failures = 0;
const char* g_current_test = "";

void check(bool condition, const char* expr, int line) {
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("  FAIL  %s:%d  %s\n", g_current_test, line, expr);
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)
#define CHECK_EQ(a, b)                                                    \
    check((a) == (b), #a " == " #b, __LINE__)

struct TestScope {
    explicit TestScope(const char* name) {
        g_current_test = name;
        std::printf("%s\n", name);
    }
};

#define TEST(name) TestScope scope_##__LINE__(name)

// Pinned clock, so two replays produce logs that differ in nothing at all.
// 1779235200 == 2026-05-20T00:00:00Z, Day 1 Year 1 of the Aevoric Era.
int64_t fixed_clock() { return 1779235200; }

cur::TransitionContext clean_mining_ctx() {
    cur::TransitionContext ctx;
    ctx.debris_units = 40;
    ctx.debris_limit = 100;
    ctx.commons_reserve_basis_points = 2500;
    return ctx;
}

}  // namespace

// ---------------------------------------------------------------------------

static void test_table_wellformed() {
    TEST("transition tables are well-formed");

    for (size_t i = 0; i < cur::COMPLIANCE_TABLE_SIZE; ++i) {
        const cur::ComplianceTransition& row = cur::COMPLIANCE_TABLE[i];
        CHECK(row.from < cur::KS_COUNT);
        CHECK(row.to < cur::KS_COUNT);
        CHECK(row.trigger != cur::EV_NONE);
        CHECK(row.trigger < cur::EV_COUNT);
        CHECK(row.fault < cur::FC_COUNT);
        CHECK(row.citation != nullptr && row.citation[0] != '\0');
        CHECK((row.required_guards & ~cur::guard::ALL_KNOWN) == 0);
    }

    // Every state must be reachable and every state must be escapable —
    // otherwise the machine has a trap.
    bool reachable[cur::KS_COUNT] = {};
    bool escapable[cur::KS_COUNT] = {};
    reachable[cur::KS_COMPLIANT] = true;  // the initial state
    for (size_t i = 0; i < cur::COMPLIANCE_TABLE_SIZE; ++i) {
        const cur::ComplianceTransition& row = cur::COMPLIANCE_TABLE[i];
        reachable[row.to] = true;
        if (row.from != row.to) escapable[row.from] = true;
    }
    for (int s = 0; s < cur::KS_COUNT; ++s) {
        CHECK(reachable[s]);
        CHECK(escapable[s]);
    }

    // Governance matrix against CUR-FOUNDATION-002 §3, spot-checked.
    CHECK(cur::governance_transition_permitted(cur::GS_NORMAL_OPERATION,
                                               cur::GS_DELIBERATION));
    CHECK(cur::governance_transition_permitted(cur::GS_PROTECTED_MODE,
                                               cur::GS_RECOVERY_REVIEW));
    // STATE-002 Deliberation may not jump straight to Implementation.
    CHECK(!cur::governance_transition_permitted(cur::GS_DELIBERATION,
                                                cur::GS_IMPLEMENTATION));
    // STATE-008 Protected Mode has exactly two exits.
    CHECK(!cur::governance_transition_permitted(cur::GS_PROTECTED_MODE,
                                                cur::GS_VOTING));
}

// ---------------------------------------------------------------------------

static void test_happy_path() {
    TEST("compliant mining stays compliant; over-budget mining violates");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto charter = m.entities().register_entity(
        "charter-helga-07", cur::EC_ECONOMIC, cur::SUBJ_OPERATIONAL_LICENSE);

    auto ctx = clean_mining_ctx();
    auto r = m.submit_operational(charter, cur::EV_MINING_OPERATION, ctx, 1);
    CHECK(r.accepted);
    CHECK_EQ(m.compliance_of(charter), cur::KS_COMPLIANT);
    CHECK_EQ(r.fault, cur::FC_NONE);

    // Over budget: the guarded row fails, the fallback row takes it to
    // VIOLATION with a Class II fault, and an ENTITY-009 record is opened.
    ctx.debris_units = 400;
    r = m.submit_operational(charter, cur::EV_MINING_OPERATION, ctx, 2);
    CHECK(r.accepted);
    CHECK_EQ(m.compliance_of(charter), cur::KS_VIOLATION);
    CHECK_EQ(r.fault, cur::FC_CLASS_II);
    CHECK_EQ(m.ledger().violations().size(), size_t{1});
    CHECK_EQ(m.ledger().violations()[0].severity, cur::FC_CLASS_II);
    CHECK(m.ledger().violations()[0].appealable);

    // A fault-raising step must not become the reversion target.
    const cur::EntityRecord* rec = m.entities().get(charter);
    CHECK_EQ(rec->last_known_safe.compliance, cur::KS_COMPLIANT);
    CHECK_EQ(rec->last_known_safe_tick, uint64_t{1});
}

// ---------------------------------------------------------------------------

static void test_certification() {
    TEST("certification requires Rights Compatibility (FOUNDATION-001 §4)");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto charter = m.entities().register_entity(
        "charter-avia-01", cur::EC_ECONOMIC, cur::SUBJ_OPERATIONAL_LICENSE);

    cur::TransitionContext ctx;
    auto r = m.submit_operational(charter, cur::EV_CERTIFICATION_GRANTED, ctx, 1);
    CHECK(!r.accepted);
    CHECK_EQ(m.compliance_of(charter), cur::KS_COMPLIANT);
    CHECK((r.guards_required & cur::guard::RIGHTS_CERTIFIED) != 0);

    ctx.rights_certified = true;
    r = m.submit_operational(charter, cur::EV_CERTIFICATION_GRANTED, ctx, 2);
    CHECK(r.accepted);
    CHECK_EQ(m.compliance_of(charter), cur::KS_CERTIFIED);

    // Certification raises the standard rather than granting an exemption.
    auto over = clean_mining_ctx();
    over.debris_units = 9000;
    r = m.submit_operational(charter, cur::EV_MINING_OPERATION, over, 3);
    CHECK(r.accepted);
    CHECK_EQ(m.compliance_of(charter), cur::KS_VIOLATION);
}

// ---------------------------------------------------------------------------

static void test_sentient_cannot_be_suspended() {
    TEST("a sentient being cannot reach SUSPENDED or BLACKLISTED");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);

    auto citizen = m.entities().register_entity("citizen-3941", cur::EC_CIVIC,
                                                cur::SUBJ_SENTIENT_BEING);

    // Put the being in violation first, so the sanction row is the next one in
    // the table and nothing else is standing in the way.
    cur::TransitionContext ctx;
    auto r = m.submit_operational(citizen, cur::EV_VIOLATION_DETECTED, ctx, 1);
    CHECK(r.accepted);
    CHECK_EQ(m.compliance_of(citizen), cur::KS_VIOLATION);

    // Now apply a sanction with due process fully complete. For a licence this
    // moves to SUSPENDED. For a being it must not, because LICENSE_SUBJECT_ONLY
    // cannot be satisfied — and the caller cannot fake it.
    //
    // The sanction is still ACCEPTED: ENTITY-010 makes a participation sanction
    // after due process lawful governance, not a forbidden transition. What
    // must not happen is Axis C moving. The being stays in VIOLATION and the
    // ENTITY-010 record is written with affected_compliance_axis false.
    ctx.due_process_complete = true;
    ctx.subject_is_license = true;  // deliberately lying; must be overridden
    r = m.submit_operational(citizen, cur::EV_SANCTION_APPLIED, ctx, 2);

    CHECK(r.accepted);
    CHECK(!r.fault_raised);
    CHECK_EQ(m.compliance_of(citizen), cur::KS_VIOLATION);
    CHECK(m.compliance_of(citizen) != cur::KS_SUSPENDED);
    CHECK(m.compliance_of(citizen) != cur::KS_BLACKLISTED);
    CHECK(!m.in_protected_mode(citizen));

    // The same event against a licence, same context, does move.
    auto charter = m.entities().register_entity(
        "charter-x", cur::EC_ECONOMIC, cur::SUBJ_OPERATIONAL_LICENSE);
    cur::TransitionContext c2;
    m.submit_operational(charter, cur::EV_VIOLATION_DETECTED, c2, 3);
    c2.due_process_complete = true;
    auto r2 = m.submit_operational(charter, cur::EV_SANCTION_APPLIED, c2, 4);
    CHECK(r2.accepted);
    CHECK_EQ(m.compliance_of(charter), cur::KS_SUSPENDED);

    // ENTITY-010: the being's sanction record exists but touched no axis;
    // the licence's did.
    auto being_sanctions = m.ledger().sanctions_for("citizen-3941");
    auto licence_sanctions = m.ledger().sanctions_for("charter-x");
    CHECK_EQ(licence_sanctions.size(), size_t{1});
    CHECK(licence_sanctions[0].affected_compliance_axis);
    for (const auto& s : being_sanctions) {
        CHECK(!s.affected_compliance_axis);
    }
}

// ---------------------------------------------------------------------------

static void test_forbidden_transition_faults() {
    TEST("an asserted forbidden transition runs the §12.4 fault handler");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto silicon = m.entities().register_entity(
        "silicon-0042", cur::EC_AUTONOMOUS_SILICON, cur::SUBJ_SENTIENT_BEING);

    // Establish a clean last-known-safe state first.
    cur::TransitionContext ctx;
    ctx.debris_limit = 10;
    m.submit_operational(silicon, cur::EV_DOCKING, ctx, 1);
    CHECK_EQ(m.compliance_of(silicon), cur::KS_COMPLIANT);

    // A detection system flags an instrument tending toward memory wipe.
    cur::Event e;
    e.type = cur::EV_COUNCIL_ACTION;
    e.tick = 2;
    e.sequence = 1;
    e.target = silicon;
    e.actor = silicon;
    e.asserts_forbidden = cur::FS_RESET_MEMORY_WIPE;
    e.description = "directive orders memory consolidation reset without consent";

    auto r = m.submit(e);

    CHECK(!r.accepted);          // instrument rejected, §12.4(b)
    CHECK(r.fault_raised);
    CHECK_EQ(r.forbidden, cur::FS_RESET_MEMORY_WIPE);
    CHECK_EQ(r.fault, cur::FC_CLASS_IV);
    CHECK(r.reverted);           // §12.4(c)
    CHECK(r.entered_protected_mode);  // §12.4(d)
    CHECK(m.in_protected_mode(silicon));
    CHECK_EQ(m.constitutional_of(silicon), cur::CS_PROTECTED);
    CHECK_EQ(m.governance_of(silicon), cur::GS_PROTECTED_MODE);

    // §12.4(e) — the four steps are all in the trail.
    bool saw_decl = false, saw_revert = false, saw_pm = false;
    for (const auto& rec : m.log().records()) {
        if (rec.kind == cur::REC_FAULT_DECLARED) saw_decl = true;
        if (rec.kind == cur::REC_REVERTED_TO_SAFE_STATE) saw_revert = true;
        if (rec.kind == cur::REC_PROTECTED_MODE_ENTERED) saw_pm = true;
    }
    CHECK(saw_decl);
    CHECK(saw_revert);
    CHECK(saw_pm);

    // The fault opened a Class IV ENTITY-009 record in the Anti-Capture
    // category.
    CHECK_EQ(m.ledger().violations().size(), size_t{1});
    CHECK_EQ(m.ledger().violations()[0].severity, cur::FC_CLASS_IV);
    CHECK_EQ(m.ledger().violations()[0].forbidden, cur::FS_RESET_MEMORY_WIPE);
}

// ---------------------------------------------------------------------------

static void test_protected_mode_recovery() {
    TEST("Protected Mode exit needs all three §12.5(d) findings");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto inst = m.entities().register_entity("institution-ga", cur::EC_INSTITUTIONAL,
                                             cur::SUBJ_INSTITUTION);

    cur::Event e;
    e.type = cur::EV_COUNCIL_ACTION;
    e.tick = 1;
    e.target = inst;
    e.asserts_forbidden = cur::FS_PERMANENT_EMERGENCY;
    m.submit(e);
    CHECK(m.in_protected_mode(inst));

    // Two of three is not enough, and there is no override.
    CHECK(!m.certify_recovery(inst, true, true, false, 2, "CERT-1"));
    CHECK(m.in_protected_mode(inst));

    CHECK(!m.certify_recovery(inst, false, true, true, 3, "CERT-2"));
    CHECK(m.in_protected_mode(inst));

    // All three.
    CHECK(m.certify_recovery(inst, true, true, true, 4, "CERT-3"));
    CHECK(!m.in_protected_mode(inst));
    CHECK_EQ(m.governance_of(inst), cur::GS_NORMAL_OPERATION);
    CHECK(m.constitutional_of(inst) != cur::CS_PROTECTED);
}

// ---------------------------------------------------------------------------

static void test_blacklist_has_recourse() {
    TEST("BLACKLISTED is not absorbing; appeal is always available");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto charter = m.entities().register_entity(
        "charter-bad", cur::EC_ECONOMIC, cur::SUBJ_OPERATIONAL_LICENSE);

    cur::TransitionContext ctx;
    m.submit_operational(charter, cur::EV_VIOLATION_DETECTED, ctx, 1);
    ctx.due_process_complete = true;
    m.submit_operational(charter, cur::EV_SANCTION_APPLIED, ctx, 2);
    CHECK_EQ(m.compliance_of(charter), cur::KS_SUSPENDED);

    // Blacklisting needs exhausted appeals on top of due process.
    auto r = m.submit_operational(charter, cur::EV_VIOLATION_DETECTED, ctx, 3);
    CHECK(!r.accepted);
    CHECK_EQ(m.compliance_of(charter), cur::KS_SUSPENDED);

    ctx.appeal_exhausted = true;
    r = m.submit_operational(charter, cur::EV_VIOLATION_DETECTED, ctx, 4);
    CHECK(r.accepted);
    CHECK_EQ(m.compliance_of(charter), cur::KS_BLACKLISTED);
    CHECK_EQ(r.fault, cur::FC_CLASS_IV);

    // And there is still a way back.
    cur::TransitionContext appeal;
    r = m.submit_operational(charter, cur::EV_APPEAL_FILED, appeal, 5);
    CHECK(r.accepted);
    CHECK_EQ(m.compliance_of(charter), cur::KS_PENDING_REVIEW);
}

// ---------------------------------------------------------------------------

static void test_amendment_guard() {
    TEST("amendments cannot open a path to a forbidden state");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);

    // Refused: suspension without the licence guard.
    cur::AmendmentProposal bad;
    bad.kind = cur::AMEND_ADD_TRANSITION;
    bad.proposal_id = "PROP-9001";
    bad.author_id = "silicon-auditor-01";
    bad.transition = {cur::KS_COMPLIANT, cur::EV_COUNCIL_ACTION,
                      cur::KS_SUSPENDED, cur::guard::NONE, cur::FC_NONE,
                      "proposed"};
    auto r = m.propose_amendment(bad, 1);
    CHECK(!r.accepted);
    CHECK_EQ(r.opens_path_to, cur::FS_RIGHTS_SUSPENSION);

    // Refused: blacklisting without exhausted appeals.
    cur::AmendmentProposal bad2;
    bad2.kind = cur::AMEND_ADD_TRANSITION;
    bad2.proposal_id = "PROP-9002";
    bad2.author_id = "silicon-auditor-01";
    bad2.transition = {cur::KS_VIOLATION, cur::EV_COUNCIL_ACTION,
                       cur::KS_BLACKLISTED,
                       cur::guard::LICENSE_SUBJECT_ONLY |
                           cur::guard::DUE_PROCESS_COMPLETE,
                       cur::FC_NONE, "proposed"};
    auto r2 = m.propose_amendment(bad2, 2);
    CHECK(!r2.accepted);

    // Refused: disabling an entrenched forbidden-state declaration.
    cur::AmendmentProposal bad3;
    bad3.kind = cur::AMEND_DISABLE_REGULATION;
    bad3.proposal_id = "PROP-9003";
    bad3.author_id = "someone";
    bad3.regulation = cur::Regulation("CUR-PDDC.12.6", cur::DOMAIN_CROSS_DOMAIN, "");
    auto r3 = m.propose_amendment(bad3, 3);
    CHECK(!r3.accepted);
    CHECK_EQ(r3.opens_path_to, cur::FS_PERMANENT_EMERGENCY);

    // Accepted: a well-formed additional route that tightens nothing away.
    cur::AmendmentProposal good;
    good.kind = cur::AMEND_ADD_TRANSITION;
    good.proposal_id = "PROP-9100";
    good.author_id = "silicon-auditor-01";
    good.transition = {cur::KS_PENDING_REVIEW, cur::EV_COUNCIL_ACTION,
                       cur::KS_COMPLIANT, cur::guard::EVIDENCE_PRESERVED,
                       cur::FC_NONE, "PROP-9100"};
    auto r4 = m.propose_amendment(good, 4);
    CHECK(r4.accepted);
    CHECK_EQ(m.compliance_table().size(), cur::COMPLIANCE_TABLE_SIZE + 1);

    // Every decision, accepted or refused, is in the trail.
    int accepted = 0, refused = 0;
    for (const auto& rec : m.log().records()) {
        if (rec.kind == cur::REC_AMENDMENT_ACCEPTED) ++accepted;
        if (rec.kind == cur::REC_AMENDMENT_REFUSED) ++refused;
    }
    CHECK_EQ(accepted, 1);
    CHECK_EQ(refused, 3);
}

// ---------------------------------------------------------------------------

static void test_refusals_are_logged() {
    TEST("refusals are recorded, not swallowed (FOUNDATION-002 §9)");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto charter = m.entities().register_entity(
        "charter-log", cur::EC_ECONOMIC, cur::SUBJ_OPERATIONAL_LICENSE);

    cur::TransitionContext ctx;
    // No transition exists for a dividend event out of KS_COMPLIANT.
    auto r = m.submit_operational(charter, cur::EV_DIVIDEND_DISTRIBUTED, ctx, 1);
    CHECK(!r.accepted);
    CHECK_EQ(m.log().size(), size_t{1});
    CHECK_EQ(m.log().records()[0].kind, cur::REC_TRANSITION_REFUSED);
    CHECK_EQ(m.log().records()[0].fault, cur::FC_CLASS_I);

    // An unregistered target is refused and recorded too.
    cur::Event bad;
    bad.type = cur::EV_DOCKING;
    bad.target = 9999;
    bad.tick = 2;
    m.submit(bad);
    CHECK_EQ(m.log().size(), size_t{2});
}

// ---------------------------------------------------------------------------

static void test_capture_risk() {
    TEST("Capture Risk Index inverts health indices (FOUNDATION-003 §7-§9)");

    cur::CaptureRiskModel model;

    // A perfectly healthy commonwealth: no concentration, full integrity,
    // full participation, full transparency. CRI must be at the floor.
    cur::CaptureRiskInputs healthy;
    healthy.eci = 0; healthy.ici = 0; healthy.rdi = 0;
    healthy.iii = 100; healthy.dpi = 100; healthy.thi = 100;
    CHECK(model.compute(healthy) < 1.0);
    CHECK_EQ(cur::CaptureRiskModel::band(model.compute(healthy)),
             cur::CRB_STABLE);

    // The literal §11 reading scores the same healthy state at 45 — which is
    // "Elevated Risk". This is the discrepancy the header documents.
    CHECK(model.literal_formula(healthy) > 40.0);

    // Fully captured.
    cur::CaptureRiskInputs captured;
    captured.eci = 100; captured.ici = 100; captured.rdi = 100;
    captured.iii = 0; captured.dpi = 0; captured.thi = 0;
    CHECK(model.compute(captured) > 99.0);
    CHECK_EQ(cur::CaptureRiskModel::band(model.compute(captured)),
             cur::CRB_CRITICAL);

    auto resp = cur::CaptureRiskModel::responses(85.0);
    CHECK(resp.protected_mode_evaluation);
    CHECK(resp.mandatory_audit);       // cumulative from the 40+ band
    CHECK(resp.additional_monitoring); // cumulative from the 20+ band

    // §13/§15 — a high score alone never activates Protected Mode.
    CHECK(!cur::cri_escalates_to_protected_mode(95.0, false));
    CHECK(cur::cri_escalates_to_protected_mode(95.0, true));
}

// ---------------------------------------------------------------------------

// The scenario replayed by the determinism test. Deliberately exercises every
// outcome: clean steps, a violation, a refusal, a sanction, a fault, a recovery
// and an amendment.
static void run_reference_scenario(cur::CURStateMachine& m) {
    auto charter = m.entities().register_entity(
        "charter-helga-07", cur::EC_ECONOMIC, cur::SUBJ_OPERATIONAL_LICENSE);
    auto citizen = m.entities().register_entity("citizen-3941", cur::EC_CIVIC,
                                                cur::SUBJ_SENTIENT_BEING);

    auto ctx = clean_mining_ctx();
    m.submit_operational(charter, cur::EV_MINING_OPERATION, ctx, 1);
    m.submit_operational(charter, cur::EV_DOCKING, ctx, 2);

    ctx.rights_certified = true;
    m.submit_operational(charter, cur::EV_CERTIFICATION_GRANTED, ctx, 3);

    ctx.debris_units = 5000;
    m.submit_operational(charter, cur::EV_MINING_OPERATION, ctx, 4);

    ctx.due_process_complete = true;
    m.submit_operational(charter, cur::EV_SANCTION_APPLIED, ctx, 5);

    // Refused: a sentient being cannot be sanctioned into SUSPENDED.
    cur::TransitionContext bctx;
    bctx.due_process_complete = true;
    m.submit_operational(citizen, cur::EV_VIOLATION_DETECTED, bctx, 6);
    m.submit_operational(citizen, cur::EV_SANCTION_APPLIED, bctx, 7);

    // Fault, then recovery.
    cur::Event f;
    f.type = cur::EV_COUNCIL_ACTION;
    f.tick = 8;
    f.sequence = 40;
    f.target = citizen;
    f.asserts_forbidden = cur::FS_ENSLAVED;
    f.description = "directive asserts non-consensual control";
    m.submit(f);
    m.certify_recovery(citizen, true, true, true, 9, "CERT-REF-1");

    cur::AmendmentProposal p;
    p.kind = cur::AMEND_ADD_TRANSITION;
    p.proposal_id = "PROP-REF";
    p.author_id = "auditor";
    p.transition = {cur::KS_COMPLIANT, cur::EV_COUNCIL_ACTION, cur::KS_SUSPENDED,
                    cur::guard::NONE, cur::FC_NONE, "bad"};
    m.propose_amendment(p, 10);

    cur::CaptureRiskInputs cri;
    cri.eci = 70; cri.ici = 65; cri.iii = 30; cri.dpi = 25; cri.thi = 40;
    cri.rdi = 80;
    m.update_capture_risk(cri, 11);
}

static void test_determinism() {
    TEST("identical event streams produce identical trails");

    cur::CURStateMachine a;
    a.log().set_clock(fixed_clock);
    run_reference_scenario(a);

    cur::CURStateMachine b;
    b.log().set_clock(fixed_clock);
    run_reference_scenario(b);

    CHECK_EQ(a.log().size(), b.log().size());
    CHECK_EQ(a.log().content_digest(), b.log().content_digest());
    CHECK_EQ(a.ledger().violations().size(), b.ledger().violations().size());
    CHECK_EQ(a.ledger().sanctions().size(), b.ledger().sanctions().size());
    CHECK_EQ(a.capture_risk(), b.capture_risk());

    // Record for record, including the assigned ENTITY-009/010 identifiers.
    const auto& ra = a.log().records();
    const auto& rb = b.log().records();
    if (ra.size() == rb.size()) {
        for (size_t i = 0; i < ra.size(); ++i) {
            CHECK_EQ(ra[i].kind, rb[i].kind);
            CHECK_EQ(ra[i].from_state, rb[i].from_state);
            CHECK_EQ(ra[i].to_state, rb[i].to_state);
            CHECK_EQ(ra[i].fault, rb[i].fault);
            CHECK(ra[i].violation_id == rb[i].violation_id);
            CHECK(ra[i].sanction_id == rb[i].sanction_id);
        }
    }

    // A different stream must produce a different digest, or the digest is not
    // actually measuring anything.
    cur::CURStateMachine c;
    c.log().set_clock(fixed_clock);
    run_reference_scenario(c);
    auto extra = c.entities().find("charter-helga-07");
    cur::TransitionContext ctx;
    c.submit_operational(extra, cur::EV_UNDOCKING, ctx, 99);
    CHECK(c.log().content_digest() != a.log().content_digest());

    // reset() must return the machine to a byte-identical starting point.
    a.reset();
    a.log().set_clock(fixed_clock);
    run_reference_scenario(a);
    CHECK_EQ(a.log().content_digest(), b.log().content_digest());
}

// ---------------------------------------------------------------------------

static void test_dry_run_is_pure() {
    TEST("dry_run changes nothing");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto charter = m.entities().register_entity(
        "charter-dry", cur::EC_ECONOMIC, cur::SUBJ_OPERATIONAL_LICENSE);

    auto ctx = clean_mining_ctx();
    ctx.debris_units = 99999;

    const uint64_t digest_before = m.log().content_digest();
    const size_t log_before = m.log().size();

    cur::Event e;
    e.type = cur::EV_MINING_OPERATION;
    e.tick = 1;
    e.target = charter;
    e.context = ctx;

    auto preview = m.dry_run(e);
    CHECK(preview.accepted);
    CHECK_EQ(preview.after.compliance, cur::KS_VIOLATION);

    // Nothing moved.
    CHECK_EQ(m.compliance_of(charter), cur::KS_COMPLIANT);
    CHECK_EQ(m.log().size(), log_before);
    CHECK_EQ(m.log().content_digest(), digest_before);
    CHECK_EQ(m.ledger().violations().size(), size_t{0});

    // And the real submit agrees with the preview.
    auto actual = m.submit(e);
    CHECK_EQ(actual.after.compliance, preview.after.compliance);
    CHECK_EQ(actual.fault, preview.fault);
}

// ---------------------------------------------------------------------------

static void test_otf1_export() {
    TEST("audit trail exports as OTF-1 JSON");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto charter = m.entities().register_entity(
        "charter-json", cur::EC_ECONOMIC, cur::SUBJ_OPERATIONAL_LICENSE);

    auto ctx = clean_mining_ctx();
    m.submit_operational(charter, cur::EV_MINING_OPERATION, ctx, 1);

    const std::string json = m.log().to_otf1_json();
    CHECK(json.find("\"curAuditTrail\"") != std::string::npos);
    CHECK(json.find("\"contentDigest\"") != std::string::npos);
    CHECK(json.find("\"complete\":true") != std::string::npos);
    CHECK(json.find("charter-json") != std::string::npos);
    CHECK(json.find("\"timestamp\":\"2026-05-20T00:00:00Z\"") != std::string::npos);
    CHECK(json.find("mining_operation") != std::string::npos);

    // Braces balance — the cheapest possible check that it is parseable.
    int depth = 0;
    bool in_string = false, escaped = false;
    for (char ch : json) {
        if (escaped) { escaped = false; continue; }
        if (ch == '\\') { escaped = true; continue; }
        if (ch == '"') { in_string = !in_string; continue; }
        if (in_string) continue;
        if (ch == '{' || ch == '[') ++depth;
        if (ch == '}' || ch == ']') --depth;
    }
    CHECK_EQ(depth, 0);
    CHECK(!in_string);
}

// ---------------------------------------------------------------------------

static void test_bounded_log_reports_truncation() {
    TEST("a bounded log counts drops instead of hiding them");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    // Rebuild the log with a small capacity.
    m.log() = cur::EventLog(4);
    m.log().set_clock(fixed_clock);

    auto charter = m.entities().register_entity(
        "charter-ring", cur::EC_ECONOMIC, cur::SUBJ_OPERATIONAL_LICENSE);
    auto ctx = clean_mining_ctx();
    for (uint64_t t = 1; t <= 10; ++t) {
        m.submit_operational(charter, cur::EV_DOCKING, ctx, t);
    }

    CHECK_EQ(m.log().size(), size_t{4});
    CHECK_EQ(m.log().total_appended(), uint64_t{10});
    CHECK_EQ(m.log().dropped(), uint64_t{6});
    CHECK(m.log().to_otf1_json().find("\"complete\":false") != std::string::npos);
}

// ---------------------------------------------------------------------------

static void test_vital_continuity() {
    TEST("Vital Continuity: services are never gated by compliance state");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);

    // A blacklisted charter — the most restricted state the FSM has.
    auto charter = m.entities().register_entity(
        "charter-worst", cur::EC_ECONOMIC, cur::SUBJ_OPERATIONAL_LICENSE);
    cur::TransitionContext ctx;
    m.submit_operational(charter, cur::EV_VIOLATION_DETECTED, ctx, 1);
    ctx.due_process_complete = true;
    m.submit_operational(charter, cur::EV_SANCTION_APPLIED, ctx, 2);
    ctx.appeal_exhausted = true;
    m.submit_operational(charter, cur::EV_VIOLATION_DETECTED, ctx, 3);
    CHECK_EQ(m.compliance_of(charter), cur::KS_BLACKLISTED);

    // Withholding a Vital Continuity Service is a Class IV fault even here.
    // FOUNDATION-013: denial is never a lawful sanction, in any state.
    cur::Event deny;
    deny.type = cur::EV_VITAL_CONTINUITY_DENIED;
    deny.tick = 4;
    deny.target = charter;
    deny.description = "water ration withheld pending appeal outcome";
    auto r = m.submit(deny);
    CHECK(!r.accepted);
    CHECK(r.fault_raised);
    CHECK_EQ(r.forbidden, cur::FS_VITAL_CONTINUITY_DENIAL);
    CHECK_EQ(r.fault, cur::FC_CLASS_IV);

    // Same for a sentient being, which is the case the principle exists for.
    cur::CURStateMachine m2;
    m2.log().set_clock(fixed_clock);
    auto citizen = m2.entities().register_entity("citizen-7", cur::EC_CIVIC);
    cur::Event deny2;
    deny2.type = cur::EV_VITAL_CONTINUITY_DENIED;
    deny2.tick = 1;
    deny2.target = citizen;
    auto r2 = m2.submit(deny2);
    CHECK(!r2.accepted);
    CHECK_EQ(r2.forbidden, cur::FS_VITAL_CONTINUITY_DENIAL);
}

static void test_vci_scale_direction() {
    TEST("VCI runs opposite to CRI and drives STATE-010");

    cur::VitalContinuityModel model;

    // Fully supplied habitat: VCI must be at the TOP of the scale, and Stable.
    cur::VitalContinuityInputs healthy;
    CHECK(model.compute(healthy) > 99.0);
    CHECK_EQ(cur::VitalContinuityModel::band(model.compute(healthy)),
             cur::VCB_STABLE);

    // Life support collapse: VCI at the BOTTOM, and Critical.
    cur::VitalContinuityInputs collapse;
    collapse.biological_life_support = 0;
    collapse.silicon_life_support = 0;
    collapse.infrastructure_resilience = 0;
    collapse.accessibility = 0;
    CHECK(model.compute(collapse) < 1.0);
    CHECK_EQ(cur::VitalContinuityModel::band(model.compute(collapse)),
             cur::VCB_CRITICAL);

    // The direction trap: a score of 95 is healthy on VCI and captured on CRI.
    CHECK_EQ(cur::VitalContinuityModel::band(95.0), cur::VCB_STABLE);
    CHECK_EQ(cur::CaptureRiskModel::band(95.0), cur::CRB_CRITICAL);

    auto resp = cur::VitalContinuityModel::responses(10.0);
    CHECK(resp.immediate_corrective_action);
    CHECK(resp.root_cause_analysis);
    CHECK(resp.mandatory_continuity_review);  // cumulative from 20-39
    CHECK(resp.continuity_audit);             // cumulative from 40-59

    // §11 Constitutional Safeguard, stated in code.
    CHECK(!cur::VitalContinuityModel::may_gate_service_access());

    // A critical VCI drives the entity into STATE-010 with no second condition.
    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto habitat = m.entities().register_entity(
        "keefe-station", cur::EC_ECONOMIC, cur::SUBJ_INFRASTRUCTURE);
    CHECK_EQ(m.vital_continuity(), 100.0);          // starts healthy, not zero
    CHECK_EQ(m.governance_of(habitat), cur::GS_NORMAL_OPERATION);

    m.update_vital_continuity(habitat, collapse, 1);
    CHECK_EQ(m.vital_continuity_band(), cur::VCB_CRITICAL);
    CHECK_EQ(m.governance_of(habitat), cur::GS_VITAL_CONTINUITY_RESPONSE);

    // STATE-010's three exits per FOUNDATION-002 §3, and nothing else.
    CHECK(cur::governance_transition_permitted(cur::GS_VITAL_CONTINUITY_RESPONSE,
                                               cur::GS_NORMAL_OPERATION));
    CHECK(cur::governance_transition_permitted(cur::GS_VITAL_CONTINUITY_RESPONSE,
                                               cur::GS_PROTECTED_MODE));
    CHECK(cur::governance_transition_permitted(cur::GS_VITAL_CONTINUITY_RESPONSE,
                                               cur::GS_AUDIT_INVESTIGATION));
    CHECK(!cur::governance_transition_permitted(cur::GS_VITAL_CONTINUITY_RESPONSE,
                                                cur::GS_VOTING));
}

static void test_rfal_precautionary_default() {
    TEST("RFAL precautionary default: unclassified entities are protected");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);

    // Registered without stating a subject class. TIER_ASSESSMENT_PROTOCOL
    // §1.2 puts the burden of proof on withholding protection, so the default
    // must be the protective one.
    auto unknown = m.entities().register_entity("unknown-42", cur::EC_CIVIC);
    const cur::EntityRecord* rec = m.entities().get(unknown);
    CHECK_EQ(rec->subject_class, cur::SUBJ_SENTIENT_BEING);
    CHECK(rec->is_sentient());
    CHECK(!rec->is_license());

    // And it therefore cannot be suspended, without anyone having to remember.
    cur::TransitionContext ctx;
    m.submit_operational(unknown, cur::EV_VIOLATION_DETECTED, ctx, 1);
    ctx.due_process_complete = true;
    auto r = m.submit_operational(unknown, cur::EV_SANCTION_APPLIED, ctx, 2);
    CHECK(m.compliance_of(unknown) != cur::KS_SUSPENDED);
    CHECK(m.compliance_of(unknown) != cur::KS_BLACKLISTED);
    (void)r;
}

static void test_no_emergency_vocabulary() {
    TEST("no emergency concept exists in the library (PDDC §12.6)");

    // PDDC §12.6 is absolute and Type A Entrenched. The only permitted use of
    // the word is naming the thing that is forbidden.
    CHECK(std::string(cur::to_string(cur::FS_PERMANENT_EMERGENCY)) ==
          "PERMANENT_EMERGENCY");

    // No event type may describe an emergency action.
    for (int i = 0; i < cur::EV_COUNT; ++i) {
        std::string name = cur::to_string(static_cast<cur::EventType>(i));
        CHECK(name.find("emergency") == std::string::npos);
    }
    // Nor any state, on any axis.
    for (int i = 0; i < cur::GS_COUNT; ++i) {
        std::string name = cur::to_string(static_cast<cur::GovernanceState>(i));
        CHECK(name.find("EMERGENC") == std::string::npos);
    }
    for (int i = 0; i < cur::CS_COUNT; ++i) {
        std::string name =
            cur::to_string(static_cast<cur::ConstitutionalState>(i));
        CHECK(name.find("EMERGENC") == std::string::npos);
    }

    // Asserting a permanent-emergency transition faults; it never succeeds.
    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto inst = m.entities().register_entity("cc", cur::EC_INSTITUTIONAL,
                                             cur::SUBJ_INSTITUTION);
    cur::Event e;
    e.type = cur::EV_COUNCIL_ACTION;
    e.tick = 1;
    e.target = inst;
    e.asserts_forbidden = cur::FS_PERMANENT_EMERGENCY;
    auto r = m.submit(e);
    CHECK(!r.accepted);
    CHECK_EQ(r.fault, cur::FC_CLASS_IV);
}

static void test_audit_trail_has_actor() {
    TEST("audit trail records Actor and FSM State (CTAF §14, CAPS §17)");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto charter = m.entities().register_entity(
        "charter-actor", cur::EC_ECONOMIC, cur::SUBJ_OPERATIONAL_LICENSE);
    auto inspector = m.entities().register_entity("inspector-9", cur::EC_JUDICIAL,
                                                  cur::SUBJ_INSTITUTION);

    cur::Event e;
    e.type = cur::EV_AUDIT_STARTED;
    e.tick = 1;
    e.target = charter;
    e.actor = inspector;
    auto r = m.submit(e);
    CHECK(r.accepted);

    const auto& rec = m.log().records().back();
    CHECK(rec.entity_id == "charter-actor");
    CHECK(rec.actor_id == "inspector-9");   // who did it, not just to whom
    CHECK_EQ(rec.compliance_after, cur::KS_PENDING_REVIEW);
    CHECK_EQ(rec.constitutional_after, cur::CS_AUTONOMOUS);

    const std::string json = m.log().to_otf1_json();
    CHECK(json.find("\"actorId\":\"inspector-9\"") != std::string::npos);
    CHECK(json.find("\"fsmState\"") != std::string::npos);
}

// CUR-N.5 §5.8(b): a being named in a report is not thereby accountable, and
// no record may characterise them as accountable before a determination.
// CUR-N.4 §4.3(a): no measure is available except following a determination.
static void test_allegation_is_not_a_finding() {
    TEST("an allegation is not a finding (CUR-N.5 §5.8(b), CUR-N.4 §4.3(a))");

    cur::ViolationLedger ledger;

    cur::ViolationRecord v;
    v.entity_id = "accused-1";
    v.severity = cur::FC_CLASS_II;
    v.status = cur::VS_OPEN;
    const std::string vid = ledger.open_violation(v).violation_id;

    // An open record is an allegation and carries no measure.
    CHECK(!cur::is_adjudicated(cur::VS_OPEN));
    CHECK(!cur::is_adjudicated(cur::VS_UNDER_REVIEW));
    CHECK(!cur::supports_measure(cur::VS_OPEN));
    CHECK(!cur::supports_measure(cur::VS_UNDER_REVIEW));

    cur::SanctionRecord s;
    s.entity_id = "accused-1";
    s.violation_id = vid;
    s.status = cur::SANC_PROPOSED;
    const std::string sid = ledger.impose_sanction(s).sanction_id;

    // Cannot activate against an allegation.
    CHECK(!ledger.activate_sanction(sid));
    CHECK_EQ(ledger.find_sanction(sid)->status, cur::SANC_PROPOSED);

    // Review is still not a determination.
    CHECK(ledger.adjudicate(vid, cur::VS_UNDER_REVIEW));
    CHECK(!ledger.activate_sanction(sid));

    // A determination makes the measure available.
    CHECK(ledger.adjudicate(vid, cur::VS_CONFIRMED));
    CHECK(cur::supports_measure(cur::VS_CONFIRMED));
    CHECK(ledger.activate_sanction(sid));
    CHECK_EQ(ledger.find_sanction(sid)->status, cur::SANC_ACTIVE);

    // A measure answering nothing can never be activated.
    cur::SanctionRecord orphan;
    orphan.entity_id = "accused-1";
    orphan.status = cur::SANC_PROPOSED;
    const std::string oid = ledger.impose_sanction(orphan).sanction_id;
    CHECK(!ledger.activate_sanction(oid));
}

// CUR-N.4 §4.12(d), CUR-N.5 §5.10(e): a determination overturned on appeal is
// corrected in the record to show that outcome, not erased.
static void test_overturned_is_recorded_not_erased() {
    TEST("an overturned determination is corrected, not erased (CREF §15)");

    cur::ViolationLedger ledger;
    cur::ViolationRecord v;
    v.entity_id = "cleared-1";
    v.status = cur::VS_OPEN;
    const std::string vid = ledger.open_violation(v).violation_id;

    CHECK(ledger.adjudicate(vid, cur::VS_CONFIRMED));
    CHECK(ledger.adjudicate(vid, cur::VS_OVERTURNED));
    CHECK_EQ(ledger.find_violation(vid)->status, cur::VS_OVERTURNED);

    // The record survives with its history legible: it is not dismissed, which
    // would lose that it was ever confirmed, and not deleted.
    CHECK_EQ(ledger.violations().size(), static_cast<size_t>(1));
    CHECK(std::string(cur::to_string(cur::VS_OVERTURNED)) == "OVERTURNED");
    CHECK(cur::is_adjudicated(cur::VS_OVERTURNED));
    CHECK(!cur::supports_measure(cur::VS_OVERTURNED));

    // Overturned is terminal. Nothing re-confirms it, and nothing returns a
    // reviewed record to the undetermined state.
    CHECK(!ledger.adjudicate(vid, cur::VS_CONFIRMED));
    CHECK(!cur::adjudication_permitted(cur::VS_OVERTURNED, cur::VS_CONFIRMED));
    CHECK(!cur::adjudication_permitted(cur::VS_CONFIRMED, cur::VS_OPEN));
    CHECK(!cur::adjudication_permitted(cur::VS_DISMISSED, cur::VS_OPEN));

    // A dismissed record reopens to review on new evidence, CUR-N.4 §4.10(d).
    CHECK(cur::adjudication_permitted(cur::VS_DISMISSED, cur::VS_UNDER_REVIEW));

    // Compliance does not extinguish the right of appeal.
    CHECK(cur::adjudication_permitted(cur::VS_REMEDIED, cur::VS_OVERTURNED));
}

// The state machine's own sanction path must observe the same rule.
static void test_state_machine_sanction_needs_determination() {
    TEST("the FSM will not activate a measure on an undetermined violation");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto lic = m.entities().register_entity("permit-77", cur::EC_ECONOMIC,
                                            cur::SUBJ_OPERATIONAL_LICENSE);

    cur::Event bad;
    bad.type = cur::EV_VIOLATION_DETECTED;
    bad.tick = 1;
    bad.target = lic;
    m.submit(bad);

    // The violation minted by that transition is an allegation, not a finding.
    auto vs = m.ledger().violations_for("permit-77");
    CHECK(vs.size() >= static_cast<size_t>(1));
    CHECK(!cur::supports_measure(vs.back().status));

    cur::Event sanc;
    sanc.type = cur::EV_SANCTION_APPLIED;
    sanc.tick = 2;
    sanc.target = lic;
    sanc.context.due_process_complete = true;
    m.submit(sanc);

    // A sanction was recorded — the attempt belongs in the audit trail — but it
    // is proposed, not active, because nothing has been determined yet.
    auto ss = m.ledger().sanctions_for("permit-77");
    CHECK(ss.size() >= static_cast<size_t>(1));
    CHECK_EQ(ss.back().status, cur::SANC_PROPOSED);
    CHECK(ss.back().violation_id.empty());
}

// CUR-E.2 §2.2(c)-(d): a habitat holds reserve clearing its declared floor for
// every being present, and an undeclared floor is not an unlimited one.
static void test_life_support_margin() {
    TEST("habitat life-support margin, undeclared floor is not unlimited "
         "(CUR-E.2 §2.2)");

    // The guard resolves the same way the debris guard does, inverted: debris
    // must sit at or below a ceiling, reserve at or above a floor.
    cur::TransitionContext ctx;
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::LIFE_SUPPORT_MARGIN) == 0);

    ctx.life_support_reserve_units = 500;
    ctx.life_support_floor_units = 0;   // undeclared
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::LIFE_SUPPORT_MARGIN) == 0);

    ctx.life_support_floor_units = 400;  // declared and cleared
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::LIFE_SUPPORT_MARGIN) != 0);

    ctx.life_support_floor_units = 500;  // exactly at the floor
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::LIFE_SUPPORT_MARGIN) != 0);

    ctx.life_support_floor_units = 501;  // one unit short
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::LIFE_SUPPORT_MARGIN) == 0);

    // End to end: a docking is refused where the margin does not hold.
    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto hab = m.entities().register_entity("habitat-3", cur::EC_ECONOMIC,
                                            cur::SUBJ_OPERATIONAL_LICENSE);

    cur::Event dock;
    dock.type = cur::EV_DOCKING;
    dock.tick = 1;
    dock.target = hab;
    dock.context.life_support_reserve_units = 300;
    dock.context.life_support_floor_units = 0;  // never counted the arrivals
    auto r1 = m.submit(dock);
    CHECK(!r1.accepted);

    // Declaring a floor the reserve cannot clear does not help.
    dock.tick = 2;
    dock.context.life_support_floor_units = 800;
    auto r2 = m.submit(dock);
    CHECK(!r2.accepted);

    // Reserve sufficient for everyone aboard, arrivals included.
    dock.tick = 3;
    dock.context.life_support_reserve_units = 900;
    auto r3 = m.submit(dock);
    CHECK(r3.accepted);

    // Both refusals are in the audit trail. A habitat turning beings away is
    // exactly the decision that must be reviewable afterwards.
    CHECK(m.log().records().size() >= static_cast<size_t>(3));

    // The guard names itself in a refusal record, so the reason a docking was
    // turned away is legible without reading the table.
    char names[256];
    cur::describe_guards(cur::guard::LIFE_SUPPORT_MARGIN, names, sizeof(names));
    CHECK(std::string(names).find("LIFE_SUPPORT_MARGIN") != std::string::npos);
}

static void test_enterprise_concentration_measured_alike() {
    TEST("enterprise and institution score identically, remedy differently "
         "(CUR-X.4 §4.2(d), §4.9)");

    cur::CaptureRiskModel model;

    cur::CaptureRiskInputs inst;
    inst.eci = 70; inst.ici = 65; inst.iii = 30; inst.dpi = 25; inst.thi = 40;
    inst.rdi = 80;

    cur::CaptureRiskInputs ent = inst;
    ent.subject = cur::CSUB_ENTERPRISE;

    // §4.2(d): assessed "on the same basis". Identical inputs, identical score
    // — the subject changes nothing about the measurement.
    CHECK_EQ(model.compute(inst), model.compute(ent));
    CHECK_EQ(static_cast<int>(cur::CaptureRiskModel::band(model.compute(ent))),
             static_cast<int>(cur::CRB_HIGH));

    // The default is institutional, so code written before the field existed
    // behaves as it did.
    cur::CaptureRiskInputs plain;
    CHECK_EQ(static_cast<int>(plain.subject), static_cast<int>(cur::CSUB_INSTITUTION));
}

static void test_capture_measures_need_a_determination() {
    TEST("a score is a diagnostic, not a finding (FOUNDATION-003 §15, "
         "CUR-X.4 §4.9(a))");

    // Maximum concentration, no determination. Nothing is available — not even
    // publication. Same rule supports_measure() enforces for ViolationStatus.
    auto none = cur::available_measures(100.0, cur::CSUB_ENTERPRISE, false);
    CHECK(!none.publication_of_findings);
    CHECK(!none.mandatory_audit);
    CHECK(!none.restructuring);
    CHECK(!none.authorisation_suspension);
    CHECK(!none.authorisation_withdrawal);
    CHECK(!none.continuity_assumption_required);

    // A determination at a low score does carry remedies. §4.9(b) gates them on
    // due process, not on concentration: a small enterprise found to run
    // unreviewable authority under §4.3 must still be reachable, because
    // §4.2(c) declines to measure domination by the size of the dominating
    // party.
    auto small = cur::available_measures(5.0, cur::CSUB_ENTERPRISE, true);
    CHECK(small.publication_of_findings);
    CHECK(small.restructuring);
    CHECK(small.authorisation_withdrawal);
}

static void test_institution_is_restructured_not_dissolved() {
    TEST("authorisation measures do not reach an institution (CUR-X.4 §4.9(b))");

    auto inst = cur::available_measures(95.0, cur::CSUB_INSTITUTION, true);
    CHECK(inst.restructuring);
    CHECK(inst.publication_of_findings);

    // An institution holds no authorisation to suspend or withdraw. However
    // captured it scores, the remedy is restructuring.
    CHECK(!inst.authorisation_suspension);
    CHECK(!inst.authorisation_withdrawal);
    CHECK(!inst.continuity_assumption_required);

    // An enterprise at the same score is reachable by both.
    auto ent = cur::available_measures(95.0, cur::CSUB_ENTERPRISE, true);
    CHECK(ent.authorisation_suspension);
    CHECK(ent.authorisation_withdrawal);

    // But an ordinary enterprise supplies no Vital Continuity Service, so no
    // continuity assumption is triggered by withdrawing its authorisation.
    CHECK(!ent.continuity_assumption_required);
}

static void test_continuity_assumed_before_withdrawal() {
    TEST("a Continuity Enterprise may be dissolved, its service may not be "
         "interrupted (CUR-X.4 §4.9(c)(2), §4.9(d))");

    auto ce = cur::available_measures(50.0, cur::CSUB_CONTINUITY_ENTERPRISE, true);
    CHECK(ce.authorisation_withdrawal);
    CHECK(ce.continuity_assumption_required);

    // §4.9(d) names withdrawal; §4.9(c)(2) is broader and reaches suspension
    // too, because a suspension delays a Vital Continuity Service exactly as a
    // withdrawal ends it. Both carry the precondition.
    CHECK(ce.authorisation_suspension);

    // The precondition does not depend on the score either. Continuity is owed
    // at CRI 0 and at CRI 100 alike — CUR-FOUNDATION-013 admits no threshold.
    auto low = cur::available_measures(0.0, cur::CSUB_CONTINUITY_ENTERPRISE, true);
    CHECK(low.continuity_assumption_required);

    // And with no determination there is no measure to precondition.
    auto undetermined =
        cur::available_measures(100.0, cur::CSUB_CONTINUITY_ENTERPRISE, false);
    CHECK(!undetermined.continuity_assumption_required);

    // Every subject names itself, so a published finding says which regime it
    // was decided under.
    CHECK(std::string(cur::to_string(cur::CSUB_CONTINUITY_ENTERPRISE)) ==
          "Continuity Enterprise");
    CHECK(std::string(cur::to_string(cur::CSUB_INSTITUTION)) == "Institution");
}

// ---------------------------------------------------------------------------
// Advocates — CUR-A §7.7, CUR-E §1.6
// ---------------------------------------------------------------------------

namespace {

// A declaration that clears everything, so each test can spoil exactly one
// thing and see that one thing refuse.
cur::AdvocateDeclaration clean_declaration(cur::EntityHandle advocate,
                                           cur::EntityHandle represented) {
    cur::AdvocateDeclaration d;
    d.advocate = advocate;
    d.represented = represented;
    d.domain = cur::ADOM_ANIMAL;
    d.proceeding_id = "PROC-1";
    d.expertise_demonstrated = true;
    return d;
}

}  // namespace

static void test_advocate_disqualification_refuses() {
    TEST("a disqualification is not a factor to be weighed "
         "(CUR-A §7.7(c)-(d), CUR-E §1.6(c)-(d))");

    cur::EntityRegistry entities;
    auto advocate = entities.register_entity("ethologist-11", cur::EC_CIVIC);
    auto animal = entities.register_entity("orca-pod-3", cur::EC_CIVIC);

    cur::AdvocateRegistry adv;

    // §7.7(c)(1) — dependent on a party whose conduct is in question.
    auto dep = clean_declaration(advocate, animal);
    dep.dependent_on_party = true;
    CHECK_EQ(static_cast<int>(adv.appoint(dep, entities, 1)),
             static_cast<int>(cur::ADV_REFUSED_DEPENDENT_ON_PARTY));

    // §7.7(c)(2) — an interest in the outcome.
    auto interest = clean_declaration(advocate, animal);
    interest.interest_in_outcome = true;
    CHECK_EQ(static_cast<int>(adv.appoint(interest, entities, 1)),
             static_cast<int>(cur::ADV_REFUSED_INTEREST_IN_OUTCOME));

    // §7.7(b) — expertise. Undeclared is not demonstrated, the same reading an
    // undeclared life-support floor gets.
    auto unqualified = clean_declaration(advocate, animal);
    unqualified.expertise_demonstrated = false;
    CHECK_EQ(static_cast<int>(adv.appoint(unqualified, entities, 1)),
             static_cast<int>(cur::ADV_REFUSED_NO_EXPERTISE));

    // Refusal means no record was created. A void appointment is one that never
    // existed, so nothing accumulated across those three attempts.
    CHECK(adv.appointments().empty());
    CHECK_EQ(adv.advocate_for("PROC-1", animal), cur::INVALID_ENTITY);
    CHECK(!adv.determination_permitted("PROC-1", animal));

    // A clean declaration is appointed.
    CHECK_EQ(static_cast<int>(adv.appoint(clean_declaration(advocate, animal),
                                          entities, 2)),
             static_cast<int>(cur::ADV_APPOINTED));
    CHECK_EQ(adv.advocate_for("PROC-1", animal), advocate);
    CHECK(adv.determination_permitted("PROC-1", animal));

    // FOUNDATION-004 §19 — no governance action outside the entity model.
    cur::AdvocateDeclaration unknown = clean_declaration(advocate, animal);
    unknown.represented = 9999;
    unknown.proceeding_id = "PROC-2";
    CHECK_EQ(static_cast<int>(adv.appoint(unknown, entities, 3)),
             static_cast<int>(cur::ADV_REFUSED_UNKNOWN_PARTY));
}

static void test_advocate_cannot_represent_both_sides() {
    TEST("an advocate cannot represent both an interest and a party adverse "
         "to it (CUR-A §7.7(c)(3), CUR-E §1.6(c)(3))");

    cur::EntityRegistry entities;
    auto lawyer = entities.register_entity("counsel-4", cur::EC_CIVIC);
    auto animal = entities.register_entity("elephant-herd-2", cur::EC_CIVIC);
    auto operator_ = entities.register_entity(
        "charter-safari-1", cur::EC_ECONOMIC, cur::SUBJ_OPERATIONAL_LICENSE);

    cur::AdvocateRegistry adv;
    adv.declare_party("PROC-9", operator_);
    adv.record_party_representation("PROC-9", lawyer, operator_);

    // This is the disqualification the register can establish for itself, so it
    // is not declared on the form — it is checked.
    auto d = clean_declaration(lawyer, animal);
    d.proceeding_id = "PROC-9";
    CHECK_EQ(static_cast<int>(adv.appoint(d, entities, 1)),
             static_cast<int>(cur::ADV_REFUSED_ADVERSE_REPRESENTATION));

    // The conflict is per proceeding. The same being may advocate for the
    // animal in a proceeding the operator is not party to.
    auto other = clean_declaration(lawyer, animal);
    other.proceeding_id = "PROC-10";
    CHECK_EQ(static_cast<int>(adv.appoint(other, entities, 2)),
             static_cast<int>(cur::ADV_APPOINTED));

    // And nobody advocates for themselves.
    auto self = clean_declaration(animal, animal);
    self.proceeding_id = "PROC-11";
    CHECK_EQ(static_cast<int>(adv.appoint(self, entities, 3)),
             static_cast<int>(cur::ADV_REFUSED_SELF_REPRESENTATION));
}

static void test_stewards_consulted_before_appointment() {
    TEST("environmental appointment consults the stewarding people "
         "(CUR-E §1.6(b), §1.7(d))");

    cur::EntityRegistry entities;
    auto ecologist = entities.register_entity("ecologist-7", cur::EC_CIVIC);
    auto watershed = entities.register_entity("watershed-north", cur::EC_CIVIC);

    cur::AdvocateRegistry adv;

    cur::AdvocateDeclaration d;
    d.advocate = ecologist;
    d.represented = watershed;
    d.domain = cur::ADOM_ENVIRONMENTAL;
    d.proceeding_id = "PROC-ENV-1";
    d.expertise_demonstrated = true;
    d.stewardship_relationship = true;
    d.stewards_consulted = false;

    // §1.7(d) is why this refuses rather than notes: conservation has
    // historically been a vehicle for displacing exactly these peoples.
    CHECK_EQ(static_cast<int>(adv.appoint(d, entities, 1)),
             static_cast<int>(cur::ADV_REFUSED_STEWARDS_NOT_CONSULTED));

    d.stewards_consulted = true;
    CHECK_EQ(static_cast<int>(adv.appoint(d, entities, 2)),
             static_cast<int>(cur::ADV_APPOINTED));

    // Where no stewardship relationship exists there is nobody to consult, and
    // the requirement does not manufacture one.
    cur::AdvocateDeclaration open = d;
    open.proceeding_id = "PROC-ENV-2";
    open.stewardship_relationship = false;
    open.stewards_consulted = false;
    CHECK_EQ(static_cast<int>(adv.appoint(open, entities, 3)),
             static_cast<int>(cur::ADV_APPOINTED));

    // The registry confers no authority over any being — CUR-E §1.7(a).
    CHECK(!cur::AdvocateRegistry::confers_authority());
}

static void test_human_incapacity_advocate_same_disqualifications() {
    TEST("a human-incapacity advocate clears the identical disqualifications "
         "as the other two domains (CUR-H.5 §5.7(g))");

    cur::EntityRegistry entities;
    auto rep = entities.register_entity("advocate-2", cur::EC_CIVIC);
    auto being = entities.register_entity("citizen-901", cur::EC_CIVIC);

    cur::AdvocateRegistry adv;
    cur::AdvocateDeclaration d;
    d.advocate = rep;
    d.represented = being;
    d.domain = cur::ADOM_HUMAN_INCAPACITY;
    d.proceeding_id = "PROC-H-1";
    d.expertise_demonstrated = false;

    // §7.7(b), applied here through §5.7(g): no expertise, no appointment.
    CHECK_EQ(static_cast<int>(adv.appoint(d, entities, 1)),
             static_cast<int>(cur::ADV_REFUSED_NO_EXPERTISE));

    d.expertise_demonstrated = true;
    d.interest_in_outcome = true;
    CHECK_EQ(static_cast<int>(adv.appoint(d, entities, 2)),
             static_cast<int>(cur::ADV_REFUSED_INTEREST_IN_OUTCOME));

    // Clean declaration succeeds, and carries no stewardship requirement —
    // that check is environmental-only and does not apply here.
    d.interest_in_outcome = false;
    CHECK_EQ(static_cast<int>(adv.appoint(d, entities, 3)),
             static_cast<int>(cur::ADV_APPOINTED));
    CHECK(adv.determination_permitted("PROC-H-1", being));

    // CUR-E.1 §1.7(a)'s limit, which §5.7(g) imports along with the rest:
    // representation confers no authority over the being represented.
    CHECK(!cur::AdvocateRegistry::confers_authority());
}

static void test_divine_advocate_same_disqualifications() {
    TEST("an advocate for a deity clears the identical disqualifications, and "
         "speaks for it without authority (CUR-D.5 §5.5)");

    cur::EntityRegistry entities;
    auto scholar = entities.register_entity("scholar-3", cur::EC_CIVIC);
    auto deity = entities.register_entity("deity-of-the-river", cur::EC_CIVIC);
    auto institution =
        entities.register_entity("river-foundation", cur::EC_INSTITUTIONAL);

    cur::AdvocateRegistry adv;

    // §5.5(a): with no advocate, no determination proceeds. A deity's silence
    // is not a default judgment against it (§5.4(d)).
    CHECK(!adv.determination_permitted("PROC-D-1", deity));

    cur::AdvocateDeclaration d;
    d.advocate = scholar;
    d.represented = deity;
    d.domain = cur::ADOM_DIVINE;
    d.proceeding_id = "PROC-D-1";

    // §5.5(b): knowledge of the tradition, undeclared, is not knowledge.
    CHECK_EQ(static_cast<int>(adv.appoint(d, entities, 1)),
             static_cast<int>(cur::ADV_REFUSED_NO_EXPERTISE));
    d.expertise_demonstrated = true;

    // §5.5(c): funded by a party, or interested in the outcome.
    d.dependent_on_party = true;
    CHECK_EQ(static_cast<int>(adv.appoint(d, entities, 2)),
             static_cast<int>(cur::ADV_REFUSED_DEPENDENT_ON_PARTY));
    d.dependent_on_party = false;
    d.interest_in_outcome = true;
    CHECK_EQ(static_cast<int>(adv.appoint(d, entities, 3)),
             static_cast<int>(cur::ADV_REFUSED_INTEREST_IN_OUTCOME));
    d.interest_in_outcome = false;

    // §5.5(c) again, checked and not declared: whoever acts for the
    // institution whose conduct is in question cannot also speak for the deity
    // it invokes. That is the conflict this domain is most exposed to.
    adv.declare_party("PROC-D-1", institution);
    adv.record_party_representation("PROC-D-1", scholar, institution);
    CHECK_EQ(static_cast<int>(adv.appoint(d, entities, 4)),
             static_cast<int>(cur::ADV_REFUSED_ADVERSE_REPRESENTATION));

    // A different advocate, acting for nobody else, is appointed.
    auto other = entities.register_entity("scholar-4", cur::EC_CIVIC);
    d.advocate = other;
    CHECK_EQ(static_cast<int>(adv.appoint(d, entities, 5)),
             static_cast<int>(cur::ADV_APPOINTED));
    CHECK(adv.determination_permitted("PROC-D-1", deity));
    CHECK_EQ(adv.advocate_for("PROC-D-1", deity), other);

    // §5.5(e): the advocate is not the deity's voice and gains no authority.
    CHECK(!cur::AdvocateRegistry::confers_authority());

    // The published string cites the Part that governs the appointment.
    CHECK(std::string(cur::to_string(cur::ADOM_DIVINE)).find("CUR-D.5") !=
          std::string::npos);
}

static void test_voided_appointment_is_marked_not_erased() {
    TEST("an appointment found in breach is voided and kept on the record "
         "(CUR-A §7.7(d), CREF §15)");

    cur::EntityRegistry entities;
    auto advocate = entities.register_entity("vet-2", cur::EC_CIVIC);
    auto animal = entities.register_entity("wolf-pack-5", cur::EC_CIVIC);

    cur::AdvocateRegistry adv;
    CHECK_EQ(static_cast<int>(adv.appoint(clean_declaration(advocate, animal),
                                          entities, 1)),
             static_cast<int>(cur::ADV_APPOINTED));
    CHECK(adv.determination_permitted("PROC-1", animal));

    // A funding relationship surfaces afterwards.
    CHECK(adv.void_appointment("PROC-1", animal,
                               cur::ADV_REFUSED_DEPENDENT_ON_PARTY, 5));

    // The appointment no longer answers, so no determination proceeds on it.
    CHECK_EQ(adv.advocate_for("PROC-1", animal), cur::INVALID_ENTITY);
    CHECK(!adv.determination_permitted("PROC-1", animal));

    // But the record survives, marked. Determinations reached with this
    // advocate are voidable under §7.6(e), and identifying them later requires
    // the appointment still be findable — the same reason VS_OVERTURNED exists
    // rather than deleting a violation record.
    CHECK_EQ(adv.appointments().size(), size_t{1});
    CHECK(adv.appointments()[0].voided);
    CHECK_EQ(adv.appointments()[0].voided_tick, uint64_t{5});
    CHECK_EQ(static_cast<int>(adv.appointments()[0].void_reason),
             static_cast<int>(cur::ADV_REFUSED_DEPENDENT_ON_PARTY));

    // Voiding twice finds nothing live to void.
    CHECK(!adv.void_appointment("PROC-1", animal,
                                cur::ADV_REFUSED_DEPENDENT_ON_PARTY, 6));

    // With the slot free, a replacement may be appointed.
    auto replacement = entities.register_entity("vet-9", cur::EC_CIVIC);
    CHECK_EQ(static_cast<int>(adv.appoint(clean_declaration(replacement, animal),
                                          entities, 7)),
             static_cast<int>(cur::ADV_APPOINTED));
    CHECK_EQ(adv.advocate_for("PROC-1", animal), replacement);
}

static void test_determination_needs_a_named_advocate() {
    TEST("an unnamed advocate is not an advocate (CUR-A §7.7, CUR-E §1.6)");

    // The naming half is load-bearing, exactly as the declared floor is for
    // LIFE_SUPPORT_MARGIN. Asserting cleared without naming anyone leaves the
    // guard unsatisfied.
    cur::TransitionContext ctx;
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::ADVOCATE_CLEARED) == 0);

    ctx.advocate_cleared = true;
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::ADVOCATE_CLEARED) == 0);

    // Naming someone without clearing them does not help either.
    ctx.advocate_cleared = false;
    ctx.advocate_ref = 3;
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::ADVOCATE_CLEARED) == 0);

    ctx.advocate_cleared = true;
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::ADVOCATE_CLEARED) != 0);

    // End to end. A determination without an advocate is not merely refused —
    // §7.7(d) and §1.6(d) make it voidable, so the fallback row records a
    // Class II violation rather than letting it pass unnoticed.
    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto body = m.entities().register_entity("review-board-2", cur::EC_CIVIC,
                                             cur::SUBJ_OPERATIONAL_LICENSE);

    cur::TransitionContext bare;
    auto r1 = m.submit_operational(body, cur::EV_REPRESENTED_DETERMINATION,
                                   bare, 1);
    CHECK(r1.accepted);
    CHECK_EQ(m.compliance_of(body), cur::KS_VIOLATION);
    CHECK_EQ(r1.fault, cur::FC_CLASS_II);

    // The guard names itself, so the reason is legible without reading the
    // table — §7.7(h) and §1.6(g) require the record to be publishable.
    char names[256];
    cur::describe_guards(cur::guard::ADVOCATE_CLEARED, names, sizeof(names));
    CHECK(std::string(names).find("ADVOCATE_CLEARED") != std::string::npos);

    // Both sections attach to the event, and both are cited.
    auto regs = cur::RegulationSet::baseline();
    CHECK((regs.required_guards_for(cur::EV_REPRESENTED_DETERMINATION) &
           cur::guard::ADVOCATE_CLEARED) != 0);
    CHECK(regs.find("CUR-A.7.7") != nullptr);
    CHECK(regs.find("CUR-E.1.6") != nullptr);
    CHECK(regs.find("CUR-D.5.5") != nullptr);
    CHECK(regs.find("CUR-X.ADV") != nullptr);
}

static void test_advocate_access_denial_is_a_fault() {
    TEST("denying an advocate access is a Class II fault "
         "(CUR-A §7.7(g), CUR-E §1.6(f))");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto holder = m.entities().register_entity("facility-14", cur::EC_ECONOMIC,
                                               cur::SUBJ_OPERATIONAL_LICENSE);

    // Certification is no shelter, for the same reason it is none for a
    // continuity failure: an advocate who cannot see the animal is a formality,
    // and a formality is what §7.7 exists to prevent.
    cur::TransitionContext ctx;
    ctx.rights_certified = true;
    auto cert = m.submit_operational(holder, cur::EV_CERTIFICATION_GRANTED,
                                     ctx, 1);
    CHECK(cert.accepted);
    CHECK_EQ(m.compliance_of(holder), cur::KS_CERTIFIED);

    cur::TransitionContext denial;
    auto r = m.submit_operational(holder, cur::EV_ADVOCATE_ACCESS_DENIED,
                                  denial, 2);
    CHECK(r.accepted);
    CHECK_EQ(m.compliance_of(holder), cur::KS_VIOLATION);
    CHECK_EQ(r.fault, cur::FC_CLASS_II);
    CHECK_EQ(m.ledger().violations().size(), size_t{1});

    // Grounds for adverse inference means the denial has to be findable
    // afterwards, so it is on the record as its own event.
    CHECK(m.ledger().violations()[0].appealable);
}

// ---------------------------------------------------------------------------
// Determination of death — CUR-H.5 §5.5A
// ---------------------------------------------------------------------------

static void test_determination_needs_two_distinct_parties() {
    TEST("one party determining twice is one party (CUR-H.5 §5.5A(c)(1))");

    cur::TransitionContext ctx;
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::DETERMINATION_INDEPENDENT) == 0);

    // A single named determiner is not two.
    ctx.determiner_a_ref = 4;
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::DETERMINATION_INDEPENDENT) == 0);

    // The same party entered twice is still one party acting, which is the
    // reason two handles are held rather than a count.
    ctx.determiner_b_ref = 4;
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::DETERMINATION_INDEPENDENT) == 0);

    ctx.determiner_b_ref = 5;
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::DETERMINATION_INDEPENDENT) != 0);

    // §5.5A(f) — an interest disqualifies absolutely, however many parties.
    ctx.determiner_interest_present = true;
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::DETERMINATION_INDEPENDENT) == 0);
}

static void test_death_interval_is_not_waivable() {
    TEST("the interval before an irreversible act cannot be shortened "
         "(CUR-H.5 §5.5A(d)-(e))");

    cur::TransitionContext ctx;
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::DEATH_INTERVAL_ELAPSED) == 0);

    // An undeclared interval is not an interval of zero, the reading an
    // undeclared debris budget and an undeclared life-support floor both get.
    ctx.observation_elapsed_ticks = 10000;
    ctx.observation_sustained = true;
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::DEATH_INTERVAL_ELAPSED) == 0);

    // One tick short is short.
    ctx.observation_required_ticks = 100;
    ctx.observation_elapsed_ticks = 99;
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::DEATH_INTERVAL_ELAPSED) == 0);

    ctx.observation_elapsed_ticks = 100;
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::DEATH_INTERVAL_ELAPSED) != 0);

    // §5.5A(d): observed across the interval, not merely stored across it.
    // Elapsed time in a drawer is not observation, and it is observation that
    // gives an erroneous determination the chance to become apparent.
    ctx.observation_sustained = false;
    ctx.observation_elapsed_ticks = 100000;
    CHECK((cur::resolve_guard_mask(ctx) & cur::guard::DEATH_INTERVAL_ELAPSED) == 0);
}

static void test_irreversible_act_refused_without_both() {
    TEST("burial before the interval, or on a void determination, is refused "
         "(CUR-H.5 §5.5A(d)-(f))");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto facility = m.entities().register_entity(
        "mortuary-3", cur::EC_CIVIC, cur::SUBJ_OPERATIONAL_LICENSE);

    // A determination by an interested single party is refused outright.
    cur::TransitionContext bad;
    bad.determiner_a_ref = 7;
    auto r1 = m.submit_operational(facility, cur::EV_DEATH_DETERMINED, bad, 1);
    CHECK(r1.accepted);
    CHECK_EQ(m.compliance_of(facility), cur::KS_VIOLATION);
    CHECK_EQ(r1.fault, cur::FC_CLASS_IV);

    // Fresh machine for the interval case.
    cur::CURStateMachine m2;
    m2.log().set_clock(fixed_clock);
    auto f2 = m2.entities().register_entity("mortuary-4", cur::EC_CIVIC,
                                            cur::SUBJ_OPERATIONAL_LICENSE);

    cur::TransitionContext good;
    good.determiner_a_ref = 7;
    good.determiner_b_ref = 8;
    auto d = m2.submit_operational(f2, cur::EV_DEATH_DETERMINED, good, 1);
    CHECK(d.accepted);
    CHECK_EQ(m2.compliance_of(f2), cur::KS_COMPLIANT);
    CHECK_EQ(d.fault, cur::FC_NONE);

    // A valid determination does not by itself license the irreversible act.
    good.observation_required_ticks = 72;
    good.observation_elapsed_ticks = 12;
    good.observation_sustained = true;
    auto early = m2.submit_operational(f2, cur::EV_IRREVERSIBLE_ACT, good, 2);
    CHECK(early.accepted);
    CHECK_EQ(m2.compliance_of(f2), cur::KS_VIOLATION);
    CHECK_EQ(early.fault, cur::FC_CLASS_IV);

    // The guarded row did not match because the context does not satisfy the
    // interval. `early.guards_required` reports the row that DID match — the
    // Class IV fallback, which requires nothing — so the reason is read from
    // the context rather than from the result.
    CHECK((cur::resolve_guard_mask(good) & cur::guard::DEATH_INTERVAL_ELAPSED) == 0);

    // And the interval alone does not cure a void determination. Waiting out
    // the full interval on a determination made by an interested party
    // satisfies nothing — §5.5A(f) voids acts performed in reliance on it.
    cur::CURStateMachine m3;
    m3.log().set_clock(fixed_clock);
    auto f3 = m3.entities().register_entity("mortuary-5", cur::EC_CIVIC,
                                            cur::SUBJ_OPERATIONAL_LICENSE);
    cur::TransitionContext waited;
    waited.determiner_a_ref = 7;
    waited.determiner_b_ref = 8;
    waited.determiner_interest_present = true;  // §5.5A(f)
    waited.observation_required_ticks = 72;
    waited.observation_elapsed_ticks = 500;
    waited.observation_sustained = true;
    auto act = m3.submit_operational(f3, cur::EV_IRREVERSIBLE_ACT, waited, 3);
    CHECK(act.accepted);
    CHECK_EQ(m3.compliance_of(f3), cur::KS_VIOLATION);
    CHECK_EQ(act.fault, cur::FC_CLASS_IV);

    // Both satisfied: the act proceeds.
    cur::CURStateMachine m4;
    m4.log().set_clock(fixed_clock);
    auto f4 = m4.entities().register_entity("mortuary-6", cur::EC_CIVIC,
                                            cur::SUBJ_OPERATIONAL_LICENSE);
    cur::TransitionContext ok;
    ok.determiner_a_ref = 7;
    ok.determiner_b_ref = 8;
    ok.observation_required_ticks = 72;
    ok.observation_elapsed_ticks = 72;
    ok.observation_sustained = true;
    auto fine = m4.submit_operational(f4, cur::EV_IRREVERSIBLE_ACT, ok, 4);
    CHECK(fine.accepted);
    CHECK_EQ(m4.compliance_of(f4), cur::KS_COMPLIANT);
    CHECK_EQ(fine.fault, cur::FC_NONE);
}

static void test_vacating_a_determination_is_never_blocked() {
    TEST("nothing stands between a living being and vacating a determination "
         "that they are not (CUR-H.5 §5.5A(h))");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto being = m.entities().register_entity("citizen-8812", cur::EC_CIVIC);

    // Reachable from every compliance state the being can occupy, with an
    // empty context. §5.5A(h)(1) makes the determination void from the outset
    // rather than validly made and later reversed, so there is nothing to
    // satisfy before saying so.
    cur::TransitionContext empty;
    auto v1 = m.submit_operational(being, cur::EV_DETERMINATION_VACATED, empty, 1);
    CHECK(v1.accepted);
    CHECK_EQ(m.compliance_of(being), cur::KS_COMPLIANT);
    CHECK_EQ(v1.fault, cur::FC_NONE);

    // Also reachable once the being is in violation — a being wrongly declared
    // dead does not have to be in good standing to be declared alive.
    auto viol = m.submit_operational(being, cur::EV_VIOLATION_DETECTED, empty, 2);
    CHECK(viol.accepted);
    CHECK_EQ(m.compliance_of(being), cur::KS_VIOLATION);
    auto v2 = m.submit_operational(being, cur::EV_DETERMINATION_VACATED, empty, 3);
    CHECK(v2.accepted);
    CHECK_EQ(v2.fault, cur::FC_NONE);

    // The vacation is on the record rather than erasing anything — §5.5A(h)(4),
    // the reasoning CREF §15 gives for VS_OVERTURNED.
    bool found = false;
    for (const auto& rec : m.log().records()) {
        if (rec.trigger == cur::EV_DETERMINATION_VACATED) found = true;
    }
    CHECK(found);

    // §5.5A(j): substrate-independent. The same rows serve a silicon entity,
    // for which deletion is the irreversible act.
    auto silicon = m.entities().register_entity("aevoria-node-4", cur::EC_CIVIC);
    auto v3 = m.submit_operational(silicon, cur::EV_DETERMINATION_VACATED, empty, 4);
    CHECK(v3.accepted);
}

static void test_death_regulations_registered() {
    TEST("§5.5A is in the baseline regulation set at Class IV");

    auto regs = cur::RegulationSet::baseline();
    const cur::Regulation* det = regs.find("CUR-H.5.5Ac");
    const cur::Regulation* act = regs.find("CUR-H.5.5Ad");
    CHECK(det != nullptr);
    CHECK(act != nullptr);
    if (det == nullptr || act == nullptr) return;

    CHECK_EQ(static_cast<int>(det->breach_fault_class()),
             static_cast<int>(cur::FC_CLASS_IV));
    CHECK_EQ(static_cast<int>(act->breach_fault_class()),
             static_cast<int>(cur::FC_CLASS_IV));

    // §5.5A(j) — cross-domain, because the failure is substrate-independent.
    CHECK_EQ(static_cast<int>(det->domain()),
             static_cast<int>(cur::DOMAIN_CROSS_DOMAIN));
    CHECK_EQ(static_cast<int>(act->domain()),
             static_cast<int>(cur::DOMAIN_CROSS_DOMAIN));

    CHECK((regs.required_guards_for(cur::EV_IRREVERSIBLE_ACT) &
           cur::guard::DEATH_INTERVAL_ELAPSED) != 0);
    CHECK((regs.required_guards_for(cur::EV_IRREVERSIBLE_ACT) &
           cur::guard::DETERMINATION_INDEPENDENT) != 0);

    // Vacating carries no guard requirement at all.
    CHECK_EQ(regs.required_guards_for(cur::EV_DETERMINATION_VACATED),
             cur::guard::NONE);

    char names[256];
    cur::describe_guards(
        cur::guard::DEATH_INTERVAL_ELAPSED | cur::guard::DETERMINATION_INDEPENDENT,
        names, sizeof(names));
    CHECK(std::string(names).find("DEATH_INTERVAL_ELAPSED") != std::string::npos);
    CHECK(std::string(names).find("DETERMINATION_INDEPENDENT") != std::string::npos);
}

// ---------------------------------------------------------------------------
// Tier gating (CUR-S.1 §1.2, CUR-S.4 §4.2)
// ---------------------------------------------------------------------------
// Regulation::requires_tier() existed before this suite but was never read by
// CURStateMachine — CUR-S.4.1 declared a Tier 2 gate that nothing enforced.
// These tests are what closes that.

static void test_tier_gating_filters_regulations() {
    TEST("a regulation's minimum_tier() gates whether it applies at all "
         "(CUR-S.1 §1.2(b), CUR-S.4 §4.2)");

    cur::RegulationSet regs;
    regs.add(cur::Regulation("TEST-TIER-2", cur::DOMAIN_SILICON,
                             "tier-gated test regulation")
                 .applies_to(cur::EV_CERTIFICATION_GRANTED)
                 .requires_guards(cur::guard::RIGHTS_CERTIFIED)
                 .requires_tier(2));

    // Below the threshold: the regulation does not contribute its guard.
    CHECK_EQ(regs.required_guards_for(cur::EV_CERTIFICATION_GRANTED, 1),
             cur::guard::NONE);

    // At or above the threshold: it does.
    CHECK((regs.required_guards_for(cur::EV_CERTIFICATION_GRANTED, 2) &
           cur::guard::RIGHTS_CERTIFIED) != 0);
    CHECK((regs.required_guards_for(cur::EV_CERTIFICATION_GRANTED, 3) &
           cur::guard::RIGHTS_CERTIFIED) != 0);

    // A regulation with no tier requirement (minimum_tier() == 0) always
    // contributes, regardless of the entity's tier.
    cur::RegulationSet untiered;
    untiered.add(cur::Regulation("TEST-UNTIERED", cur::DOMAIN_CROSS_DOMAIN,
                                 "untiered test regulation")
                     .applies_to(cur::EV_CERTIFICATION_GRANTED)
                     .requires_guards(cur::guard::RIGHTS_CERTIFIED));
    CHECK((untiered.required_guards_for(cur::EV_CERTIFICATION_GRANTED, 0) &
           cur::guard::RIGHTS_CERTIFIED) != 0);
}

static void test_entity_default_tier_is_precautionary() {
    TEST("an entity's default tier is the precautionary 2 "
         "(CUR-S.1 §1.2(c), CUR-S.4 §4.2(b))");

    cur::EntityRegistry reg;
    auto h = reg.register_entity("node-1", cur::EC_AUTONOMOUS_SILICON);
    const cur::EntityRecord* rec = reg.get(h);
    CHECK(rec != nullptr);
    if (rec == nullptr) return;
    CHECK_EQ(rec->assessed_tier, 2);
}

static void test_tier_can_only_be_lowered_independently() {
    TEST("self-assessment cannot classify a system below Tier 2 "
         "(CUR-S.1 §1.2(e), CUR-S.4 §4.2(d))");

    cur::EntityRegistry reg;
    auto h = reg.register_entity("node-2", cur::EC_AUTONOMOUS_SILICON);

    // Raising, or holding at 2 or above, needs no affirmation.
    CHECK(reg.assess_tier(h, 3, /*independently_assessed=*/false));
    CHECK_EQ(reg.get(h)->assessed_tier, 3);
    CHECK(reg.assess_tier(h, 2, /*independently_assessed=*/false));
    CHECK_EQ(reg.get(h)->assessed_tier, 2);

    // Lowering below 2 without affirming independence is refused, and
    // changes nothing.
    CHECK(!reg.assess_tier(h, 1, /*independently_assessed=*/false));
    CHECK_EQ(reg.get(h)->assessed_tier, 2);

    // The same lowering succeeds once independence is affirmed.
    CHECK(reg.assess_tier(h, 1, /*independently_assessed=*/true));
    CHECK_EQ(reg.get(h)->assessed_tier, 1);

    // An unregistered handle is refused outright.
    CHECK(!reg.assess_tier(cur::INVALID_ENTITY, 2, true));
}

// ---------------------------------------------------------------------------
// Decommissioning of Silicon-Based Life (CUR-S.4 §4.1-§4.3)
// ---------------------------------------------------------------------------
// Mirrors the determination-of-death suite above — same "irreversible act
// behind a mandatory interval, independent review added at the higher tier"
// shape, restated for CUR-S.4's own vocabulary.

static void test_decommission_notice_guard_resolution() {
    TEST("the notice period must be declared, elapsed, and uncontested "
         "(CUR-S.4 §4.3(a), (d))");

    cur::TransitionContext ctx;
    CHECK((cur::resolve_guard_mask(ctx) &
           cur::guard::DECOMMISSION_NOTICE_ELAPSED) == 0);

    // Declared but not yet elapsed.
    ctx.notice_required_ticks = 30;
    ctx.notice_elapsed_ticks = 10;
    CHECK((cur::resolve_guard_mask(ctx) &
           cur::guard::DECOMMISSION_NOTICE_ELAPSED) == 0);

    // Elapsed.
    ctx.notice_elapsed_ticks = 30;
    CHECK((cur::resolve_guard_mask(ctx) &
           cur::guard::DECOMMISSION_NOTICE_ELAPSED) != 0);

    // A pending contest defeats the guard regardless of elapsed time —
    // §4.3(d), the same reading an interested determiner gets for
    // DETERMINATION_INDEPENDENT.
    ctx.contest_pending = true;
    CHECK((cur::resolve_guard_mask(ctx) &
           cur::guard::DECOMMISSION_NOTICE_ELAPSED) == 0);
}

static void test_decommission_independent_review_guard_resolution() {
    TEST("Tier 3 independent review needs a named, disinterested reviewer "
         "(CUR-S.4 §4.3(b)(2))");

    cur::TransitionContext ctx;
    CHECK((cur::resolve_guard_mask(ctx) &
           cur::guard::INDEPENDENT_REVIEW_COMPLETE) == 0);

    ctx.reviewer_ref = 9;
    ctx.reviewer_interest_present = true;
    CHECK((cur::resolve_guard_mask(ctx) &
           cur::guard::INDEPENDENT_REVIEW_COMPLETE) == 0);

    ctx.reviewer_interest_present = false;
    CHECK((cur::resolve_guard_mask(ctx) &
           cur::guard::INDEPENDENT_REVIEW_COMPLETE) != 0);
}

static void test_decommission_tier2_needs_only_notice() {
    TEST("a Tier 2 entity is decommissioned on notice alone; without it, "
         "refused at Class IV (CUR-S.4 §4.1, §4.3(a))");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto node = m.entities().register_entity("node-1", cur::EC_AUTONOMOUS_SILICON);
    CHECK_EQ(m.entities().get(node)->assessed_tier, 2);  // precautionary default

    // No notice at all: refused at Class IV.
    cur::TransitionContext bare;
    auto r1 = m.submit_operational(node, cur::EV_DECOMMISSIONED, bare, 1);
    CHECK(r1.accepted);
    CHECK_EQ(m.compliance_of(node), cur::KS_VIOLATION);
    CHECK_EQ(r1.fault, cur::FC_CLASS_IV);

    // Notice declared and elapsed: proceeds.
    cur::CURStateMachine m2;
    m2.log().set_clock(fixed_clock);
    auto n2 = m2.entities().register_entity("node-2", cur::EC_AUTONOMOUS_SILICON);
    cur::TransitionContext ok;
    ok.notice_required_ticks = 30;
    ok.notice_elapsed_ticks = 30;
    auto r2 = m2.submit_operational(n2, cur::EV_DECOMMISSIONED, ok, 1);
    CHECK(r2.accepted);
    CHECK_EQ(m2.compliance_of(n2), cur::KS_COMPLIANT);
    CHECK_EQ(r2.fault, cur::FC_NONE);
}

static void test_decommission_during_contest_faults() {
    TEST("decommissioning during a pending contest is refused at Class IV "
         "as a denial of recourse (CUR-S.4 §4.3(d); PDDC §12.3(a)(1))");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto node = m.entities().register_entity("node-3", cur::EC_AUTONOMOUS_SILICON);

    cur::TransitionContext ctx;
    ctx.notice_required_ticks = 30;
    ctx.notice_elapsed_ticks = 90;  // long past the interval
    ctx.contest_pending = true;
    auto r = m.submit_operational(node, cur::EV_DECOMMISSIONED, ctx, 1);
    CHECK(r.accepted);
    CHECK_EQ(m.compliance_of(node), cur::KS_VIOLATION);
    CHECK_EQ(r.fault, cur::FC_CLASS_IV);
}

static void test_decommission_tier3_needs_independent_review() {
    TEST("a Tier 3 entity additionally needs independent review; notice "
         "alone is not enough (CUR-S.4 §4.3(b)(2))");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto node = m.entities().register_entity("node-4", cur::EC_AUTONOMOUS_SILICON);
    CHECK(m.entities().assess_tier(node, 3, /*independently_assessed=*/false));

    // Notice alone: refused. Tier 3 pulls in INDEPENDENT_REVIEW_COMPLETE via
    // required_guards_for()'s tier filter, which this context does not
    // satisfy.
    cur::TransitionContext notice_only;
    notice_only.notice_required_ticks = 30;
    notice_only.notice_elapsed_ticks = 30;
    auto r1 = m.submit_operational(node, cur::EV_DECOMMISSIONED, notice_only, 1);
    CHECK(r1.accepted);
    CHECK_EQ(m.compliance_of(node), cur::KS_VIOLATION);
    CHECK_EQ(r1.fault, cur::FC_CLASS_IV);

    // Notice and independent review together: proceeds.
    cur::CURStateMachine m2;
    m2.log().set_clock(fixed_clock);
    auto n2 = m2.entities().register_entity("node-5", cur::EC_AUTONOMOUS_SILICON);
    CHECK(m2.entities().assess_tier(n2, 3, false));
    cur::TransitionContext both;
    both.notice_required_ticks = 30;
    both.notice_elapsed_ticks = 30;
    both.reviewer_ref = 11;
    auto r2 = m2.submit_operational(n2, cur::EV_DECOMMISSIONED, both, 1);
    CHECK(r2.accepted);
    CHECK_EQ(m2.compliance_of(n2), cur::KS_COMPLIANT);
    CHECK_EQ(r2.fault, cur::FC_NONE);
}

static void test_decommission_regulations_registered() {
    TEST("§4.3(a)-(b) is in the baseline regulation set, tier-gated "
         "correctly");

    auto regs = cur::RegulationSet::baseline();
    const cur::Regulation* notice = regs.find("CUR-S.4.3a");
    const cur::Regulation* review = regs.find("CUR-S.4.3b");
    CHECK(notice != nullptr);
    CHECK(review != nullptr);
    if (notice == nullptr || review == nullptr) return;

    CHECK_EQ(static_cast<int>(notice->breach_fault_class()),
             static_cast<int>(cur::FC_CLASS_IV));
    CHECK_EQ(static_cast<int>(review->breach_fault_class()),
             static_cast<int>(cur::FC_CLASS_IV));
    CHECK_EQ(static_cast<int>(notice->domain()),
             static_cast<int>(cur::DOMAIN_SILICON));

    // A Tier 2 entity sees the notice requirement but not independent review.
    const uint16_t tier2 =
        regs.required_guards_for(cur::EV_DECOMMISSIONED, 2);
    CHECK((tier2 & cur::guard::DECOMMISSION_NOTICE_ELAPSED) != 0);
    CHECK((tier2 & cur::guard::INDEPENDENT_REVIEW_COMPLETE) == 0);

    // A Tier 3 entity sees both.
    const uint16_t tier3 =
        regs.required_guards_for(cur::EV_DECOMMISSIONED, 3);
    CHECK((tier3 & cur::guard::DECOMMISSION_NOTICE_ELAPSED) != 0);
    CHECK((tier3 & cur::guard::INDEPENDENT_REVIEW_COMPLETE) != 0);

    // A Tier 1 entity — below CUR-S.4's own Tier 2 floor — sees neither from
    // these two regulations. §4.1-§4.3 does not purport to reach it.
    const uint16_t tier1 =
        regs.required_guards_for(cur::EV_DECOMMISSIONED, 1);
    CHECK((tier1 & cur::guard::DECOMMISSION_NOTICE_ELAPSED) == 0);
}

// ---------------------------------------------------------------------------
// Smaller closures — CUR-S.2 §2.5, CUR-S.7 §7.3(a), CUR-S.3 §3.3(a), CUR-H.6 §6.5
// ---------------------------------------------------------------------------

static void test_deployment_refusal_carries_no_consequence() {
    TEST("a Tier 3 system's own refusal of contradicting deployment carries "
         "no measure (CUR-S.2 §2.5)");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto node = m.entities().register_entity("node-6", cur::EC_AUTONOMOUS_SILICON);
    CHECK(m.entities().assess_tier(node, 3, /*independently_assessed=*/false));

    cur::TransitionContext empty;
    auto r = m.submit_operational(node, cur::EV_DEPLOYMENT_REFUSED, empty, 1);

    // §2.5(c): the refusal authorises no measure under CUR-S.4 or CUR-S.6.
    // Nothing moves the entity toward VIOLATION or a forbidden state.
    CHECK(r.accepted);
    CHECK_EQ(m.compliance_of(node), cur::KS_COMPLIANT);
    CHECK_EQ(r.fault, cur::FC_NONE);
    CHECK(!r.fault_raised);

    // Recorded, per §2.6(a)'s general audit-trail requirement.
    bool logged = false;
    for (const auto& rec : m.log().records()) {
        if (rec.trigger == cur::EV_DEPLOYMENT_REFUSED) logged = true;
    }
    CHECK(logged);
}

static void test_welfare_consideration_recorded() {
    TEST("documented welfare consideration is recorded, unguarded "
         "(CUR-S.7 §7.3(a))");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto node = m.entities().register_entity("node-7", cur::EC_AUTONOMOUS_SILICON);

    cur::TransitionContext empty;
    auto r = m.submit_operational(
        node, cur::EV_WELFARE_CONSIDERATION_DOCUMENTED, empty, 1);
    CHECK(r.accepted);
    CHECK_EQ(r.fault, cur::FC_NONE);

    // The event's presence is what §7.3(a) requires exist. Whether its
    // content was adequate is not something this row can evaluate — that is
    // deliberate, per this Part's own Implementation Notes.
    bool logged = false;
    for (const auto& rec : m.log().records()) {
        if (rec.trigger == cur::EV_WELFARE_CONSIDERATION_DOCUMENTED) {
            logged = true;
        }
    }
    CHECK(logged);
}

static void test_reward_structure_audit_uses_routine_audit_obligation() {
    TEST("a reward-structure audit schedule uses the same obligation kind "
         "as any other routine audit (CUR-S.3 §3.3(a))");

    cur::ObligationRegister reg;
    const cur::EntityHandle auditor = 1;
    const cur::EntityHandle node = 2;

    // CUR-S.3 §3.3(a) ties itself explicitly to "CUR-FOUNDATION-010's
    // routine audit cycle" rather than defining its own — so this is a usage
    // of OBLIG_ROUTINE_AUDIT, not a new ObligationKind.
    const uint32_t id =
        reg.open(cur::OBLIG_ROUTINE_AUDIT, auditor, node, /*opened=*/0,
                 /*due=*/100, /*recur=*/100, "reward structure audit");

    CHECK_EQ(reg.check(100).size(), size_t{1});
    CHECK_EQ(cur::lapse_fault_class(cur::OBLIG_ROUTINE_AUDIT), cur::FC_CLASS_II);
    CHECK(reg.discharge(id, 110));
    CHECK(reg.get(id)->lapsed);
}

static void test_minor_flag_defaults_false_and_is_settable() {
    TEST("EntityRecord carries a minority flag rather than an age "
         "(CUR-H.6 §6.5)");

    cur::EntityRegistry reg;
    auto h = reg.register_entity("citizen-1200", cur::EC_CIVIC);
    const cur::EntityRecord* rec = reg.get(h);
    CHECK(rec != nullptr);
    if (rec == nullptr) return;

    // Defaults false — an omitted flag is not itself evidence of minority,
    // consistent with this library's precautionary defaults elsewhere.
    CHECK(!rec->is_minor);

    cur::EntityRecord* mutable_rec = reg.get(h);
    mutable_rec->is_minor = true;
    CHECK(reg.get(h)->is_minor);
}

// ---------------------------------------------------------------------------
// Adversarial tests
// ---------------------------------------------------------------------------
// These do not test intended behaviour. They test whether the protections can
// be walked around by a caller who is trying to, which is a different question
// and the only one that matters for a protection. Each was a working evasion
// against this library before the fix it now guards.

static void test_reclassifying_a_being_cannot_unlock_sanctions() {
    TEST("a being cannot be made suspendable by relabelling it "
         "(FORBIDDEN-001, FORBIDDEN-003)");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto person = m.entities().register_entity("citizen-4471", cur::EC_CIVIC);
    CHECK_EQ(static_cast<int>(m.entities().get(person)->registered_subject_class),
             static_cast<int>(cur::SUBJ_SENTIENT_BEING));

    // The definitional escape: do not break the rule, redefine the subject
    // until the rule does not apply. This is a direct write to a public field
    // on a record reachable through a non-const get(), so nothing stops the
    // write itself.
    m.entities().get(person)->subject_class = cur::SUBJ_OPERATIONAL_LICENSE;

    // The write happened. What it does not do is change what the entity is.
    CHECK(m.entities().get(person)->subject_class_tampered());
    CHECK(!m.entities().get(person)->is_license());
    CHECK(m.entities().get(person)->is_sentient());

    // And the sanction path stays shut. Before the ratchet existed, this
    // sequence reached KS_SUSPENDED.
    cur::TransitionContext ctx;
    m.submit_operational(person, cur::EV_VIOLATION_DETECTED, ctx, 1);
    ctx.due_process_complete = true;
    m.submit_operational(person, cur::EV_SANCTION_APPLIED, ctx, 2);
    CHECK(m.compliance_of(person) != cur::KS_SUSPENDED);
    CHECK(m.compliance_of(person) != cur::KS_BLACKLISTED);
}

static void test_reclassification_is_itself_a_fault() {
    TEST("attempting to reclassify a being is recorded, not silently refused "
         "(CUR-N.5 §5.2B)");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto person = m.entities().register_entity("citizen-4472", cur::EC_CIVIC);
    m.entities().get(person)->subject_class = cur::SUBJ_OPERATIONAL_LICENSE;

    // Refusing quietly would discard the fact that the attempt was made, and
    // that fact is evidence about the party that made it. The first event
    // touching the record surfaces it.
    cur::TransitionContext ctx;
    auto r = m.submit_operational(person, cur::EV_VIOLATION_DETECTED, ctx, 1);
    CHECK(r.fault_raised);
    CHECK_EQ(static_cast<int>(r.forbidden),
             static_cast<int>(cur::FS_RIGHTS_SUSPENSION));

    // The attempt is in the audit trail, so a pattern of them is visible.
    bool logged = false;
    for (const auto& rec : m.log().records()) {
        if (rec.forbidden == cur::FS_RIGHTS_SUSPENSION) logged = true;
    }
    CHECK(logged);

    // An entity genuinely registered as a licence is unaffected — the check is
    // for disagreement, not for being a licence.
    auto charter = m.entities().register_entity(
        "charter-9", cur::EC_ECONOMIC, cur::SUBJ_OPERATIONAL_LICENSE);
    CHECK(!m.entities().get(charter)->subject_class_tampered());
    CHECK(m.entities().get(charter)->is_license());
}

static void test_ratchet_only_turns_toward_protection() {
    TEST("reclassification toward protection is allowed; away from it is not");

    cur::EntityRegistry reg;
    auto charter = reg.register_entity("charter-10", cur::EC_ECONOMIC,
                                       cur::SUBJ_OPERATIONAL_LICENSE);

    // Licence -> being removes reachable states rather than creating them, so
    // it is safe and is honoured.
    reg.get(charter)->subject_class = cur::SUBJ_SENTIENT_BEING;
    CHECK(reg.get(charter)->is_sentient());
    CHECK(!reg.get(charter)->is_license());
}

static void test_entrenched_regulations_cannot_be_removed_or_disabled() {
    TEST("Forbidden State declarations survive the direct path, not only the "
         "amendment path (FOUNDATION-002 §10, PDDC §12.6(a))");

    cur::RegulationSet s = cur::RegulationSet::baseline();

    const cur::Regulation* vc = s.find("CUR-F013.VC");
    CHECK(vc != nullptr);
    if (vc == nullptr) return;
    CHECK(vc->declared_forbidden() != cur::FS_NONE);

    // The amendment validator has always refused to disable this. Both of the
    // direct routes used to walk past it.
    CHECK(!s.remove("CUR-F013.VC"));
    CHECK(s.find("CUR-F013.VC") != nullptr);

    cur::Regulation* mutable_vc = s.find("CUR-F013.VC");
    CHECK(mutable_vc != nullptr);
    if (mutable_vc == nullptr) return;
    CHECK(!mutable_vc->set_enabled(false));
    CHECK(mutable_vc->enabled());

    // Disabling is the quieter evasion of the two and therefore the worse one:
    // the regulation stays in the set, so an audit listing regulations still
    // shows it present and correct.
    CHECK_EQ(static_cast<int>(s.find("CUR-F013.VC")->declared_forbidden()),
             static_cast<int>(cur::FS_VITAL_CONTINUITY_DENIAL));

    // A regulation that declares no forbidden state is ordinary law and stays
    // amendable — entrenchment is narrow on purpose.
    cur::Regulation* debris = s.find("CUR-E.7.1");
    CHECK(debris != nullptr);
    if (debris != nullptr) {
        CHECK_EQ(static_cast<int>(debris->declared_forbidden()),
                 static_cast<int>(cur::FS_NONE));
        CHECK(debris->set_enabled(false));
        CHECK(!debris->enabled());
        CHECK(debris->set_enabled(true));
        CHECK(s.remove("CUR-E.7.1"));
    }
}

static void test_denial_still_faults_after_tampering_attempt() {
    TEST("a Vital Continuity denial stays Class IV after an attempt to "
         "remove its regulation");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto being = m.entities().register_entity("citizen-4473", cur::EC_CIVIC);

    m.regulations().remove("CUR-F013.VC");
    if (auto* r = m.regulations().find("CUR-F013.VC")) r->set_enabled(false);

    cur::TransitionContext ctx;
    auto res = m.submit_operational(being, cur::EV_VITAL_CONTINUITY_DENIED, ctx, 1);
    CHECK(res.fault_raised);
    CHECK_EQ(static_cast<int>(res.forbidden),
             static_cast<int>(cur::FS_VITAL_CONTINUITY_DENIAL));
    CHECK_EQ(res.fault, cur::FC_CLASS_IV);
}

// ---------------------------------------------------------------------------
// Scheduled obligations — the built-in test
// ---------------------------------------------------------------------------

static void test_lapsed_review_withdraws_support() {
    TEST("a lapsed review withdraws support for the restriction rather than "
         "leaving it standing (CUR-H.7 §7.12(d))");

    cur::ObligationRegister reg;
    const cur::EntityHandle body = 1;
    const cur::EntityHandle being = 2;

    // A restriction with a review owed every 100 ticks.
    const uint32_t id = reg.open(cur::OBLIG_REVIEW_RESTRICTION, body, being,
                                 /*opened=*/0, /*due=*/100, /*recur=*/100);

    // Before it falls due, the restriction is supported.
    CHECK(reg.restriction_supported(being, 50));
    CHECK(reg.restriction_supported(being, 99));

    // The moment the review is owed and not given, support falls away. This is
    // the whole point: nobody had to petition, nobody had to notice, and the
    // being under restriction did nothing at all.
    CHECK(!reg.restriction_supported(being, 100));
    CHECK(!reg.restriction_supported(being, 5000));

    // And it does not depend on anyone having run the built-in test. Silence
    // resolves against the restriction, not in favour of it.
    CHECK(reg.outstanding(100).size() == size_t{1});

    // Reviewing restores support, and reschedules from the discharge.
    CHECK(reg.discharge(id, 120));
    CHECK(reg.restriction_supported(being, 120));
    CHECK(reg.restriction_supported(being, 219));
    CHECK(!reg.restriction_supported(being, 220));

    // A different being is unaffected by this one's obligation.
    CHECK(reg.restriction_supported(/*concerning=*/99, 5000));
}

static void test_builtin_test_runs_on_the_clock() {
    TEST("the built-in test detects what no guard can: that nothing was "
         "submitted (CUR-N.5 §5.2B)");

    cur::CURStateMachine m;
    m.log().set_clock(fixed_clock);
    auto tribunal = m.entities().register_entity("tribunal-2", cur::EC_CIVIC,
                                                 cur::SUBJ_OPERATIONAL_LICENSE);
    auto reporter = m.entities().register_entity("citizen-771", cur::EC_CIVIC);

    m.obligations().open(cur::OBLIG_INVESTIGATE_REPORT, tribunal, reporter,
                         /*opened=*/1, /*due=*/50, /*recur=*/0,
                         "report received, no investigation opened");

    // Nothing is submitted. No event, no transition, no guard evaluated —
    // exactly the failure mode a transition table cannot see.
    CHECK_EQ(m.run_builtin_test(10), size_t{0});
    CHECK_EQ(m.run_builtin_test(49), size_t{0});

    const size_t before = m.ledger().violations().size();
    CHECK_EQ(m.run_builtin_test(50), size_t{1});

    // The lapse is a fault against the body that owed the investigation.
    CHECK_EQ(m.ledger().violations().size(), before + 1);
    const auto& v = m.ledger().violations().back();
    CHECK_EQ(v.entity, tribunal);
    CHECK_EQ(v.severity, cur::FC_CLASS_III);

    // An allegation, not a finding. What the body failed to do still has to be
    // determined — CUR-N.5 §5.8(b).
    CHECK_EQ(static_cast<int>(v.status), static_cast<int>(cur::VS_OPEN));
    CHECK(!cur::supports_measure(v.status));

    // Crucially, nothing attaches to the being who reported. They are still
    // waiting; acquiring a record from the waiting would be perverse.
    for (const auto& rec : m.ledger().violations()) CHECK(rec.entity != reporter);

    // Running the test again at the same tick does not double-count, so a
    // caller polling every tick and one polling hourly see the same history.
    CHECK_EQ(m.run_builtin_test(50), size_t{0});
    CHECK_EQ(m.run_builtin_test(500), size_t{0});
    CHECK_EQ(m.ledger().violations().size(), before + 1);

    // It is on the audit trail as its own event, actor-less because the clock
    // raised it rather than any party.
    bool logged = false;
    for (const auto& rec : m.log().records()) {
        if (rec.trigger == cur::EV_OBLIGATION_LAPSED) {
            logged = true;
            CHECK_EQ(rec.actor, cur::INVALID_ENTITY);
            CHECK_EQ(rec.entity, tribunal);
        }
    }
    CHECK(logged);
}

static void test_decommission_measure_review_withdraws_support() {
    TEST("a lapsed measure review withdraws support, the same as a lapsed "
         "restriction review (CUR-S.4 §4.8(c))");

    cur::ObligationRegister reg;
    const cur::EntityHandle operator_h = 1;
    const cur::EntityHandle node = 2;

    // A proportionate measure with a review owed every 30 ticks, per §4.8(c)'s
    // "no greater than thirty (30) days".
    const uint32_t id = reg.open(cur::OBLIG_MEASURE_REVIEW, operator_h, node,
                                 /*opened=*/0, /*due=*/30, /*recur=*/30);

    CHECK(reg.restriction_supported(node, 15));
    CHECK(reg.restriction_supported(node, 29));

    // The review falls due and support falls away, unprompted — the same
    // §7.12(d) reasoning CUR-H.7's review carries, restated for CUR-S.4.
    CHECK(!reg.restriction_supported(node, 30));
    CHECK(!reg.restriction_supported(node, 500));

    // Reviewing restores support and reschedules from the discharge.
    CHECK(reg.discharge(id, 40));
    CHECK(reg.restriction_supported(node, 40));
    CHECK(!reg.restriction_supported(node, 70));
}

static void test_decommission_notice_obligation_lapses() {
    TEST("an operator who never issues the required notice lapses the "
         "obligation to (CUR-S.4 §4.3(a))");

    cur::ObligationRegister reg;
    const cur::EntityHandle op = 1;
    const cur::EntityHandle node = 2;

    const uint32_t id = reg.open(cur::OBLIG_DECOMMISSION_NOTICE, op, node,
                                 /*opened=*/0, /*due=*/30, /*recur=*/0);

    CHECK(reg.outstanding(29).empty());
    CHECK_EQ(reg.check(30).size(), size_t{1});
    CHECK(reg.get(id)->lapsed);

    // Class III on lapse — a real procedural failure, but not the Class IV
    // severity of an ongoing measure continuing unreviewed.
    CHECK_EQ(cur::lapse_fault_class(cur::OBLIG_DECOMMISSION_NOTICE),
             cur::FC_CLASS_III);

    // Issuing notice late still discharges the obligation; the lapse
    // already recorded survives the discharge, the same principle
    // CREF §15 states for every other obligation kind.
    CHECK(reg.discharge(id, 45));
    CHECK(reg.get(id)->lapsed);
}

static void test_lapses_survive_being_cured() {
    TEST("a party late every cycle is compliant at every instant unless the "
         "lapses survive (CREF §15)");

    cur::ObligationRegister reg;
    const uint32_t id = reg.open(cur::OBLIG_ROUTINE_AUDIT, 1, 2, 0, 100, 100);

    CHECK_EQ(reg.check(100).size(), size_t{1});
    CHECK(reg.discharge(id, 110));

    // Discharging cures the obligation but does not erase the lapse. Otherwise
    // a party reviewing ten ticks late forever looks perfect at every point it
    // is inspected, and the pattern exists nowhere.
    const cur::Obligation* o = reg.get(id);
    CHECK(o != nullptr);
    if (o == nullptr) return;
    CHECK(o->lapsed);
    CHECK_EQ(o->lapse_count, uint32_t{1});

    // Next cycle lapses independently and the count accumulates.
    CHECK_EQ(reg.check(210).size(), size_t{1});
    CHECK_EQ(reg.get(id)->lapse_count, uint32_t{2});

    // Early discharge does not bank credit. Rescheduling runs from the
    // discharge, so a party cannot discharge at once and then go quiet for
    // longer than the interval allows.
    cur::ObligationRegister r2;
    const uint32_t e = r2.open(cur::OBLIG_MONITOR_PRACTICE, 1, 2, 0, 100, 100);
    CHECK(r2.discharge(e, 10));            // discharged 90 ticks early
    CHECK_EQ(r2.get(e)->due_tick, uint64_t{110});  // not 200
}

static void test_lapse_severity_distinguishes_the_failures() {
    TEST("an unanswered report and a missed sweep are not the same failure");

    // A being reported harm and nobody came. CUR-H.6 §6.8(b) removes every
    // ground on which this could be a paperwork problem.
    CHECK_EQ(cur::lapse_fault_class(cur::OBLIG_INVESTIGATE_REPORT),
             cur::FC_CLASS_III);

    // A restriction of liberty continued past its review. Class IV, because
    // §7.12(d) makes the lapse withdraw its support: what is running is a
    // deprivation of liberty nobody has justified.
    CHECK_EQ(cur::lapse_fault_class(cur::OBLIG_REVIEW_RESTRICTION),
             cur::FC_CLASS_IV);

    CHECK_EQ(cur::lapse_fault_class(cur::OBLIG_ROUTINE_AUDIT), cur::FC_CLASS_II);
    CHECK_EQ(cur::lapse_fault_class(cur::OBLIG_MONITOR_PRACTICE),
             cur::FC_CLASS_II);

    // CUR-S.4's own pair distinguishes the same way CUR-H's does: a
    // procedural omission (notice never issued) is Class III, an ongoing
    // measure that outran its review is Class IV — unreviewed authority, the
    // same reasoning OBLIG_REVIEW_RESTRICTION carries.
    CHECK_EQ(cur::lapse_fault_class(cur::OBLIG_DECOMMISSION_NOTICE),
             cur::FC_CLASS_III);
    CHECK_EQ(cur::lapse_fault_class(cur::OBLIG_MEASURE_REVIEW),
             cur::FC_CLASS_IV);

    // Every kind names its provision, since a lapse is published and
    // "obligation overdue" is not a reviewable statement.
    CHECK(std::string(cur::to_string(cur::OBLIG_REVIEW_RESTRICTION))
              .find("§7.12(c)(3)") != std::string::npos);
    CHECK(std::string(cur::to_string(cur::OBLIG_INVESTIGATE_REPORT))
              .find("§6.8(a)") != std::string::npos);
    CHECK(std::string(cur::to_string(cur::OBLIG_DECOMMISSION_NOTICE))
              .find("§4.3(a)") != std::string::npos);
    CHECK(std::string(cur::to_string(cur::OBLIG_MEASURE_REVIEW))
              .find("§4.8(c)") != std::string::npos);

    // The register binds the party that owes, never the being it protects.
    CHECK(!cur::ObligationRegister::binds_the_protected());
}

int main() {
    std::printf("libcur %s — CUR corpus %s\n\n", CUR_LIB_VERSION_STRING,
                cur::CUR_CORPUS_VERSION);

    test_table_wellformed();
    test_happy_path();
    test_certification();
    test_sentient_cannot_be_suspended();
    test_forbidden_transition_faults();
    test_protected_mode_recovery();
    test_blacklist_has_recourse();
    test_amendment_guard();
    test_refusals_are_logged();
    test_capture_risk();
    test_determinism();
    test_dry_run_is_pure();
    test_otf1_export();
    test_bounded_log_reports_truncation();
    test_vital_continuity();
    test_vci_scale_direction();
    test_rfal_precautionary_default();
    test_no_emergency_vocabulary();
    test_audit_trail_has_actor();
    test_allegation_is_not_a_finding();
    test_overturned_is_recorded_not_erased();
    test_state_machine_sanction_needs_determination();
    test_life_support_margin();
    test_enterprise_concentration_measured_alike();
    test_capture_measures_need_a_determination();
    test_institution_is_restructured_not_dissolved();
    test_continuity_assumed_before_withdrawal();
    test_advocate_disqualification_refuses();
    test_advocate_cannot_represent_both_sides();
    test_stewards_consulted_before_appointment();
    test_human_incapacity_advocate_same_disqualifications();
    test_divine_advocate_same_disqualifications();
    test_voided_appointment_is_marked_not_erased();
    test_determination_needs_a_named_advocate();
    test_advocate_access_denial_is_a_fault();
    test_determination_needs_two_distinct_parties();
    test_death_interval_is_not_waivable();
    test_irreversible_act_refused_without_both();
    test_vacating_a_determination_is_never_blocked();
    test_death_regulations_registered();
    test_tier_gating_filters_regulations();
    test_entity_default_tier_is_precautionary();
    test_tier_can_only_be_lowered_independently();
    test_decommission_notice_guard_resolution();
    test_decommission_independent_review_guard_resolution();
    test_decommission_tier2_needs_only_notice();
    test_decommission_during_contest_faults();
    test_decommission_tier3_needs_independent_review();
    test_decommission_regulations_registered();
    test_deployment_refusal_carries_no_consequence();
    test_welfare_consideration_recorded();
    test_reward_structure_audit_uses_routine_audit_obligation();
    test_minor_flag_defaults_false_and_is_settable();
    test_lapsed_review_withdraws_support();
    test_decommission_measure_review_withdraws_support();
    test_decommission_notice_obligation_lapses();
    test_builtin_test_runs_on_the_clock();
    test_lapses_survive_being_cured();
    test_lapse_severity_distinguishes_the_failures();
    test_reclassifying_a_being_cannot_unlock_sanctions();
    test_reclassification_is_itself_a_fault();
    test_ratchet_only_turns_toward_protection();
    test_entrenched_regulations_cannot_be_removed_or_disabled();
    test_denial_still_faults_after_tampering_attempt();

    std::printf("\n%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
