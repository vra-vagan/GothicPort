#include "gp/ui_dialogue.h"

#include "gp/trade.h"

#include <algorithm>

namespace gp {

namespace {

constexpr float kCutsceneTick = 0.25f;

}

UiDialogueSession::UiDialogueSession(Dialogue& dialogue, ItemCatalog& catalog)
    : dialogue_(dialogue), catalog_(catalog) {}

std::string UiDialogueSession::name_of(int32_t symbol) const {
    if (symbol < 0) return {};
    DaedalusInstance* instance = catalog_.vm().instance_of(uint32_t(symbol));
    if (!instance) return {};
    const std::string name = catalog_.vm().get_string(*instance, "C_NPC.NAME", 0);
    return name;
}

bool UiDialogueSession::start(DaedalusInstance* npc, std::string partner) {
    if (!npc || disabled_) return false;
    npc_ = npc;
    trading_ = false;
    trade_pending_ = false;
    line_ = 0;
    lines_.clear();
    serials_.clear();
    waiting_line_ = false;
    waiting_end_ = false;
    collected_.clear();
    error_.clear();
    state_ = UiDialogue{};
    state_.partner = partner.empty() ? name_of(int32_t(npc->symbol)) : std::move(partner);
    dialogue_.clear_choices();
    dialogue_.set_open(true);
    important_total_ = dialogue_.topics(npc, true).size();
    important_step_ = 0;
    importants_ = true;
    next_important();
    return true;
}

void UiDialogueSession::next_important() {
    while (npc_ && important_step_ < important_total_) {
        const std::vector<DialogueTopic> important = dialogue_.topics(npc_, true);
        const size_t step = important_step_++;
        if (step >= important.size()) continue;
        dialogue_.run(npc_, important[step].info);
        collect();
        return;
    }
    importants_ = false;
    show_topics();
}

bool UiDialogueSession::poll() {
    if (active()) return (waiting_line_ || waiting_end_) && tick(0, false);
    DaedalusInstance* npc = dialogue_.take_talk_request();
    if (!npc) return false;
    return start(npc, "");
}

void UiDialogueSession::stop() {
    if (barter_) barter_->end();
    barter_.reset();
    DaedalusInstance* partner = npc_;
    const bool was_open = dialogue_.open();
    dialogue_.set_open(false);
    npc_ = nullptr;
    trading_ = false;
    trade_pending_ = false;
    importants_ = false;
    lines_.clear();
    serials_.clear();
    waiting_line_ = false;
    waiting_end_ = false;
    line_ = 0;
    phase_ = LinePhase::Playing;
    state_ = UiDialogue{};
    player_items_ = nullptr;
    merchant_items_ = nullptr;
    announce();
    if (was_open && on_close_) on_close_(partner);
}

void UiDialogueSession::set_speech(SpeechPlayer player, SpeechTime time) {
    player_ = std::move(player);
    time_ = std::move(time);
    speech_.clear();
    line_seconds_ = 0;
    remaining_ = 0;
    announce();
}

void UiDialogueSession::announce() {
    const bool have = state_.mode == UiDialogueMode::Line;
    if (!have && speech_.empty()) {
        line_seconds_ = 0;
        remaining_ = 0;
        return;
    }
    speech_ = have ? state_.line.sound : std::string();
    line_seconds_ = have && time_ ? time_(speech_, state_.line.text.size()) : 0.0f;
    if (line_seconds_ < 0) line_seconds_ = 0;
    remaining_ = line_seconds_;
    ++serial_;
    if (player_) player_(speech_);
}

void UiDialogueSession::set_pacing(bool on) {
    pacing_ = on;
    if (waiting_line_ || waiting_end_) return;
    if (pacing_ || phase_ == LinePhase::Playing) return;
    const bool starting = phase_ == LinePhase::Starting;
    phase_ = LinePhase::Playing;
    if (state_.mode != UiDialogueMode::Line) return;
    if (starting) {
        state_.line = lines_[line_];
        announce();
    } else {
        advance();
    }
}

bool UiDialogueSession::tick(float seconds, bool voiced) {
    if (!npc_) return false;
    bool changed = false;
    if (waiting_line_ && line_ < serials_.size() && dialogue_.released(serials_[line_])) {
        begin_line();
        changed = true;
    }
    if (waiting_end_) {
        if (!end_ready()) return changed;
        waiting_end_ = false;
        finish_lines();
        return true;
    }
    if (state_.mode == UiDialogueMode::Topics && !trading_ && dialogue_.stop_serial() != 0 &&
        dialogue_.released(dialogue_.stop_serial())) {
        stop();
        return true;
    }
    if (state_.mode != UiDialogueMode::Line || waiting_line_) return changed;
    if (phase_ == LinePhase::Playing && !voiced && line_seconds_ > 0 && seconds > 0) {
        remaining_ -= seconds;
        if (remaining_ <= 0) {
            remaining_ = 0;
            changed = !pacing_;
            finish_line();
        }
    }
    if (pacing_ && state_.mode == UiDialogueMode::Line) changed = pace(seconds) || changed;
    return changed;
}

bool UiDialogueSession::speech_finished() {
    if (state_.mode != UiDialogueMode::Line || phase_ != LinePhase::Playing || waiting_line_ || waiting_end_) return false;
    remaining_ = 0;
    finish_line();
    return !pacing_;
}

void UiDialogueSession::finish_line() {
    if (!pacing_) {
        advance();
        return;
    }
    phase_ = LinePhase::Ending;
}

bool UiDialogueSession::pace(float seconds) {
    if (clock_ < kCutsceneTick) {
        clock_ += std::max(seconds, 0.0f);
        return false;
    }
    clock_ = 0;
    if (phase_ == LinePhase::Starting) {
        phase_ = LinePhase::Playing;
        state_.line = lines_[line_];
        announce();
        return true;
    }
    if (phase_ != LinePhase::Ending) return false;
    phase_ = LinePhase::Playing;
    if (line_ < serials_.size()) dialogue_.finish_line(serials_[line_]);
    if (line_ + 1 < lines_.size()) {
        ++line_;
        begin_line();
        return waiting_line_;
    }
    after_lines();
    return true;
}

void UiDialogueSession::blank_line() {
    state_.mode = UiDialogueMode::Line;
    state_.line = UiDialogueLine{};
    state_.topics.clear();
    phase_ = LinePhase::Playing;
    speech_.clear();
    line_seconds_ = 0;
    remaining_ = 0;
    ++serial_;
    if (player_) player_(std::string());
}

void UiDialogueSession::begin_line() {
    if (line_ >= lines_.size()) return;
    if (line_ < serials_.size() && !dialogue_.released(serials_[line_])) {
        waiting_line_ = true;
        blank_line();
        return;
    }
    const bool was_waiting = waiting_line_;
    waiting_line_ = false;
    state_.mode = UiDialogueMode::Line;
    state_.topics.clear();
    if (pacing_) {
        phase_ = LinePhase::Starting;
        if (line_ == 0 || was_waiting) state_.line = lines_[line_];
        if (player_) player_(std::string());
        return;
    }
    phase_ = LinePhase::Playing;
    state_.line = lines_[line_];
    announce();
}

bool UiDialogueSession::end_ready() const {
    const uint64_t stop = dialogue_.stop_serial();
    if (stop != 0) return dialogue_.released(stop);
    return dialogue_.idle(npc_);
}

void UiDialogueSession::collect() {
    error_ = dialogue_.last_error();
    collected_ = dialogue_.events();
    lines_.clear();
    serials_.clear();
    line_ = 0;
    waiting_line_ = false;
    waiting_end_ = false;
    for (const DialogueEvent& event : collected_) {
        switch (event.kind) {
            case DialogueEventKind::Line: {
                UiDialogueLine line;
                line.speaker = name_of(event.npc);
                line.text = event.text.empty() ? event.name : event.text;
                line.sound = event.sound;
                line.hero = dialogue_.hero() != nullptr && event.npc == int32_t(dialogue_.hero()->symbol);
                lines_.push_back(std::move(line));
                serials_.push_back(event.serial);
                break;
            }
            case DialogueEventKind::Trade: trade_pending_ = true; break;
            default: break;
        }
    }
    if (!lines_.empty()) {
        begin_line();
        return;
    }
    after_lines();
}

void UiDialogueSession::after_lines() {
    if (end_ready()) {
        finish_lines();
        return;
    }
    waiting_end_ = true;
    blank_line();
}

void UiDialogueSession::finish_lines() {
    if (dialogue_.stop_serial() != 0) {
        stop();
        return;
    }
    if (trade_pending_) {
        trade_pending_ = false;
        begin_trade();
        if (trading_) {
            state_.mode = UiDialogueMode::Topics;
            state_.line = UiDialogueLine{};
            state_.topics.clear();
            announce();
            return;
        }
    }
    if (!dialogue_.choices().empty()) {
        importants_ = false;
        show_topics();
        return;
    }
    if (importants_) {
        next_important();
        return;
    }
    show_topics();
}

void UiDialogueSession::show_topics() {
    state_.mode = UiDialogueMode::Topics;
    state_.line = UiDialogueLine{};
    state_.topics.clear();
    announce();
    if (!npc_) return;
    const std::vector<DialogueChoice>& choices = dialogue_.choices();
    if (!choices.empty()) {
        for (size_t i = 0; i < choices.size(); ++i) {
            UiDialogueChoice entry;
            entry.text = choices[i].text;
            entry.info = choices[i].info;
            entry.index = i;
            entry.choice = true;
            state_.topics.push_back(std::move(entry));
        }
        return;
    }
    const std::vector<DialogueTopic> topics = dialogue_.topics(npc_);
    for (size_t i = 0; i < topics.size(); ++i) {
        if (topics[i].description.empty()) continue;
        UiDialogueChoice entry;
        entry.text = topics[i].description;
        entry.info = topics[i].info;
        entry.index = i;
        entry.choice = false;
        state_.topics.push_back(std::move(entry));
    }
    if (!state_.topics.empty()) return;
    if (important_total_ >= 1) {
        stop();
        return;
    }
    UiDialogueChoice end;
    end.text = end_text();
    end.end = true;
    state_.topics.push_back(std::move(end));
}

std::string UiDialogueSession::end_text() const {
    const DaedalusScript& script = catalog_.vm().script();
    const int32_t symbol = script.index_of("DIALOG_ENDE");
    if (symbol >= 0 && !script.symbols[size_t(symbol)].strings.empty() &&
        !script.symbols[size_t(symbol)].strings[0].empty()) {
        return script.symbols[size_t(symbol)].strings[0];
    }
    return "ENDE.";
}

bool UiDialogueSession::choose(size_t index) {
    if (!npc_ || index >= state_.topics.size()) return false;
    const UiDialogueChoice entry = state_.topics[index];
    if (entry.end) {
        stop();
        return true;
    }
    if (!entry.choice && dialogue_.condition(npc_, entry.info) == 0) {
        error_ = "the topic is no longer available";
        show_topics();
        return false;
    }
    const bool ok = entry.choice ? dialogue_.run_choice(npc_, entry.index) : dialogue_.run(npc_, entry.info);
    collect();
    return ok;
}

bool UiDialogueSession::advance() {
    if (!npc_) return false;
    if (waiting_line_ || waiting_end_) {
        tick(0, false);
        return true;
    }
    if (state_.mode != UiDialogueMode::Line) {
        show_topics();
        return npc_ != nullptr;
    }
    if (pacing_) {
        if (phase_ != LinePhase::Playing) return true;
        remaining_ = 0;
        if (player_) player_(std::string());
        finish_line();
        return true;
    }
    if (line_ < serials_.size()) dialogue_.finish_line(serials_[line_]);
    if (line_ + 1 < lines_.size()) {
        ++line_;
        begin_line();
        return true;
    }
    after_lines();
    return npc_ != nullptr;
}

void UiDialogueSession::begin_trade() {
    if (!npc_) return;
    Inventory* player = dialogue_.inventory_of(dialogue_.hero());
    Inventory* merchant = dialogue_.inventory_of(npc_);
    if (!player || !merchant) return;
    open_trade(*player, *merchant, {});
}

bool UiDialogueSession::open_trade(Inventory& player, Inventory& merchant, std::string partner) {
    if (barter_) barter_->end();
    barter_.reset();
    player_items_ = &player;
    merchant_items_ = &merchant;
    Trade probe(catalog_);
    if (!probe.uses_currency()) {
        barter_ = std::make_unique<Trade>(catalog_);
        barter_->set_parties(dialogue_.hero(), npc_);
        barter_->begin(&player, &merchant);
    }
    trading_ = true;
    state_.trade = true;
    if (!partner.empty()) state_.partner = std::move(partner);
    refresh_trade();
    return true;
}

void UiDialogueSession::refresh_trade() {
    if (!player_items_ || !merchant_items_) return;
    trade_ = build_ui_trade(catalog_, *player_items_, *merchant_items_, state_.partner);
    if (!barter_) return;
    trade_.barter = true;
    const int32_t currency = ui_currency_item(catalog_);
    for (UiInventory* side : {&trade_.player, &trade_.merchant}) {
        if (side->gold > 0) side->items.insert(side->items.begin(), build_ui_item(catalog_, currency, side->gold, false));
    }
    const auto offered = [this, currency](const TradeOffer& offer) {
        Inventory goods;
        for (const InventoryStack& stack : offer.stacks) goods.add(stack.item, stack.count);
        UiInventory out = build_ui_inventory(catalog_, goods);
        if (out.gold > 0) out.items.insert(out.items.begin(), build_ui_item(catalog_, currency, out.gold, false));
        return out;
    };
    trade_.player_offer = offered(barter_->player_offer());
    trade_.merchant_offer = offered(barter_->trader_offer());
    trade_.player_value = barter_->player_offer().value;
    trade_.merchant_value = barter_->trader_offer().value;
}

bool UiDialogueSession::offer(bool from_player, size_t index, int32_t count) {
    if (!bartering()) return false;
    const std::vector<UiItem>& items = from_player ? trade_.player.items : trade_.merchant.items;
    if (index >= items.size()) return false;
    const int32_t item = items[index].item;
    if (from_player && sale_filter_ && sale_filter_(item)) return false;
    Inventory* owner = from_player ? player_items_ : merchant_items_;
    const int32_t free = owner->free_count(catalog_, item);
    if (free <= 0) return false;
    const int32_t moved = barter_->offer(from_player, item, std::min(count, free));
    refresh_trade();
    return moved > 0;
}

int32_t UiDialogueSession::offered(bool from_player, int32_t item) const {
    return bartering() ? barter_->offered(from_player, item) : 0;
}

int32_t UiDialogueSession::offer_limit(bool from_player, int32_t item) const {
    if (!bartering()) return 0;
    const Inventory* owner = from_player ? player_items_ : merchant_items_;
    if (!owner) return barter_->offer_limit(from_player, item);
    const int32_t free = owner->free_count(catalog_, item);
    if (free <= 0) return 0;
    return std::min(free, barter_->offer_limit(from_player, item));
}

bool UiDialogueSession::set_offer(bool from_player, int32_t item, int32_t amount) {
    if (!bartering() || offer_limit(from_player, item) <= 0) return false;
    const int32_t before = barter_->offered(from_player, item);
    const int32_t after = barter_->set_offer(from_player, item, amount);
    refresh_trade();
    return after != before;
}

bool UiDialogueSession::offer_currency(bool from_player, int32_t count) {
    if (!bartering() || count <= 0) return false;
    const int32_t currency = ui_currency_item(catalog_);
    Inventory* owner = from_player ? player_items_ : merchant_items_;
    if (currency < 0) return false;
    const int32_t moved = barter_->offer(from_player, currency, std::min(count, owner->count(currency)));
    refresh_trade();
    return moved > 0;
}

bool UiDialogueSession::withdraw(bool from_player, size_t index, int32_t count) {
    if (!bartering()) return false;
    const std::vector<UiItem>& items = from_player ? trade_.player_offer.items : trade_.merchant_offer.items;
    if (index >= items.size()) return false;
    const int32_t moved = barter_->withdraw(from_player, items[index].item, count);
    refresh_trade();
    return moved > 0;
}

bool UiDialogueSession::accept_barter() {
    if (!bartering()) return false;
    const bool done = barter_->accept();
    if (!done) error_ = barter_->last_error();
    refresh_trade();
    return done;
}

void UiDialogueSession::reset_barter() {
    if (!bartering()) return;
    barter_->reset();
    refresh_trade();
}

void UiDialogueSession::close_trade() {
    if (barter_) barter_->end();
    barter_.reset();
    trading_ = false;
    state_.trade = false;
    importants_ = false;
    if (dialogue_.stop_serial() != 0 || !npc_) {
        stop();
        return;
    }
    show_topics();
}

bool UiDialogueSession::buy(size_t index, int32_t count) {
    if (!trading_ || !player_items_ || !merchant_items_ || index >= trade_.merchant.items.size() || count <= 0) {
        return false;
    }
    Trade trade(catalog_);
    trade.set_parties(dialogue_.hero(), npc_);
    trade.begin(player_items_, merchant_items_);
    const int32_t bought = trade.buy(trade_.merchant.items[index].item, count);
    trade.end();
    refresh_trade();
    return bought > 0;
}

bool UiDialogueSession::sell(size_t index, int32_t count) {
    if (!trading_ || !player_items_ || !merchant_items_ || index >= trade_.player.items.size() || count <= 0) {
        return false;
    }
    const int32_t item = trade_.player.items[index].item;
    if (sale_filter_ && sale_filter_(item)) return false;
    const int32_t free = player_items_->free_count(catalog_, item);
    if (free <= 0) return false;
    Trade trade(catalog_);
    trade.set_parties(dialogue_.hero(), npc_);
    trade.begin(player_items_, merchant_items_);
    const int32_t sold = trade.sell(item, std::min(count, free));
    trade.end();
    refresh_trade();
    return sold > 0;
}

int32_t UiDialogueSession::buy_limit(size_t index) const {
    if (!trading_ || !merchant_items_ || index >= trade_.merchant.items.size()) return 0;
    return merchant_items_->free_count(catalog_, trade_.merchant.items[index].item);
}

int32_t UiDialogueSession::sell_limit(size_t index) const {
    if (!trading_ || !player_items_ || index >= trade_.player.items.size()) return 0;
    return player_items_->free_count(catalog_, trade_.player.items[index].item);
}

}
