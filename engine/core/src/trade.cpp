#include "gp/trade.h"

#include "gp/vfs.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace gp {

namespace {

float float_constant(const DaedalusScript& script, const char* name, float fallback) {
    const int32_t symbol = script.index_of(name);
    if (symbol < 0 || script.symbols[symbol].words.empty()) return fallback;
    const int32_t bits = script.symbols[symbol].words[0];
    float value = fallback;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

std::string string_constant(const DaedalusScript& script, const char* name) {
    const int32_t symbol = script.index_of(name);
    if (symbol < 0 || script.symbols[symbol].strings.empty()) return {};
    return script.symbols[symbol].strings[0];
}

int32_t take(TradeOffer& offer, int32_t item, int32_t count) {
    for (size_t i = 0; i < offer.stacks.size(); ++i) {
        if (offer.stacks[i].item != item) continue;
        const int32_t taken = std::min(count, offer.stacks[i].count);
        offer.stacks[i].count -= taken;
        if (offer.stacks[i].count <= 0) offer.stacks.erase(offer.stacks.begin() + static_cast<std::ptrdiff_t>(i));
        return taken;
    }
    return 0;
}

void put(TradeOffer& offer, int32_t item, int32_t count) {
    for (InventoryStack& stack : offer.stacks) {
        if (stack.item == item) {
            stack.count += count;
            return;
        }
    }
    offer.stacks.push_back(InventoryStack{item, count});
}

}

int32_t item_trade_value(const ItemDef& def) {
    float value = static_cast<float>(def.value);
    if (def.hp_max > 0) value *= static_cast<float>(def.hp / def.hp_max);
    return static_cast<int32_t>(std::floor(value));
}

bool trade_barter_rules(const DaedalusScript& script) {
    return script.index_of("ITKE_LOCKPICK") < 0 && script.index_of("ITKELOCKPICK") >= 0;
}

float trade_value_multiplier(const DaedalusScript& script) {
    const float value = float_constant(script, "TRADE_VALUE_MULTIPLIER", 0.0f);
    if (value > 0.0f) return value;
    return trade_barter_rules(script) ? 0.5f : 0.3f;
}

int32_t trade_currency_item(ItemCatalog& catalog) {
    const DaedalusScript& script = catalog.vm().script();
    std::string name = to_upper_ascii(string_constant(script, "TRADE_CURRENCY_INSTANCE"));
    if (name.empty()) name = trade_barter_rules(script) ? "ITMINUGGET" : "ITMI_GOLD";
    const int32_t symbol = script.index_of(name);
    return catalog.is_item(symbol) ? symbol : -1;
}

bool trader_lists_item(const ItemDef& def, bool equipped) {
    if (equipped) return false;
    return ((def.flags | def.main_flag) & 0x10) == 0;
}

int32_t trade_transfer_step(int32_t transferred) {
    if (transferred >= 10000) return 10000;
    if (transferred >= 1000) return 1000;
    if (transferred >= 100) return 100;
    if (transferred >= 10) return 10;
    return 1;
}

Trade::Trade(ItemCatalog& catalog) : catalog_(catalog) {
    const DaedalusScript& script = catalog.vm().script();
    barter_ = trade_barter_rules(script);
    multiplier_ = trade_value_multiplier(script);
    currency_ = trade_currency_item(catalog);
}

void Trade::begin(Inventory* player, Inventory* trader) {
    reset();
    player_ = player;
    trader_ = trader;
}

void Trade::end() {
    reset();
    player_ = nullptr;
    trader_ = nullptr;
}

int32_t Trade::gold(const Inventory& inventory) const {
    return currency_ >= 0 ? inventory.count(currency_) : 0;
}

int32_t Trade::buy_piece(int32_t item) {
    const ItemDef* def = catalog_.def(item);
    return def ? item_trade_value(*def) : 0;
}

int32_t Trade::sell_piece(int32_t item) {
    const ItemDef* def = catalog_.def(item);
    if (!def || item == currency_) return 0;
    const int32_t value = item_trade_value(*def);
    if (value <= 0) return 0;
    const float price = multiplier_ * static_cast<float>(value);
    const auto rounded = static_cast<int32_t>(std::nearbyint(price));
    return rounded > 0 ? rounded : 1;
}

int32_t Trade::buy_price(int32_t item, int32_t count) {
    if (count <= 0) return 0;
    return buy_piece(item) * count;
}

int32_t Trade::sell_price(int32_t item, int32_t count) {
    if (count <= 0) return 0;
    return sell_piece(item) * count;
}

void Trade::call_script(const char* function, DaedalusInstance* self, DaedalusInstance* other, int32_t item) {
    DaedalusVm& vm = catalog_.vm();
    const int32_t symbol = vm.script().index_of(function);
    if (symbol < 0 || vm.script().symbols[symbol].type != DaedalusType::Function) return;
    DaedalusInstance* const saved_self = vm.global_instance("SELF");
    DaedalusInstance* const saved_other = vm.global_instance("OTHER");
    DaedalusInstance* const saved_item = vm.global_instance("ITEM");
    if (self) vm.set_global_instance("SELF", self);
    if (other) vm.set_global_instance("OTHER", other);
    DaedalusInstance* item_instance = item >= 0 && catalog_.def(item) ? vm.instance_of(static_cast<uint32_t>(item)) : nullptr;
    if (item_instance) vm.set_global_instance("ITEM", item_instance);
    const size_t depth = vm.stack_size();
    vm.clear_error();
    vm.call(static_cast<uint32_t>(symbol));
    vm.truncate_stack(depth);
    vm.set_global_instance("SELF", saved_self);
    vm.set_global_instance("OTHER", saved_other);
    vm.set_global_instance("ITEM", saved_item);
}

int32_t Trade::buy(int32_t item, int32_t count) {
    error_.clear();
    if (!active()) {
        error_ = "no trade is open";
        return 0;
    }
    if (!uses_currency()) {
        error_ = "this game trades by barter";
        return 0;
    }
    int32_t bought = 0;
    for (int32_t piece = 0; piece < count; ++piece) {
        if (trader_->free_count(catalog_, item) <= 0) {
            if (bought == 0) error_ = "the trader has none left";
            break;
        }
        const int32_t price = buy_piece(item);
        if (price > 0) {
            if (player_->count(currency_) < price) {
                error_ = "not enough gold";
                call_script("PLAYER_TRADE_NOT_ENOUGH_GOLD", player_npc_, trader_npc_);
                break;
            }
            player_->remove(currency_, price);
        }
        trader_->remove(item, 1);
        player_->add(item, 1);
        ++bought;
    }
    return bought;
}

int32_t Trade::sell(int32_t item, int32_t count) {
    error_.clear();
    if (!active()) {
        error_ = "no trade is open";
        return 0;
    }
    if (!uses_currency()) {
        error_ = "this game trades by barter";
        return 0;
    }
    if (item == currency_) {
        error_ = "the currency itself is not sold";
        return 0;
    }
    int32_t sold = 0;
    for (int32_t piece = 0; piece < count; ++piece) {
        if (player_->free_count(catalog_, item) <= 0) {
            if (sold == 0) error_ = "you have none left";
            break;
        }
        const int32_t price = sell_piece(item);
        player_->remove(item, 1);
        trader_->add(item, 1);
        if (price > 0) player_->add(currency_, price);
        ++sold;
    }
    return sold;
}

int32_t Trade::offer_piece_value(bool from_player, int32_t item) {
    const ItemDef* def = catalog_.def(item);
    if (!def) return 0;
    const int32_t base = item_trade_value(*def);
    const float multiplier = from_player && item != currency_ ? multiplier_ : 1.0f;
    const auto piece = static_cast<int32_t>(std::round(multiplier * static_cast<float>(base)));
    if (piece == 0) return base > 0 ? 1 : 0;
    return piece;
}

void Trade::revalue(TradeOffer& offer) {
    offer.value = 0;
    const bool from_player = &offer == &player_offer_;
    for (const InventoryStack& stack : offer.stacks) offer.value += offer_piece_value(from_player, stack.item) * stack.count;
}

int32_t Trade::offer(bool from_player, int32_t item, int32_t count) {
    if (!active() || count <= 0) {
        error_ = "no trade is open";
        return 0;
    }
    Inventory* source = from_player ? player_ : trader_;
    TradeOffer& target = from_player ? player_offer_ : trader_offer_;
    const int32_t moved = source->remove(item, count);
    if (moved > 0) put(target, item, moved);
    revalue(target);
    return moved;
}

int32_t Trade::withdraw(bool from_player, int32_t item, int32_t count) {
    if (!active() || count <= 0) return 0;
    TradeOffer& source = from_player ? player_offer_ : trader_offer_;
    Inventory* target = from_player ? player_ : trader_;
    const int32_t moved = take(source, item, count);
    if (moved > 0) target->add(item, moved);
    revalue(source);
    return moved;
}

int32_t Trade::offered(bool from_player, int32_t item) const {
    const TradeOffer& offer = from_player ? player_offer_ : trader_offer_;
    for (const InventoryStack& stack : offer.stacks) {
        if (stack.item == item) return stack.count;
    }
    return 0;
}

int32_t Trade::offer_limit(bool from_player, int32_t item) const {
    if (!active()) return 0;
    const Inventory* source = from_player ? player_ : trader_;
    return source->free_count(catalog_, item) + offered(from_player, item);
}

int32_t Trade::set_offer(bool from_player, int32_t item, int32_t amount) {
    if (!active()) {
        error_ = "no trade is open";
        return 0;
    }
    const int32_t wanted = std::clamp(amount, 0, offer_limit(from_player, item));
    const int32_t current = offered(from_player, item);
    if (wanted > current) offer(from_player, item, wanted - current);
    if (wanted < current) withdraw(from_player, item, current - wanted);
    return offered(from_player, item);
}

void Trade::reset() {
    if (player_) {
        for (const InventoryStack& stack : player_offer_.stacks) player_->add(stack.item, stack.count);
    }
    if (trader_) {
        for (const InventoryStack& stack : trader_offer_.stacks) trader_->add(stack.item, stack.count);
    }
    player_offer_ = TradeOffer{};
    trader_offer_ = TradeOffer{};
}

bool Trade::accept() {
    if (!active()) {
        error_ = "no trade is open";
        return false;
    }
    if (!balanced()) {
        error_ = "the offered goods are not valuable enough";
        call_script("G_CANNOTTRADE", player_npc_, trader_npc_);
        return false;
    }
    for (const InventoryStack& stack : trader_offer_.stacks) call_script("G_ITEM_TRADED", trader_npc_, player_npc_, stack.item);
    for (const InventoryStack& stack : player_offer_.stacks) call_script("G_ITEM_TRADED", player_npc_, trader_npc_, stack.item);
    for (const InventoryStack& stack : player_offer_.stacks) trader_->add(stack.item, stack.count);
    for (const InventoryStack& stack : trader_offer_.stacks) player_->add(stack.item, stack.count);
    player_offer_ = TradeOffer{};
    trader_offer_ = TradeOffer{};
    error_.clear();
    return true;
}

}
