#pragma once

#include <bit>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <variant>
#include <vector>

#include "hproto_reflection.h"
#include "hlog.h"

static_assert(std::endian::native == std::endian::little, "Big-endian not supported");

typedef uint64_t h_size_t;
typedef uint64_t h_offset_t;

template <typename T>
struct hproto_traits {};

// arithmetic

template <typename T>
    requires std::is_arithmetic_v<T>
struct hproto_traits<T> {
    static constexpr size_t size() {
        return sizeof(T);
    }

    static constexpr size_t dyn_size(const T &) {
        return 0;
    }

    static void write_impl(const T &obj, char **data, const char *, char **) {
        std::memcpy(*data, &obj, sizeof(T));
        *data += sizeof(T);
    }

    static T read_impl(const char **data, const char *) {
        T obj;
        std::memcpy(&obj, *data, sizeof(T));
        *data += size();
        return obj;
    }
};

// aggregate struct

struct any_t {
    template <typename T> operator T();
};

template <typename T>
constexpr auto as_tuple(T &object) {
    using U = std::remove_cvref_t<T>;

    if constexpr (requires { U{any_t{}, any_t{}, any_t{}, any_t{}, any_t{}}; }) {
        static_assert(false, "hproto reflection: Type contains too many fields");
    } else if constexpr (requires { U{any_t{}, any_t{}, any_t{}, any_t{}}; }) {
        auto &&[a, b, c, d] = object;
        return std::tie(a, b, c, d);
    } else if constexpr (requires { U{any_t{}, any_t{}, any_t{}}; }) {
        auto &&[a, b, c] = object;
        return std::tie(a, b, c);
    } else if constexpr (requires { U{any_t{}, any_t{}}; }) {
        auto &&[a, b] = object;
        return std::tie(a, b);
    } else if constexpr (requires { U{any_t{}}; }) {
        auto &&[a] = object;
        return std::tie(a);
    } else {
        return std::tuple<>{};
    }
}

template <typename T>
    requires std::is_aggregate_v<T>
struct hproto_traits<T> {
    static constexpr size_t size() {
        using fields_tuple = decltype(as_tuple(std::declval<T &>()));

        return []<typename... Fs>(std::type_identity<std::tuple<Fs...>>) {
            return (size_t{0} + ... + hproto_traits<std::remove_cvref_t<Fs>>::size());
        }(std::type_identity<fields_tuple>{});
    }

    static size_t dyn_size(const T &obj) {
        return std::apply([](const auto &...fields) {
            return (size_t{0} + ... + hproto_traits<std::remove_cvref_t<decltype(fields)>>::dyn_size(fields));
        }, as_tuple(obj));
    }

    static void write_impl(const T &obj, char **data, const char *data_start, char **dyn_data) {
        std::apply([&](const auto &...fields) {
            (hproto_traits<std::remove_cvref_t<decltype(fields)>>::write_impl(fields, data, data_start, dyn_data), ...);
        }, as_tuple(obj));
    }

    static T read_impl(const char **data, const char *data_start) {
        using fields_tuple = decltype(as_tuple(std::declval<T &>()));

        return [data, data_start]<typename... Fs>(std::type_identity<std::tuple<Fs...>>) {
            return T{hproto_traits<std::remove_cvref_t<Fs>>::read_impl(data, data_start)...};
        }(std::type_identity<fields_tuple>{});
    }
};

// std::variant

template <typename T, typename... Ts>
bool hproto_try_variant_type(const char **data, hproto_id_t id, std::variant<Ts...> &var, const char *data_start) {
    if (id != hproto_id<T>())
        return false;

    var.template emplace<T>(hproto_traits<T>::read_impl(data, data_start));

    return true;
}

template<typename... Ts>
struct hproto_traits<std::variant<Ts...>> {
    static constexpr size_t size() {
        return sizeof(hproto_id_t) + sizeof(h_offset_t);
    }

    static size_t dyn_size(const std::variant<Ts...> &var) {
        return std::visit([](const auto& value) {
            return hproto_traits<std::remove_cvref_t<decltype(value)>>::size()
                 + hproto_traits<std::remove_cvref_t<decltype(value)>>::dyn_size(value);
        }, var);
    }

    static void write_impl(const std::variant<Ts...> &var, char **data, const char *data_start, char **dyn_data) {
        std::visit([data, data_start, dyn_data](const auto& value) {
            using V = std::remove_cvref_t<decltype(value)>;

            char *static_data = *dyn_data;
            *dyn_data += hproto_traits<V>::size();
            h_offset_t offset = static_data - data_start;

            hproto_traits<V>::write_impl(value, &static_data, data_start, dyn_data);

            hproto_traits<hproto_id_t>::write_impl(hproto_id<V>(), data, data_start, dyn_data);
            hproto_traits<h_offset_t>::write_impl(offset, data, data_start, dyn_data);
        }, var);
    }

    static std::variant<Ts...> read_impl(const char **data, const char *data_start) {
        hproto_id_t id = hproto_traits<hproto_id_t>::read_impl(data, data_start);
        h_offset_t offset = hproto_traits<h_offset_t>::read_impl(data, data_start);
        std::variant<Ts...> var;

        const char *dyn_data = data_start + offset;
        (hproto_try_variant_type<Ts, Ts...>(&dyn_data, id, var, data_start) || ...);

        return var;
    }
};

// std::vector

template<typename T>
struct hproto_traits<std::vector<T>> {
    static constexpr size_t size() {
        return sizeof(h_offset_t) + sizeof(h_size_t);
    }

    static size_t dyn_size(const std::vector<T> &vec) {
        size_t size = hproto_traits<T>::size() * vec.size();
        for (const T &o : vec)
            size += hproto_traits<T>::dyn_size(o);

        return size;
    }

    static void write_impl(const std::vector<T> &vec, char **data, const char *data_start, char **dyn_data) {
        char *items_static = *dyn_data;
        h_offset_t offset = items_static - data_start;

        *dyn_data += hproto_traits<T>::size() * vec.size();
        for (const T &o : vec)
            hproto_traits<T>::write_impl(o, &items_static, data_start, dyn_data);

        hproto_traits<h_offset_t>::write_impl(offset, data, data_start, dyn_data);
        hproto_traits<h_size_t>::write_impl(vec.size(), data, data_start, dyn_data);
    }

    static std::vector<T> read_impl(const char **data, const char *data_start) {
        h_offset_t offset = hproto_traits<h_offset_t>::read_impl(data, data_start);
        h_size_t n = hproto_traits<h_size_t>::read_impl(data, data_start);
        std::vector<T> vec(n);

        const char *items_static = data_start + offset;
        for (T &o : vec)
            o = hproto_traits<T>::read_impl(&items_static, data_start);

        return vec;
    }
};

// end user functions

template<typename T>
concept hproto_serializable = requires(const T& value) {
    { hproto_traits<T>::size() } -> std::same_as<size_t>;
    { hproto_traits<T>::dyn_size(value) } -> std::same_as<size_t>;
    { hproto_traits<T>::write_impl(value, nullptr, nullptr, nullptr) } -> std::same_as<void>;
    { hproto_traits<T>::read_impl(nullptr, nullptr) } -> std::same_as<T>;
};

template<hproto_serializable T>
void hproto_write(const T &obj, char *data) {
    char *dyn_data_acc = data + hproto_traits<T>::size();
    const char *data_start = data;
    hproto_traits<T>::write_impl(obj, &data, data_start, &dyn_data_acc);
}

template<hproto_serializable T>
T hproto_read(const char *data) {
    const char *data_start = data;
    return hproto_traits<T>::read_impl(&data, data_start);
}

template<hproto_serializable T>
size_t hproto_size(const T &obj) {
    return hproto_traits<T>::size() + hproto_traits<T>::dyn_size(obj);
}
