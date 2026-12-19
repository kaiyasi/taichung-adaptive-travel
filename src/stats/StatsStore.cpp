#include "stats/StatsStore.hpp"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <fstream>
#include <random>
#include <sys/file.h>
#include <unistd.h>

namespace {

class LockedFile {
public:
    LockedFile(const std::string& path, int flags) {
        fd_ = ::open(path.c_str(), flags | O_CLOEXEC, 0640);
        if (fd_ >= 0 && ::flock(fd_, LOCK_EX) != 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }
    ~LockedFile() {
        if (fd_ >= 0) {
            ::flock(fd_, LOCK_UN);
            ::close(fd_);
        }
    }
    LockedFile(const LockedFile&) = delete;
    LockedFile& operator=(const LockedFile&) = delete;
    int fd() const { return fd_; }

private:
    int fd_ = -1;
};

}  // namespace

StatsStore StatsStore::fromEnvironment() {
    StatsStore store;
    const char* dir = std::getenv("STATS_DIR");
    if (dir != nullptr && *dir != '\0') store.dir_ = dir;
    return store;
}

void StatsStore::append(const nlohmann::json& event) const {
    if (!enabled()) return;
    try {
        const std::string line = event.dump() + "\n";
        LockedFile file(dir_ + "/events.jsonl", O_WRONLY | O_CREAT | O_APPEND);
        if (file.fd() < 0) return;
        const char* data = line.data();
        std::size_t left = line.size();
        while (left > 0) {
            const ssize_t written = ::write(file.fd(), data, left);
            if (written <= 0) return;
            data += written;
            left -= static_cast<std::size_t>(written);
        }
        ::fsync(file.fd());
    } catch (...) {
    }
}

long StatsStore::nextFeedbackId() const {
    if (!enabled()) return 0;
    try {
        LockedFile file(dir_ + "/feedback.seq", O_RDWR | O_CREAT);
        if (file.fd() < 0) return 0;
        char buffer[32] = {};
        const ssize_t got = ::pread(file.fd(), buffer, sizeof(buffer) - 1, 0);
        long current = got > 0 ? std::strtol(buffer, nullptr, 10) : 0;
        if (current < 0) current = 0;
        const long next = current + 1;
        const std::string text = std::to_string(next) + "\n";
        if (::ftruncate(file.fd(), 0) != 0) return 0;
        if (::pwrite(file.fd(), text.data(), text.size(), 0) !=
            static_cast<ssize_t>(text.size())) {
            return 0;
        }
        ::fsync(file.fd());
        return next;
    } catch (...) {
        return 0;
    }
}

std::vector<nlohmann::json> StatsStore::readAll() const {
    std::vector<nlohmann::json> events;
    if (!enabled()) return events;
    std::ifstream input(dir_ + "/events.jsonl");
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty()) continue;
        nlohmann::json parsed = nlohmann::json::parse(line, nullptr, false);
        if (parsed.is_object()) events.push_back(std::move(parsed));
    }
    return events;
}

std::string StatsStore::newSessionId() {
    std::random_device device;
    std::uniform_int_distribution<unsigned long long> pick;
    char buffer[24];
    std::snprintf(buffer, sizeof(buffer), "%016llx", pick(device));
    return buffer;
}

long StatsStore::now() {
    return static_cast<long>(std::time(nullptr));
}
