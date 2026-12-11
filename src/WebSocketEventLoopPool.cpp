#include "WebSocketEventLoopPool.h"
#include <event2/event.h>
#include <event2/dns.h>
#include <event2/thread.h>
#include <vector>
#include <mutex>
#include <thread>
#include <stdexcept>
#include <utility>
#include <exception>
#include <cstdlib>
#include <cstdio>

namespace { thread_local const void* current_worker = nullptr; }

struct WebSocketEventLoopPool::Worker::Impl {
    event_base* base = nullptr;
    evdns_base* dns = nullptr;
    event* wake = nullptr;
    std::thread thread;
    std::mutex mutex;
    std::vector<std::function<void()>> queue;
    std::vector<std::function<void()>> batch;
    bool pending = false;
    bool stopping = false;

    static void dispatch(evutil_socket_t, short, void* arg) {
        auto& self = *static_cast<Impl*>(arg);
        bool stop;
        {
            std::lock_guard<std::mutex> lock(self.mutex);
            self.batch.swap(self.queue);
            self.pending = false;
            stop = self.stopping;
        }
        for (auto& task : self.batch) {
            try { task(); } catch (...) { std::terminate(); }
        }
        self.batch.clear();
        if (stop) event_base_loopbreak(self.base);
    }

    ~Impl() {
        if (thread.joinable()) {
            if (thread.get_id() == std::this_thread::get_id()) std::terminate();
            {
                std::lock_guard<std::mutex> lock(mutex);
                stopping = true;
                event_active(wake, 0, 0);
            }
            thread.join();
        }
        if (wake) event_free(wake);
        if (dns) evdns_base_free(dns, 0);
        if (base) event_base_free(base);
    }
};

WebSocketEventLoopPool::Worker::Worker() : impl_(new Impl) {
    auto& p = *impl_;
    p.base = event_base_new();
    if (!p.base) throw std::runtime_error("WebSocket worker event_base_new failed");
    p.dns = evdns_base_new(p.base, 1);
    if (!p.dns) throw std::runtime_error("WebSocket worker evdns_base_new failed");
    p.wake = event_new(p.base, -1, EV_PERSIST, &Impl::dispatch, &p);
    if (!p.wake || event_add(p.wake, nullptr) != 0)
        throw std::runtime_error("WebSocket worker wake event failed");
    p.thread = std::thread([&p] {
        current_worker = &p;
        if (event_base_loop(p.base, EVLOOP_NO_EXIT_ON_EMPTY) < 0) std::terminate();
    });
}
WebSocketEventLoopPool::Worker::~Worker() = default;
bool WebSocketEventLoopPool::Worker::post(std::function<void()> task) {
    if (!task) return false;
    auto& p = *impl_;
    bool notify = false;
    {
        std::lock_guard<std::mutex> lock(p.mutex);
        if (p.stopping) return false;
        p.queue.push_back(std::move(task));
        if (!p.pending) {
            p.pending = true;
            notify = true;
        }
    }
    if (notify) event_active(p.wake, 0, 0);
    return true;
}
bool WebSocketEventLoopPool::Worker::isCurrentThread() const {
    return current_worker == impl_.get();
}
event_base* WebSocketEventLoopPool::Worker::base() const { return impl_->base; }
evdns_base* WebSocketEventLoopPool::Worker::dns() const { return impl_->dns; }

WebSocketEventLoopPool::WebSocketEventLoopPool(std::size_t count) {
    if (!count) throw std::invalid_argument("WebSocket worker count must be positive");
    // Must run before any libevent base is created in the process. Integration
    // must unify this initialization with the existing client/server setup.
    if (!initializeThreads()) throw std::runtime_error("libevent pthread initialization failed");
    workers_.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
        workers_.push_back(std::unique_ptr<Worker>(new Worker));
}
WebSocketEventLoopPool::~WebSocketEventLoopPool() = default;
WebSocketEventLoopPool::Worker& WebSocketEventLoopPool::acquire() {
    return *workers_[next_.fetch_add(1, std::memory_order_relaxed) % workers_.size()];
}
std::size_t WebSocketEventLoopPool::size() const { return workers_.size(); }

WebSocketEventLoopPool& WebSocketEventLoopPool::instance() {
    static WebSocketEventLoopPool pool([]() -> std::size_t {
        std::size_t count = 4;
        const char* value = std::getenv("LIBWSC_WORKERS");
        if (value && *value) {
            unsigned parsed = 0;
            bool valid = true;
            for (const char* p = value; *p; ++p) {
                if (*p < '0' || *p > '9') { valid = false; break; }
                parsed = parsed * 10 + static_cast<unsigned>(*p - '0');
                if (parsed > 64) { valid = false; break; }
            }
            if (valid && parsed > 0) count = parsed;
        }
        std::fprintf(stderr, "[libwsc] WebSocket workers: %zu\n", count);
        return count;
    }());
    return pool;
}
bool WebSocketEventLoopPool::onWorkerThread() { return current_worker != nullptr; }
bool WebSocketEventLoopPool::initializeThreads() {
    static const bool ready = evthread_use_pthreads() == 0;
    return ready;
}
