// A multiplayer match. The host orders everyone's commands into numbered turns; every
// copy of the game plays the same turns over the same starting state. The host never
// waits for a slow guest: guests buffer turns and catch up. Checksums are compared every
// few seconds, and a copy that has drifted is sent the host's state.
#pragma once
#include <deque>
#include <map>
#include <memory>

#include "link.h"
#include "sim/ai.h"
#include "sim/world.h"

namespace fen {

constexpr uint32_t kProtocol = 2;  // 2: hills
constexpr int kTurnTicks = 2;    // 100 ms
constexpr size_t kNameMax = 12;
constexpr int kBurst = 96;       // most commands a guest can have waiting

struct Lobby {
    std::vector<std::string> people;  // in seat order; the host is first
    int computers = 0;
    int skill = 1;
    int seats() const { return int(people.size()) + computers; }
};

struct NetNote { int seat; std::string text; bool chat; };  // seat -1 = the game itself

class Session {
public:
    enum class State { Connecting, Lobby, Playing, Ended };

    static std::unique_ptr<Session> host(const std::string& name, uint16_t port, const char*& why);
    static std::unique_ptr<Session> join(const std::string& address, const std::string& name, const char*& why);
    ~Session();

    void poll();  // call every frame
    State state() const { return state_; }
    bool hosting() const { return host_; }
    const std::string& ending() const { return ending_; }  // why the state is Ended
    const Lobby& lobby() const { return lobby_; }
    int seat() const { return seat_; }
    uint16_t port() const { return listener_.port(); }
    const std::vector<std::string>& names() const { return names_; }  // per player, once playing
    bool human(int player) const { return player >= 0 && player < humans_; }

    // Host, in the lobby.
    void configure(int computers, int skill);
    bool begin(uint64_t seed);

    // Hands over the starting state, once.
    bool takeStart(std::unique_ptr<World>& w, std::vector<Ai>& ais);
    // Advances the match by one tick. False means the next turn has not arrived yet.
    bool step(std::unique_ptr<World>& w, std::vector<Ai>& ais);
    void command(Command c);
    void chat(const std::string& text);
    float rate() const;            // how fast a guest should run to stay close to the host
    double stalledFor() const { return stallSince_ > 0 ? netSeconds() - stallSince_ : 0; }
    int resyncs() const { return resyncs_; }

    std::vector<NetNote> notes;          // drained by the front end
    std::vector<const char*> refusals;   // our own commands the match turned down

private:
    struct Turn { int64_t tick = 0; std::vector<Command> cmds; std::vector<uint8_t> drops; };
    struct Guest {
        std::unique_ptr<Conn> conn;
        std::string name;
        int seat = -1;             // -1 until it has said hello
        bool wantSync = false;
        int64_t syncedAt = -1;
        double since = 0;
        int budget = kBurst;       // commands allowed now; full from the start, so early orders count
    };
    Session() = default;
    void pollHost();
    void pollGuest();
    void hear(Guest& g, const Msg& m);
    void refuse(Guest& g, const std::string& why);
    void sendLobby();
    void broadcast(uint8_t type, const std::vector<uint8_t>& body);
    void apply(const Turn& t, World& w, std::vector<Ai>& ais);
    void end(const std::string& why);
    template <class Ar> static void ioTurn(Ar& ar, Turn& t);

    State state_ = State::Connecting;
    bool host_ = false;
    std::string ending_, name_;
    Lobby lobby_;
    int seat_ = 0, humans_ = 0;
    std::vector<std::string> names_;

    Listener listener_;
    Beacon beacon_;
    std::vector<Guest> guests_;
    std::vector<Command> pending_;
    std::vector<uint8_t> drops_;
    std::map<int64_t, uint64_t> hashes_;
    double beaconAt_ = 0, pingAt_ = 0;

    Conn link_;                    // guest's connection to the host
    bool greeted_ = false;
    std::deque<Turn> turns_;
    std::vector<uint8_t> snapshot_;
    bool buffering_ = true;
    double stallSince_ = 0;
    int resyncs_ = 0;

    std::unique_ptr<World> startWorld_;
    std::vector<Ai> startAis_;
    int size_ = 0;                 // map size, for checking coordinates
};

}  // namespace fen
