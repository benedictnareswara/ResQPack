// Events waiting to be published, oldest first, plus the sequence numbers of the last
// few that were. The Mega repeats an event until it is acknowledged; this is what
// keeps those repeats from being published twice. No Arduino dependency.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "bridge_line.hpp"

static const size_t EVENT_QUEUE_CAPACITY = 24;
static const size_t PUBLISHED_MEMORY = 16;

enum class EnqueueResult { Queued, AlreadyQueued, AlreadyPublished };

class EventQueue {
 public:
  // When full, drops the oldest event so that the latest can still enter.
  EnqueueResult add(const BridgeEvent &event);

  // The oldest event, or nullptr. Valid until the next add() or markFrontPublished().
  const BridgeEvent *front() const;
  void markFrontPublished();

  size_t size() const { return count_; }
  uint32_t dropped() const { return dropped_; }

 private:
  void removeFront();
  BridgeEvent *findQueued(uint32_t seq);
  bool wasPublished(uint32_t seq) const;

  BridgeEvent events_[EVENT_QUEUE_CAPACITY] = {};
  size_t head_ = 0;
  size_t count_ = 0;
  uint32_t dropped_ = 0;

  uint32_t published_[PUBLISHED_MEMORY] = {};
  size_t publishedNext_ = 0;
  size_t publishedCount_ = 0;
};
