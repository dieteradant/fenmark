// The playable front end: camera, input, world drawing and HUD around a World.
#pragma once
#include <functional>
#include <memory>

#include "art.h"
#include "audio.h"
#include "canvas.h"
#include "saves.h"
#include "net/session.h"
#include "sim/ai.h"
#include "sim/mission.h"
#include "sim/world.h"

namespace fen {

enum class Screen { Menu, Playing, Over };
enum class Mode { Normal, Place, AttackMove };
enum class Sheet { None, Save, Load };
enum class Page { Main, Campaign, Online, Room };  // of the menu
enum class Field { None, Name, Address, Chat };  // what the keyboard is typing into

struct Button {
    Box box;
    char key = 0;
    std::string title, detail;
    Cost cost{};
    const char* blocked = nullptr;  // reason it cannot be used
    bool active = false;
    int icon = 0;                   // 0 none, 1 kind, 2 tech, 3 barter, 4 glyph
    int arg = 0;
    std::function<void()> run;
};

struct Fx { int type; P at; Vec2 pos; float t, life; Kind kind; int player; float seed; };
struct Notice { std::string text; float t; Color color; Vec2 pos; bool hasPos; };

class Game {
public:
    Game(Canvas& c, Audio& a) : c_(c), audio_(a) {}
    void start(int rivals, Skill skill, uint64_t seed);
    void startChapter(int chapter, Skill skill);
    void toMenu();
    void resize(float w, float h) { w_ = w; h_ = h; }
    void event(const SDL_Event& e);
    void update(float dt);
    void draw();
    bool wantsQuit() const { return quit_; }

    void useSaves(const std::string& dir);
    const Mission* mission() const { return mission_.get(); }
    void usePort(uint16_t p) { port_ = p; }
    void useName(const std::string& n) { if (!n.empty()) name_ = cleanText(n, kNameMax); }
    void hostOnline();
    void joinOnline(const std::string& address);
    bool typing() const { return focus_ != Field::None; }
    int me() const { return me_; }
    size_t foundCount() const { return found_.size(); }
    Session* net() { return net_.get(); }
    bool save(const std::string& slot);
    bool load(const std::string& slot);
    void autosave();  // does nothing unless a live match is in progress

    // Test hooks used by --script.
    void fastForward(int ticks);
    World* world() { return world_.get(); }
    P screenOf(Vec2 t) const { return toScreen(t.x, t.y); }
    Vec2 tileAt(P p) const { return toTile(p); }
    const std::vector<EntityId>& selection() const { return sel_; }
    void centerOn(Vec2 p) { cam_ = p; clampCam(); }
    void reveal(bool on) { reveal_ = on; }
    void setZoom(float z) { zoom_ = z; }
    void printAt(int64_t tick) { printAt_ = tick; }

private:
    // --- view
    P toScreen(float x, float y, float z = 0) const;   // a point standing on the ground there
    P flatScreen(float x, float y, float z = 0) const; // the same as if there were no hills
    Vec2 flatTile(P s) const;
    float lift(Vec2 at) const { return world_->height(at) * kRise; }
    // Under half a tile a level, so no slope ever hides ground behind it and every point on
    // the screen shows exactly one place.
    static constexpr float kRise = 0.46f;
    void shadeHills();
    Vec2 toTile(P s) const;
    void clampCam();
    Box worldArea() const { return {0, kTop, w_, h_ - kTop - kBottom}; }
    bool overHud(P p) const;
    float lightAt(int x, int y) const;
    float lightCorner(int x, int y) const;
    Vec2 lerped(const Entity& e) const;
    int eraOf(int p) const { return world_->player(p).era(); }

    void drawWorld();
    void drawGround(int x0, int y0, int x1, int y1);
    void drawObjects(int x0, int y0, int x1, int y1);
    void drawShots();
    void drawFx();
    void drawGhost();
    void drawHealth(const Entity& e, P top, float width);

    // --- hud.cpp
    void drawHud();
    void drawTopBar();
    void drawMinimap();
    void drawSelection();
    void drawCard();
    void drawTooltip();
    void drawNotices();
    void drawGuide();
    void drawGoals();
    void drawMarkers();
    void drawBriefing();
    void drawCampaign(float x, float y, float w);
    void drawMenu();
    void drawOnline(float x, float y, float w);
    void drawRoom(float x, float y, float w);
    void textField(Box b, Field f, const std::string& text, const char* hint);
    void drawPeople();
    void drawOver();
    void drawHelp();
    void drawSheet();
    void openSheet(Sheet s);
    void resetView();
    // Saves hold one player's match against computers, seen from the first seat.
    bool saveable() const { return world_ && screen_ == Screen::Playing && saves_.enabled() && !net_ && me_ == 0; }

    // --- campaign.cpp
    void openCampaign();
    void advance();                // one tick of a match on this computer
    void readProgress();
    void chapterEnded();
    bool chapterOpen(int i) const { return i == 0 || allOpen_ || best_[size_t(i - 1)] >= 0; }
    bool matchOver() const { return mission_ ? mission_->outcome() != 0 : world_->winner() >= 0 || !world_->player(me_).alive; }
    bool matchWon() const { return mission_ ? mission_->outcome() > 0 : world_->winner() == me_; }

    // --- online.cpp
    void updateNet();
    void beginNet();
    void orphaned();               // the host went away mid-match
    void openOnline();
    void leaveNet();
    void backdrop();
    void typeKey(SDL_Keycode k, SDL_Keymod mod);
    void typeText(const char* s);
    std::string& fieldText();
    void remember() const;
    std::string holdName(int p) const;
    void panel(Box b);
    void costLine(const Cost& c, float x, float y, bool check);
    bool menuButton(Box b, const std::string& label, bool on, char key = 0);
    void buildCard();
    P miniPoint(Vec2 t) const;
    Vec2 miniTile(P p) const;
    bool overMini(P p) const;

    // --- input
    void leftDown(P p, bool shift);
    void leftUp(P p, bool shift);
    void rightClick(P p);
    void keyDown(SDL_Keycode k, SDL_Keymod mod);
    void finishPlacement(P p, bool shift);
    EntityId pick(P p) const;
    int pickResource(P p) const;
    bool commandable() const;       // our own units or buildings are selected
    std::vector<EntityId> workersIn() const;
    bool hasUnits() const;
    void select(std::vector<EntityId> ids, bool add);
    void selectSameKind(EntityId id);
    void pruneSelection();
    void say(const std::string& s, Color c, Vec2 at = {}, bool hasAt = false);
    bool order(Command c, bool quietOk = false);
    void nextIdle();
    void selectAll(Kind k, bool jump);
    void drainEvents();
    float hear(Vec2 p, float& pan) const;
    void playAt(Sfx s, Vec2 p, float vol);
    void cancelMode() { mode_ = Mode::Normal; wallDrag_ = false; }

    static constexpr float kTop = 40, kBottom = 176;

    Canvas& c_;
    Audio& audio_;
    std::unique_ptr<World> world_;
    std::vector<Ai> ais_;
    std::unique_ptr<Mission> mission_;  // the campaign chapter being played, if any
    bool briefing_ = false;             // reading about it; the match waits
    std::array<int, Mission::kChapters> best_ = {-1, -1, -1, -1, -1, -1};  // hardest skill each chapter was won at
    bool allOpen_ = false;
    int menuChapter_ = 0;
    Screen screen_ = Screen::Menu;
    Mode mode_ = Mode::Normal;
    Kind placing_ = Kind::Cottage;
    bool wallDrag_ = false;
    Vec2 wallFrom_;
    float w_ = 1280, h_ = 800;
    Vec2 cam_;
    float zoom_ = 1.25f;
    float acc_ = 0, alpha_ = 0, time_ = 0;
    int speed_ = 1;
    bool paused_ = false, reveal_ = false, quit_ = false, help_ = false, guide_ = true;
    P mouse_{640, 400}, dragFrom_, panFrom_;
    bool dragging_ = false, leftHeld_ = false, panning_ = false, miniHeld_ = false, focused_ = true, mouseIn_ = false;
    bool up_ = false, down_ = false, left_ = false, right_ = false;
    std::vector<EntityId> sel_;
    std::array<std::vector<EntityId>, 10> groups_;
    int lastGroup_ = -1;
    float lastGroupAt_ = -9, lastClickAt_ = -9;
    EntityId lastClicked_ = 0;
    size_t idleAt_ = 0;
    std::vector<Button> card_;
    std::vector<Button> misc_;     // queue items, top bar and menu buttons
    int hover_ = -1;
    std::vector<Fx> fx_;
    std::vector<Notice> notices_;
    Vec2 lastAlert_;
    bool hasAlert_ = false;
    std::vector<Color> tint_;      // per-tile ground colour
    std::vector<float> shade_;     // light on each corner of the ground
    std::array<bool, 7> steps_{};  // first-steps checklist
    int me_ = 0;
    int menuRivals_ = 1;
    int menuSkill_ = 1;
    uint64_t seed_ = 1;
    Saves saves_;
    Sheet sheet_ = Sheet::None;
    std::vector<SaveSlot> slots_;
    std::string confirm_;          // slot waiting for a second click to overwrite
    float quickLoadAt_ = -9;
    int64_t lastAuto_ = 0;

    std::unique_ptr<Session> net_;
    Beacon finder_;
    std::vector<Found> found_;
    std::vector<std::string> addresses_, names_;  // names_ is empty outside online matches
    Page page_ = Page::Main;
    Field focus_ = Field::None;
    std::string name_ = "Player", address_, chat_, netError_, profile_;
    uint16_t port_ = kMatchPort;
    int64_t printAt_ = -1;
};

}  // namespace fen
