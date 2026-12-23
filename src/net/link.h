// Non-blocking TCP messages, plus UDP beacons for finding matches on the local network.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace fen {

constexpr uint16_t kMatchPort = 47623;   // TCP
constexpr uint16_t kBeaconPort = 47624;  // UDP

double netSeconds();
// Printable ASCII only, trimmed to a length. Everything received goes through this.
std::string cleanText(const std::string& s, size_t max);

struct Msg { uint8_t type = 0; std::vector<uint8_t> body; };

// One TCP connection carrying length-prefixed messages.
class Conn {
public:
    Conn() = default;
    explicit Conn(int fd);
    ~Conn() { close(); }
    Conn(const Conn&) = delete;
    Conn& operator=(const Conn&) = delete;

    // Starts connecting to "host" or "host:port". Returns nullptr or the reason it cannot.
    const char* dial(const std::string& address);
    void send(uint8_t type, const std::vector<uint8_t>& body);
    void pump(std::vector<Msg>& in, size_t maxBody);
    void close();
    bool dead() const { return fd_ < 0; }
    bool connecting() const { return connecting_; }
    double heard() const { return heard_; }

private:
    void flush();
    int fd_ = -1;
    bool connecting_ = false;
    double heard_ = 0;
    std::vector<uint8_t> in_, out_;
    size_t sent_ = 0;
};

class Listener {
public:
    ~Listener() { close(); }
    bool open(uint16_t port);  // 0 = any free port
    int accept();              // a new socket, or -1
    void close();
    uint16_t port() const { return port_; }

private:
    int fd_ = -1;
    uint16_t port_ = 0;
};

struct Found { std::string name, address; int people = 0; double seen = 0; };

// Announces a hosted match, or listens for announcements.
class Beacon {
public:
    ~Beacon() { close(); }
    bool open(bool listen);
    void announce(const std::string& name, uint16_t port, int people);
    void poll(std::vector<Found>& found);
    void close();

private:
    int fd_ = -1;
};

std::vector<std::string> localAddresses();

}  // namespace fen
