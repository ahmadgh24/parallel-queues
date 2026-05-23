#include "BoundedQueue1p1c.h"

#include <atomic>

class BoundedQueue1p1c : public BoundedQueueAbstract_1p1c {
public:
    BoundedQueue1p1c(int capacity) 
        : m_capacity(capacity), m_head(0), m_tail(0), m_queue(new int[capacity]) {}

    ~BoundedQueue1p1c() {
        delete[] m_queue;
    }

    BoundedQueue1p1c(const BoundedQueue1p1c&) = delete;

    BoundedQueue1p1c& operator=(const BoundedQueue1p1c&) = delete;

    int size() override{
        std::size_t tail = m_tail.load(std::memory_order_acquire);
        std::size_t head = m_head.load(std::memory_order_acquire);
        return static_cast<int>(tail - head);
    }

    bool pop(int &val) override {
        std::size_t tail = m_tail.load(std::memory_order_acquire);
        std::size_t head = m_head.load(std::memory_order_relaxed);

        if (head == tail) {
            return false;
        }
        val = m_queue[head % m_capacity];
        m_head.store(1 + head, std::memory_order_release);
        return true;
    }

     bool push(int v) override {
        std::size_t tail = m_tail.load(std::memory_order_relaxed);
        std::size_t head = m_head.load(std::memory_order_acquire);

        if (tail - head == static_cast<std::size_t>(m_capacity)) {
            return false;
        }
        m_queue[tail % m_capacity] = v;
        m_tail.store(1 + tail, std::memory_order_release);
        return true;
     }

private:
    const int m_capacity;
    std::atomic<std::size_t> m_head;
    std::atomic<std::size_t> m_tail;
    int* m_queue;
};
