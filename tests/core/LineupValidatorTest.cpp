#include "core/algorithms/LineupValidator.hpp"
#include "core/algorithms/Formations.hpp"
#include "core/algorithms/LineupRules.hpp"

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <vector>

using namespace fdss::core;

namespace {

// 4-4-2 with players 1..11 in the slots (gk rb cb cb lb rm cm cm lm st st); everyone available and
// in a nominal position. Bench players 21.. play centre midfield.
struct Fixture {
    Lineup lineup = emptyLineup(*findFormation("4-4-2"));
    LineupContext context;

    Fixture() {
        for (std::size_t i = 0; i < lineup.pitchSlots.size(); ++i) {
            const PlayerId id{static_cast<std::int64_t>(i + 1)};
            lineup.pitchSlots[i].player = id;
            context.players[id] =
                LineupPlayerFacts{.primaryPosition = lineup.pitchSlots[i].position};
        }
    }

    PlayerId addBench(std::int64_t id) {
        lineup.bench.push_back(PlayerId{id});
        context.players[PlayerId{id}] = LineupPlayerFacts{.primaryPosition = Position::Cm};
        return PlayerId{id};
    }

    LineupPlayerFacts& facts(std::int64_t id) { return context.players.at(PlayerId{id}); }

    [[nodiscard]] std::vector<LineupIssue> validate() const {
        return LineupValidator().validate(lineup, context);
    }
};

std::vector<LineupRule> rulesOf(const std::vector<LineupIssue>& issues) {
    std::vector<LineupRule> rules;
    for (const LineupIssue& issue : issues) {
        rules.push_back(issue.rule);
    }
    return rules;
}

} // namespace

TEST(LineupValidatorTest, AFullAvailableLineupHasNoIssues) {
    Fixture f;
    f.addBench(21);
    EXPECT_TRUE(f.validate().empty());
    EXPECT_FALSE(hasErrors(f.validate()));
}

// Laws of the game (P20): at least 7 players to start; 7–10 start short-handed.
TEST(LineupValidatorTest, StartingElevenCountsThePlayersInTheSlots) {
    struct Case {
        int players;
        std::optional<LineupRule> rule;
        LineupSeverity severity;
    };
    for (const Case c : {Case{6, LineupRule::StartingEleven, LineupSeverity::Error},
                         Case{7, LineupRule::ShortHanded, LineupSeverity::Warning},
                         Case{10, LineupRule::ShortHanded, LineupSeverity::Warning},
                         Case{11, std::nullopt, LineupSeverity::Warning}}) {
        Fixture f;
        // Empty the outfield slots from the last one; the goalkeeper stays.
        for (int slot = kLineupSlots - 1; slot >= c.players; --slot) {
            f.lineup.pitchSlots[static_cast<std::size_t>(slot)].player.reset();
        }
        const auto issues = f.validate();
        if (!c.rule) {
            EXPECT_TRUE(issues.empty()) << c.players;
            continue;
        }
        ASSERT_EQ(issues.size(), 1U) << c.players;
        EXPECT_EQ(issues[0].rule, *c.rule) << c.players;
        EXPECT_EQ(issues[0].severity, c.severity) << c.players;
        EXPECT_EQ(issues[0].count, c.players);
        EXPECT_EQ(issues[0].player, std::nullopt);
        EXPECT_EQ(hasErrors(issues), c.severity == LineupSeverity::Error) << c.players;
    }
}

TEST(LineupValidatorTest, AnEmptyGoalkeeperSlotIsAnError) {
    Fixture f;
    f.lineup.pitchSlots[0].player.reset();
    EXPECT_EQ(rulesOf(f.validate()),
              (std::vector{LineupRule::Goalkeeper, LineupRule::ShortHanded}));
}

TEST(LineupValidatorTest, NoGoalkeeperPositionAtAllIsAnError) {
    Fixture f;
    ASSERT_EQ(moveSlot(f.lineup, 0, Position::Cb), LineupEdit::Done);
    // Player 1 is a goalkeeper in a centre back slot: out of position too.
    EXPECT_EQ(rulesOf(f.validate()),
              (std::vector{LineupRule::Goalkeeper, LineupRule::OutOfPosition}));
}

TEST(LineupValidatorTest, AnOutfieldPlayerInGoalIsOnlyAWarning) {
    Fixture f;
    ASSERT_EQ(swapSlots(f.lineup, 0, 9), LineupEdit::Done); // striker 10 in goal
    const auto issues = f.validate();
    EXPECT_FALSE(hasErrors(issues));
    ASSERT_EQ(issues.size(), 2U);
    EXPECT_EQ(issues[0].rule, LineupRule::OutOfPosition);
    EXPECT_EQ(issues[0].player, PlayerId{10});
    EXPECT_EQ(issues[0].slot, 0);
    EXPECT_EQ(issues[0].slotPosition, Position::Gk);
    EXPECT_EQ(issues[1].player, PlayerId{1});
    EXPECT_EQ(issues[1].slotPosition, Position::St);
}

TEST(LineupValidatorTest, EveryUnavailableStatusIsAnError) {
    for (const PlayerStatus status : {PlayerStatus::Injured, PlayerStatus::Ill,
                                      PlayerStatus::Suspended, PlayerStatus::Absent}) {
        Fixture f;
        f.facts(4).statusOnMatchDay = status;
        const auto issues = f.validate();
        ASSERT_EQ(issues.size(), 1U);
        EXPECT_EQ(issues[0].rule, LineupRule::Unavailable);
        EXPECT_EQ(issues[0].severity, LineupSeverity::Error);
        EXPECT_EQ(issues[0].player, PlayerId{4});
        EXPECT_EQ(issues[0].slot, 3);
        EXPECT_EQ(issues[0].status, status);
    }
}

TEST(LineupValidatorTest, AnUnavailablePlayerOnTheBenchIsAnError) {
    Fixture f;
    f.addBench(21);
    const PlayerId injured = f.addBench(22);
    f.facts(22).statusOnMatchDay = PlayerStatus::Injured;
    const auto issues = f.validate();
    ASSERT_EQ(issues.size(), 1U);
    EXPECT_EQ(issues[0].player, injured);
    EXPECT_EQ(issues[0].slot, std::nullopt);
    EXPECT_EQ(issues[0].benchIndex, 1);
}

TEST(LineupValidatorTest, ADuplicateIsReportedWhereItRepeats) {
    Fixture f;
    f.lineup.bench.push_back(PlayerId{7});
    const auto issues = f.validate();
    ASSERT_EQ(issues.size(), 1U);
    EXPECT_EQ(issues[0].rule, LineupRule::Duplicate);
    EXPECT_EQ(issues[0].player, PlayerId{7});
    EXPECT_EQ(issues[0].benchIndex, 0);

    Fixture distinct;
    distinct.addBench(21);
    distinct.addBench(22);
    EXPECT_TRUE(distinct.validate().empty());
}

TEST(LineupValidatorTest, HighLoadWarnsOnlyForHigh) {
    Fixture f;
    const PlayerId bench = f.addBench(21);
    f.facts(2).loadStatus = LoadStatus::High;
    f.facts(3).loadStatus = LoadStatus::Elevated;
    f.facts(4).loadStatus = LoadStatus::NotEnoughData;
    f.facts(21).loadStatus = LoadStatus::High;
    const auto issues = f.validate();
    ASSERT_EQ(issues.size(), 2U);
    EXPECT_EQ(issues[0].rule, LineupRule::HighLoad);
    EXPECT_EQ(issues[0].severity, LineupSeverity::Warning);
    EXPECT_EQ(issues[0].player, PlayerId{2});
    EXPECT_EQ(issues[1].player, bench);
}

TEST(LineupValidatorTest, PrimaryAndSecondaryPositionsAreNominal) {
    Fixture f;
    f.facts(3).primaryPosition = Position::Dm;
    f.facts(3).secondaryPositions = {Position::Rb, Position::Cb};
    f.facts(4).primaryPosition = Position::Lb; // in a centre back slot
    f.facts(4).secondaryPositions = {Position::Lwb};
    f.addBench(21);
    f.facts(21).primaryPosition = Position::Gk; // the bench has no positions
    const auto issues = f.validate();
    ASSERT_EQ(issues.size(), 1U);
    EXPECT_EQ(issues[0].rule, LineupRule::OutOfPosition);
    EXPECT_EQ(issues[0].player, PlayerId{4});
    EXPECT_EQ(issues[0].slotPosition, Position::Cb);
}

// P19 decision 6: a player without a primary position is not out of position; a note says so.
TEST(LineupValidatorTest, APlayerWithoutAPositionGetsANoteInsteadOfTheCheck) {
    Fixture f;
    f.facts(4).primaryPosition = std::nullopt;
    f.facts(4).secondaryPositions.clear();
    f.addBench(21);
    f.facts(21).primaryPosition = std::nullopt;

    const auto issues = f.validate();

    EXPECT_FALSE(hasErrors(issues));
    ASSERT_EQ(issues.size(), 1U);
    EXPECT_EQ(issues[0].rule, LineupRule::PositionNotGiven);
    EXPECT_EQ(issues[0].severity, LineupSeverity::Info);
    EXPECT_EQ(issues[0].player, PlayerId{4});
    EXPECT_EQ(issues[0].slot, 3);
    EXPECT_EQ(issues[0].slotPosition, Position::Cb);
}

// Notes come after the warnings.
TEST(LineupValidatorTest, ANoteComesAfterTheWarnings) {
    Fixture f;
    f.facts(4).primaryPosition = std::nullopt;
    f.facts(9).missedRecentSessions = true;

    EXPECT_EQ(rulesOf(f.validate()),
              (std::vector{LineupRule::MissedSessions, LineupRule::PositionNotGiven}));
}

TEST(LineupValidatorTest, MissedSessions) {
    Fixture f;
    f.facts(9).missedRecentSessions = true;
    const auto issues = f.validate();
    ASSERT_EQ(issues.size(), 1U);
    EXPECT_EQ(issues[0].rule, LineupRule::MissedSessions);
    EXPECT_EQ(issues[0].player, PlayerId{9});
    EXPECT_EQ(issues[0].count, kRecentSessions);
}

// Cards accumulate up to a suspension and the count starts again (P12 decision 3).
TEST(LineupValidatorTest, YellowCardsOneBeforeEverySuspension) {
    struct Case {
        int cards;
        bool warns;
    };
    for (const Case c : {Case{0, false}, Case{2, false}, Case{3, true}, Case{4, false},
                         Case{5, false}, Case{7, true}, Case{8, false}, Case{11, true}}) {
        Fixture f;
        f.context.yellowCardThreshold = 4;
        f.facts(6).yellowCards = c.cards;
        const auto issues = f.validate();
        ASSERT_EQ(issues.size(), c.warns ? 1U : 0U) << c.cards;
        if (c.warns) {
            EXPECT_EQ(issues[0].rule, LineupRule::YellowCards);
            EXPECT_EQ(issues[0].player, PlayerId{6});
            EXPECT_EQ(issues[0].count, c.cards);
        }
    }
}

TEST(LineupValidatorTest, YellowCardsWithAnotherThreshold) {
    Fixture f;
    f.context.yellowCardThreshold = 2;
    f.facts(6).yellowCards = 1;
    f.facts(7).yellowCards = 2;
    f.facts(8).yellowCards = 3;
    EXPECT_EQ(f.validate().size(), 2U);

    f.context.yellowCardThreshold = 1; // below the range: no warning at all
    EXPECT_TRUE(f.validate().empty());
}

// P20: PZPN Disciplinary Regulations art. 58 §1 with T = 4: the 4th and the 8th card suspend for
// the next match, the 12th and every further 4th for the next two. Entries: the counted yellows of
// each finished match of the competition before this one, by date.
TEST(LineupValidatorTest, DueSuspensionWindows) {
    struct Case {
        const char* name;
        std::vector<int> byMatch;
        std::optional<DueSuspension> due;
    };
    const std::vector<Case> cases{
        {"no cards", {0, 0, 0}, std::nullopt},
        {"3 cards", {1, 1, 0, 1}, std::nullopt},
        {"4th in the last match", {1, 1, 0, 1, 1}, DueSuspension{4, 1}},
        {"4th, one match since", {1, 1, 1, 1, 0}, std::nullopt},
        {"8th in the last match", {1, 1, 1, 1, 0, 1, 1, 1, 1}, DueSuspension{8, 1}},
        {"8th, one match since", {1, 1, 1, 1, 0, 1, 1, 1, 1, 0}, std::nullopt},
        {"12th in the last match",
         {1, 1, 1, 1, 0, 1, 1, 1, 1, 0, 1, 1, 1, 1},
         DueSuspension{12, 2}},
        {"12th, one match since",
         {1, 1, 1, 1, 0, 1, 1, 1, 1, 0, 1, 1, 1, 1, 0},
         DueSuspension{12, 2}},
        {"12th, two matches since", {1, 1, 1, 1, 0, 1, 1, 1, 1, 0, 1, 1, 1, 1, 0, 0}, std::nullopt},
        {"16th in the last match", {4, 0, 4, 0, 4, 0, 1, 1, 1, 1}, DueSuspension{16, 2}},
        // A match in which the player was sent off counts 0 (the service leaves its cards out).
        {"sent-off match counts 0", {1, 1, 1, 0}, std::nullopt},
        {"no finished match", {}, std::nullopt},
    };
    for (const Case& c : cases) {
        EXPECT_EQ(dueSuspension(c.byMatch, 4), c.due) << c.name;
    }
    // Threshold 2: the 2nd card suspends for one match.
    EXPECT_EQ(dueSuspension(std::vector{1, 0, 1}, 2), (DueSuspension{2, 1}));
    // Off (0) or below the range: never.
    EXPECT_EQ(dueSuspension(std::vector{1, 1, 1, 1}, 0), std::nullopt);
    EXPECT_EQ(dueSuspension(std::vector{1, 1, 1, 1}, 1), std::nullopt);
}

TEST(LineupValidatorTest, SuspensionDueWarnsForTheXIAndTheBench) {
    Fixture f;
    f.context.yellowCardThreshold = 4;
    f.facts(6).yellowCardsByMatch = {1, 1, 1, 1};
    f.facts(6).yellowCards = 4; // not one away: only the suspension
    f.addBench(21);
    f.facts(21).yellowCardsByMatch = {4, 0, 4, 0, 4};
    f.facts(21).yellowCards = 12;
    const auto issues = f.validate();
    ASSERT_EQ(issues.size(), 2U);
    EXPECT_FALSE(hasErrors(issues));
    EXPECT_EQ(issues[0].rule, LineupRule::SuspensionDue);
    EXPECT_EQ(issues[0].severity, LineupSeverity::Warning);
    EXPECT_EQ(issues[0].player, PlayerId{6});
    EXPECT_EQ(issues[0].count, 4);
    EXPECT_EQ(issues[0].matches, 1);
    EXPECT_EQ(issues[1].player, PlayerId{21});
    EXPECT_EQ(issues[1].benchIndex, 0);
    EXPECT_EQ(issues[1].count, 12);
    EXPECT_EQ(issues[1].matches, 2);

    f.context.yellowCardThreshold = 0; // no suspensions in this league
    EXPECT_TRUE(f.validate().empty());
}

// A suspension already entered in Availability is the error of the unavailable-player rule; the
// same suspension is not reported twice. Another status (an injury) keeps the warning.
TEST(LineupValidatorTest, SuspensionDueIsNotRepeatedForASuspendedPlayer) {
    Fixture f;
    f.context.yellowCardThreshold = 4;
    f.facts(6).yellowCardsByMatch = {1, 1, 1, 1};
    f.facts(6).yellowCards = 4;
    f.facts(6).statusOnMatchDay = PlayerStatus::Suspended;
    auto issues = f.validate();
    ASSERT_EQ(issues.size(), 1U);
    EXPECT_EQ(issues[0].rule, LineupRule::Unavailable);
    EXPECT_EQ(issues[0].status, PlayerStatus::Suspended);
    EXPECT_EQ(issues[0].player, PlayerId{6});

    f.facts(6).statusOnMatchDay = PlayerStatus::Injured;
    issues = f.validate();
    EXPECT_EQ(rulesOf(issues), (std::vector{LineupRule::Unavailable, LineupRule::SuspensionDue}));
}

TEST(LineupValidatorTest, APlayerOutsideTheSquadIsCheckedOnlyForCountsAndDuplicates) {
    Fixture f;
    f.context.players.erase(PlayerId{5});
    EXPECT_TRUE(f.validate().empty());
}

TEST(LineupValidatorTest, ErrorsFirstThenWarningsInPlaceOrder) {
    Fixture f;
    f.lineup.pitchSlots[0].player.reset();                  // Goalkeeper, ShortHanded
    f.facts(10).statusOnMatchDay = PlayerStatus::Suspended; // slot 9
    f.facts(3).statusOnMatchDay = PlayerStatus::Injured;    // slot 2
    f.facts(3).loadStatus = LoadStatus::High;               // warning, slot 2
    f.facts(2).yellowCards = 3;                             // warning, slot 1
    f.addBench(21);
    f.facts(21).missedRecentSessions = true; // warning, bench 0
    const auto issues = f.validate();
    EXPECT_EQ(rulesOf(issues),
              (std::vector{LineupRule::Goalkeeper, LineupRule::Unavailable, LineupRule::Unavailable,
                           LineupRule::ShortHanded, LineupRule::YellowCards, LineupRule::HighLoad,
                           LineupRule::MissedSessions}));
    EXPECT_EQ(issues[1].slot, 2);
    EXPECT_EQ(issues[2].slot, 9);
}

TEST(LineupValidatorTest, RulesAreStrategies) {
    std::vector<std::unique_ptr<ILineupRule>> rules;
    rules.push_back(std::make_unique<GoalkeeperRule>());
    const LineupValidator onlyGoalkeeper(std::move(rules));
    Fixture f;
    f.lineup.pitchSlots[0].player.reset();
    f.facts(3).statusOnMatchDay = PlayerStatus::Injured;
    EXPECT_EQ(rulesOf(onlyGoalkeeper.validate(f.lineup, f.context)),
              (std::vector{LineupRule::Goalkeeper}));
}
