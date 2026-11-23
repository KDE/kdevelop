/*
    SPDX-FileCopyrightText: 2026 Jarmo Tiitto <jarmo.tiitto@gmail.com>

    SPDX-License-Identifier: LGPL-2.1-or-later
*/
#ifndef KDEVPLATFORM_UTIL_HASHVALUE_H
#define KDEVPLATFORM_UTIL_HASHVALUE_H

#include "utilexport.h"

#include <concepts>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <ranges>
#include <type_traits>
#include <utility>

class QDebug;

namespace KDevelop {

class HashValue;

namespace detail {

template<typename T>
concept decayed_pointer = std::is_pointer_v<std::decay_t<T>>;

/**
 * T can be hashed if:
 * 1. Is not a HashValue or a pointer type.
 * 2. Satisfes std::is_standard_layout<>.
 * 3. Satisfes std::has_unique_object_representations<> (C++17)
 */
template<typename T>
concept Hashable = !(decayed_pointer<T> || std::same_as<std::decay_t<T>, HashValue>)
    && std::is_standard_layout_v<std::decay_t<T>> && std::has_unique_object_representations_v<std::decay_t<T>>;

template<typename T>
concept HashValueAdaptor = std::is_base_of_v<HashValue, T>;

/**
 * Is T a hash-value?
 */
template<typename T>
concept IsHashValue = HashValueAdaptor<T> || std::same_as<std::decay_t<T>, HashValue>;

/**
 * Same as Hashable<T> but also accepts any HashValue.
 */
template<typename T>
concept AnyHashable = HashValueAdaptor<T>
    || (!decayed_pointer<T> && std::is_standard_layout_v<std::decay_t<T>>
        && std::has_unique_object_representations_v<std::decay_t<T>>);

/**
 * Check if T is a contiguous hashable container.
 */
template<typename T>
concept HashableRange =
    std::ranges::contiguous_range<T> && std::ranges::sized_range<T> && Hashable<std::ranges::range_value_t<T>>;
}

/**
 * Compute a 32-bit hash value for a object or an array of such.
 *
 * @brief The provided functionality in this header is usually enough. If necessary, a custom
 * HashValue can be derived from this class to implement more functionality. Such a derived type value
 * shall immediately be converted to the base HashValue.
 */
class HashValue
{
protected:
    std::uint32_t m_hash;

    static constexpr std::uint32_t InitialSeed = 0x87c37b91;

    /**
     * The primitive hash function, without finalization.
     * @param data pointer to data of length @p size.
     * @param size length of data. If zero, @p data is ignored.
     * @param seed return value of this function or InitialSeed.
     */
    static std::uint32_t KDEVPLATFORMUTIL_EXPORT hashProcess(const void* data, std::size_t size,
                                                             std::uint32_t seed) noexcept;

    /**
     * Finalize a hash.
     */
    static constexpr std::uint32_t hashFinalize(std::uint32_t seed, std::size_t size) noexcept
    {
        // Murmur3 32-Bit hash fmix32 finalization part.
        seed ^= size;
        seed ^= seed >> 16;
        seed *= 0x85ebca6b;
        seed ^= seed >> 13;
        seed *= 0xc2b2ae35;
        seed ^= seed >> 16;
        return seed;
    }

    /**
     * One-shot hashFinalize(hashProcess(..., size), size)
     */
    static std::uint32_t KDEVPLATFORMUTIL_EXPORT hashRange(const void* data, std::size_t size) noexcept;

    /**
     * Mix hash values.
     * @param seed any value
     * @param hash any value.
     * @return A well distributed hash value.
     */
    static constexpr std::uint32_t hashCombine(std::uint32_t seed, std::uint32_t hash) noexcept
    {
        // Based on boost::hash_combine() v1.90
        constexpr std::uint32_t m1 = 0x21f0aaad;
        constexpr std::uint32_t m2 = 0xf35a2d97;
        // This magic number m0 is pow(2,32) / ((1 + sqrt(5)) / 2). (reciprocal of the golden ratio)
        constexpr std::uint32_t m0 = 0x9e3779b9;
        seed += hash + m0;
        seed ^= seed >> 16;
        seed *= m1;
        seed ^= seed >> 15;
        seed *= m2;
        seed ^= seed >> 15;
        return seed;
    }

    struct tag_t
    {
    };
    static constexpr auto tag = tag_t{};
    /**
     * Delegate constructor for adaptor classes.
     * @param hash InitialSeed if only hashProcess() and hashFinalize() are ought to be used.
     *        Zero or any value can be used as the seed for hashCombine() otherwise.
     */
    constexpr HashValue(const tag_t&, std::uint32_t hash)
        : m_hash(hash)
    {
    }

public:
    // HashValue is never "empty".
    HashValue() = delete;

    template<detail::Hashable T>
    HashValue(const T* data, std::size_t length) noexcept
        : m_hash(hashRange(data, length * sizeof(T)))
    {
    }

    template<detail::Hashable T, std::size_t extent>
    HashValue(const T (&data)[extent]) noexcept
        requires(extent > 0)
        : HashValue(data, extent)
    {
    }

    /**
     * Compute a hash value from all elements in a contiguous container.
     */
    template<detail::HashableRange T>
    explicit HashValue(T const& cont)
        : HashValue(std::ranges::cdata(cont), std::ranges::size(cont))
    {
    }

    /**
     * Implicit conversion from any derived HashValue type.
     */
    template<detail::HashValueAdaptor T>
    constexpr HashValue(T&& hash) noexcept
        : m_hash(hash.m_hash)
    {
    }

    template<detail::HashValueAdaptor T>
    constexpr HashValue& operator=(const T& hash) noexcept
    {
        m_hash = hash.m_hash;
        return *this;
    }

    /**
     * Compute a initial hash value for further combining.
     */
    template<detail::Hashable T>
    explicit constexpr HashValue(T&& value, tag_t* = nullptr) noexcept
        : m_hash((HashValue(tag, 0) << value).toInt())
    {
        // (This ctor would conflict without tag_t with the earlier, which cannot have it)
    }

    /**
     * Combine hashes.
     */
    constexpr HashValue& operator<<(HashValue hash) noexcept
    {
        m_hash = hashCombine(m_hash, hash.m_hash);
        return *this;
    }

    /**
     * Compute a hash value and combine.
     */
    template<detail::Hashable T>
    constexpr HashValue& operator<<(T&& value) noexcept
    {
        // Murmur3 is too slow below 12 bytes.
        if constexpr (sizeof(T) <= 4) {
            std::uint32_t x = 0;
            std::memcpy(&x, &value, sizeof(T));
            m_hash = hashCombine(m_hash, x);
        } else if constexpr (sizeof(T) <= 8) {
            std::uint32_t x[2] = {0, 0};
            std::memcpy(x, &value, sizeof(T));
            m_hash = hashCombine(hashCombine(m_hash, x[0]), x[1]);
        } else if constexpr (sizeof(T) <= 12) {
            std::uint32_t x[3] = {0, 0, 0};
            std::memcpy(x, &value, sizeof(T));
            m_hash = hashCombine(hashCombine(hashCombine(m_hash, x[0]), x[1]), x[2]);
        } else {
            // Murmur3's finalization is not done here because hashCombine() distributes the
            // bits equally well, if not better, and doesn't care the hash came from Murmur3.
            m_hash = hashCombine(m_hash, hashProcess(&value, sizeof(T), InitialSeed) ^ sizeof(T));
        }
        return *this;
    }

    /**
     * Combine multiple HashValues.
     */
    explicit constexpr HashValue(const std::initializer_list<HashValue> hashvalues) noexcept
        : m_hash(hashvalues.begin()->toInt())
    {
        for (auto h = hashvalues.begin() + 1; h != hashvalues.end(); ++h) {
            m_hash = hashCombine(m_hash, h->m_hash);
        }
    }

    inline bool operator==(const HashValue& rhs) const noexcept = default;

    /**
     * Convert to the integer type.
     */
    constexpr operator std::uint32_t() const noexcept
    {
        return m_hash;
    }

    constexpr std::uint32_t toInt() const noexcept
    {
        return m_hash;
    }
};

/**
 * Prints the hash as 8 hexadecimal characters.
 */
KDEVPLATFORMUTIL_EXPORT QDebug operator<<(QDebug debug, const HashValue& p);

/**
 * Compute a hash value from multiple values.
 * @note HashFromValues should be preferred over combining invidual
 *       items with operator<< because it can be more efficient.
 */
class HashFromValues : public HashValue
{
protected:
    template<detail::AnyHashable... Args>
    inline std::uint32_t process(Args&&... args) noexcept
    {
        // Concatenate the args into a zero initialized buffer and hash this.
        constexpr std::size_t bytes = (sizeof(std::decay_t<Args>) + ...);
        std::uint32_t x[(bytes + 3) / 4] = {0};
        void* out = x;
        ([&]{
            std::memcpy(out, &args, sizeof(args));
            out = static_cast<std::byte*>(out) + sizeof(args);
        }(), ...);

        if constexpr (bytes <= 4) {
            return hashCombine(m_hash, x[0]);
        } else if constexpr (bytes <= 8) {
            return hashCombine(hashCombine(m_hash, x[0]), x[1]);
        } else if constexpr (bytes <= 12) {
            return hashCombine(hashCombine(hashCombine(m_hash, x[0]), x[1]), x[2]);
        } else {
            return hashCombine(m_hash, hashProcess(x, bytes, InitialSeed) ^ bytes);
        }
    }

public:
    // Derived classes are non copyable and moveable.
    HashFromValues(const HashFromValues&) = delete;
    HashFromValues(HashFromValues&&) = delete;

    template<detail::Hashable... Args>
    explicit HashFromValues(Args&&... args) noexcept
        : HashValue(tag, 0)
    {
        m_hash = this->process(std::forward<Args>(args)...);
    }

    template<detail::IsHashValue H, detail::AnyHashable... Args>
    explicit HashFromValues(H&& hash, Args&&... args)
        : HashValue(tag, hash.toInt())
    {
        m_hash = this->process(std::forward<Args>(args)...);
    }
};
}

#endif
