#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>

namespace pulse {
struct LocalPrefix {
    std::array<std::uint8_t,16> address{};
    unsigned length = 0, bits = 0;
    bool physical = false;
    auto operator<=>(const LocalPrefix&) const = default;
    bool Owns(std::span<const std::uint8_t> ip) const {
        return length == ip.size() && std::equal(ip.begin(), ip.end(), address.begin());
    }
    bool Contains(std::span<const std::uint8_t> peer) const {
        if (length != peer.size() || !bits || bits > length * 8) return false;
        for (unsigned i = 0; i < bits / 8; ++i)
            if (address[i] != peer[i]) return false;
        const auto rest = bits % 8;
        return !rest || ((address[bits / 8] ^ peer[bits / 8]) >> (8 - rest)) == 0;
    }
};

inline std::span<const std::uint8_t> NormalizeAddress(std::span<const std::uint8_t> ip) {
    if (ip.size() == 16) {
        // IPv4-mapped IPv6 addresses use the same exclusions as ordinary IPv4.
        constexpr std::array<std::uint8_t,12> mapped{0,0,0,0,0,0,0,0,0,0,255,255};
        if (std::equal(mapped.begin(), mapped.end(), ip.begin())) ip = ip.subspan(12);
    }
    return ip;
}

inline bool PublicPeer(std::span<const std::uint8_t> ip, std::span<const LocalPrefix> local) {
    ip = NormalizeAddress(ip);
    if (ip.size() == 4) {
        const auto a = ip[0], b = ip[1], c = ip[2];
        if (!a || a == 10 || a == 127 || a >= 224 ||
            (a == 100 && b >= 64 && b < 128) || (a == 169 && b == 254) ||
            (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168) ||
            (a == 192 && b == 0 && (c == 0 || c == 2)) ||
            (a == 198 && (b == 18 || b == 19 || (b == 51 && c == 100))) ||
            (a == 203 && b == 0 && c == 113)) return false;
    } else if (ip.size() == 16) {
        // Global unicast only. Excludes link-local, ULA, multicast and loopback.
        if ((ip[0] & 0xe0) != 0x20 ||
            (ip[0] == 0x20 && ip[1] == 1 && ip[2] == 0x0d && ip[3] == 0xb8)) return false;
    } else return false;
    // A VPN can install a broad prefix. Only real links define a local subnet.
    for (const auto& prefix : local)
        if (prefix.physical ? prefix.Contains(ip) : prefix.Owns(ip)) return false;
    return true;
}

struct TrafficBytes {
    std::uint64_t received = 0, sent = 0;
    bool unclassifiedIn = false, unclassifiedOut = false;
    void Add(const TrafficBytes& b) {
        received += b.received;
        sent += b.sent;
        unclassifiedIn |= b.unclassifiedIn;
        unclassifiedOut |= b.unclassifiedOut;
    }
    bool MissingTransport() const {
        return (unclassifiedIn && !received) || (unclassifiedOut && !sent);
    }
};

// Microsoft-Windows-Kernel-Network v0 prefix: PID, size, destination, source.
// No endpoints or process IDs are recorded.
inline bool CountInternetEvent(unsigned id, unsigned version, std::span<const std::uint8_t> data,
                               std::span<const LocalPrefix> local, TrafficBytes& total) {
    const unsigned width = (id == 10 || id == 11 || id == 42 || id == 43) ? 4 :
                           (id == 26 || id == 27 || id == 58 || id == 59) ? 16 : 0;
    if (!width) return true;
    if (version || data.size() < 8 + 2 * width) return false;
    const bool incoming = (id & 1) != 0;
    // Receive events can put the peer in either field. Count the outer
    // transport on a physical interface, never the VPN's virtual copy.
    const auto a = NormalizeAddress(data.subspan(8, width));
    const auto b = NormalizeAddress(data.subspan(8 + width, width));
    const bool publicA = PublicPeer(a, local), publicB = PublicPeer(b, local);
    if (!publicA && !publicB) return true;
    const std::uint32_t size = data[4] | (data[5] << 8) | (data[6] << 16) | (std::uint32_t(data[7]) << 24);
    if (!size) return true;
    for (const auto& p : local)
        if (p.physical && ((publicA && p.Owns(b)) || (publicB && p.Owns(a)))) {
            (incoming ? total.received : total.sent) += size;
            return true;
        }
    (incoming ? total.unclassifiedIn : total.unclassifiedOut) = true;
    return true;
}

// Kept by the collector across trace restarts. Add each complete ETW window
// exactly once, even when the UI coalesces snapshots or trims chart history.
struct InternetUsage {
    std::uint64_t received = 0, sent = 0;
    bool measured = false;
    bool Record(const TrafficBytes& window) {
        if (window.MissingTransport()) return false;
        received += window.received;
        sent += window.sent;
        measured = true;
        return true;
    }
};

class InternetTraffic {
public:
    struct Sample {
        std::optional<double> download, upload;
        std::string error;
        double seconds = 0;
    };
    InternetTraffic();
    ~InternetTraffic();
    Sample Read();
    const InternetUsage& Usage() const { return usage_; }
    void Stop();
private:
    struct Session;
    std::unique_ptr<Session> session_;
    InternetUsage usage_;
};
}
