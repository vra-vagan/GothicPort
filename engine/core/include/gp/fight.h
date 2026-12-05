#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace gp {

class DaedalusScript;

constexpr int kFightMovesMax = 6;

enum class FightMove : int32_t {
    None = 0,
    Run = 1,
    RunBack = 2,
    JumpBack = 3,
    Turn = 4,
    Strafe = 5,
    Attack = 6,
    SideAttack = 7,
    FrontAttack = 8,
    TripleAttack = 9,
    WhirlAttack = 10,
    MasterAttack = 11,
    TurnToHit = 15,
    Parade = 17,
    StandUp = 18,
    Wait = 19,
    WaitLonger = 23,
    WaitExt = 24,
};

enum class FightSituation : uint8_t {
    EnemyPrehit,
    EnemyStormPrehit,
    MeleeCombo,
    MeleeRunTo,
    MeleeStrafe,
    MeleeFocus,
    MeleeNoFocus,
    AwayCombo,
    AwayRunTo,
    AwayStrafe,
    AwayFocus,
    AwayNoFocus,
    FarFocus,
    RangedFocusFar,
    RangedNoFocusFar,
    MagicFocus,
    MagicNoFocus,
    Count,
};

constexpr int kFightSituationCount = static_cast<int>(FightSituation::Count);

const char* fight_situation_name(FightSituation situation);
const char* fight_move_name(FightMove move);

struct FightMoves {
    std::array<FightMove, kFightMovesMax> moves{};
    uint8_t count = 0;
};

struct FightTactic {
    int32_t id = 0;
    std::array<FightMoves, kFightSituationCount> situations{};
};

class FightTable {
public:
    bool load(const DaedalusScript& script, std::string* error = nullptr);

    const FightTactic* tactic(int32_t id) const;
    const FightMoves* moves(int32_t tactic, FightSituation situation) const;
    FightMove pick(int32_t tactic, FightSituation situation, uint32_t& random) const;
    const std::vector<FightTactic>& tactics() const { return tactics_; }

private:
    std::vector<FightTactic> tactics_;
};

bool load_fight_table(const std::string& game_dir, FightTable& table, std::string* error = nullptr);

}
