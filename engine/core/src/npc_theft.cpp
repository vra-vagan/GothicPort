#include "gp/npc_ai.h"

namespace gp {

bool NpcSimulation::catch_thief(DaedalusInstance* victim, DaedalusInstance* thief) {
    Agent* agent = agent_of(victim);
    if (!agent || agent->dead || !thief) return false;
    const int32_t symbol = vm_->script().index_of("PERC_CATCHTHIEF");
    int32_t perception = 16;
    if (symbol >= 0 && !vm_->script().symbols[size_t(symbol)].words.empty()) {
        perception = vm_->script().symbols[size_t(symbol)].words[0];
    }
    if (perception < 0 || size_t(perception) >= agent->perceptions.size()) return false;
    const int32_t handler = agent->perceptions[size_t(perception)];
    if (handler <= 0) return false;
    return send_perception(*agent, perception, actor_of(thief), agent->actor);
}

int32_t NpcSimulation::body_state_of(size_t agent) const {
    return agent < agents_.size() ? agents_[agent].body_state : 0;
}

}
