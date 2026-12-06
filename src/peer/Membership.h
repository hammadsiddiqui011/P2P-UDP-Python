// The list of active peers: who is alive, and when we last heard from them.
//
// Shared by the receiving thread, the maintenance thread, the chat and the
// file-sharing parts, so every method locks the list.

#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace p2p {

class Membership {
public:
    // A JOIN, WELCOME or HEARTBEAT arrived from `sender` with this header session.
    // Returns false if it must be ignored: the same peer seen through a second
    // network card (VirtualBox, VPN...) while its first id is still active.
    // Otherwise marks the peer alive; isNew tells if it was not active before,
    // and others lists the other active peers (for the WELCOME reply).
    bool noteDiscovery(uint32_t session, const std::string& sender, bool& isNew,
                       std::vector<std::string>& others);

    // Mark a peer alive now. Returns true if it was not active before.
    bool touch(const std::string& peerId);

    // Remove a peer (it sent LEAVE). Returns true if it was active.
    bool remove(const std::string& peerId);

    bool isActive(const std::string& peerId) const;

    // Active peer ids, in the order they joined
    std::vector<std::string> ids() const;

    // Active peer ids, sorted
    std::vector<std::string> sortedIds() const;

    size_t count() const;

    // Remove every peer silent for more than `timeout` seconds; returns them
    std::vector<std::string> expire(double timeout);

private:
    mutable std::mutex lock_;
    std::map<std::string, double> lastSeen_;       // peer id -> time we last heard from it
    std::vector<std::string> order_;               // peer ids in the order they joined
    std::map<uint32_t, std::string> sessions_;     // header session number -> peer id

    bool touchLocked(const std::string& peerId);
    void eraseLocked(const std::string& peerId);
};

}  // namespace p2p
