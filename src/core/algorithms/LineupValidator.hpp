#pragma once

#include "core/algorithms/Load.hpp"
#include "core/domain/Availability.hpp"
#include "core/domain/Enums.hpp"
#include "core/domain/Ids.hpp"
#include "core/domain/Lineup.hpp"

#include <map>
#include <memory>
#include <optional>
#include <span>
#include <vector>

// The lineup validator (SPEC section 7.2, packet P12): a Strategy pattern, one class per rule
// (core/algorithms/LineupRules.hpp). Pure: the service gathers the facts about the players.

namespace fdss::core {

inline constexpr int kDefaultYellowCardThreshold = 4;
inline constexpr int kMinYellowCardThreshold = 2;
inline constexpr int kMaxYellowCardThreshold = 15;
// Sessions with saved attendance that the missed-sessions rule looks at.
inline constexpr int kRecentSessions = 3;
// PZPN Disciplinary Regulations art. 58 §1, generalised to the threshold T (P20): the first and the
// second crossing of a multiple of T suspend for the next match, every further one for the next
// two.
inline constexpr int kShortSuspensionCrossings = 2;
inline constexpr int kShortSuspensionMatches = 1;
inline constexpr int kLongSuspensionMatches = 2;

// Info: an explanation, not a problem; it changes neither the counts of errors and warnings nor
// whether the lineup may be saved (P19 decision 6).
enum class LineupSeverity { Error, Warning, Info };

enum class LineupRule {
    // Errors
    StartingEleven,
    Goalkeeper,
    Unavailable,
    Duplicate,
    // Warnings
    ShortHanded,
    HighLoad,
    OutOfPosition,
    MissedSessions,
    YellowCards,
    SuspensionDue,
    // Info
    PositionNotGiven
};

struct LineupIssue {
    LineupRule rule = LineupRule::StartingEleven;
    LineupSeverity severity = LineupSeverity::Error;
    std::optional<PlayerId> player; // empty for StartingEleven and Goalkeeper
    std::optional<int> slot;        // index into Lineup::pitchSlots
    std::optional<int> benchIndex;
    // StartingEleven, ShortHanded: players in the XI; YellowCards: cards so far; MissedSessions:
    // sessions; SuspensionDue: the card that brought the suspension.
    int count = 0;
    int matches = 0;                               // SuspensionDue: matches of the suspension
    PlayerStatus status = PlayerStatus::Available; // Unavailable
    std::optional<Position> slotPosition;          // OutOfPosition, PositionNotGiven

    friend bool operator==(const LineupIssue&, const LineupIssue&) = default;
};

struct LineupPlayerFacts {
    // Empty: not given; the position check does not apply then (PositionNotGiven, P19).
    std::optional<Position> primaryPosition;
    std::vector<Position> secondaryPositions;
    PlayerStatus statusOnMatchDay = PlayerStatus::Available;
    // Empty while not known: the load is computed in the background (P11).
    std::optional<LoadStatus> loadStatus;
    // Not present in any of the last kRecentSessions sessions with saved attendance.
    bool missedRecentSessions = false;
    // In this competition and season, without matches with a red card (P12 decision 3).
    int yellowCards = 0;
    // P20: one entry per finished match of this competition and season before this match, by
    // date: the yellow cards counted as for yellowCards (0 when none or sent off). Every player has
    // the same number of entries, so the matches between a card and this match are known.
    std::vector<int> yellowCardsByMatch;

    friend bool operator==(const LineupPlayerFacts&, const LineupPlayerFacts&) = default;
};

struct LineupContext {
    // The squad: players who are not archived. A player of the lineup who is not here is checked
    // only by the rules that need no facts.
    std::map<PlayerId, LineupPlayerFacts> players;
    int yellowCardThreshold = kDefaultYellowCardThreshold;

    friend bool operator==(const LineupContext&, const LineupContext&) = default;
};

class ILineupRule {
public:
    ILineupRule() = default;
    virtual ~ILineupRule() = default;
    ILineupRule(const ILineupRule&) = delete;
    ILineupRule& operator=(const ILineupRule&) = delete;
    ILineupRule(ILineupRule&&) = delete;
    ILineupRule& operator=(ILineupRule&&) = delete;

    [[nodiscard]] virtual LineupRule rule() const noexcept = 0;
    [[nodiscard]] virtual LineupSeverity severity() const noexcept = 0;
    // Appends what it finds to `issues`.
    virtual void check(const Lineup& lineup, const LineupContext& context,
                       std::vector<LineupIssue>& issues) const = 0;
};

class LineupValidator {
public:
    // The rules of SPEC section 7.2.
    LineupValidator();
    explicit LineupValidator(std::vector<std::unique_ptr<ILineupRule>> rules);

    // Errors first, then warnings. Within each: issues of the whole lineup, then the slots in
    // order, then the bench; on one place in the order of the rules.
    [[nodiscard]] std::vector<LineupIssue> validate(const Lineup& lineup,
                                                    const LineupContext& context) const;

private:
    std::vector<std::unique_ptr<ILineupRule>> m_rules;
};

[[nodiscard]] bool hasErrors(std::span<const LineupIssue> issues) noexcept;

struct DueSuspension {
    int card = 0;    // the card that crossed a multiple of the threshold (4, 8, 12, …)
    int matches = 0; // kShortSuspensionMatches or kLongSuspensionMatches

    friend bool operator==(const DueSuspension&, const DueSuspension&) = default;
};

// The suspension this match falls in (P20): the k-th crossing of a multiple of `threshold` suspends
// for the next kShortSuspensionMatches matches while k <= kShortSuspensionCrossings, otherwise for
// the next kLongSuspensionMatches; this match is in it while fewer matches than that lie after the
// match of the crossing. `yellowCardsByMatch` as LineupPlayerFacts. A threshold below
// kMinYellowCardThreshold (0: no suspensions): nullopt.
[[nodiscard]] std::optional<DueSuspension> dueSuspension(std::span<const int> yellowCardsByMatch,
                                                         int threshold);

} // namespace fdss::core
