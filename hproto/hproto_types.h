#pragma once

#include "hproto.h"
#include "hsocket.h"

class HSocketAddress {
public:
    HSocketAddress() {}

    HSocketAddress(uint32_t ip, uint16_t port) {
        m_ip = ip;
        m_port = port;
    }

    HSocketAddress(sockaddr_in address) {
        m_ip = ntohl(address.sin_addr.s_addr);
        m_port = ntohs(address.sin_port);
    }

    uint32_t ip() const { return m_ip; }
    void setIp(uint32_t ip) { m_ip = ip; }

    uint16_t port() const { return m_port; }
    void setPort(uint16_t port) { m_port = port; }

    sockaddr_in sockaddr() const {
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(m_port);
        address.sin_addr.s_addr = htonl(m_ip);
        return address;
    }

    auto operator<=>(const HSocketAddress& other) const {
        if (auto cmp = m_ip <=> other.m_ip; cmp != 0)
            return cmp;
        return m_port <=> other.m_port;
    }
    bool operator==(const HSocketAddress& other) const = default;

private:
    uint32_t m_ip = 0;
    uint16_t m_port = 0;
};

template <>
struct hproto_traits<HSocketAddress> {
    static constexpr size_t size() {
        return hproto_traits<uint32_t>::size()
            + hproto_traits<uint16_t>::size();
    }

    static size_t dyn_size(const HSocketAddress &) {
        return 0;
    }

    static void write_impl(const HSocketAddress &obj, char **data, const char *data_start, char **dyn_data) {
        hproto_traits<uint32_t>::write_impl(obj.ip(), data, data_start, dyn_data);
        hproto_traits<uint16_t>::write_impl(obj.port(), data, data_start, dyn_data);
    }

    static HSocketAddress read_impl(const char **data, const char *data_start) {
        return {
            hproto_traits<uint32_t>::read_impl(data, data_start),
            hproto_traits<uint16_t>::read_impl(data, data_start)
        };
    }
};
