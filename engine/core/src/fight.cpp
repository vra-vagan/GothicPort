#include "gp/fight.h"

#include "gp/daedalus.h"
#include "gp/mapped_file.h"
#include "gp/population.h"

#include <algorithm>
#include <cstdlib>

namespace gp {

namespace {

struct SituationName {
    const char* prefix;
    const char* name;
    FightSituation situation;
};

constexpr SituationName kSituations[] = {
    {"FA_ENEMY_PREHIT_", "ENEMY_PREHIT", FightSituation::EnemyPrehit},
    {"FA_ENEMY_STORMPREHIT_", "ENEMY_STORMPREHIT", FightSituation::EnemyStormPrehit},
    {"FA_MY_W_COMBO_", "MY_W_COMBO", FightSituation::MeleeCombo},
    {"FA_MY_W_RUNTO_", "MY_W_RUNTO", FightSituation::MeleeRunTo},
    {"FA_MY_W_STRAFE_", "MY_W_STRAFE", FightSituation::MeleeStrafe},
    {"FA_MY_W_FOCUS_", "MY_W_FOCUS", FightSituation::MeleeFocus},
    {"FA_MY_W_NOFOCUS_", "MY_W_NOFOCUS", FightSituation::MeleeNoFocus},
    {"FA_MY_G_COMBO_", "MY_G_COMBO", FightSituation::AwayCombo},
    {"FA_MY_G_RUNTO_", "MY_G_RUNTO", FightSituation::AwayRunTo},
    {"FA_MY_G_STRAFE_", "MY_G_STRAFE", FightSituation::AwayStrafe},
    {"FA_MY_G_FOCUS_", "MY_G_FOCUS", FightSituation::AwayFocus},
    {"FA_MY_G_FK_NOFOCUS_", "MY_G_FK_NOFOCUS", FightSituation::AwayNoFocus},
    {"FA_MY_FK_FOCUS_FAR_", "MY_FK_FOCUS_FAR", FightSituation::RangedFocusFar},
    {"FA_MY_FK_NOFOCUS_FAR_", "MY_FK_NOFOCUS_FAR", FightSituation::RangedNoFocusFar},
    {"FA_MY_FK_FOCUS_MAG_", "MY_FK_FOCUS_MAG", FightSituation::MagicFocus},
    {"FA_MY_FK_NOFOCUS_MAG_", "MY_FK_NOFOCUS_MAG", FightSituation::MagicNoFocus},
    {"FA_MY_FK_FOCUS_", "MY_FK_FOCUS", FightSituation::FarFocus},
};

}

const char* fight_situation_name(FightSituation situation) {
    for (const SituationName& entry : kSituations) {
        if (entry.situation != situation) continue;
        return entry.name;
    }
    return "FA_?";
}

const char* fight_move_name(FightMove move) {
    switch (move) {
        case FightMove::None: return "NONE";
        case FightMove::Run: return "RUN";
        case FightMove::RunBack: return "RUNBACK";
        case FightMove::JumpBack: return "JUMPBACK";
        case FightMove::Turn: return "TURN";
        case FightMove::Strafe: return "STRAFE";
        case FightMove::Attack: return "ATTACK";
        case FightMove::SideAttack: return "SIDEATTACK";
        case FightMove::FrontAttack: return "FRONTATTACK";
        case FightMove::TripleAttack: return "TRIPLEATTACK";
        case FightMove::WhirlAttack: return "WHIRLATTACK";
        case FightMove::MasterAttack: return "MASTERATTACK";
        case FightMove::TurnToHit: return "TURNTOHIT";
        case FightMove::Parade: return "PARADE";
        case FightMove::StandUp: return "STANDUP";
        case FightMove::Wait: return "WAIT";
        case FightMove::WaitLonger: return "WAIT_LONGER";
        case FightMove::WaitExt: return "WAIT_EXT";
    }
    return "?";
}

bool FightTable::load(const DaedalusScript& script, std::string* error) {
    const int32_t cls = script.index_of("C_FightAI");
    if (cls < 0) {
        if (error) *error = "no C_FightAI in the fight script";
        return false;
    }
    DaedalusVm vm(script);
    tactics_.clear();
    for (uint32_t i = 0; i < script.symbols.size(); ++i) {
        const DaedalusSymbol& symbol = script.symbols[i];
        if (symbol.type != DaedalusType::Instance || symbol.parent != cls) continue;
        FightSituation situation = FightSituation::Count;
        size_t digits = std::string::npos;
        for (const SituationName& entry : kSituations) {
            if (!symbol.name.starts_with(entry.prefix)) continue;
            situation = entry.situation;
            digits = std::string(entry.prefix).size();
            break;
        }
        if (situation == FightSituation::Count) continue;
        const int32_t id = std::atoi(symbol.name.c_str() + digits);
        if (id <= 0) continue;
        DaedalusInstance* instance = vm.init_instance(i);
        if (!instance) continue;
        if (size_t(id) >= tactics_.size()) tactics_.resize(size_t(id) + 1);
        FightTactic& tactic = tactics_[size_t(id)];
        tactic.id = id;
        FightMoves& moves = tactic.situations[size_t(situation)];
        moves.count = 0;
        for (uint32_t m = 0; m < kFightMovesMax; ++m) {
            const int32_t value = vm.get_int(*instance, "C_FightAI.move", m);
            if (value == 0) continue;
            moves.moves[moves.count++] = static_cast<FightMove>(value);
        }
    }
    if (tactics_.empty()) {
        if (error) *error = "no C_FightAI instances in the fight script";
        return false;
    }
    return true;
}

const FightTactic* FightTable::tactic(int32_t id) const {
    if (id <= 0 || size_t(id) >= tactics_.size() || tactics_[size_t(id)].id == 0) return nullptr;
    return &tactics_[size_t(id)];
}

const FightMoves* FightTable::moves(int32_t id, FightSituation situation) const {
    const FightTactic* found = tactic(id);
    if (!found || situation == FightSituation::Count) return nullptr;
    const FightMoves& moves = found->situations[size_t(situation)];
    return moves.count > 0 ? &moves : nullptr;
}

FightMove FightTable::pick(int32_t id, FightSituation situation, uint32_t& random) const {
    const FightMoves* list = moves(id, situation);
    if (!list) return FightMove::None;
    random = random * 1664525u + 1013904223u;
    return list->moves[(random >> 16) % list->count];
}

bool load_fight_table(const std::string& game_dir, FightTable& table, std::string* error) {
    const std::string path = find_compiled_script(game_dir, "FIGHT.DAT");
    if (path.empty()) {
        if (error) *error = "FIGHT.DAT not found in " + game_dir;
        return false;
    }
    auto file = MappedFile::open(path, error);
    if (!file) return false;
    DaedalusScript script;
    if (!script.load(file->bytes(), error)) return false;
    return table.load(script, error);
}

}
