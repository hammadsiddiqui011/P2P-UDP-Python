#include "Membership.h"

#include <algorithm>

#include "../common/Clock.h"

namespace p2p {

bool Membership::touchLocked(const std::string& peerId) {
    bool isNew = lastSeen_.find(peerId) == lastSeen_.end();
    lastSeen_[peerId] = Clock::now();
    if (isNew) order_.push_back(peerId);
    return isNew;
}

void Membership::eraseLocked(const std::string& peerId) {
    lastSeen_.erase(peerId);
    order_.erase(std::remove(order_.begin(), order_.end(), peerId), order_.end());
}

bool Membership::noteDiscovery(uint32_t session, const std::string& sender, bool& isNew,
                               std::vector<std::string>& others) {
    std::lock_guard<std::mutex> guard(lock_);

    auto known = sessions_.find(session);
    if (known != sessions_.end() && known->second != sender &&
        lastSeen_.find(known->second) != lastSeen_.end()) {
        return false;
    }
    sessions_[session] = sender;

    isNew = touchLocked(sender);

    others.clear();
    for (const std::string& peerId : order_) {
        if (peerId != sender) others.push_back(peerId);
    }
    return true;
}

bool Membership::touch(const std::string& peerId) {
    std::lock_guard<std::mutex> guard(lock_);
    return touchLocked(peerId);
}

bool Membership::remove(const std::string& peerId) {
    std::lock_guard<std::mutex> guard(lock_);
    bool wasActive = lastSeen_.find(peerId) != lastSeen_.end();
    eraseLocked(peerId);
    return wasActive;
}

bool Membership::isActive(const std::string& peerId) const {
    std::lock_guard<std::mutex> guard(lock_);
    return lastSeen_.find(peerId) != lastSeen_.end();
}

std::vector<std::string> Membership::ids() const {
    std::lock_guard<std::mutex> guard(lock_);
    return order_;
}

std::vector<std::string> Membership::sortedIds() const {
    std::vector<std::string> result = ids();
    std::sort(result.begin(), result.end());
    return result;
}

size_t Membership::count() const {
    std::lock_guard<std::mutex> guard(lock_);
    return order_.size();
}

std::vector<std::string> Membership::expire(double timeout) {
    std::lock_guard<std::mutex> guard(lock_);
    double now = Clock::now();

    std::vector<std::string> failed;
    for (const std::string& peerId : order_) {
        if (now - lastSeen_[peerId] > timeout) failed.push_back(peerId);
    }
    for (const std::string& peerId : failed) eraseLocked(peerId);
    return failed;
}

}  // namespace p2p
