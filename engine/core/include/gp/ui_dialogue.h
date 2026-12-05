#pragma once

#include "gp/dialogue.h"
#include "gp/trade.h"
#include "gp/ui_state.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace gp {

class UiDialogueSession {
public:
    using SpeechPlayer = std::function<void(const std::string& file)>;
    using SpeechTime = std::function<float(const std::string& file, size_t text_length)>;

    UiDialogueSession(Dialogue& dialogue, ItemCatalog& catalog);

    using CloseHandler = std::function<void(DaedalusInstance* npc)>;

    bool start(DaedalusInstance* npc, std::string partner);
    void stop();
    bool poll();
    void set_close_handler(CloseHandler handler) { on_close_ = std::move(handler); }
    bool active() const { return npc_ != nullptr; }
    void set_disabled(bool disabled) { disabled_ = disabled; }
    DaedalusInstance* partner_instance() const { return npc_; }

    Dialogue& dialogue() const { return dialogue_; }
    const UiDialogue& state() const { return state_; }
    bool choose(size_t index);
    bool advance();
    bool speaking() const { return state_.mode == UiDialogueMode::Line; }

    void set_speech(SpeechPlayer player, SpeechTime time = {});
    const std::string& speech() const { return speech_; }
    uint64_t speech_serial() const { return serial_; }
    float line_seconds() const { return line_seconds_; }
    float line_remaining() const { return remaining_; }
    bool tick(float seconds, bool voiced = false);
    bool speech_finished();
    void set_pacing(bool on);
    bool pacing() const { return pacing_; }
    bool line_waiting() const { return phase_ != LinePhase::Playing; }

    bool open_trade(Inventory& player, Inventory& merchant, std::string partner);
    bool trading() const { return trading_; }
    const UiTrade& trade() const { return trade_; }
    bool buy(size_t index, int32_t count = 1);
    bool sell(size_t index, int32_t count = 1);
    int32_t buy_limit(size_t index) const;
    int32_t sell_limit(size_t index) const;
    bool bartering() const { return trading_ && barter_ != nullptr; }
    bool offer(bool from_player, size_t index, int32_t count = 1);
    bool offer_currency(bool from_player, int32_t count);
    int32_t offered(bool from_player, int32_t item) const;
    int32_t offer_limit(bool from_player, int32_t item) const;
    bool set_offer(bool from_player, int32_t item, int32_t amount);
    bool withdraw(bool from_player, size_t index, int32_t count = 1);
    bool accept_barter();
    void reset_barter();
    void close_trade();
    void set_sale_filter(std::function<bool(int32_t item)> filter) { sale_filter_ = std::move(filter); }

    const std::vector<DialogueEvent>& events() const { return collected_; }
    const std::string& last_error() const { return error_; }

private:
    enum class LinePhase { Playing, Ending, Starting };

    void collect();
    void finish_line();
    bool pace(float seconds);
    void begin_line();
    void blank_line();
    bool end_ready() const;
    void after_lines();
    void finish_lines();
    void next_important();
    void show_topics();
    std::string end_text() const;
    void announce();
    void begin_trade();
    void refresh_trade();
    std::string name_of(int32_t symbol) const;

    Dialogue& dialogue_;
    ItemCatalog& catalog_;
    DaedalusInstance* npc_ = nullptr;
    UiDialogue state_;
    UiTrade trade_;
    std::function<bool(int32_t item)> sale_filter_;
    std::vector<DialogueEvent> collected_;
    std::vector<UiDialogueLine> lines_;
    std::vector<uint64_t> serials_;
    bool waiting_line_ = false;
    bool waiting_end_ = false;
    Inventory* player_items_ = nullptr;
    Inventory* merchant_items_ = nullptr;
    std::unique_ptr<Trade> barter_;
    SpeechPlayer player_;
    SpeechTime time_;
    CloseHandler on_close_;
    std::string speech_;
    uint64_t serial_ = 0;
    float line_seconds_ = 0;
    float remaining_ = 0;
    size_t line_ = 0;
    LinePhase phase_ = LinePhase::Playing;
    float clock_ = 0;
    bool pacing_ = false;
    size_t important_total_ = 0;
    size_t important_step_ = 0;
    bool importants_ = false;
    bool trade_pending_ = false;
    bool trading_ = false;
    bool disabled_ = false;
    std::string error_;
};

}
