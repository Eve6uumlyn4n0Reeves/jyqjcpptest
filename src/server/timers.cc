#include "server/timers.h"

#include <chrono>

namespace server {

std::uint64_t TimerWheel::Add(int fd, std::uint64_t deadline_ns) {
  Entry entry{fd, deadline_ns, next_id_++};
  heap_.push(entry);
  return entry.id;
}

void TimerWheel::Cancel(std::uint64_t id) {
  cancelled_.insert(id);
}

std::uint64_t TimerWheel::NextDeadline() const {
  if (heap_.empty()) {
    return 0;
  }
  return heap_.top().deadline_ns;
}

bool TimerWheel::Empty() const {
  return heap_.empty();
}

bool TimerWheel::PopExpired(std::uint64_t now_ns, Entry& entry) {
  while (!heap_.empty()) {
    const Entry& top = heap_.top();
    if (top.deadline_ns > now_ns) {
      return false;
    }
    if (cancelled_.erase(top.id) > 0) {
      heap_.pop();
      continue;
    }
    entry = top;
    heap_.pop();
    return true;
  }
  return false;
}

}  // namespace server
