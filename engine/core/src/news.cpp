#include "gp/game_state.h"
#include "gp/npc_ai.h"

#include <algorithm>

namespace gp {
namespace {

constexpr size_t kNewsMemorySize = 200;
constexpr float kNewsSpreadMs = 60000.0f;
constexpr int32_t kNewsSourceGossip = 1;
constexpr int32_t kSpreadFriendOfVictim = 1;
constexpr int32_t kSpreadFriendOfWitness = 2;
constexpr int32_t kSpreadFriendOfOffender = 3;
constexpr int32_t kSpreadGuildOfVictim = 4;
constexpr int32_t kNoNewsRef = -1;
constexpr int32_t kHeroNewsRef = -2;

}

int32_t NpcSimulation::news_call(int32_t function, DaedalusInstance* self, DaedalusInstance* other,
                                 DaedalusInstance* victim, std::initializer_list<int32_t> args) {
    if (function < 0 || size_t(function) >= script_->symbols.size()) return 0;
    const size_t depth = vm_->stack_size();
    vm_->set_global_instance("SELF", self);
    vm_->set_global_instance("OTHER", other);
    vm_->set_global_instance("VICTIM", victim);
    for (const int32_t value : args) vm_->push_int(value);
    ++script_calls_;
    int32_t result = 0;
    if (vm_->call(uint32_t(function)) && (script_->symbols[size_t(function)].flags & kDaedalusReturn) &&
        vm_->stack_size() > depth) {
        result = vm_->pop_int();
    }
    vm_->truncate_stack(depth);
    return result;
}

int32_t NpcSimulation::true_guild_of(uint32_t actor) const {
    if (const Npc* npc = npc_of_actor(actor); npc && npc->true_guild >= 0) return npc->true_guild;
    DaedalusInstance* instance = instance_of_actor(actor);
    return instance ? vm_->get_int(*instance, "C_NPC.GUILD") : 0;
}

int32_t NpcSimulation::guild_of(uint32_t actor) const {
    DaedalusInstance* instance = instance_of_actor(actor);
    return instance ? vm_->get_int(*instance, "C_NPC.GUILD") : 0;
}

void NpcSimulation::create_news(int32_t id, bool gossip, uint32_t witness, uint32_t offender, uint32_t victim,
                                bool guild_victim) {
    if (witness == kNone) return;
    std::deque<News>& memory = news_[witness];
    for (News& news : memory) {
        if (news.id != id || news.offender != offender || news.victim != victim) continue;
        if (gossip) {
            news.gossip = true;
            news.spread_time = 0;
        }
        return;
    }
    if (hero_actor_ != kNoHero && witness == uint32_t(hero_actor_)) {
        if (memory.empty()) news_.erase(witness);
        return;
    }
    News news;
    news.id = id;
    news.gossip = gossip;
    news.witness = witness;
    news.offender = offender;
    news.victim = victim;
    news.guild_victim = guild_victim;
    if (memory.size() >= kNewsMemorySize) memory.erase(memory.begin() + std::ptrdiff_t(kNewsMemorySize - 1), memory.end());
    memory.push_front(news);
    if (gossip) return;
    const int32_t can_spread = script_->index_of("C_CANNEWSBESPREAD");
    if (can_spread <= 0) return;
    const int32_t type = news_call(can_spread, instance_of_actor(witness), instance_of_actor(offender),
                                   instance_of_actor(victim), {});
    if (type == 0) return;
    for (News& stored : news_[witness]) {
        if (stored.id != id || stored.offender != offender || stored.victim != victim) continue;
        stored.spread_time = kNewsSpreadMs;
        stored.spread_type = type;
        return;
    }
}

bool NpcSimulation::news_receiver(const News& news, uint32_t receiver) const {
    const int32_t receiver_guild = true_guild_of(receiver);
    auto friendly = [&](uint32_t subject) {
        if (subject == kNone) return false;
        const int32_t subject_guild = gothic1_ ? true_guild_of(subject) : guild_of(subject);
        return attitudes_.get(subject_guild, receiver_guild) == kAttitudeFriendly;
    };
    switch (news.spread_type) {
        case kSpreadFriendOfVictim: return friendly(news.victim);
        case kSpreadFriendOfWitness: return friendly(news.witness);
        case kSpreadFriendOfOffender: return friendly(news.offender);
        case kSpreadGuildOfVictim: return news.victim != kNone && true_guild_of(news.victim) == receiver_guild;
        default: return false;
    }
}

void NpcSimulation::spread_news(const News& news) {
    if (news.gossip) return;
    const int32_t memorize = script_->index_of("B_SPREADANDMEMORIZE");
    if (memorize < 0) return;
    DaedalusInstance* offender = instance_of_actor(news.offender);
    DaedalusInstance* victim = instance_of_actor(news.victim);
    std::vector<uint32_t> receivers;
    for (const Agent& agent : agents_) {
        if (!agent.self || agent.removed || !agent.active || agent.actor == news.witness) continue;
        if (vm_->get_int(*agent.self, "C_NPC.ATTRIBUTE", AttrHitpoints) <= 0) continue;
        if (hero_actor_ != kNoHero && agent.actor == uint32_t(hero_actor_)) continue;
        if (news_receiver(news, agent.actor)) receivers.push_back(agent.actor);
    }
    for (const uint32_t receiver : receivers) {
        news_call(memorize, instance_of_actor(receiver), offender, victim, {news.id, kNewsSourceGossip});
    }
}

void NpcSimulation::news_step(float dt) {
    if (news_.empty()) return;
    const float ms = std::max(dt, 0.0f) * 1000.0f;
    std::vector<News> due;
    for (const Agent& agent : agents_) {
        if (!agent.active || agent.removed || agent.dead) continue;
        const auto found = news_.find(agent.actor);
        if (found == news_.end()) continue;
        for (News& news : found->second) {
            if (!(news.spread_time > 0)) continue;
            news.spread_time = std::max(0.0f, news.spread_time - ms);
            if (news.spread_time <= 0) due.push_back(news);
        }
    }
    for (const News& news : due) spread_news(news);
}

const NpcSimulation::News* NpcSimulation::news_by_number(uint32_t actor, int32_t number) const {
    const auto found = news_.find(actor);
    if (found == news_.end() || number < 1 || size_t(number) > found->second.size()) return nullptr;
    return &found->second[size_t(number - 1)];
}

void NpcSimulation::register_news_externals() {
    DaedalusVm& vm = *vm_;
    for (const bool guild : {false, true}) {
        vm.register_external(guild ? "NPC_MEMORYENTRYGUILD" : "NPC_MEMORYENTRY", [this, guild](DaedalusVm& v) {
            const uint32_t victim = actor_of(v.pop_instance());
            const int32_t id = v.pop_int();
            const uint32_t offender = actor_of(v.pop_instance());
            const int32_t source = v.pop_int();
            const uint32_t witness = actor_of(v.pop_instance());
            create_news(id, source != 0, witness, offender, victim, guild);
        });
    }
    vm.register_external("NPC_HASNEWS", [this](DaedalusVm& v) {
        DaedalusInstance* victim_instance = v.pop_instance();
        DaedalusInstance* offender_instance = v.pop_instance();
        const int32_t id = v.pop_int();
        const uint32_t npc = actor_of(v.pop_instance());
        const uint32_t victim = victim_instance ? actor_of(victim_instance) : kNone;
        const uint32_t offender = offender_instance ? actor_of(offender_instance) : kNone;
        const auto found = news_.find(npc);
        int32_t number = 0;
        if (found != news_.end()) {
            for (size_t i = 0; i < found->second.size(); ++i) {
                const News& news = found->second[i];
                if (news.id != id) continue;
                if (offender_instance && news.offender != offender) continue;
                if (victim_instance && news.victim != victim) continue;
                number = int32_t(i + 1);
                break;
            }
        }
        v.push_int(number);
    });
    auto person = [this](uint32_t News::*field) {
        return [this, field](DaedalusVm& v) {
            const int32_t number = v.pop_int();
            const uint32_t npc = actor_of(v.pop_instance());
            const News* news = npc == kNone ? nullptr : news_by_number(npc, number);
            v.push_instance(news && news->*field != kNone ? instance_of_actor(news->*field) : nullptr);
        };
    };
    vm.register_external("NPC_GETNEWSWITNESS", person(&News::witness));
    vm.register_external("NPC_GETNEWSOFFENDER", person(&News::offender));
    vm.register_external("NPC_GETNEWSVICTIM", person(&News::victim));
    vm.register_external("NPC_ISNEWSGOSSIP", [this](DaedalusVm& v) {
        const int32_t number = v.pop_int();
        const uint32_t npc = actor_of(v.pop_instance());
        const News* news = npc == kNone ? nullptr : news_by_number(npc, number);
        v.push_int(news && news->gossip ? 1 : 0);
    });
    vm.register_external("NPC_DELETENEWS", [this](DaedalusVm& v) {
        const int32_t number = v.pop_int();
        const uint32_t npc = actor_of(v.pop_instance());
        const auto found = news_.find(npc);
        if (found == news_.end() || number < 1 || size_t(number) > found->second.size()) {
            v.push_int(0);
            return;
        }
        found->second.erase(found->second.begin() + std::ptrdiff_t(number - 1));
        v.push_int(1);
    });
    vm.register_external("NPC_GETGUILDATTITUDE", [this](DaedalusVm& v) {
        const uint32_t other = actor_of(v.pop_instance());
        const uint32_t npc = actor_of(v.pop_instance());
        if (npc == kNone || other == kNone) {
            v.push_int(kAttitudeNeutral);
            return;
        }
        const int32_t own = gothic1_ ? true_guild_of(npc) : guild_of(npc);
        v.push_int(attitudes_.get(own, true_guild_of(other)));
    });
}

int32_t NpcSimulation::news_ref(uint32_t actor) const {
    if (actor == kNone) return kNoNewsRef;
    if (actor == hero_body_actor()) return kHeroNewsRef;
    for (const Agent& agent : agents_) {
        if (agent.actor != actor) continue;
        if (population_.hero < population_.npcs.size() && agent.npc > population_.hero) return int32_t(agent.npc - 1);
        return int32_t(agent.npc);
    }
    return kNoNewsRef;
}

uint32_t NpcSimulation::news_actor(int32_t ref) const {
    if (ref == kHeroNewsRef) return hero_body_actor() == kNoHero ? kNone : uint32_t(hero_body_actor());
    if (ref < 0) return kNone;
    for (const Agent& agent : agents_) {
        if (agent.npc == size_t(ref)) return agent.actor;
    }
    return kNone;
}

void NpcSimulation::capture_news(uint32_t actor, NpcRecord& record) const {
    record.news.clear();
    const auto found = news_.find(actor);
    if (found == news_.end()) return;
    for (const News& news : found->second) {
        NewsRecord saved;
        saved.id = news.id;
        saved.gossip = news.gossip;
        saved.guild_victim = news.guild_victim;
        saved.told = news.told;
        saved.witness = news_ref(news.witness);
        saved.offender = news_ref(news.offender);
        saved.victim = news_ref(news.victim);
        saved.spread_time = news.spread_time;
        saved.spread_type = news.spread_type;
        record.news.push_back(saved);
    }
}

void NpcSimulation::restore_news(uint32_t actor, const NpcRecord& record) {
    news_.erase(actor);
    if (record.news.empty()) return;
    std::deque<News>& memory = news_[actor];
    for (const NewsRecord& saved : record.news) {
        News news;
        news.id = saved.id;
        news.gossip = saved.gossip;
        news.guild_victim = saved.guild_victim;
        news.told = saved.told;
        news.witness = news_actor(saved.witness);
        news.offender = news_actor(saved.offender);
        news.victim = news_actor(saved.victim);
        news.spread_time = saved.spread_time;
        news.spread_type = saved.spread_type;
        memory.push_back(news);
        if (memory.size() >= kNewsMemorySize) break;
    }
}

}
