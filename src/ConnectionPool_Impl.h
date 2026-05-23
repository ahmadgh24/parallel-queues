#include "Connection.h"

#include <condition_variable>
#include <memory>
#include <mutex>

class ConnectionPool : public ConnectionPoolAbstract {
public:
    ConnectionPool(size_t poolSize) : ConnectionPoolAbstract(poolSize) {
        for (size_t i = 0; i < poolSize; ++i) {
            pool.push(std::make_unique<Connection>(i));
        }
    }

    std::shared_ptr<Connection> borrowConnection() override {
        std::unique_lock<std::mutex> lock(mtx);
        while (pool.empty()) {
            available.wait(lock);
        }
        Connection* raw = pool.front().release();
        pool.pop();
        return std::shared_ptr<Connection>(raw, [this](Connection* c) {
            std::unique_lock<std::mutex> lock(mtx);
            pool.push(std::unique_ptr<Connection>(c));
            available.notify_one();
        });
    }

private:
    std::mutex mtx;
    std::condition_variable available;
};
