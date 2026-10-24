#pragma once

#include <cassert>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <variant>

#include "hproto_reflection.h"
#include "hlog.h"

#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "Big-endian not supported"
#endif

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

    static void write_impl(const T &obj, char **data) {
        std::memcpy(*data, &obj, sizeof(T));
        *data += sizeof(T);
    }

    static T read_impl(const char **data) {
        T obj = *reinterpret_cast<const T*>(*data);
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

    static void write_impl(const T &obj, char **data) {
        std::apply([&](const auto &...fields) {
            (hproto_traits<std::remove_cvref_t<decltype(fields)>>::write_impl(fields, data), ...);
        }, as_tuple(obj));
    }

    static T read_impl(const char **data) {
        using fields_tuple = decltype(as_tuple(std::declval<T &>()));

        return [data]<typename... Fs>(std::type_identity<std::tuple<Fs...>>) {
            return T{hproto_traits<std::remove_cvref_t<Fs>>::read_impl(data)...};
        }(std::type_identity<fields_tuple>{});
    }
};

// std::variant

template <typename T, typename... Ts>
bool hproto_try_variant_type(const char **data, hproto_id_t id, std::variant<Ts...> &var) {
    if (id != hproto_id<T>())
        return false;

    var.template emplace<T>(std::move(hproto_traits<T>::read_impl(data)));

    return true;
}

template<typename... Ts>
struct hproto_traits<std::variant<Ts...>> {
    static constexpr size_t size() {
        return sizeof(hproto_id_t) +
               std::max({ hproto_traits<std::remove_cvref_t<Ts>>::size()... });
    }

    static void write_impl(const std::variant<Ts...> &var, char **data) {
        std::visit([data](const auto& value) {
            hproto_id_t id = hproto_id<std::remove_cvref_t<decltype(value)>>();
            hproto_traits<hproto_id_t>::write_impl(id, data);
            hproto_traits<std::remove_cvref_t<decltype(value)>>::write_impl(value, data);
        }, var);
    }

    static std::variant<Ts...> read_impl(const char **data) {
        hproto_id_t id = hproto_traits<hproto_id_t>::read_impl(data);
        std::variant<Ts...> var;

        (hproto_try_variant_type<Ts, Ts...>(data, id, var) || ...);

        return var;
    }
};

// end user functions

template<typename T>
concept hproto_serializable = requires(const T& value) {
    { hproto_traits<T>::size() } -> std::same_as<size_t>;
    { hproto_traits<T>::write_impl(value, nullptr) } -> std::same_as<void>;
    { hproto_traits<T>::read_impl(nullptr) } -> std::same_as<T>;
};

template<hproto_serializable T>
void hproto_write(const T &obj, char *data) {
    hproto_traits<T>::write_impl(obj, &data);
}

template<hproto_serializable T>
T hproto_read(const char *data) {
    return hproto_traits<T>::read_impl(&data);
}

template<hproto_serializable T>
size_t hproto_size(const T &obj) {
    return hproto_traits<T>::size();
}
