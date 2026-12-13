#include <Geode/Geode.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/Button.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/OverlayManager.hpp>
#include <Geode/ui/BasedButtonSprite.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/utils/Keyboard.hpp>
#include <Geode/loader/SettingV3.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/GJGameLevel.hpp>
#include <Geode/modify/CCParticleSystemQuad.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

using namespace geode::prelude;

void edenToggleMenu();
void edenTogglePalette();

// ---------------------------------------------------------------------------
// Cheat state (with built-in safe mode)
// ---------------------------------------------------------------------------
// Safe mode is always on: if noclip or a speed change was used in a level,
// completion and progress for that level session are NOT saved/submitted.

struct EdenState {
    static inline bool noclip = false;
    static inline bool noParticles = false;
    static inline float speed = 1.f;
    static inline bool unsafe = false;

    static bool cheating() { return noclip || speed != 1.f; }

    static void notify(std::string const& text, NotificationIcon icon = NotificationIcon::Info) {
        Notification::create(text, icon, 2.5f)->show();
    }

    static void cheatChanged() {
        if (cheating() && PlayLayer::get()) unsafe = true;
    }

    static void toggleNoclip() {
        noclip = !noclip;
        cheatChanged();
        notify(noclip ? "Noclip ON - progress won't be saved this level" : "Noclip OFF",
            noclip ? NotificationIcon::Warning : NotificationIcon::Info);
    }

    static void toggleParticles() {
        noParticles = !noParticles;
        Mod::get()->setSavedValue<bool>("no-particles", noParticles);
        notify(noParticles ? "Particles hidden" : "Particles shown");
    }

    static void setSpeed(float s) {
        speed = s;
        CCDirector::sharedDirector()->getScheduler()->setTimeScale(s);
        cheatChanged();
        if (s == 1.f) notify("Speed: normal");
        else notify(fmt::format("Speed: {}x - progress won't be saved this level", s), NotificationIcon::Warning);
    }
};

// ---------------------------------------------------------------------------
// Cosmetic toggles (batch 1)
// ---------------------------------------------------------------------------

enum class Cos : size_t {
    HidePlayer, HideUI, NoTrail, NoWaveTrail, NoGhostTrail, NoDashFire, NoRobotFire,
    NoSwingFire, NoDeathEffect, NoRespawnFlash, NoShake, NoMirror, NoNewBest, Count
};

struct CosDef {
    Cos id;
    char const* key;
    char const* label;
    char const* keywords;
};

static const CosDef kCosDefs[] = {
    { Cos::HidePlayer,     "hide-player",     "Hide Player",       "invisible icon" },
    { Cos::HideUI,         "hide-ui",         "Hide UI",           "hud interface percentage bar" },
    { Cos::NoTrail,        "no-trail",        "No Trail",          "streak icon trail" },
    { Cos::NoWaveTrail,    "no-wave-trail",   "No Wave Trail",     "wave streak" },
    { Cos::NoGhostTrail,   "no-ghost-trail",  "No Ghost Trail",    "ghost afterimage" },
    { Cos::NoDashFire,     "no-dash-fire",    "No Dash Fire",      "dash orb flame" },
    { Cos::NoRobotFire,    "no-robot-fire",   "No Robot Fire",     "robot jetpack flame" },
    { Cos::NoSwingFire,    "no-swing-fire",   "No Swing Fire",     "swing copter flame" },
    { Cos::NoDeathEffect,  "no-death-effect", "No Death Effect",   "explosion die" },
    { Cos::NoRespawnFlash, "no-respawn-flash","No Respawn Flash",  "spawn effect flash" },
    { Cos::NoShake,        "no-shake",        "No Shake",          "camera shake trigger" },
    { Cos::NoMirror,       "no-mirror",       "No Mirror",         "mirror portal flip" },
    { Cos::NoNewBest,      "no-new-best",     "No New Best Popup", "new best popup record" },
};

struct Cosmetics {
    static inline std::array<bool, static_cast<size_t>(Cos::Count)> on {};

    static bool get(Cos c) { return on[static_cast<size_t>(c)]; }

    static void load() {
        for (auto const& d : kCosDefs) {
            on[static_cast<size_t>(d.id)] = Mod::get()->getSavedValue<bool>(std::string("cos-") + d.key, false);
        }
    }

    static void toggle(Cos c) {
        auto i = static_cast<size_t>(c);
        on[i] = !on[i];
        for (auto const& d : kCosDefs) {
            if (d.id == c) Mod::get()->setSavedValue<bool>(std::string("cos-") + d.key, on[i]);
        }
    }
};

// hides/shows a node while remembering what the game had it set to
struct VisState {
    static inline std::unordered_map<CCNode*, bool> saved;

    static void clear() { saved.clear(); }

    static void set(CCNode* node, bool hide) {
        if (!node) return;
        auto it = saved.find(node);
        if (hide) {
            if (it == saved.end()) saved[node] = node->isVisible();
            node->setVisible(false);
        }
        else if (it != saved.end()) {
            node->setVisible(it->second);
            saved.erase(it);
        }
    }
};

static void applyPlayerCosmetics(PlayerObject* p) {
    if (!p) return;
    VisState::set(p, Cosmetics::get(Cos::HidePlayer));
    VisState::set(p->m_regularTrail, Cosmetics::get(Cos::NoTrail));
    VisState::set(p->m_waveTrail, Cosmetics::get(Cos::NoWaveTrail));
    VisState::set(p->m_ghostTrail, Cosmetics::get(Cos::NoGhostTrail));
    VisState::set(p->m_dashFireSprite, Cosmetics::get(Cos::NoDashFire));
    VisState::set(p->m_robotFire, Cosmetics::get(Cos::NoRobotFire));
    bool swing = Cosmetics::get(Cos::NoSwingFire);
    VisState::set(p->m_swingFireTop, swing);
    VisState::set(p->m_swingFireMiddle, swing);
    VisState::set(p->m_swingFireBottom, swing);
}

static void applyCosmetics(PlayLayer* pl) {
    if (!pl) return;
    applyPlayerCosmetics(pl->m_player1);
    applyPlayerCosmetics(pl->m_player2);
    VisState::set(pl->m_uiLayer, Cosmetics::get(Cos::HideUI));
}

// ---------------------------------------------------------------------------
// FPS overlay
// ---------------------------------------------------------------------------

class FpsOverlay : public CCNode {
    CCLabelBMFont* m_label = nullptr;
    float m_accum = 0.f;
    int m_frames = 0;

    bool init() override {
        if (!CCNode::init()) return false;
        m_label = CCLabelBMFont::create("FPS", "chatFont.fnt");
        m_label->setAnchorPoint({ 0.f, 1.f });
        m_label->setScale(0.7f);
        m_label->setOpacity(200);
        this->addChild(m_label);
        this->scheduleUpdate();
        return true;
    }

    void update(float dt) override {
        m_accum += dt;
        ++m_frames;
        if (m_accum >= 0.5f) {
            auto text = fmt::format("{:.0f} FPS", static_cast<float>(m_frames) / m_accum);
            m_label->setString(text.c_str());
            m_accum = 0.f;
            m_frames = 0;
        }
        auto winSize = CCDirector::sharedDirector()->getWinSize();
        this->setPosition({ 4.f, winSize.height - 4.f });
    }

public:
    static inline FpsOverlay* s_instance = nullptr;

    static void setShown(bool on) {
        if (on && !s_instance) {
            auto node = new FpsOverlay();
            if (node->init()) {
                node->autorelease();
                s_instance = node;
                OverlayManager::get()->addChild(node, 1000);
            }
            else {
                delete node;
            }
        }
        else if (!on && s_instance) {
            s_instance->removeFromParent();
            s_instance = nullptr;
        }
    }

    static void toggle() {
        bool on = !s_instance;
        setShown(on);
        Mod::get()->setSettingValue<bool>("fps-overlay", on);
    }
};

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

struct EdenCommand {
    std::string name;
    std::string group;
    std::string keywords;
    std::function<void()> run;
};

static void goToScene(CCScene* scene) {
    CCDirector::sharedDirector()->replaceScene(CCTransitionFade::create(0.4f, scene));
}

static std::vector<EdenCommand> buildCommands() {
    std::vector<EdenCommand> cmds;

    auto pl = PlayLayer::get();
    if (pl) {
        cmds.push_back({ "Restart level", "Level", "reset retry respawn", [] {
            if (auto p = PlayLayer::get()) p->resetLevel();
        } });
        cmds.push_back({ "Pause", "Level", "menu stop", [] {
            if (auto p = PlayLayer::get()) p->pauseGame(false);
        } });
        cmds.push_back({ "Toggle practice mode", "Level", "practice checkpoint", [] {
            if (auto p = PlayLayer::get()) p->togglePracticeMode(!p->m_isPracticeMode);
        } });
        cmds.push_back({ "Exit level", "Level", "quit leave back", [] {
            if (auto p = PlayLayer::get()) p->onQuit();
        } });
    }
    else {
        cmds.push_back({ "Open Garage", "Go to", "icons customize gamemode", [] {
            goToScene(GJGarageLayer::scene());
        } });
        cmds.push_back({ "Open Creator", "Go to", "create levels search browse", [] {
            goToScene(CreatorLayer::scene());
        } });
    }

    cmds.push_back({ std::string("Noclip: ") + (EdenState::noclip ? "ON" : "OFF"), "Cheat", "noclip no clip invincible godmode", [] {
        EdenState::toggleNoclip();
    } });
    cmds.push_back({ std::string("No particles: ") + (EdenState::noParticles ? "ON" : "OFF"), "Visual", "particles hide effects performance", [] {
        EdenState::toggleParticles();
    } });
    cmds.push_back({ "Speed 0.5x", "Cheat", "speedhack slow slowmo", [] { EdenState::setSpeed(0.5f); } });
    cmds.push_back({ "Speed 1x (normal)", "Cheat", "speedhack reset normal", [] { EdenState::setSpeed(1.f); } });
    cmds.push_back({ "Speed 2x", "Cheat", "speedhack fast", [] { EdenState::setSpeed(2.f); } });

    for (auto const& d : kCosDefs) {
        Cos id = d.id;
        cmds.push_back({ std::string(d.label) + ": " + (Cosmetics::get(id) ? "ON" : "OFF"), "Cosmetic", d.keywords, [id] {
            Cosmetics::toggle(id);
        } });
    }

    cmds.push_back({ "Open Eden menu", "Eden", "panels windows hacks menu", [] {
        edenToggleMenu();
    } });
    cmds.push_back({ "Toggle FPS overlay", "Eden", "fps counter framerate stats", [] {
        FpsOverlay::toggle();
    } });
    cmds.push_back({ "Eden settings", "Eden", "options config", [] {
        openSettingsPopup(Mod::get());
    } });
    cmds.push_back({ "Geode mods list", "Geode", "mods manage installed", [] {
        openModsList();
    } });

    return cmds;
}

static std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

// -1 = no match, higher = better match
static int fuzzyScore(std::string const& query, std::string const& text) {
    if (query.empty()) return 0;
    auto q = toLower(query);
    auto t = toLower(text);
    if (auto pos = t.find(q); pos != std::string::npos) {
        return 1000 - static_cast<int>(pos) * 10 - static_cast<int>(t.size() - q.size());
    }
    size_t qi = 0;
    int score = 0;
    int streak = 0;
    for (size_t i = 0; i < t.size() && qi < q.size(); ++i) {
        if (t[i] == q[qi]) {
            ++qi;
            ++streak;
            score += 10 * streak;
        }
        else {
            streak = 0;
        }
    }
    return qi == q.size() ? score : -1;
}

// ---------------------------------------------------------------------------
// Palette popup
// ---------------------------------------------------------------------------

class EdenPalette : public Popup {
protected:
    static constexpr float WIDTH = 320.f;
    static constexpr float HEIGHT = 290.f;
    static constexpr float ROW_W = 284.f;
    static constexpr float ROW_H = 22.f;
    static constexpr size_t MAX_ROWS = 8;

    TextInput* m_input = nullptr;
    CCNode* m_results = nullptr;
    std::vector<EdenCommand> m_all;
    std::vector<EdenCommand> m_matches;
    size_t m_selected = 0;
    size_t m_offset = 0;
    std::string m_query;
    ListenerHandle m_keyHandle;

    bool initPalette() {
        if (!Popup::init(WIDTH, HEIGHT)) return false;
        this->setTitle("Eden");

        m_all = buildCommands();

        m_input = TextInput::create(ROW_W, "Type a command...", "bigFont.fnt");
        m_input->setCallback([this](std::string const& value) {
            m_query = value;
            this->applyFilter();
        });
        m_input->setEnterCallback([this](std::string const&) {
            this->runSelected();
        });
        m_mainLayer->addChildAtPosition(m_input, Anchor::BottomLeft, { WIDTH / 2.f, HEIGHT - 55.f });

        m_results = CCNode::create();
        m_mainLayer->addChildAtPosition(m_results, Anchor::BottomLeft, { 0.f, 0.f });

        auto hint = CCLabelBMFont::create("Up/Down: select    Enter: run    Esc: close", "chatFont.fnt");
        hint->setScale(0.55f);
        hint->setOpacity(150);
        m_mainLayer->addChildAtPosition(hint, Anchor::BottomLeft, { WIDTH / 2.f, 9.f });

        m_keyHandle = KeyboardInputEvent().listen([this](KeyboardInputData& data) -> ListenerResult {
            if (data.action == KeyboardInputData::Action::Release) return ListenerResult::Propagate;
            if (data.key == cocos2d::KEY_Down) {
                if (!m_matches.empty()) {
                    m_selected = (m_selected + 1) % m_matches.size();
                    this->render();
                }
                return ListenerResult::Stop;
            }
            if (data.key == cocos2d::KEY_Up) {
                if (!m_matches.empty()) {
                    m_selected = (m_selected + m_matches.size() - 1) % m_matches.size();
                    this->render();
                }
                return ListenerResult::Stop;
            }
            return ListenerResult::Propagate;
        });

        this->applyFilter();
        return true;
    }

    void applyFilter() {
        std::vector<std::pair<int, size_t>> ranked;
        for (size_t i = 0; i < m_all.size(); ++i) {
            auto const& c = m_all[i];
            int s = std::max(fuzzyScore(m_query, c.name), fuzzyScore(m_query, c.keywords) - 50);
            if (s >= 0) ranked.emplace_back(s, i);
        }
        std::stable_sort(ranked.begin(), ranked.end(), [](auto const& a, auto const& b) {
            return a.first > b.first;
        });

        m_matches.clear();
        for (auto const& entry : ranked) {
            m_matches.push_back(m_all[entry.second]);
        }
        m_selected = 0;
        m_offset = 0;
        this->render();
    }

    void render() {
        if (m_selected >= m_matches.size()) m_selected = 0;
        if (m_selected < m_offset) m_offset = m_selected;
        if (m_selected >= m_offset + MAX_ROWS) m_offset = m_selected + 1 - MAX_ROWS;

        m_results->removeAllChildren();

        if (m_matches.empty()) {
            auto none = CCLabelBMFont::create("No matching commands", "chatFont.fnt");
            none->setScale(0.8f);
            none->setOpacity(160);
            none->setPosition({ WIDTH / 2.f, HEIGHT - 100.f });
            m_results->addChild(none);
            return;
        }

        size_t end = std::min(m_matches.size(), m_offset + MAX_ROWS);
        for (size_t i = m_offset; i < end; ++i) {
            bool selected = (i == m_selected);
            size_t slot = i - m_offset;

            auto row = CCNode::create();
            row->setContentSize({ ROW_W, ROW_H });
            row->setAnchorPoint({ 0.5f, 0.5f });

            auto bg = CCScale9Sprite::create("square02b_001.png", { 0.f, 0.f, 80.f, 80.f });
            bg->setContentSize({ ROW_W, ROW_H });
            bg->setPosition({ ROW_W / 2.f, ROW_H / 2.f });
            bg->setColor(selected ? ccColor3B { 90, 200, 255 } : ccColor3B { 0, 0, 0 });
            bg->setOpacity(selected ? 210 : 100);
            row->addChild(bg);

            auto name = CCLabelBMFont::create(m_matches[i].name.c_str(), "bigFont.fnt");
            name->setAnchorPoint({ 0.f, 0.5f });
            name->setScale(0.4f);
            name->setPosition({ 10.f, ROW_H / 2.f });
            row->addChild(name);

            auto group = CCLabelBMFont::create(m_matches[i].group.c_str(), "chatFont.fnt");
            group->setAnchorPoint({ 1.f, 0.5f });
            group->setScale(0.6f);
            group->setOpacity(selected ? 230 : 140);
            group->setPosition({ ROW_W - 10.f, ROW_H / 2.f });
            row->addChild(group);

            size_t index = i;
            auto btn = Button::createWithNode(row, [this, index](Button*) {
                m_selected = index;
                this->runSelected();
            });
            btn->setPosition({ WIDTH / 2.f, HEIGHT - 85.f - static_cast<float>(slot) * (ROW_H + 3.f) });
            m_results->addChild(btn);
        }
    }

    void runSelected() {
        if (m_matches.empty() || m_selected >= m_matches.size()) return;
        auto fn = m_matches[m_selected].run;
        this->onClose(nullptr);
        if (fn) fn();
    }

    ~EdenPalette() {
        if (s_open == this) s_open = nullptr;
    }

public:
    static inline EdenPalette* s_open = nullptr;

    void show() override {
        Popup::show();
        if (m_input) m_input->focus();
    }

    static void toggle() {
        if (s_open) {
            s_open->onClose(nullptr);
            s_open = nullptr;
            return;
        }
        auto ret = new EdenPalette();
        if (ret->initPalette()) {
            ret->autorelease();
            s_open = ret;
            ret->show();
        }
        else {
            delete ret;
        }
    }
};

// ---------------------------------------------------------------------------
// Eden panel menu (draggable, collapsible panels)
// ---------------------------------------------------------------------------

struct MenuRow {
    std::string label;
    std::function<bool()> isOn;   // empty = plain action row
    std::function<void()> onClick;
    bool closesMenu = false;
};

struct MenuPanel {
    std::string id;
    std::string title;
    std::vector<MenuRow> rows;
};

static std::vector<MenuPanel> buildPanels() {
    std::vector<MenuPanel> panels;

    MenuPanel player { "player", "Player", {} };
    player.rows.push_back({ "Noclip", [] { return EdenState::noclip; }, [] { EdenState::toggleNoclip(); }, false });
    player.rows.push_back({ "Speed 0.5x", [] { return EdenState::speed == 0.5f; }, [] { EdenState::setSpeed(0.5f); }, false });
    player.rows.push_back({ "Speed 1x", [] { return EdenState::speed == 1.f; }, [] { EdenState::setSpeed(1.f); }, false });
    player.rows.push_back({ "Speed 2x", [] { return EdenState::speed == 2.f; }, [] { EdenState::setSpeed(2.f); }, false });
    panels.push_back(std::move(player));

    MenuPanel cosmetic { "cosmetic", "Cosmetic", {} };
    for (auto const& d : kCosDefs) {
        Cos id = d.id;
        cosmetic.rows.push_back({ d.label, [id] { return Cosmetics::get(id); }, [id] { Cosmetics::toggle(id); }, false });
    }
    panels.push_back(std::move(cosmetic));

    MenuPanel visual { "visual", "Visual", {} };
    visual.rows.push_back({ "No Particles", [] { return EdenState::noParticles; }, [] { EdenState::toggleParticles(); }, false });
    visual.rows.push_back({ "FPS Counter", [] { return FpsOverlay::s_instance != nullptr; }, [] { FpsOverlay::toggle(); }, false });
    panels.push_back(std::move(visual));

    MenuPanel level { "level", "Level", {} };
    level.rows.push_back({ "Restart Level", {}, [] { if (auto p = PlayLayer::get()) p->resetLevel(); }, true });
    level.rows.push_back({ "Pause", {}, [] { if (auto p = PlayLayer::get()) p->pauseGame(false); }, true });
    level.rows.push_back({ "Practice Mode",
        [] { auto p = PlayLayer::get(); return p && p->m_isPracticeMode; },
        [] { if (auto p = PlayLayer::get()) p->togglePracticeMode(!p->m_isPracticeMode); }, false });
    level.rows.push_back({ "Exit Level", {}, [] { if (auto p = PlayLayer::get()) p->onQuit(); }, true });
    panels.push_back(std::move(level));

    MenuPanel nav { "goto", "Go To", {} };
    nav.rows.push_back({ "Garage", {}, [] { if (!PlayLayer::get()) goToScene(GJGarageLayer::scene()); }, true });
    nav.rows.push_back({ "Creator", {}, [] { if (!PlayLayer::get()) goToScene(CreatorLayer::scene()); }, true });
    nav.rows.push_back({ "Geode Mods", {}, [] { openModsList(); }, true });
    panels.push_back(std::move(nav));

    MenuPanel eden { "eden", "Eden", {} };
    eden.rows.push_back({ "Command Palette", {}, [] { edenTogglePalette(); }, true });
    eden.rows.push_back({ "Settings", {}, [] { openSettingsPopup(Mod::get()); }, true });
    eden.rows.push_back({ "Close Menu", {}, [] {}, true });
    panels.push_back(std::move(eden));

    return panels;
}

class EdenMenu : public CCLayer {
protected:
    static constexpr float PANEL_W = 108.f;
    static constexpr float HEADER_H = 18.f;
    static constexpr float ROW_H = 15.f;
    static constexpr float GAP = 6.f;

    CCNode* m_root = nullptr;
    std::vector<MenuPanel> m_panels;
    std::vector<CCPoint> m_topLeft;
    std::vector<bool> m_collapsed;
    std::vector<CCNode*> m_nodes;

    int m_dragPanel = -1;
    CCPoint m_dragOffset { 0.f, 0.f };
    int m_pressPanel = -1;
    int m_pressRow = -1;
    CCPoint m_pressStart { 0.f, 0.f };
    bool m_moved = false;
    bool m_closing = false;
    ListenerHandle m_keyHandle;

    static ccColor3B accent() { return { 64, 214, 160 }; }

    float panelHeight(size_t i) const {
        return HEADER_H + (m_collapsed[i] ? 0.f : static_cast<float>(m_panels[i].rows.size()) * ROW_H);
    }

    bool init() override {
        if (!CCLayer::init()) return false;
        this->setTouchEnabled(true);

        auto dim = CCLayerColor::create({ 0, 0, 0, 110 });
        this->addChild(dim);

        m_root = CCNode::create();
        float scale = static_cast<float>(Mod::get()->getSettingValue<double>("menu-scale"));
        if (scale < 0.4f) scale = 0.4f;
        m_root->setScale(scale);
        this->addChild(m_root);

        m_panels = buildPanels();

        auto winSize = CCDirector::sharedDirector()->getWinSize();
        float visibleW = winSize.width / scale;
        float visibleH = winSize.height / scale;

        for (size_t i = 0; i < m_panels.size(); ++i) {
            m_collapsed.push_back(Mod::get()->getSavedValue<bool>("menu-" + m_panels[i].id + "-collapsed", false));
        }

        // default layout: left to right, wrapping to a new row when the screen is full
        float margin = 10.f;
        float cursorX = margin;
        float rowTop = visibleH - 14.f;
        float rowMaxH = 0.f;
        for (size_t i = 0; i < m_panels.size(); ++i) {
            std::string key = "menu-" + m_panels[i].id;
            if (cursorX + PANEL_W > visibleW - margin && cursorX > margin) {
                cursorX = margin;
                rowTop -= rowMaxH + GAP;
                rowMaxH = 0.f;
            }
            float defX = cursorX;
            float defY = rowTop;
            cursorX += PANEL_W + GAP;
            rowMaxH = std::max(rowMaxH, this->panelHeight(i));

            float x = Mod::get()->getSavedValue<float>(key + "-x", -9999.f);
            float y = Mod::get()->getSavedValue<float>(key + "-y", -9999.f);
            if (x < -9000.f || y < -9000.f) { x = defX; y = defY; }
            m_topLeft.push_back(CCPoint(x, y));
        }

        m_keyHandle = KeyboardInputEvent().listen([this](KeyboardInputData& data) -> ListenerResult {
            if (data.action == KeyboardInputData::Action::Press && data.key == cocos2d::KEY_Escape) {
                this->requestClose();
                return ListenerResult::Stop;
            }
            return ListenerResult::Propagate;
        });

        this->rebuild();
        return true;
    }

    void registerWithTouchDispatcher() override {
        CCDirector::sharedDirector()->getTouchDispatcher()->addTargetedDelegate(this, -600, true);
    }

    void rebuild() {
        m_root->removeAllChildren();
        m_nodes.clear();

        for (size_t i = 0; i < m_panels.size(); ++i) {
            auto const& panel = m_panels[i];
            float h = this->panelHeight(i);

            auto node = CCNode::create();
            node->setPosition({ m_topLeft[i].x, m_topLeft[i].y - h });

            auto header = CCLayerColor::create({ accent().r, accent().g, accent().b, 255 }, PANEL_W, HEADER_H);
            header->setPosition({ 0.f, h - HEADER_H });
            node->addChild(header);

            auto title = CCLabelBMFont::create(panel.title.c_str(), "bigFont.fnt");
            title->setScale(0.36f);
            title->setPosition({ PANEL_W / 2.f, h - HEADER_H / 2.f });
            node->addChild(title);

            auto sign = CCLabelBMFont::create(m_collapsed[i] ? "+" : "-", "bigFont.fnt");
            sign->setScale(0.4f);
            sign->setPosition({ 9.f, h - HEADER_H / 2.f });
            node->addChild(sign);

            if (!m_collapsed[i]) {
                for (size_t r = 0; r < panel.rows.size(); ++r) {
                    auto const& row = panel.rows[r];
                    bool on = row.isOn ? row.isOn() : false;
                    float y = h - HEADER_H - static_cast<float>(r + 1) * ROW_H;

                    GLubyte shade = (r % 2 == 0) ? 34 : 40;
                    auto bg = CCLayerColor::create({ shade, shade, static_cast<GLubyte>(shade + 4), 238 }, PANEL_W, ROW_H - 1.f);
                    bg->setPosition({ 0.f, y + 1.f });
                    node->addChild(bg);

                    auto label = CCLabelBMFont::create(row.label.c_str(), "chatFont.fnt");
                    label->setAnchorPoint({ 0.f, 0.5f });
                    label->setScale(0.72f);
                    label->setColor(on ? accent() : ccColor3B { 225, 225, 225 });
                    label->setPosition({ 7.f, y + ROW_H / 2.f });
                    node->addChild(label);

                    if (on) {
                        auto bar = CCLayerColor::create({ accent().r, accent().g, accent().b, 255 }, 3.f, ROW_H - 1.f);
                        bar->setPosition({ PANEL_W - 3.f, y + 1.f });
                        node->addChild(bar);
                    }
                }
            }

            m_root->addChild(node);
            m_nodes.push_back(node);
        }
    }

    void savePanel(size_t i) {
        std::string key = "menu-" + m_panels[i].id;
        Mod::get()->setSavedValue<float>(key + "-x", m_topLeft[i].x);
        Mod::get()->setSavedValue<float>(key + "-y", m_topLeft[i].y);
        Mod::get()->setSavedValue<bool>(key + "-collapsed", m_collapsed[i]);
    }

    // ---- touches ----

    bool ccTouchBegan(CCTouch* touch, CCEvent*) override {
        if (m_closing) return true;
        auto p = m_root->convertToNodeSpace(touch->getLocation());
        m_pressPanel = -1;
        m_pressRow = -1;
        m_dragPanel = -1;
        m_moved = false;
        m_pressStart = p;

        for (int i = static_cast<int>(m_panels.size()) - 1; i >= 0; --i) {
            float h = this->panelHeight(i);
            float left = m_topLeft[i].x;
            float top = m_topLeft[i].y;
            float bottom = top - h;
            if (p.x < left || p.x > left + PANEL_W || p.y < bottom || p.y > top) continue;

            if (p.y >= top - HEADER_H) {
                if (p.x < left + 18.f) {
                    m_collapsed[i] = !m_collapsed[i];
                    this->savePanel(i);
                    this->rebuild();
                }
                else {
                    m_dragPanel = i;
                    m_dragOffset = CCPoint(p.x - left, p.y - top);
                }
            }
            else {
                m_pressPanel = i;
                m_pressRow = static_cast<int>((top - HEADER_H - p.y) / ROW_H);
            }
            return true;
        }
        return true; // swallow everything while the menu is open
    }

    void ccTouchMoved(CCTouch* touch, CCEvent*) override {
        if (m_closing) return;
        auto p = m_root->convertToNodeSpace(touch->getLocation());
        if (std::hypot(p.x - m_pressStart.x, p.y - m_pressStart.y) > 5.f) m_moved = true;

        if (m_dragPanel >= 0 && m_moved) {
            m_topLeft[m_dragPanel] = CCPoint(p.x - m_dragOffset.x, p.y - m_dragOffset.y);
            float h = this->panelHeight(m_dragPanel);
            m_nodes[m_dragPanel]->setPosition({ m_topLeft[m_dragPanel].x, m_topLeft[m_dragPanel].y - h });
        }
    }

    void ccTouchEnded(CCTouch*, CCEvent*) override {
        if (m_closing) return;

        if (m_dragPanel >= 0) {
            this->savePanel(m_dragPanel);
            m_dragPanel = -1;
            return;
        }

        if (m_pressPanel >= 0 && !m_moved) {
            auto const& rows = m_panels[m_pressPanel].rows;
            if (m_pressRow >= 0 && m_pressRow < static_cast<int>(rows.size())) {
                auto fn = rows[m_pressRow].onClick;
                bool closes = rows[m_pressRow].closesMenu;
                m_pressPanel = -1;
                m_pressRow = -1;
                if (closes) this->requestClose();
                if (fn) fn();
                if (!closes) this->rebuild();
                return;
            }
        }
        m_pressPanel = -1;
        m_pressRow = -1;
    }

    void ccTouchCancelled(CCTouch*, CCEvent*) override {
        m_dragPanel = -1;
        m_pressPanel = -1;
        m_pressRow = -1;
    }

    void doClose(float) {
        this->removeFromParent();
    }

    ~EdenMenu() {
        if (s_open == this) s_open = nullptr;
    }

public:
    static inline EdenMenu* s_open = nullptr;

    void requestClose() {
        if (m_closing) return;
        m_closing = true;
        this->scheduleOnce(schedule_selector(EdenMenu::doClose), 0.f);
    }

    static void toggle() {
        if (s_open) {
            s_open->requestClose();
            return;
        }
        auto ret = new EdenMenu();
        if (ret->init()) {
            ret->autorelease();
            s_open = ret;
            OverlayManager::get()->addChild(ret, 1500);
        }
        else {
            delete ret;
        }
    }
};

void edenToggleMenu() { EdenMenu::toggle(); }
void edenTogglePalette() { EdenPalette::toggle(); }

$on_game(Loaded) {
    EdenState::noParticles = Mod::get()->getSavedValue<bool>("no-particles", false);
    Cosmetics::load();
    if (Mod::get()->getSettingValue<bool>("fps-overlay")) {
        FpsOverlay::setShown(true);
    }
    listenForKeybindSettingPresses("menu-keybind", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat) EdenMenu::toggle();
    });
    listenForKeybindSettingPresses("palette-keybind", [](Keybind const&, bool down, bool repeat, double) {
        if (down && !repeat) EdenPalette::toggle();
    });
}

// ---------------------------------------------------------------------------
// Main menu button - round green style, custom Eden icon
// ---------------------------------------------------------------------------

class $modify(EdenMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        if (!Mod::get()->getSettingValue<bool>("menu-button")) return true;

        auto spr = CircleButtonSprite::createWithSprite("eden-icon.png"_spr, 1.f, CircleBaseColor::Green, CircleBaseSize::MediumAlt);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(EdenMenuLayer::onEden));
        btn->setID("eden-button"_spr);

        if (auto bottomMenu = this->getChildByID("bottom-menu")) {
            bottomMenu->addChild(btn);
            bottomMenu->updateLayout();
        }
        else {
            auto menu = CCMenu::create();
            menu->setPosition({ 0.f, 0.f });
            btn->setPosition({ 45.f, 45.f });
            menu->addChild(btn);
            this->addChild(menu, 100);
        }
        return true;
    }

    void onEden(CCObject*) {
        if (Mod::get()->getSettingValue<std::string>("button-action") == "Command palette") {
            edenTogglePalette();
        }
        else {
            edenToggleMenu();
        }
    }
};

// ---------------------------------------------------------------------------
// Cheat hooks
// ---------------------------------------------------------------------------

class $modify(EdenPlayLayer, PlayLayer) {
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        // every level session starts clean; if a cheat is already on, it is unsafe from the start
        EdenState::unsafe = EdenState::cheating();
        VisState::clear();
        return PlayLayer::init(level, dontCreateObjects);
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        applyCosmetics(this);
    }

    void showNewBest(bool newReward, int orbs, int diamonds, bool demonKey, bool noRetry, bool noTitle) {
        if (Cosmetics::get(Cos::NoNewBest)) return;
        PlayLayer::showNewBest(newReward, orbs, diamonds, demonKey, noRetry, noTitle);
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        if (EdenState::noclip && object != m_anticheatSpike) {
            EdenState::unsafe = true;
            return;
        }
        PlayLayer::destroyPlayer(player, object);
    }

    void levelComplete() {
        if (EdenState::unsafe || EdenState::cheating()) {
            EdenState::notify("Cheats were used - completion not saved", NotificationIcon::Warning);
            this->resetLevel();
            return;
        }
        PlayLayer::levelComplete();
    }
};

class $modify(EdenGameLevel, GJGameLevel) {
    void savePercentage(int percent, bool isPracticeMode, int clicks, int attempts, bool isChkValid) {
        if (EdenState::unsafe) return;
        GJGameLevel::savePercentage(percent, isPracticeMode, clicks, attempts, isChkValid);
    }
};

class $modify(EdenParticles, CCParticleSystemQuad) {
    void draw() {
        if (EdenState::noParticles) return;
        CCParticleSystemQuad::draw();
    }
};

class $modify(EdenPlayerObject, PlayerObject) {
    void playDeathEffect() {
        if (Cosmetics::get(Cos::NoDeathEffect)) return;
        PlayerObject::playDeathEffect();
    }

    void playSpawnEffect() {
        if (Cosmetics::get(Cos::NoRespawnFlash)) return;
        PlayerObject::playSpawnEffect();
    }
};

class $modify(EdenBaseGameLayer, GJBaseGameLayer) {
    void shakeCamera(float duration, float strength, float interval) {
        if (Cosmetics::get(Cos::NoShake)) return;
        GJBaseGameLayer::shakeCamera(duration, strength, interval);
    }

    void toggleFlipped(bool flip, bool noEffects) {
        if (flip && Cosmetics::get(Cos::NoMirror)) return;
        GJBaseGameLayer::toggleFlipped(flip, noEffects);
    }
};
