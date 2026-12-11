#pragma once

#include <functional>
#include <memory>
#include <vector>
#include <atomic>
#include <cstddef>

struct event_base;
struct evdns_base;

// Internal reactor. Tasks must not block or throw. Pool owner must outlive
// all registered connections and must destroy the pool off its workers.
class WebSocketEventLoopPool {
public:
    class Worker {
    public:
        ~Worker();
        bool post(std::function<void()> task);
        bool isCurrentThread() const;
        event_base* base() const;
        evdns_base* dns() const;
    private:
        friend class WebSocketEventLoopPool;
        Worker();
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };

    static bool setWorkerCount(std::size_t count);
    static WebSocketEventLoopPool& instance();
    static bool onWorkerThread();
    static bool initializeThreads();
    explicit WebSocketEventLoopPool(std::size_t count = 4);
    ~WebSocketEventLoopPool();
    Worker& acquire();
    std::size_t size() const;
private:
    std::vector<std::unique_ptr<Worker>> workers_;
    std::atomic<std::size_t> next_{0};
};
