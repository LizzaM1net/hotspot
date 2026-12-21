#pragma once

#ifdef _MSC_VER
#include <BaseTsd.h>
using ssize_t = SSIZE_T;
#else
#include <sys/types.h>
#endif

#include <cstddef>
#include <functional>

class HChannel {
public:
    virtual ~HChannel() = default;

    // Notified when read() may make progress, until close() or the next onReadable().
    // The caller pulls with read(). A read() with nothing ready returns -2.
    virtual void onReadable(std::function<void()> handler) = 0;
    virtual ssize_t read(char *data, size_t size) = 0;
    virtual bool readable() const = 0;

    virtual ssize_t write(const char *data, size_t size) = 0;
    virtual void close() = 0;
};
