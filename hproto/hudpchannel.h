#pragma once

#include <netinet/in.h>
#include <cstdint>
#include <functional>
#include <map>
#include <coroutine>
#include <memory>
#include <exception>

#include "hproto_types.h"

struct ReadAwaitable;

struct Task {
    struct promise_type {
        ReadAwaitable *pending = nullptr;

        Task get_return_object() {
            return Task{std::coroutine_handle<promise_type>::from_promise(*this)};
        }
        std::suspend_never initial_suspend() { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        void return_void() {}
        void unhandled_exception() { std::terminate(); }
    };

    std::coroutine_handle<promise_type> handle;
};

struct ReadAwaitable {
    bool await_ready() { return false; }
    void await_suspend(std::coroutine_handle<Task::promise_type> handle) {
        handle.promise().pending = this;
    }
    void await_resume() { }
};

class HUdpServer;

class HUdpChannel {
    friend class HUdpServer;
public:
    HUdpChannel(HUdpServer *server, HSocketAddress peer,
                const std::function<Task(HUdpChannel *)> &handler);
    ~HUdpChannel();

    HUdpChannel(const HUdpChannel&) = delete;
    HUdpChannel& operator=(const HUdpChannel&) = delete;

    void close();

    ReadAwaitable readable();

    ssize_t read(char *data, size_t size);
    ssize_t write(const char *data, size_t size);

    HSocketAddress peer() const;

private:
    std::coroutine_handle<Task::promise_type> m_handle;

    HSocketAddress m_peer;
    HUdpServer *m_server;
};

class HUdpServer {
    friend class HUdpChannel;
public:
    HUdpServer(in_addr_t addr, uint16_t port,
               std::function<Task(HUdpChannel *)> newHandler);
    ~HUdpServer();

    bool isValid();
    HSocketAddress address();
    bool processDatagram();
    int sockfd();

    std::shared_ptr<HUdpChannel> channelToAddress(HSocketAddress address);
    void closeChannel(HUdpChannel *channel);

private:
    ssize_t read(char *data, size_t size, HSocketAddress addr);
    ssize_t write(const char *data, size_t size, HSocketAddress addr);

    bool m_valid = false;
    int m_sockfd = 0;
    HSocketAddress m_activeReadChannel;

    std::function<Task(HUdpChannel *)> m_handler;
    std::map<HSocketAddress, std::shared_ptr<HUdpChannel>> m_chans;
};
