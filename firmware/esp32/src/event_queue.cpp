#include "event_queue.hpp"

namespace {

// The network calls can hold up loop() for seconds, and a line that waited in the UART
// buffer meanwhile looks as if it had just arrived. Its trigger then seems later than
// it was, never earlier, so of two copies the one with the earlier trigger is right.
void keepEarlierTrigger(BridgeEvent &queued, const BridgeEvent &resend) {
  const uint32_t gapMs = resend.receivedMs - queued.receivedMs;
  if (resend.sinceMs > gapMs && resend.sinceMs - gapMs > queued.sinceMs) {
    queued.sinceMs = resend.sinceMs - gapMs;
  }
}

}  // namespace

EnqueueResult EventQueue::add(const BridgeEvent &event) {
  // The old format is never resent, and its numbers restart at 0 with the Mega. There,
  // a number seen before means a new event, not a repeat.
  if (event.resendable) {
    BridgeEvent *queued = findQueued(event.seq);
    if (queued != nullptr) {
      keepEarlierTrigger(*queued, event);
      return EnqueueResult::AlreadyQueued;
    }
    if (wasPublished(event.seq)) {
      return EnqueueResult::AlreadyPublished;
    }
  }

  if (count_ == EVENT_QUEUE_CAPACITY) {
    removeFront();
    dropped_++;
  }
  events_[(head_ + count_) % EVENT_QUEUE_CAPACITY] = event;
  count_++;
  return EnqueueResult::Queued;
}

const BridgeEvent *EventQueue::front() const {
  return count_ == 0 ? nullptr : &events_[head_];
}

void EventQueue::markFrontPublished() {
  if (count_ == 0) {
    return;
  }
  if (events_[head_].resendable) {
    published_[publishedNext_] = events_[head_].seq;
    publishedNext_ = (publishedNext_ + 1) % PUBLISHED_MEMORY;
    if (publishedCount_ < PUBLISHED_MEMORY) {
      publishedCount_++;
    }
  }
  removeFront();
}

void EventQueue::removeFront() {
  head_ = (head_ + 1) % EVENT_QUEUE_CAPACITY;
  count_--;
}

BridgeEvent *EventQueue::findQueued(uint32_t seq) {
  for (size_t i = 0; i < count_; i++) {
    BridgeEvent &event = events_[(head_ + i) % EVENT_QUEUE_CAPACITY];
    if (event.resendable && event.seq == seq) {
      return &event;
    }
  }
  return nullptr;
}

bool EventQueue::wasPublished(uint32_t seq) const {
  for (size_t i = 0; i < publishedCount_; i++) {
    if (published_[i] == seq) {
      return true;
    }
  }
  return false;
}
