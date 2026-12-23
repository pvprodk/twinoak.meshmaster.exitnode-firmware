// The pace and the price.
//
// The **price** is `TransactionCosts.For` of src/MeshMaster.Core/Transport/PlannedLoad.cs - the
// table of EXIT-NODES §7 as code, and what the server's planned load charges a schedule with
// before the operator is allowed to save it. If this board spent a different number of
// transactions on the same job, the page's promise would be a guess.
//
// The **pace** is `Throttle` of src/MeshMaster.Agent/Budget.cs: one transaction at a time, at
// least `minGapSeconds` between two starts, at most `maxTransactionsPerMinute` in any sixty
// seconds, and a burst of claimed work executed at that pace rather than refused.
//
// The session cache beside them is what makes a claimed status+telemetry pair cost one login.

#include <gtest/gtest.h>

#include <agent/Airtime.h>
#include <agent/Sessions.h>

namespace {

// ------------------------------------------------------------------ the price

TEST(TransactionCosts, TheFourTypesCostWhatThePlannedLoadPricesThem) {
  // status: the status request, and the owner-info request beside it - two at **every** class
  // since meshmaster.dk's task p4.30-181, which took the class parameter off
  // `TransactionCosts.StatusRequests` because `handleRequest` checks no permission for that
  // request and its reply carries the node name and the owner info as well as the version. This
  // is §7's row - the ceiling - and `transactionsOf` is what takes it back down to one for a
  // claim whose payload said the reply is not wanted.
  EXPECT_EQ(mm::transactionsFor("status", mm::CredentialClass::Guest), 2);
  EXPECT_EQ(mm::transactionsFor("status", mm::CredentialClass::Admin), 2);
  EXPECT_EQ(mm::transactionsFor("status", mm::CredentialClass::Acl), 2);

  EXPECT_EQ(mm::transactionsFor("telemetry", mm::CredentialClass::Acl), 1);
  EXPECT_EQ(mm::transactionsFor("trace", mm::CredentialClass::None), 1);

  // neighbours: the firmware answers a page at a time, so a well-connected repeater costs more
  // than a lonely one. Unknown is the one page every reply has.
  EXPECT_EQ(mm::transactionsFor("neighbours", mm::CredentialClass::Acl), 1);
  EXPECT_EQ(mm::transactionsFor("neighbours", mm::CredentialClass::Acl, 0), 1);
  EXPECT_EQ(mm::transactionsFor("neighbours", mm::CredentialClass::Acl, 9), 1);
  EXPECT_EQ(mm::transactionsFor("neighbours", mm::CredentialClass::Acl, 10), 2);
  EXPECT_EQ(mm::transactionsFor("neighbours", mm::CredentialClass::Acl, 18), 2);
  EXPECT_EQ(mm::transactionsFor("neighbours", mm::CredentialClass::Acl, 19), 3);
}

// MONITORING §2's own arithmetic, in the guidance printed beside the schedule fields: a
// status+telemetry pair is one login and two requests, and the status read's own second request
// makes it four - at either class since meshmaster.dk's task p4.30-181, which is the read that
// fetches the owner-info reply; the twenty-three daily reads whose claim says the reply is fresh
// are three, as `transactionsOf` prices them.
// The writes (tasks p4-53, 54, 55): an apply is n + m + 1 with m = n, two commands being five
// transactions and a login; every other write is one command, one reply, sent once.
TEST(TransactionCosts, TheWritesCostWhatThePlannedLoadPricesThem) {
  EXPECT_EQ(mm::transactionsFor("config.apply", mm::CredentialClass::Admin, 2), 5);
  EXPECT_EQ(mm::transactionsFor("config.apply", mm::CredentialClass::Admin, 3), 7);
  EXPECT_EQ(mm::transactionsFor("config.apply", mm::CredentialClass::Admin, 1), 3);
  EXPECT_EQ(mm::transactionsFor("config.apply", mm::CredentialClass::Admin), 3) << "an unknown plan is priced as one command";
  for (const char* type : {"cli", "advert.request", "clock.sync", "password.set", "reboot"}) {
    EXPECT_EQ(mm::transactionsFor(type, mm::CredentialClass::Admin), 1) << type;
  }
}

// **The line that cannot be asked twice is priced with its check** (task p1.10-48). `setperm
// <own key> <level>` is one command and one reply in §7's row, and that is what it costs on a
// repeater that answers it - but it is sent once and its silence read back with a blank login,
// so the row is the line **and** that check, and so is the restore, which is the same line. The
// second round a check answered at admin leads to is beyond the estimate, exactly as the
// login's own second try is (`kTransactionsForLogin` is one and the sequence tries twice): the
// lease bounds those, and counting them here would refuse the daily probes of every pair that
// holds a grant.
TEST(TransactionCosts, TheLineThatCannotBeAskedTwiceIsPricedWithItsCheck) {
  EXPECT_EQ(mm::kTransactionsForOwnEntryWrite, 2) << "the line, and the blank login that checks it";
  EXPECT_EQ(mm::kTransactionsForLogin, 1) << "one, though the sequence tries twice: the same kind of estimate";
  EXPECT_EQ(mm::transactionsFor("acl.set", mm::CredentialClass::Admin), mm::kTransactionsForOwnEntryWrite);
  EXPECT_EQ(mm::kTransactionsForAclRestore, mm::kTransactionsForOwnEntryWrite)
      << "the restore is the same line, checked the same way";
  // And nothing else moved with it: the row of every other write is still one.
  for (const char* type : {"cli", "advert.request", "clock.sync", "password.set", "reboot", "discover"}) {
    EXPECT_EQ(mm::transactionsFor(type, mm::CredentialClass::Admin), 1) << type;
  }
}

TEST(TransactionCosts, TheStatusAndTelemetryPairCostsFourAtEitherClass) {
  const int guestPair = mm::kTransactionsForLogin + mm::transactionsFor("status", mm::CredentialClass::Guest) +
                        mm::transactionsFor("telemetry", mm::CredentialClass::Guest);
  const int aclPair = mm::kTransactionsForLogin + mm::transactionsFor("status", mm::CredentialClass::Acl) +
                      mm::transactionsFor("telemetry", mm::CredentialClass::Acl);
  EXPECT_EQ(guestPair, 4);
  EXPECT_EQ(aclPair, 4);
}

TEST(TransactionCosts, ATraceNeedsNoLoginAtAll) {
  // "trace | none | 1" in EXIT-NODES §7's table: the firmware answers a trace to anybody.
  EXPECT_EQ(mm::roleNeededFor(mm::CredentialClass::None), mm::kPermGuest);
  EXPECT_EQ(mm::transactionsFor("trace", mm::CredentialClass::None), 1);
}

// ------------------------------------------------------------------ the pace

mm::AirtimeGate gateWith(int perMinute, int gapSeconds) {
  mm::AirtimeGate gate;
  mm::AgentBudget budget;
  budget.maxTransactionsPerMinute = perMinute;
  budget.minGapSeconds = gapSeconds;
  gate.setBudget(budget);
  return gate;
}

TEST(AirtimeGate, TheFirstTransactionGoesAtOnce) {
  mm::AirtimeGate gate = gateWith(2, 20);
  EXPECT_EQ(gate.waitMs(0), 0u);
  EXPECT_EQ(gate.waitMs(1234567), 0u);
}

TEST(AirtimeGate, TheGapIsHeldBetweenTwoStarts) {
  mm::AirtimeGate gate = gateWith(120, 20);  // a ceiling far away, so only the gap can bite
  gate.took(1000);
  EXPECT_EQ(gate.waitMs(1000), 20000u);
  EXPECT_EQ(gate.waitMs(15000), 6000u);
  EXPECT_EQ(gate.waitMs(21000), 0u);
  EXPECT_EQ(gate.waitMs(999999), 0u);
}

TEST(AirtimeGate, TheCeilingHoldsTheThirdOfTwoAMinuteUntilTheWindowMoves) {
  mm::AirtimeGate gate = gateWith(2, 0);  // no gap, so only the ceiling can bite
  gate.took(0);
  gate.took(30000);
  // Two in the window: the next may go when the oldest is a minute old.
  EXPECT_EQ(gate.waitMs(30000), 30000u);
  EXPECT_EQ(gate.waitMs(59999), 1u);
  EXPECT_EQ(gate.waitMs(60000), 0u);
  EXPECT_EQ(gate.inWindow(60000), 1u) << "the first has left the minute";
}

// Five queued reads at a budget of one a minute take five minutes and never a burst - the .NET
// agent's ThrottleTests, arithmetic for arithmetic.
TEST(AirtimeGate, FiveQueuedReadsAreRunAtTheBudgetsPaceAndNeverInABurst) {
  mm::AirtimeGate gate = gateWith(1, 20);
  uint32_t now = 0;
  uint32_t waited = 0;
  for (int i = 0; i < 5; i++) {
    const uint32_t wait = gate.waitMs(now);
    now += wait;
    waited += wait;
    gate.took(now);
  }
  EXPECT_EQ(gate.transmissions(), 5u);
  EXPECT_EQ(waited, 4u * 60000u) << "four minutes of waiting for the last four of five";
  EXPECT_EQ(now, 240000u);
}

TEST(AirtimeGate, TheLongerOfTheGapAndTheWindowIsWhatIsWaited) {
  mm::AirtimeGate gate = gateWith(2, 45);
  gate.took(0);
  EXPECT_EQ(gate.waitMs(0), 45000u) << "only the gap has anything to say about the second";
  gate.took(45000);
  // Two in the minute now. The window would admit the third at 60 000 (a minute after the
  // first) and the gap not until 90 000 (45 s after the second): the longer of the two is what
  // is waited, which is the gap.
  EXPECT_EQ(gate.waitMs(45000), 45000u);
  EXPECT_EQ(gate.waitMs(80000), 10000u);
  EXPECT_EQ(gate.waitMs(90000), 0u);
}

TEST(AirtimeGate, ItSurvivesTheMillisecondCounterWrapping) {
  mm::AirtimeGate gate = gateWith(2, 20);
  const uint32_t nearTheEnd = 0xFFFFF000u;
  gate.took(nearTheEnd);
  EXPECT_EQ(gate.waitMs(nearTheEnd + 1000), 19000u);
  EXPECT_EQ(gate.waitMs(nearTheEnd + 20000), 0u) << "the sum wrapped and the arithmetic still holds";
}

TEST(AirtimeGate, ABudgetOfZeroIsReadAsOneRatherThanAsNoTrafficAtAll) {
  mm::AirtimeGate gate = gateWith(0, 0);
  gate.took(0);
  EXPECT_EQ(gate.waitMs(0), 60000u);
  EXPECT_EQ(gate.waitMs(60000), 0u);
}

TEST(AirtimeGate, TheDefaultBudgetIsTheConservativeOneOfSectionEight) {
  mm::AirtimeGate gate;
  EXPECT_EQ(gate.budget().maxTransactionsPerMinute, 2);
  EXPECT_EQ(gate.budget().minGapSeconds, 20);
}

// ------------------------------------------------------------------ the sessions

TEST(Sessions, AReusedSessionIsWhatMakesAClaimedPairCostOneLogin) {
  mm::SessionStore sessions;
  const char* key = "a1b2";
  EXPECT_EQ(sessions.get(key, mm::CredentialClass::Acl, 0), nullptr);

  ASSERT_NE(sessions.put(key, mm::CredentialClass::Acl, mm::kPermReadOnly, 1000), nullptr);
  const mm::RepeaterSession* reused = sessions.get(key, mm::CredentialClass::Acl, 2000);
  ASSERT_NE(reused, nullptr);
  EXPECT_STREQ(reused->tier(), "read-only");
  EXPECT_EQ(sessions.live(2000), 1u);
}

TEST(Sessions, ASessionIsNeverHeldAboveItsLevel) {
  mm::SessionStore sessions;
  const char* key = "a1b2";
  // A blank login answered at guest for a job that asked for acl: stored at guest, which is what
  // it can carry, and invisible to the class that asked.
  const mm::RepeaterSession* stored = sessions.put(key, mm::CredentialClass::Acl, mm::kPermGuest, 0);
  ASSERT_NE(stored, nullptr);
  EXPECT_EQ(stored->credentialClass, mm::CredentialClass::Guest);
  EXPECT_EQ(sessions.get(key, mm::CredentialClass::Acl, 0), nullptr);
  EXPECT_NE(sessions.get(key, mm::CredentialClass::Guest, 0), nullptr);
  // A session serves its own class and no other, unless it is admin: the .NET store's
  // `session.Class == wanted || session.IsAdmin`. A `trace` runs at class none and asks for no
  // session at all, so nothing is lost by the guest session being invisible to it.
  EXPECT_EQ(sessions.get(key, mm::CredentialClass::None, 0), nullptr);
}

// And that rule is what keeps **guest is enough to read with** honest (meshmaster.dk's task
// p4.30-180): an `acl`-class `status` or `neighbours` whose login was answered at guest runs on
// the session it was given, and the store keeps that session at `guest` - so the next job of a
// class it does not satisfy is handed nothing and logs in afresh, to be judged on its own merits.
// Nothing about the reading that ran widens what the session may carry.
TEST(Sessions, ASessionKeptAtGuestForAReadIsNeverHandedToAJobThatNeedsMore) {
  mm::SessionStore sessions;
  const char* key = "aa44";
  const mm::RepeaterSession* stored = sessions.put(key, mm::CredentialClass::Acl, mm::kPermGuest, 0);
  ASSERT_NE(stored, nullptr);
  EXPECT_STREQ(stored->tier(), "guest");
  EXPECT_FALSE(stored->satisfies(mm::CredentialClass::Acl));
  // The read ran on it; the telemetry of the same claim, and every later acl-class job, does not.
  EXPECT_EQ(sessions.get(key, mm::CredentialClass::Acl, 1000), nullptr);
  EXPECT_EQ(sessions.get(key, mm::CredentialClass::Admin, 1000), nullptr);
  EXPECT_EQ(sessions.get(key, mm::CredentialClass::Guest, 1000), stored);
}

TEST(Sessions, AnAdminSessionServesEveryClassAndAnAclOneServesItsOwn) {
  mm::SessionStore sessions;
  sessions.put("admin", mm::CredentialClass::Admin, mm::kPermAdmin, 0);
  EXPECT_NE(sessions.get("admin", mm::CredentialClass::Admin, 0), nullptr);
  EXPECT_NE(sessions.get("admin", mm::CredentialClass::Acl, 0), nullptr);
  EXPECT_NE(sessions.get("admin", mm::CredentialClass::Guest, 0), nullptr);

  sessions.put("acl", mm::CredentialClass::Acl, mm::kPermReadWrite, 0);
  EXPECT_NE(sessions.get("acl", mm::CredentialClass::Acl, 0), nullptr);
  EXPECT_EQ(sessions.get("acl", mm::CredentialClass::Admin, 0), nullptr);
}

TEST(Sessions, ASessionExpiresAndIsGoneRatherThanStale) {
  mm::SessionStore sessions;
  sessions.put("a1b2", mm::CredentialClass::Acl, mm::kPermReadOnly, 0);
  EXPECT_NE(sessions.get("a1b2", mm::CredentialClass::Acl, mm::SessionStore::kLifetimeMs - 1), nullptr);
  EXPECT_EQ(sessions.get("a1b2", mm::CredentialClass::Acl, mm::SessionStore::kLifetimeMs), nullptr);
  EXPECT_EQ(sessions.live(mm::SessionStore::kLifetimeMs), 0u);
}

TEST(Sessions, ADroppedSessionIsGoneAtOnce) {
  mm::SessionStore sessions;
  sessions.put("a1b2", mm::CredentialClass::Acl, mm::kPermReadOnly, 0);
  sessions.invalidate("a1b2");
  EXPECT_EQ(sessions.get("a1b2", mm::CredentialClass::Acl, 0), nullptr);
}

// The old shape the field printed (`session reused (Admin, read-only, 92 s old)`, task
// p3.5-41): an admin-password login answered read-only, cached under the class that asked.
// Seeded that way, the store refuses it to an admin job and to an acl job, and offers it to a
// guest one - so a below-class session can never be handed to the class that asked for it.
TEST(Sessions, AReadOnlySessionPutUnderAdminIsRefusedToAnAdminJobAndOfferedToAGuestOne) {
  mm::SessionStore sessions;
  const char* key = "b2b2";
  const mm::RepeaterSession* stored = sessions.put(key, mm::CredentialClass::Admin, mm::kPermReadOnly, 0);
  ASSERT_NE(stored, nullptr);
  EXPECT_EQ(stored->credentialClass, mm::CredentialClass::Guest);
  EXPECT_STREQ(stored->tier(), "read-only");
  EXPECT_FALSE(stored->isAdmin());
  EXPECT_EQ(sessions.get(key, mm::CredentialClass::Admin, 0), nullptr);
  EXPECT_EQ(sessions.get(key, mm::CredentialClass::Acl, 0), nullptr);
  EXPECT_EQ(sessions.get(key, mm::CredentialClass::Guest, 0), stored);
  EXPECT_EQ(sessions.live(0), 1u);
}

// An acl.set on our own key is the session's level (task p4.1-60): after a grant the admin
// session is a read-only one, reusable by the next acl-class job and invisible to an admin-class
// one; after a revoke it is gone. The restore's put is the same call.
TEST(Sessions, AnAclSetOfOurOwnKeyDropsTheAdminSessionToTheLevelSetAndARevokeDropsIt) {
  mm::SessionStore sessions;
  const char* key = "ef15";
  sessions.put(key, mm::CredentialClass::Admin, mm::kPermAdmin, 0);
  ASSERT_NE(sessions.get(key, mm::CredentialClass::Admin, 0), nullptr);

  // The restore at the end of an admin session, confirmed by its "OK" or by the blank login that
  // checked it (task p1.10-48). A **grant** of our own key keeps no session at all since that
  // task - the verify logs in by key - so `invalidate` is both halves of this test's second part.
  const mm::RepeaterSession* after = sessions.put(key, mm::CredentialClass::Acl, mm::kPermReadOnly, 1000);
  ASSERT_NE(after, nullptr);
  EXPECT_EQ(after->credentialClass, mm::CredentialClass::Acl);
  EXPECT_STREQ(after->tier(), "read-only");
  EXPECT_EQ(sessions.get(key, mm::CredentialClass::Admin, 1000), nullptr) << "no admin session survives its own setperm";
  EXPECT_EQ(sessions.get(key, mm::CredentialClass::Acl, 1000), after);
  EXPECT_EQ(sessions.live(1000), 1u) << "one session per repeater: the put replaced, not added";

  // The revoke: `setperm <own key> 0` confirmed.
  sessions.invalidate(key);
  EXPECT_EQ(sessions.get(key, mm::CredentialClass::Acl, 1000), nullptr);
  EXPECT_EQ(sessions.get(key, mm::CredentialClass::Guest, 1000), nullptr);
  EXPECT_EQ(sessions.live(1000), 0u);
}

TEST(Sessions, TheSlotsAreReadableForTheConsoleAndHoldNoSecret) {
  mm::SessionStore sessions;
  sessions.put("c3d4", mm::CredentialClass::Acl, mm::kPermReadOnly, 5000);
  int live = 0;
  for (size_t i = 0; i < mm::SessionStore::kMaxSessions; i++) {
    const mm::RepeaterSession* s = sessions.slot(i, 6000);
    if (s == nullptr) continue;
    live++;
    EXPECT_STREQ(s->key, "c3d4");
    EXPECT_EQ(s->loggedInAtMs, 5000u);
    EXPECT_EQ(s->credentialClass, mm::CredentialClass::Acl);
    EXPECT_STREQ(s->tier(), "read-only");
    // What a session is: a key, a class, a role byte, a time - and, since task p1.21-71, the
    // path the claim of the job that opened it carried, which is what the repeater was told the
    // way back from and what tells a job reusing this session that the route has changed. The
    // struct is no bigger than those fields and their padding. **Still no secret**: a hop hash
    // is the server's own and public by construction - it travels in every claim and in the
    // header of every direct packet - and the console prints a session as it always did.
    EXPECT_LE(sizeof(mm::RepeaterSession), sizeof(s->key) + sizeof(s->credentialClass) + sizeof(s->permissions) +
                                               sizeof(s->loggedInAtMs) + sizeof(s->hasPath) + sizeof(s->pathLen) +
                                               sizeof(s->path) + 3 /* alignment */);
    EXPECT_FALSE(s->hasPath) << "a session put with no path carries none";
  }
  EXPECT_EQ(live, 1);
  EXPECT_EQ(sessions.slot(0, 5000 + mm::SessionStore::kLifetimeMs), nullptr) << "an expired slot is not shown";
  EXPECT_EQ(sessions.slot(mm::SessionStore::kMaxSessions, 6000), nullptr);
}

// **A session keeps the firmware level its login was told** (task p1.38-105), so that a job
// which reuses it - and makes no login of its own - sends its console lines with the prefix that
// level calls for. One byte and a flag, in the two bytes the struct's alignment already paid for:
// the size is what it was, which is why no board's static RAM moved for it.
TEST(Sessions, ASessionKeepsTheFirmwareLevelItsLoginWasToldAndIsNoBigger) {
  EXPECT_EQ(sizeof(mm::RepeaterSession), 140u)
      << "65 of key, a class, a role byte, four of time, a flag, a length, 64 of path - 137 - and three of "
         "alignment, two of which are now the level and its flag";
  EXPECT_EQ(sizeof(mm::SessionStore), 4 * 140u + 4u) << "four sessions and four used flags, as before";

  mm::SessionStore sessions;
  const mm::RepeaterSession* s =
      sessions.put("c3d4", mm::CredentialClass::Admin, mm::kPermAdmin, 1000, nullptr, 0, false, true, 2);
  ASSERT_NE(s, nullptr);
  EXPECT_TRUE(s->hasFirmwareLevel);
  EXPECT_EQ(s->firmwareLevel, 2);
  const mm::RepeaterSession* live = sessions.get("c3d4", mm::CredentialClass::Admin, 2000);
  ASSERT_NE(live, nullptr);
  EXPECT_TRUE(live->hasFirmwareLevel) << "the job that reuses the session reads it here";
  EXPECT_EQ(live->firmwareLevel, 2);

  // Level 0 is *told, and told 0*, which is not the same as not told.
  s = sessions.put("c3d4", mm::CredentialClass::Admin, mm::kPermAdmin, 3000, nullptr, 0, false, true, 0);
  EXPECT_TRUE(s->hasFirmwareLevel);
  EXPECT_EQ(s->firmwareLevel, 0);

  // A login replaces what the session held: a legacy reply, which names no level, leaves none -
  // and a caller that says nothing about a level is such a caller.
  s = sessions.put("c3d4", mm::CredentialClass::Admin, mm::kPermAdmin, 4000, nullptr, 0, false, false, 7);
  EXPECT_FALSE(s->hasFirmwareLevel);
  EXPECT_EQ(s->firmwareLevel, 0) << "no level is no number either";
  s = sessions.put("e5f6", mm::CredentialClass::Acl, mm::kPermReadOnly, 4000);
  EXPECT_FALSE(s->hasFirmwareLevel);
}

TEST(Sessions, FourRepeatersFitAndTheFifthTakesAnExpiredSlot) {
  mm::SessionStore sessions;
  const char* keys[] = {"one", "two", "three", "four"};
  for (const char* k : keys) sessions.put(k, mm::CredentialClass::Acl, mm::kPermReadOnly, 0);
  EXPECT_EQ(sessions.live(0), mm::SessionStore::kMaxSessions);

  const uint32_t later = mm::SessionStore::kLifetimeMs + 1;
  sessions.put("five", mm::CredentialClass::Acl, mm::kPermReadOnly, later);
  EXPECT_NE(sessions.get("five", mm::CredentialClass::Acl, later), nullptr);
  EXPECT_EQ(sessions.live(later), 1u) << "the four before it had expired";
}

// ------------------------------------------- the way back, remembered (task p1.33-97)
//
// A job that logs in to nobody has no login to hang the way back on, so what owes one is this
// table: by key and by the path it was told along, the oldest row replaced.

TEST(WaysBack, ARepeaterToldIsHeldByItsKeyAndItsPath) {
  mm::WayBackStore told;
  const uint8_t path[] = {0xa1, 0x7f};
  const uint8_t two = (0 << 6) | 2;  // one byte a hop, two hops

  EXPECT_FALSE(told.holds("a1b2", path, two, true));
  told.note("a1b2", path, two, true);
  EXPECT_TRUE(told.holds("a1b2", path, two, true));
  EXPECT_EQ(told.count(), 1u);

  // Another repeater is another row, and a key nobody told is held by nothing.
  EXPECT_FALSE(told.holds("c3d4", path, two, true));
  // The **same** hops at another width are other hops: what a packet is addressed to is the bytes.
  const uint8_t wider = (1 << 6) | 2;  // two bytes a hop
  EXPECT_FALSE(told.holds("a1b2", path, wider, true));
  // And a claim with no path at all is not the empty path of a direct pair.
  EXPECT_FALSE(told.holds("a1b2", nullptr, 0, false));

  // A repeater whose path has changed replaces its **own** row: its `out_path` is one field, and
  // the newest telling is what it holds.
  const uint8_t other[] = {0xbb, 0xcc, 0xdd};
  told.note("a1b2", other, (0 << 6) | 3, true);
  EXPECT_EQ(told.count(), 1u) << "one row a repeater";
  EXPECT_FALSE(told.holds("a1b2", path, two, true));
  EXPECT_TRUE(told.holds("a1b2", other, (0 << 6) | 3, true));
}

TEST(WaysBack, ADirectPairIsTheEmptyPathAndAFloodIsNoPathAtAll) {
  mm::WayBackStore told;
  told.note("direct", nullptr, 0, true);  // a direct neighbour: the empty path
  EXPECT_TRUE(told.holds("direct", nullptr, 0, true));
  EXPECT_FALSE(told.holds("direct", nullptr, 0, false));

  told.note("flooded", nullptr, 0, false);  // no path: the sends flood and nothing precedes them
  EXPECT_TRUE(told.holds("flooded", nullptr, 0, false));
  EXPECT_FALSE(told.holds("flooded", nullptr, 0, true));
  EXPECT_EQ(told.count(), 2u);
}

TEST(WaysBack, AFloodedReplyForgetsTheRowAndTheNextSendOwesOne) {
  mm::WayBackStore told;
  const uint8_t path[] = {0xa1};
  told.note("a1b2", path, 1, true);
  ASSERT_TRUE(told.holds("a1b2", path, 1, true));
  told.forget("a1b2");
  EXPECT_FALSE(told.holds("a1b2", path, 1, true));
  EXPECT_EQ(told.count(), 0u);
  told.forget("nobody told this one");  // safe
}

TEST(WaysBack, EightRepeatersFitAndTheNinthReplacesTheOldest) {
  mm::WayBackStore told;
  const uint8_t path[] = {0xa1};
  char key[16];
  for (size_t i = 0; i < mm::WayBackStore::kMaxRemembered; i++) {
    std::snprintf(key, sizeof key, "key-%u", static_cast<unsigned>(i));
    told.note(key, path, 1, true);
  }
  EXPECT_EQ(told.count(), mm::WayBackStore::kMaxRemembered);
  EXPECT_TRUE(told.holds("key-0", path, 1, true));

  told.note("key-8", path, 1, true);
  EXPECT_EQ(told.count(), mm::WayBackStore::kMaxRemembered) << "fixed: a row went to make room";
  EXPECT_FALSE(told.holds("key-0", path, 1, true)) << "the oldest is the one that goes";
  EXPECT_TRUE(told.holds("key-8", path, 1, true));
  EXPECT_TRUE(told.holds("key-7", path, 1, true));
}

// The slots are readable for the console's `sessions`, and nothing in one is a secret: a public
// key and the hops a packet goes by.
TEST(WaysBack, TheSlotsAreReadableForTheConsoleAndHoldNoSecret) {
  mm::WayBackStore told;
  const uint8_t path[] = {0xa1, 0x7f};
  told.note("a1b2", path, (0 << 6) | 2, true);
  const mm::WayBackTold* row = told.slot(0);
  ASSERT_NE(row, nullptr);
  EXPECT_STREQ(row->key, "a1b2");
  EXPECT_TRUE(row->hasPath);
  EXPECT_EQ(row->pathLen & 63, 2);
  EXPECT_EQ(told.slot(mm::WayBackStore::kMaxRemembered), nullptr);
  told.clear();
  EXPECT_EQ(told.count(), 0u);
  EXPECT_EQ(told.slot(0), nullptr);
}

// **What the table costs in static RAM** (task p1.33-97, deliverable 6): eight rows of a key, a
// flag, the encoded `path_len` byte and the widest path a claim can carry, which is
// `kMaxClaimPathHops` hops of three bytes. Every member is a byte or an array of bytes, so there
// is no padding and the figure is the sum. Pinned here because the report quotes it and the RAM
// rail holds it.
TEST(WaysBack, TheTableIsTheSizeTheReportSays) {
  EXPECT_EQ(mm::kWayBackPathCap, 24u);
  EXPECT_EQ(sizeof(mm::WayBackTold), 92u)
      << "65 of key, one flag, one length byte, 24 of path, and one count of silent jobs (task p1.36-102)";
  EXPECT_EQ(sizeof(mm::WayBackStore), 745u) << "eight rows, eight used flags and the round-robin index";
}

// **The count of jobs in a row that heard nothing** (task p1.36-102), which is the one thing this
// table grew by: a repeater that restarts answers along the path it last wrote to flash and
// nothing an exit node can see says so, so three such jobs buy one more telling of the way back.
TEST(WaysBack, ThreeJobsThatHeardNothingOweATellingAndAnythingHeardStartsTheCountAgain) {
  mm::WayBackStore told;
  const uint8_t path[] = {0xa1, 0x7f};
  told.note("a1b2", path, (0 << 6) | 2, true);
  ASSERT_NE(told.slot(0), nullptr);
  EXPECT_EQ(told.slot(0)->silentJobs, 0) << "a fresh telling starts the count at nothing";
  EXPECT_FALSE(told.owedAfterSilentJobs("a1b2"));

  told.nothingHeard("a1b2");
  EXPECT_FALSE(told.owedAfterSilentJobs("a1b2")) << "one silent job is what a lossy path sounds like";
  told.nothingHeard("a1b2");
  EXPECT_EQ(told.slot(0)->silentJobs, 2);
  EXPECT_FALSE(told.owedAfterSilentJobs("a1b2")) << "and so are two";
  told.nothingHeard("a1b2");
  EXPECT_EQ(told.slot(0)->silentJobs, mm::WayBackStore::kSilentJobsBeforeTelling);
  EXPECT_TRUE(told.owedAfterSilentJobs("a1b2")) << "three in a row are the evidence";

  // The count stops at the bound rather than wrapping: a repeater nobody reaches for a day is
  // owed one telling and not 255.
  for (int i = 0; i < 300; i++) told.nothingHeard("a1b2");
  EXPECT_EQ(told.slot(0)->silentJobs, mm::WayBackStore::kSilentJobsBeforeTelling);

  // Anything heard from it starts the row again, and so does the telling itself.
  told.heard("a1b2");
  EXPECT_EQ(told.slot(0)->silentJobs, 0);
  EXPECT_FALSE(told.owedAfterSilentJobs("a1b2"));
  told.nothingHeard("a1b2");
  told.nothingHeard("a1b2");
  told.nothingHeard("a1b2");
  ASSERT_TRUE(told.owedAfterSilentJobs("a1b2"));
  told.note("a1b2", path, (0 << 6) | 2, true);
  EXPECT_FALSE(told.owedAfterSilentJobs("a1b2")) << "the telling spent the three";

  // A key the table does not hold is owed a telling for want of a row, and nothing here could make
  // that truer: all three are safe to call for one.
  told.nothingHeard("nobody told this one");
  told.heard("nobody told this one");
  EXPECT_FALSE(told.owedAfterSilentJobs("nobody told this one"));
  EXPECT_EQ(told.count(), 1u) << "and none of the three writes a row";
}

}  // namespace

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
