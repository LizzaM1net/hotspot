#pragma once

#include <sys/types.h>

#include <cstddef>
#include <functional>

class HChannel {
public:
    virtual ~HChannel() = default;

    virtual void read(char *data, size_t size, std::function<void(ssize_t)> handler) = 0;
    virtual ssize_t write(const char *data, size_t size) = 0;
    virtual void close() = 0;
};
