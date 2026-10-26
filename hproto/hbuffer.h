#pragma once

#include "hproto.h"

#include <cstddef>
#include <string>
#include <vector>

template <>
struct hproto_traits<std::vector<char>> {
    static constexpr size_t size() {
        return sizeof(h_offset_t) + sizeof(h_size_t);
    }

    static size_t dyn_size(const std::vector<char> &c) {
        return c.size();
    }

    static void write_impl(const std::vector<char> &c, char **data, const char *data_start, char **dyn_data) {
        h_size_t n = c.size();
        memcpy(*dyn_data, c.data(), n);
        h_offset_t offset = *dyn_data - data_start;
        *dyn_data += n;
        hproto_traits<h_offset_t>::write_impl(offset, data, data_start, dyn_data);
        hproto_traits<h_size_t>::write_impl(n, data, data_start, dyn_data);
    }

    static std::vector<char> read_impl(const char **data, const char *data_start) {
        h_offset_t offset = hproto_traits<h_offset_t>::read_impl(data, data_start);
        h_size_t n = hproto_traits<h_size_t>::read_impl(data, data_start);
        return std::vector<char>(data_start+offset, data_start+offset+n);
    }
};

template <>
struct hproto_traits<std::string> {
    static constexpr size_t size() {
        return sizeof(h_offset_t) + sizeof(h_size_t);
    }

    static size_t dyn_size(const std::string &s) {
        return s.size();
    }

    static void write_impl(const std::string &s, char **data, const char *data_start, char **dyn_data) {
        h_size_t n = s.size();

        memcpy(*dyn_data, s.data(), n);
        h_offset_t offset = *dyn_data - data_start;
        *dyn_data += n;

        hproto_traits<h_offset_t>::write_impl(offset, data, data_start, dyn_data);
        hproto_traits<h_size_t>::write_impl(n, data, data_start, dyn_data);
    }

    static std::string read_impl(const char **data, const char *data_start) {
        h_offset_t offset = hproto_traits<h_offset_t>::read_impl(data, data_start);
        h_size_t n = hproto_traits<h_size_t>::read_impl(data, data_start);

        return std::string(data_start+offset, n);
    }
};

template <>
constexpr std::string_view hproto_name<std::string>() {
    return "HString";
}
