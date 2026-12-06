#pragma once

// A thread-safe queue for passing messages between threads (like Java's BlockingQueue).
// One thread calls push(); another waits in pop()/popUntil(). close() wakes up the waiting
// thread and makes it stop.

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <vector>

template <typename T> class BlockingQueue {
  public:
    // Adds an item. Ignored once the queue is closed.
    void push(T item) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_closed) {
                return;
            }
            m_items.push_back(std::move(item));
        }
        m_itemAvailable.notify_one();
    }

    // Waits for the next item. Returns nothing once the queue is closed.
    std::optional<T> pop() {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_itemAvailable.wait(lock, [&]() {
            return m_closed || !m_items.empty();
        });
        return takeFront();
    }

    // Like pop(), but gives up at `deadline`. Returns nothing on timeout or when closed.
    std::optional<T> popUntil(std::chrono::steady_clock::time_point deadline) {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_itemAvailable.wait_until(lock, deadline, [&]() {
            return m_closed || !m_items.empty();
        });
        return takeFront();
    }

    // Removes and returns everything currently queued, without waiting.
    std::vector<T> takeAll() {
        std::lock_guard<std::mutex> lock(m_mutex);
        std::vector<T> result(
            std::make_move_iterator(m_items.begin()),
            std::make_move_iterator(m_items.end())
        );
        m_items.clear();
        return result;
    }

    void close() {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_closed = true;
            m_items.clear();
        }
        m_itemAvailable.notify_all();
    }

    bool isClosed() const {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_closed;
    }

  private:
    // Caller must hold the lock.
    std::optional<T> takeFront() {
        if (m_closed || m_items.empty()) {
            return std::nullopt;
        }
        T item = std::move(m_items.front());
        m_items.pop_front();
        return item;
    }

    mutable std::mutex m_mutex;
    std::condition_variable m_itemAvailable;
    std::deque<T> m_items;
    bool m_closed = false;
};
