#import "GameUiBridge.h"

#include "gp/script_libraries.h"
#include "gp/script_screen.h"
#import "GameFiles.h"

#import <QuartzCore/QuartzCore.h>

#include "gp/font.h"
#include "gp/output_units.h"
#include "gp/ui_state.h"

#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

@interface GameUiBridge ()
- (void)tick:(CADisplayLink*)link;
@end

@interface GameUiBridgeTicker : NSObject
@property(nonatomic, weak) GameUiBridge* bridge;
@end

@implementation GameUiBridgeTicker
- (void)tick:(CADisplayLink*)link {
    GameUiBridge* bridge = self.bridge;
    if (bridge) {
        [bridge tick:link];
    } else {
        [link invalidate];
    }
}
@end

@implementation GameUiBridge {
    NSString* _gameDirectory;
    gp::DaedalusVm* _vm;
    std::shared_ptr<gp::NpcSimulation> _simulation;
    std::unique_ptr<gp::ItemCatalog> _catalog;
    std::unique_ptr<gp::MenuScript> _menus;
    std::unique_ptr<gp::OutputUnits> _units;
    std::unique_ptr<gp::Dialogue> _dialogue;
    std::unique_ptr<gp::UiDialogueSession> _session;
    std::unique_ptr<gp::ItemActions> _actions;
    std::unique_ptr<gp::Pickpocket> _pickpocket;
    std::unique_ptr<gp::Documents> _documents;
    CADisplayLink* _ticker;
    CFTimeInterval _lastTick;
    std::vector<gp::JournalTopic> _collected;
    BOOL _unitsReady;
    NSInteger _plunderCachedAgent;
    size_t _plunderCachedNpc;
}

- (instancetype)initWithGameDirectory:(NSString*)gameDirectory
                                   vm:(gp::DaedalusVm*)vm
                           simulation:(std::shared_ptr<gp::NpcSimulation>)simulation {
    self = [super init];
    if (!self) return nil;
    _gameDirectory = [gameDirectory copy];
    _vm = vm;
    _simulation = std::move(simulation);
    _breathMax = 30;
    _focusAgent = -1;
    _day = 1;
    _plunderCachedAgent = -1;
    _plunderCachedNpc = SIZE_MAX;
    if (_vm) _catalog = std::make_unique<gp::ItemCatalog>(*_vm);
    if (_vm && _catalog) _actions = std::make_unique<gp::ItemActions>(*_vm, *_catalog);
    if (_actions) {
        if (std::shared_ptr<gp::Vfs> vfs = shared_vfs(_gameDirectory)) _actions->load_consuming_schemes(*vfs);
    }
    if (_vm) {
        _documents = std::make_unique<gp::Documents>(*_vm);
        _documents->install();
    }
    _menus = std::make_unique<gp::MenuScript>();
    if (!_menus->load(_gameDirectory.UTF8String)) _menus.reset();
    if (_menus) [self uiApplyMenuTexts:_menus.get()];
    [self loadOutputUnits];
    return self;
}

- (gp::Population&)population {
    return const_cast<gp::Population&>(_simulation->population());
}

- (gp::DaedalusInstance*)hero {
    if (!_simulation) return nullptr;
    const gp::Population& population = _simulation->population();
    if (population.hero >= population.npcs.size()) return nullptr;
    return population.npcs[population.hero].script_instance;
}

- (gp::Inventory*)heroInventory {
    if (!_simulation) return nullptr;
    gp::Population& population = [self population];
    if (population.hero >= population.npcs.size()) return nullptr;
    return &population.npcs[population.hero].inventory;
}

- (void)loadOutputUnits {
    NSString* directory = _gameDirectory;
    __weak GameUiBridge* weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        auto units = std::make_shared<gp::OutputUnits>();
        const bool ok = gp::load_output_units(directory.UTF8String, *units);
        dispatch_async(dispatch_get_main_queue(), ^{
            GameUiBridge* strongSelf = weakSelf;
            if (!strongSelf || !ok) return;
            [strongSelf applyOutputUnits:units];
        });
    });
}

- (void)applyOutputUnits:(std::shared_ptr<gp::OutputUnits>)units {
    _units = std::make_unique<gp::OutputUnits>(std::move(*units));
    _unitsReady = YES;
    if (_dialogue) _dialogue->set_output_units(_units.get());
}

- (void)startTicking {
    [self ensureSession];
    if (_ticker) return;
    GameUiBridgeTicker* ticker = [[GameUiBridgeTicker alloc] init];
    ticker.bridge = self;
    _ticker = [CADisplayLink displayLinkWithTarget:ticker selector:@selector(tick:)];
    [_ticker addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}

- (void)stopTicking {
    [_ticker invalidate];
    _ticker = nil;
    _progression = nullptr;
}

- (void)tick:(CADisplayLink*)link {
    const CFTimeInterval now = link.timestamp;
    const float dt = _lastTick > 0 ? float(std::min(now - _lastTick, 0.25)) : 0;
    _lastTick = now;
    if (_progression) _progression->update_screen_messages(dt);
    if (_session && _unitsReady && _session->poll() && _dialogueChanged) _dialogueChanged();
    if (_frameHandler) _frameHandler();
}

- (void)dealloc {
    [_ticker invalidate];
}

- (gp::Pickpocket*)pickpocket {
    if (!_pickpocket && _catalog && _progression) _pickpocket = std::make_unique<gp::Pickpocket>(*_catalog, *_progression);
    return _pickpocket.get();
}

- (const std::vector<gp::ScreenMessage>*)uiScreenMessages {
    return _progression ? &_progression->screen_messages() : nullptr;
}

- (const std::vector<gp::StackedPrint>*)uiStackedPrints {
    return _progression ? &_progression->stacked_prints() : nullptr;
}

- (BOOL)uiGothic1 {
    return self.gothic1;
}

- (std::vector<gp::UiMap>)uiOwnedMaps {
    gp::Inventory* bag = [self heroInventory];
    if (!self.gothic1 || !bag || !_catalog) return {};
    return gp::ui_owned_maps_gothic1(*_catalog, *bag);
}

- (BOOL)uiHeroX:(float*)x z:(float*)z yaw:(float*)yaw world:(std::string&)world {
    if (!self.heroPose) return NO;
    NSString* name = nil;
    if (!self.heroPose(x, z, yaw, &name) || !name) return NO;
    world = name.UTF8String;
    return YES;
}

- (std::vector<std::string>)uiTakePrintLines {
    return _progression ? _progression->take_print_lines() : std::vector<std::string>{};
}

- (double)uiPrintScrollSeconds {
    return self.gothic1 ? 7.0 : 1.0;
}

- (BOOL)uiStealOpen {
    return _pickpocket && _pickpocket->active();
}

- (BOOL)fillUiSteal:(gp::UiInventory&)victim hero:(gp::UiInventory&)hero name:(std::string&)name {
    if (![self uiStealOpen] || !_catalog || !_vm) return NO;
    gp::Inventory goods;
    for (const gp::InventoryStack& stack : _pickpocket->items()) goods.add(stack.item, stack.count);
    victim = [self containerSide:goods];
    gp::Inventory* bag = [self heroInventory];
    if (bag) hero = [self containerSide:*bag];
    gp::DaedalusInstance* npc = _pickpocket->victim();
    name = npc ? _vm->get_string(*npc, "C_NPC.NAME", 0) : std::string();
    return YES;
}

- (gp::StealAttempt)openStealOn:(gp::DaedalusInstance*)victim
                           state:(const gp::StealVictimState&)state
                           range:(float)range {
    gp::Pickpocket* thief = [self pickpocket];
    if (!thief || !victim) return gp::StealAttempt{};
    return thief->open([self hero], victim, [self heroInventory], [self inventoryOf:victim], state, range);
}

- (BOOL)uiStealTake:(int32_t)item {
    if (!_pickpocket) return NO;
    const gp::StealResult result = _pickpocket->take(item);
    if (result == gp::StealResult::Caught) {
        if (_simulation && _pickpocket->caught_by()) _simulation->catch_thief(_pickpocket->caught_by(), [self hero]);
        if (self.stealEnded) self.stealEnded(YES);
        return NO;
    }
    if (result == gp::StealResult::Taken && !_pickpocket->active() && self.stealEnded) self.stealEnded(NO);
    return result == gp::StealResult::Taken;
}

- (void)uiStealClose {
    if (!_pickpocket || !_pickpocket->active()) return;
    _pickpocket->close();
    if (self.stealEnded) self.stealEnded(NO);
}

- (gp::UiDialogueSession*)ensureSession {
    if (_session) return _session.get();
    if (!_vm || !_catalog || ![self hero]) return nullptr;
    _dialogue = std::make_unique<gp::Dialogue>(*_vm, *_catalog, _unitsReady ? _units.get() : nullptr);
    _dialogue->set_hero([self hero]);
    if (_simulation) _simulation->attach_dialogue(_dialogue.get());
    __weak GameUiBridge* weak = self;
    _dialogue->set_inventory_lookup([weak](gp::DaedalusInstance* npc) -> gp::Inventory* {
        GameUiBridge* bridge = weak;
        return bridge ? [bridge inventoryOf:npc] : nullptr;
    });
    _session = std::make_unique<gp::UiDialogueSession>(*_dialogue, *_catalog);
    if (_simulation) {
        std::weak_ptr<gp::NpcSimulation> weakSimulation = _simulation;
        _session->set_sale_filter([weakSimulation](int32_t item) {
            const auto simulation = weakSimulation.lock();
            return simulation && simulation->mod_refuses_sale(item);
        });
    }
    _session->set_close_handler([weak](gp::DaedalusInstance* partner) {
        GameUiBridge* bridge = weak;
        if (bridge && bridge.dialogueClosed) bridge.dialogueClosed(partner);
    });
    return _session.get();
}

- (gp::Inventory*)inventoryOf:(gp::DaedalusInstance*)npc {
    gp::Npc* owner = gp::npc_of_instance(npc);
    return owner ? &owner->inventory : nullptr;
}

- (gp::UiLinks)links {
    gp::UiLinks links;
    links.vm = _vm;
    links.hero = [self hero];
    links.catalog = _catalog.get();
    links.inventory = [self heroInventory];
    links.menus = _menus.get();
    links.journal = _journal ? &_journal->topics() : &_collected;
    links.breath = _breath;
    links.breath_max = _breathMax;
    links.diving = _diving;
    if (_progression) {
        gp::Progression* progression = _progression;
        links.talent = [progression](size_t talent) { return int32_t(progression->talent(talent)); };
    }
    links.day = _journal ? _journal->day() : _day;
    links.minutes_of_day = _simulation ? _simulation->minutes_of_day() : 600;
    return links;
}

- (void)collectJournal {
    if (!_session || _journal) return;
    std::vector<gp::JournalTopic>& journal = _collected;
    auto topic_of = [&journal](const std::string& name) -> gp::JournalTopic& {
        for (gp::JournalTopic& topic : journal) {
            if (topic.name == name) return topic;
        }
        journal.push_back(gp::JournalTopic{name, false, gp::JournalStatus::Running, {}});
        return journal.back();
    };
    const int minutes = _simulation ? int(_simulation->minutes_of_day()) : 600;
    for (const gp::DialogueEvent& event : _session->events()) {
        if (event.kind == gp::DialogueEventKind::JournalTopic) {
            topic_of(event.name).mission = event.value == 1;
        } else if (event.kind == gp::DialogueEventKind::JournalEntry) {
            topic_of(event.name).entries.push_back(gp::JournalEntry{event.text, 1, (minutes / 60) % 24, minutes % 60});
        } else if (event.kind == gp::DialogueEventKind::JournalStatus) {
            gp::JournalTopic& topic = topic_of(event.name);
            topic.status = event.value == 2   ? gp::JournalStatus::Success
                           : event.value == 3 ? gp::JournalStatus::Failed
                           : event.value == 4 ? gp::JournalStatus::Obsolete
                                              : gp::JournalStatus::Running;
        }
    }
}

- (BOOL)fillUiState:(gp::UiState&)state {
    [self collectJournal];
    const gp::UiLinks links = [self links];
    if (!gp::build_ui_state(links, state)) return NO;
    [self fillFocus:state.hud];
    return YES;
}

- (BOOL)fillUiHud:(gp::UiHud&)hud {
    gp::UiLinks links = [self links];
    if (_simulation && _simulation->transformed()) {
        if (gp::DaedalusInstance* player = _simulation->player_instance()) links.hero = player;
    }
    gp::build_ui_hud(links, hud);
    [self fillFocus:hud];
    hud.hidden = _simulation && _simulation->mod_camera_lock();
    if (const gp::ScriptScreen* screen = [self uiScriptScreen]) {
        const gp::ScriptStatusBar health = screen->health_bar();
        const gp::ScriptStatusBar mana = screen->mana_bar();
        const gp::ScriptStatusBar focus = screen->focus_bar();
        hud.health_moved = health.hidden;
        hud.mana_moved = mana.hidden;
        hud.focus_moved = focus.hidden;
        hud.health_alpha = float(health.alpha) / 255.0f;
        hud.mana_alpha = float(mana.alpha) / 255.0f;
        hud.focus_alpha = float(focus.alpha) / 255.0f;
    }
    return YES;
}

- (gp::ScriptScreen*)uiScriptScreen {
    return _simulation ? _simulation->vm().libraries().screen() : nullptr;
}

- (void)uiScriptKey:(int32_t)code down:(BOOL)down {
    if (_simulation) _simulation->vm().libraries().set_key(code, down);
}

- (BOOL)uiScriptDialogueKey:(int32_t)code {
    gp::ScriptScreen* screen = [self uiScriptScreen];
    return screen && screen->dialogue_key(code);
}

- (void)uiScriptDialogueType:(NSString*)text {
    if (gp::ScriptScreen* screen = [self uiScriptScreen]) screen->dialogue_type(text.UTF8String ?: "");
}

- (std::string)uiScriptDialogueText:(size_t)index raw:(const std::string&)raw {
    const gp::ScriptScreen* screen = [self uiScriptScreen];
    return screen ? screen->dialogue_text(index, raw) : raw;
}

- (void)uiScriptDialogueSelected:(NSInteger)selected {
    gp::ScriptScreen* screen = [self uiScriptScreen];
    if (!screen) return;
    gp::ScriptDialogueState state;
    gp::UiDialogueSession* session = _session.get();
    if (session && session->active() && session->state().mode == gp::UiDialogueMode::Topics) {
        gp::Dialogue& talk = session->dialogue();
        const gp::UiDialogue& dialogue = session->state();
        const std::vector<gp::DialogueChoice>& choices = talk.choices();
        state.active = true;
        state.npc = session->partner_instance();
        state.player = _simulation->player_instance();
        state.selected = int32_t(selected);
        bool choice = false;
        for (const gp::UiDialogueChoice& topic : dialogue.topics) {
            choice = choice || topic.choice;
            state.lines.push_back(topic.text);
            gp::DaedalusInstance* info = !topic.end && topic.info >= 0 ? talk.instance_of(topic.info) : nullptr;
            state.infos.push_back(topic.choice ? nullptr : info);
            int32_t function = -1;
            if (topic.choice && topic.index < choices.size()) {
                function = choices[topic.index].function;
                if (!state.info && choices[topic.index].info >= 0) state.info = talk.instance_of(choices[topic.index].info);
            }
            state.functions.push_back(function);
        }
        state.mode = choice ? 2 : 1;
    }
    screen->set_dialogue(state);
}

- (void)fillFocus:(gp::UiHud&)hud {
    hud.focus.name = _focusName.length > 0 ? gp::encode_text(_focusName.UTF8String) : std::string();
    hud.focus.health = 0;
    hud.focus.health_max = 0;
    hud.focus.visible = NO;
    if (!_simulation || _focusAgent < 0) return;
    const size_t agent = size_t(_focusAgent);
    if (agent >= _simulation->agent_count() || _simulation->dead(agent) || _simulation->no_focus(agent)) return;
    const float maximum = float(_simulation->hitpoints_max_of(agent));
    if (maximum <= 0) return;
    hud.focus.health = std::clamp(float(_simulation->hitpoints_of(agent)), 0.0f, maximum);
    hud.focus.health_max = maximum;
    hud.focus.visible = YES;
}

- (BOOL)uiCanItemAction:(GameUiItemAction)action item:(int32_t)item {
    if (item < 0 || !_catalog) return NO;
    const gp::ItemDef* def = _catalog->def(item);
    if (!def) return NO;
    gp::Inventory* inventory = [self heroInventory];
    if (!inventory) return NO;
    switch (action) {
        case GameUiItemActionEquip: {
            gp::EquipSlot slot = gp::EquipSlot::Melee;
            return (!inventory->is_equipped(item) || inventory->free_count(*_catalog, item) > 0) &&
                   gp::equip_slot_of(*def, *inventory, slot);
        }
        case GameUiItemActionUnequip: return inventory->is_equipped(item);
        case GameUiItemActionUse: return _actions && _actions->usable(*def);
        case GameUiItemActionDrop: return self.dropItem != nil;
    }
    return NO;
}

- (BOOL)uiItemAction:(GameUiItemAction)action item:(int32_t)item {
    if (![self uiCanItemAction:action item:item]) return NO;
    gp::Inventory* inventory = [self heroInventory];
    gp::DaedalusInstance* hero = [self hero];
    if (!inventory) return NO;
    switch (action) {
        case GameUiItemActionEquip: return _actions && _actions->equip(hero, *inventory, item);
        case GameUiItemActionUnequip: return _actions && _actions->unequip(hero, *inventory, item);
        case GameUiItemActionUse:
            if (self.useItem) return self.useItem(item);
            return _actions && _actions->use(hero, *inventory, item);
        case GameUiItemActionDrop: return self.dropItem ? self.dropItem(item) : NO;
    }
    return NO;
}

- (uint64_t)uiInventoryRevision {
    gp::Inventory* inventory = [self heroInventory];
    return inventory ? inventory->revision() : 0;
}

- (const gp::Document*)uiDocument {
    return _documents ? _documents->shown() : nullptr;
}

- (void)uiCloseDocument {
    if (_documents) _documents->close();
}

- (GameUiSaveInfo*)uiSaveInfo:(NSInteger)slot {
    return self.saveInfo ? self.saveInfo(slot) : nil;
}

- (void)uiLoadSlot:(NSInteger)slot {
    if (self.loadSlot) self.loadSlot(slot);
}

- (void)uiSpellKey:(NSInteger)key {
    if (self.spellKey) self.spellKey(key);
}

- (BOOL)uiEquipSpell:(int32_t)item slot:(NSInteger)slot {
    gp::Inventory* inventory = [self heroInventory];
    if (!inventory || !_actions || slot < 0) return NO;
    return _actions->equip_spell([self hero], *inventory, item, size_t(slot));
}

- (BOOL)uiSaveAllowed {
    return self.saveAllowed ? self.saveAllowed() : NO;
}

- (BOOL)uiSaveSlot:(NSInteger)slot {
    return self.saveSlot ? self.saveSlot(slot) : NO;
}

- (BOOL)uiSaveSlot:(NSInteger)slot title:(NSString*)title {
    if (self.saveTitledSlot) return self.saveTitledSlot(slot, title);
    return [self uiSaveSlot:slot];
}

- (void)uiDeleteSlot:(NSInteger)slot {
    if (self.deleteSlot) self.deleteSlot(slot);
}

- (gp::UiDialogueSession*)uiDialogue {
    return [self ensureSession];
}

- (gp::UiDialogueSession*)existingDialogue {
    return _session.get();
}

- (gp::MenuScript*)uiMenus {
    return _menus.get();
}

- (void)uiApplyMenuTexts:(gp::MenuScript*)menus {
    if (!menus || !_vm || !_vm->libraries().kmlib_menu()) return;
    menus->set_item_text("MENUITEM_VERSION", _vm->libraries().kmlib_version_name());
}

- (void)uiLeaveGame {
    if (self.leaveGame) self.leaveGame();
}

- (gp::DaedalusInstance*)focusInstance {
    if (_focusName.length == 0 || !_simulation || !_vm) return nullptr;
    const std::string wanted = gp::encode_text(_focusName.UTF8String);
    const gp::Population& population = _simulation->population();
    for (const gp::Npc& npc : population.npcs) {
        if (!npc.script_instance || npc.script_instance == [self hero]) continue;
        if (_vm->get_string(*npc.script_instance, "C_NPC.NAME", 0) == wanted) return npc.script_instance;
    }
    return nullptr;
}

- (int32_t)heroActor {
    gp::DaedalusInstance* hero = [self hero];
    return hero && _simulation ? _simulation->actor_of_instance(hero) : -1;
}

- (int32_t)containerMob {
    const int32_t actor = [self heroActor];
    return _mobs && actor >= 0 ? _mobs->open_container(uint32_t(actor)) : -1;
}

- (gp::UiInventory)containerSide:(const gp::Inventory&)inventory {
    gp::UiInventory side = gp::build_ui_inventory(*_catalog, inventory);
    const int32_t currency = gp::ui_currency_item(*_catalog);
    if (side.gold > 0 && currency >= 0) {
        side.items.insert(side.items.begin(), gp::build_ui_item(*_catalog, currency, side.gold, false));
    }
    return side;
}

- (gp::Npc*)plunderNpc {
    const NSInteger agent = _plunderAgent ? _plunderAgent() : -1;
    if (agent < 0 || !_simulation || size_t(agent) >= _simulation->agent_count()) return nullptr;
    gp::Population& population = [self population];
    if (agent != _plunderCachedAgent || _plunderCachedNpc >= population.npcs.size()) {
        _plunderCachedAgent = agent;
        _plunderCachedNpc = SIZE_MAX;
        const int32_t actor = int32_t(_simulation->agent_actor(size_t(agent)));
        for (size_t i = 0; i < population.npcs.size(); ++i) {
            const gp::DaedalusInstance* instance = population.npcs[i].script_instance;
            if (instance && i != population.hero && _simulation->actor_of_instance(instance) == actor) {
                _plunderCachedNpc = i;
                break;
            }
        }
    }
    return _plunderCachedNpc < population.npcs.size() ? &population.npcs[_plunderCachedNpc] : nullptr;
}

- (bool)plunderable:(int32_t)item from:(const gp::Npc&)npc {
    if (!_catalog || npc.inventory.free_count(*_catalog, item) <= 0) return false;
    const gp::ItemDef* def = _catalog->def(item);
    if (!def) return false;
    const int32_t armor = _catalog->constants().kat_armor;
    return armor == 0 || ((def->main_flag | def->flags) & armor) == 0;
}

- (gp::Inventory)plunderGoods:(const gp::Npc&)npc {
    gp::Inventory goods;
    for (const gp::InventoryStack& stack : npc.inventory.stacks()) {
        if (stack.count > 0 && [self plunderable:stack.item from:npc]) {
            goods.add(stack.item, npc.inventory.free_count(*_catalog, stack.item));
        }
    }
    return goods;
}

- (BOOL)uiContainerOpen {
    return [self containerMob] >= 0 || [self plunderNpc] != nullptr;
}

- (BOOL)fillUiContainer:(gp::UiInventory&)contents hero:(gp::UiInventory&)hero name:(std::string&)name {
    const int32_t mob = [self containerMob];
    gp::Inventory* bag = [self heroInventory];
    if (mob < 0) {
        gp::Npc* npc = [self plunderNpc];
        if (!npc || !bag || !_catalog) return NO;
        contents = [self containerSide:[self plunderGoods:*npc]];
        hero = [self containerSide:*bag];
        name = _vm && npc->script_instance ? _vm->get_string(*npc->script_instance, "C_NPC.NAME", 0) : npc->name;
        return YES;
    }
    if (!bag || !_catalog) return NO;
    const gp::Mob& found = _mobs->mobs()[size_t(mob)];
    contents = [self containerSide:found.contents];
    hero = [self containerSide:*bag];
    name = found.display_name;
    return YES;
}

- (int32_t)uiContainerMove:(int32_t)item count:(int32_t)count toHero:(BOOL)toHero {
    const int32_t mob = [self containerMob];
    gp::Inventory* bag = [self heroInventory];
    if (mob < 0) {
        gp::Npc* npc = [self plunderNpc];
        if (!npc || !bag || count <= 0) return 0;
        if (toHero) {
            if (![self plunderable:item from:*npc]) return 0;
            const int32_t moved = npc->inventory.remove(item, std::min(count, npc->inventory.free_count(*_catalog, item)));
            if (moved > 0) bag->add(item, moved);
            return moved;
        }
        if (!_catalog || bag->free_count(*_catalog, item) <= 0) return 0;
        const int32_t moved = bag->remove(item, std::min(count, bag->free_count(*_catalog, item)));
        if (moved > 0) npc->inventory.add(item, moved);
        return moved;
    }
    if (!bag) return 0;
    if (!toHero) {
        const int32_t free = _catalog ? bag->free_count(*_catalog, item) : 0;
        if (free <= 0) return 0;
        count = std::min(count, free);
    }
    return toHero ? _mobs->take_item(uint32_t(mob), item, count, *bag) : _mobs->put_item(uint32_t(mob), item, count, *bag);
}

- (int32_t)uiContainerTakeAll {
    const int32_t mob = [self containerMob];
    gp::Inventory* bag = [self heroInventory];
    if (mob < 0) {
        gp::Npc* npc = [self plunderNpc];
        if (!npc || !bag) return 0;
        int32_t taken = 0;
        const gp::Inventory goods = [self plunderGoods:*npc];
        for (const gp::InventoryStack& stack : goods.stacks()) {
            const int32_t moved = npc->inventory.remove(stack.item, stack.count);
            if (moved > 0) bag->add(stack.item, moved);
            taken += moved;
        }
        return taken;
    }
    return bag ? _mobs->take_contents(uint32_t(mob), *bag) : 0;
}

- (void)uiContainerLeave {
    if ([self containerMob] < 0 && [self plunderNpc]) {
        if (_closePlunder) _closePlunder();
        return;
    }
    const int32_t actor = [self heroActor];
    if (_mobs && actor >= 0) _mobs->leave(uint32_t(actor));
}

- (BOOL)openTradeWith:(NSString*)instance {
    if (!_simulation || !_vm) return NO;
    const int32_t symbol = _vm->script().index_of(instance.uppercaseString.UTF8String);
    if (symbol < 0) return NO;
    gp::Inventory* bag = [self heroInventory];
    for (const gp::Npc& npc : [self population].npcs) {
        if (!npc.script_instance || int32_t(npc.script_instance->symbol) != symbol) continue;
        gp::UiDialogueSession* session = [self ensureSession];
        gp::Inventory* stock = [self inventoryOf:npc.script_instance];
        if (!session || !bag || !stock) return NO;
        if (!session->active() && !session->start(npc.script_instance, _vm->get_string(*npc.script_instance, "C_NPC.NAME", 0))) {
            return NO;
        }
        return session->open_trade(*bag, *stock, _vm->get_string(*npc.script_instance, "C_NPC.NAME", 0));
    }
    return NO;
}

- (void)attachInteraction:(gp::Interaction*)interaction {
    if (interaction) interaction->set_item_actions(_actions.get(), [self hero]);
}

- (BOOL)startDialogueWithFocus {
    gp::DaedalusInstance* npc = [self focusInstance];
    if (!npc) return NO;
    gp::UiDialogueSession* session = [self ensureSession];
    if (!session) return NO;
    if (session->active()) return YES;
    return session->start(npc, _vm->get_string(*npc, "C_NPC.NAME", 0));
}

- (void)uiDrawWeapon {
    if (self.drawWeapon) self.drawWeapon();
}

@end
