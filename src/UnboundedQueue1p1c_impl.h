#include "UnboundedQueue1p1c.h"

#include <atomic>

struct Node {
    int value;
    std::atomic<Node*> next;

    Node(int v) : value(v), next(nullptr) {}
};

class UnboundedQueue1p1c : public UnboundedQueue1p1cAbstract {
public:
    UnboundedQueue1p1c() : m_head(new Node(0)), m_tail(m_head), m_size(0) {}

    ~UnboundedQueue1p1c() {
        Node* current = m_head;
        while (current != nullptr) {
            Node* next = current->next.load();
            delete current;
            current = next;
        }
    }

    UnboundedQueue1p1c(const UnboundedQueue1p1c&) = delete;

    UnboundedQueue1p1c& operator=(const UnboundedQueue1p1c&) = delete;

    // Pop the next element (integer value) from the queue.
    // if the buffer is empty, ruturn_false. Otherwise, true.
    bool pop(int &val) override {
        Node* head = m_head;
        Node* next = head->next.load(std::memory_order_acquire);
        if (next == nullptr) {
            return false;
        }

        val = next->value;
        m_head = next;
        delete head;
        m_size.fetch_sub(1, std::memory_order_relaxed);
        return true;
    }

    // Push a new integer to the queue.
    // v - the new integer to push into the queue.
    void push(int value) override {
        Node* new_node = new Node(value);
        m_tail->next.store(new_node, std::memory_order_release);
        m_tail = new_node;
        m_size.fetch_add(1, std::memory_order_relaxed);
    }

    // Return the number of elements in the queue
    int size() const override {
        return m_size.load(std::memory_order_relaxed);
    }

private:
    Node* m_head;
    Node* m_tail;
    std::atomic<int> m_size;
};
