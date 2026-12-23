#include "link.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>

#include "sim/archive.h"

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace fen {

static constexpr size_t kMaxQueued = 12u << 20;  // a peer this far behind is gone
static const char kBeaconMark[8] = {'F', 'E', 'N', 'B', 'C', 'N', '0', '1'};

double netSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

std::string cleanText(const std::string& s, size_t max) {
    std::string out;
    for (char c : s)
        if (c >= 32 && c < 127 && out.size() < max) out += c;
    while (!out.empty() && out.back() == ' ') out.pop_back();
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    return out;
}

static void prepare(int fd) {
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    int on = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
#ifdef SO_NOSIGPIPE
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
}

// ------------------------------------------------------------ Conn

Conn::Conn(int fd) : fd_(fd), heard_(netSeconds()) { prepare(fd); }

const char* Conn::dial(const std::string& address) {
    std::string host = address, port = std::to_string(kMatchPort);
    size_t colon = host.rfind(':');
    if (!host.empty() && host[0] == '[') {  // [v6]:port
        size_t end = host.find(']');
        if (end == std::string::npos) return "That address is not complete";
        if (end + 1 < host.size() && host[end + 1] == ':') port = host.substr(end + 2);
        host = host.substr(1, end - 1);
    } else if (colon != std::string::npos && host.find(':') == colon) {
        port = host.substr(colon + 1);
        host = host.substr(0, colon);
    }
    if (host.empty()) return "Type the host's address first";
    addrinfo want{}, *list = nullptr;
    want.ai_family = AF_UNSPEC;
    want.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host.c_str(), port.c_str(), &want, &list) || !list) return "No such address";
    // Prefer IPv4: it is what the host screen shows.
    addrinfo* pick = list;
    for (addrinfo* a = list; a; a = a->ai_next) if (a->ai_family == AF_INET) { pick = a; break; }
    int fd = ::socket(pick->ai_family, SOCK_STREAM, 0);
    if (fd >= 0) {
        prepare(fd);
        if (::connect(fd, pick->ai_addr, pick->ai_addrlen) == 0 || errno == EINPROGRESS) {
            fd_ = fd;
            connecting_ = true;
            heard_ = netSeconds();
        } else ::close(fd);
    }
    freeaddrinfo(list);
    return fd_ < 0 ? "Could not reach that address" : nullptr;
}

void Conn::send(uint8_t type, const std::vector<uint8_t>& body) {
    if (fd_ < 0) return;
    Writer head;
    uint32_t n = uint32_t(body.size());
    io(head, n);
    io(head, type);
    out_.insert(out_.end(), head.out.begin(), head.out.end());
    out_.insert(out_.end(), body.begin(), body.end());
    if (out_.size() - sent_ > kMaxQueued) { close(); return; }
    if (!connecting_) flush();
}

void Conn::flush() {
    while (fd_ >= 0 && sent_ < out_.size()) {
        ssize_t n = ::send(fd_, out_.data() + sent_, out_.size() - sent_, MSG_NOSIGNAL);
        if (n > 0) sent_ += size_t(n);
        else if (n < 0 && errno == EINTR) continue;
        else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        else { close(); return; }
    }
    if (sent_ == out_.size()) { out_.clear(); sent_ = 0; }
    else if (sent_ > (1u << 20)) { out_.erase(out_.begin(), out_.begin() + long(sent_)); sent_ = 0; }
}

void Conn::pump(std::vector<Msg>& in, size_t maxBody) {
    if (fd_ < 0) return;
    if (connecting_) {
        pollfd p{fd_, POLLOUT, 0};
        if (::poll(&p, 1, 0) <= 0) return;
        int err = 0;
        socklen_t len = sizeof err;
        getsockopt(fd_, SOL_SOCKET, SO_ERROR, &err, &len);
        if (err) { close(); return; }
        connecting_ = false;
        heard_ = netSeconds();
    }
    uint8_t buf[16384];
    bool ended = false;
    for (int i = 0; i < 256; i++) {  // bounded, so one peer cannot hold up a frame
        ssize_t n = ::recv(fd_, buf, sizeof buf, 0);
        if (n > 0) { in_.insert(in_.end(), buf, buf + n); heard_ = netSeconds(); }
        else if (n < 0 && errno == EINTR) continue;
        else { ended = n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK); break; }
        if (in_.size() > maxBody + sizeof buf) break;
    }
    size_t at = 0;
    while (in_.size() - at >= 5) {
        uint32_t n;
        std::memcpy(&n, in_.data() + at, 4);
        if (n > maxBody) { close(); return; }
        if (in_.size() - at < 5 + size_t(n)) break;
        const uint8_t* b = in_.data() + at + 5;
        in.push_back({in_[at + 4], std::vector<uint8_t>(b, b + n)});
        at += 5 + n;
    }
    in_.erase(in_.begin(), in_.begin() + long(at));
    if (ended) close();
    else flush();
}

void Conn::close() {
    if (fd_ >= 0) {
        // Unread input would make the system cut the connection before our last words arrive.
        uint8_t buf[4096];
        ::shutdown(fd_, SHUT_WR);
        for (int i = 0; i < 64 && ::recv(fd_, buf, sizeof buf, 0) > 0; i++) {}
        ::close(fd_);
    }
    fd_ = -1;
    connecting_ = false;
}

// ------------------------------------------------------------ Listener

bool Listener::open(uint16_t port) {
    close();
    int on = 1, off = 0;
    // Port 0 is for tests: this computer only, and never a port some other program holds here
    // (a wildcard socket may share its number with one, which then gets our guests).
    const bool local = port == 0;
    fd_ = local ? -1 : ::socket(AF_INET6, SOCK_STREAM, 0);
    if (fd_ >= 0) {  // one socket for both IPv4 and IPv6
        setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
        setsockopt(fd_, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof off);
        sockaddr_in6 a{};
        a.sin6_family = AF_INET6;
        a.sin6_addr = in6addr_any;
        a.sin6_port = htons(port);
        if (::bind(fd_, reinterpret_cast<sockaddr*>(&a), sizeof a) || ::listen(fd_, 8)) close();
        else {
            socklen_t len = sizeof a;
            getsockname(fd_, reinterpret_cast<sockaddr*>(&a), &len);
            port_ = ntohs(a.sin6_port);
        }
    }
    if (fd_ < 0) {
        fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd_ < 0) return false;
        if (!local) setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(local ? INADDR_LOOPBACK : INADDR_ANY);
        a.sin_port = htons(port);
        if (::bind(fd_, reinterpret_cast<sockaddr*>(&a), sizeof a) || ::listen(fd_, 8)) { close(); return false; }
        socklen_t len = sizeof a;
        getsockname(fd_, reinterpret_cast<sockaddr*>(&a), &len);
        port_ = ntohs(a.sin_port);
    }
    prepare(fd_);
    return true;
}

int Listener::accept() { return fd_ < 0 ? -1 : ::accept(fd_, nullptr, nullptr); }

void Listener::close() {
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
}

// ------------------------------------------------------------ Beacon

bool Beacon::open(bool listen) {
    close();
    fd_ = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd_ < 0) return false;
    fcntl(fd_, F_SETFL, fcntl(fd_, F_GETFL, 0) | O_NONBLOCK);
    fcntl(fd_, F_SETFD, FD_CLOEXEC);
    int on = 1;
    setsockopt(fd_, SOL_SOCKET, SO_BROADCAST, &on, sizeof on);
    if (!listen) return true;
    setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
#ifdef SO_REUSEPORT
    setsockopt(fd_, SOL_SOCKET, SO_REUSEPORT, &on, sizeof on);
#endif
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(kBeaconPort);
    if (::bind(fd_, reinterpret_cast<sockaddr*>(&a), sizeof a)) { close(); return false; }
    return true;
}

void Beacon::announce(const std::string& name, uint16_t port, int people) {
    if (fd_ < 0) return;
    Writer w;
    char mark[8];
    std::memcpy(mark, kBeaconMark, 8);
    w.raw(mark, 8);
    std::string n = name;
    uint8_t count = uint8_t(people);
    io(w, port); io(w, count); io(w, n);
    auto to = [&](in_addr_t addr) {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = addr;
        a.sin_port = htons(kBeaconPort);
        ::sendto(fd_, w.out.data(), w.out.size(), 0, reinterpret_cast<sockaddr*>(&a), sizeof a);
    };
    to(htonl(INADDR_LOOPBACK));  // other copies on this machine
    ifaddrs* list = nullptr;
    if (getifaddrs(&list)) return;
    for (ifaddrs* i = list; i; i = i->ifa_next)
        if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && (i->ifa_flags & IFF_BROADCAST) && (i->ifa_flags & IFF_UP) && i->ifa_broadaddr)
            to(reinterpret_cast<sockaddr_in*>(i->ifa_broadaddr)->sin_addr.s_addr);
    freeifaddrs(list);
}

void Beacon::poll(std::vector<Found>& found) {
    const double now = netSeconds();
    uint8_t buf[256];
    for (int i = 0; i < 64 && fd_ >= 0; i++) {
        sockaddr_in from{};
        socklen_t len = sizeof from;
        ssize_t n = ::recvfrom(fd_, buf, sizeof buf, 0, reinterpret_cast<sockaddr*>(&from), &len);
        if (n <= 0) break;
        Reader r(buf, size_t(n));
        char mark[8];
        uint16_t port = 0;
        uint8_t people = 0;
        std::string name;
        r.raw(mark, 8);
        io(r, port); io(r, people); io(r, name);
        if (!r.ok || std::memcmp(mark, kBeaconMark, 8)) continue;
        char ip[INET_ADDRSTRLEN] = "";
        inet_ntop(AF_INET, &from.sin_addr, ip, sizeof ip);
        Found f{cleanText(name, 12), std::string(ip) + ":" + std::to_string(port), std::min<int>(people, 4), now};
        // The same match heard over loopback and Wi-Fi is one match.
        auto same = std::find_if(found.begin(), found.end(), [&](const Found& o) {
            return o.address == f.address || (o.name == f.name && o.address.substr(o.address.rfind(':')) == f.address.substr(f.address.rfind(':')));
        });
        if (same != found.end()) { same->people = f.people; same->seen = now; }
        else if (found.size() < 16) found.push_back(f);
    }
    std::erase_if(found, [&](const Found& f) { return now - f.seen > 4; });
}

void Beacon::close() {
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
}

std::vector<std::string> localAddresses() {
    std::vector<std::string> out;
    ifaddrs* list = nullptr;
    if (getifaddrs(&list)) return out;
    for (ifaddrs* i = list; i; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP) || (i->ifa_flags & IFF_LOOPBACK)) continue;
        char ip[INET_ADDRSTRLEN] = "";
        inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(i->ifa_addr)->sin_addr, ip, sizeof ip);
        if (std::strncmp(ip, "169.254.", 8)) out.push_back(ip);
    }
    freeifaddrs(list);
    return out;
}

}  // namespace fen
