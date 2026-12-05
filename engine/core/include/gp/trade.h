#pragma once

#include "gp/inventory.h"
#include "gp/item.h"

#include <cstdint>
#include <string>
#include <vector>

namespace gp {

int32_t item_trade_value(const ItemDef& def);
int32_t trade_transfer_step(int32_t transferred);
bool trade_barter_rules(const DaedalusScript& script);
int32_t trade_currency_item(ItemCatalog& catalog);
float trade_value_multiplier(const DaedalusScript& script);
bool trader_lists_item(const ItemDef& def, bool equipped);

struct TradeOffer {
    std::vector<InventoryStack> stacks;
    int32_t value = 0;
};

class Trade {
public:
    explicit Trade(ItemCatalog& catalog);

    void begin(Inventory* player, Inventory* trader);
    void end();
    bool active() const { return player_ != nullptr && trader_ != nullptr; }
    Inventory* player() const { return player_; }
    Inventory* trader() const { return trader_; }

    int32_t currency() const { return currency_; }
    float multiplier() const { return multiplier_; }
    bool uses_currency() const { return !barter_ && currency_ >= 0; }
    bool barter() const { return barter_; }
    void set_parties(DaedalusInstance* player, DaedalusInstance* trader) {
        player_npc_ = player;
        trader_npc_ = trader;
    }
    int32_t offer_piece_value(bool from_player, int32_t item);
    int32_t gold(const Inventory& inventory) const;

    int32_t buy_price(int32_t item, int32_t count = 1);
    int32_t sell_price(int32_t item, int32_t count = 1);

    int32_t buy(int32_t item, int32_t count = 1);
    int32_t sell(int32_t item, int32_t count = 1);

    int32_t offer(bool from_player, int32_t item, int32_t count = 1);
    int32_t withdraw(bool from_player, int32_t item, int32_t count = 1);
    int32_t offered(bool from_player, int32_t item) const;
    int32_t offer_limit(bool from_player, int32_t item) const;
    int32_t set_offer(bool from_player, int32_t item, int32_t amount);
    const TradeOffer& player_offer() const { return player_offer_; }
    const TradeOffer& trader_offer() const { return trader_offer_; }
    bool balanced() const { return player_offer_.value >= trader_offer_.value; }
    bool accept();
    void reset();

    const std::string& last_error() const { return error_; }

private:
    int32_t buy_piece(int32_t item);
    int32_t sell_piece(int32_t item);
    void revalue(TradeOffer& offer);
    void call_script(const char* function, DaedalusInstance* self = nullptr, DaedalusInstance* other = nullptr,
                     int32_t item = -1);

    ItemCatalog& catalog_;
    Inventory* player_ = nullptr;
    Inventory* trader_ = nullptr;
    TradeOffer player_offer_;
    TradeOffer trader_offer_;
    int32_t currency_ = -1;
    float multiplier_ = 1.0f;
    bool barter_ = false;
    DaedalusInstance* player_npc_ = nullptr;
    DaedalusInstance* trader_npc_ = nullptr;
    std::string error_;
};

}
