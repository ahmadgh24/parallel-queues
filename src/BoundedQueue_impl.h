#include "BoundedQueue.h"

#include <condition_variable>
#include <mutex>


class BoundedQueue : public BoundedQueueAbstract {
public:
    BoundedQueue(int capacity) 
        : m_capacity(capacity), m_size(0), m_head(0), m_queue(new int[capacity]) {}

    ~BoundedQueue() {
        delete[] m_queue;
    }

    BoundedQueue(const BoundedQueue&) = delete;

    BoundedQueue& operator=(const BoundedQueue&) = delete;

    int size() override {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_size;
    }

    int pop() override {
        std::unique_lock<std::mutex> lock(m_mutex);

        while (m_size == 0) {
            m_empty.wait(lock);
        }

        int value = m_queue[m_head];
        m_size--;
        m_head = (m_head + 1) % m_capacity;

        m_full.notify_one();
        return value;
    }
    
    void push(int v) override {
        std::unique_lock<std::mutex> lock(m_mutex);

        while (m_size == m_capacity) {
            m_full.wait(lock);
        }

        m_queue[(m_head + m_size) % m_capacity] = v;
        m_size++;
        m_empty.notify_one();
    };

private:
    const int m_capacity;
    int m_size;
    int m_head;
    int* m_queue;
    std::mutex m_mutex;
    std::condition_variable m_empty;
    std::condition_variable m_full;
};
