#pragma once

#include <cstdint>
#include <queue>
#include <unordered_set>
#include <vector>

namespace server {

class TimerWheel {
 public:
  struct Entry {
    int fd;
    std::uint64_t deadline_ns;
    std::uint64_t id;
    bool operator>(const Entry& other) const {
      return deadline_ns > other.deadline_ns;
    }
  };

  std::uint64_t Add(int fd, std::uint64_t deadline_ns);
  void Cancel(std::uint64_t id);
  std::uint64_t NextDeadline() const;
  bool Empty() const;
  bool PopExpired(std::uint64_t now_ns, Entry& entry);

 private:
  std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> heap_;
  std::unordered_set<std::uint64_t> cancelled_;
  std::uint64_t next_id_ = 1;
};

}  // namespace server
