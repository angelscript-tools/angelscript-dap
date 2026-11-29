// MIT Licensed
// see https://github.com/Paril/angelscript-debugger

#pragma once

#include <algorithm>
#include <angelscript.h>
#include <array>
#include <cassert>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

BEGIN_AS_NAMESPACE

/**
 * @brief Tests whole-path equality after folding case and treating slash directions alike.
 * @param[in] a First path or section spelling.
 * @param[in] b Second path or section spelling.
 * @return True if both paths match, including when both are empty.
 */
inline bool PathEqualsCaseInsensitive(std::string_view a, std::string_view b)
{
    if (a.length() != b.length())
        return false;
    for (size_t i = 0; i < a.length(); ++i)
    {
        char ca = (a[i] == '\\') ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(a[i])));
        char cb = (b[i] == '\\') ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(b[i])));
        if (ca != cb)
            return false;
    }
    return true;
}

/**
 * @brief Tests a path suffix after folding case and treating slash directions alike.
 * @param[in] full Path to search.
 * @param[in] suffix Text to match at the end of the path.
 * @return True for a matching suffix. An empty suffix always matches.
 */
inline bool PathEndsWithCaseInsensitive(std::string_view full, std::string_view suffix)
{
    if (full.length() < suffix.length())
        return false;
    size_t offset = full.length() - suffix.length();
    for (size_t i = 0; i < suffix.length(); ++i)
    {
        char ca = (full[offset + i] == '\\')
                      ? '/'
                      : static_cast<char>(std::tolower(static_cast<unsigned char>(full[offset + i])));
        char cb = (suffix[i] == '\\') ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(suffix[i])));
        if (ca != cb)
            return false;
    }
    return true;
}

/**
 * @brief Matches paths by equality or by a suffix beginning at a directory boundary.
 * @param[in] pathA First path, possibly an engine section name.
 * @param[in] pathB Second path, possibly a client path.
 * @return True if the paths match in either order. Empty paths never match.
 */
inline bool PathMatchesSection(std::string_view pathA, std::string_view pathB)
{
    if (pathA.empty() || pathB.empty())
        return false;

    if (PathEqualsCaseInsensitive(pathA, pathB))
        return true;

    if (pathA.length() > pathB.length())
    {
        size_t offset = pathA.length() - pathB.length();
        if (PathEndsWithCaseInsensitive(pathA, pathB))
        {
            char prevChar = pathA[offset - 1];
            if (prevChar == '/' || prevChar == '\\')
                return true;
        }
    }
    else if (pathB.length() > pathA.length())
    {
        size_t offset = pathB.length() - pathA.length();
        if (PathEndsWithCaseInsensitive(pathB, pathA))
        {
            char prevChar = pathB[offset - 1];
            if (prevChar == '/' || prevChar == '\\')
                return true;
        }
    }

    return false;
}

namespace fmt = std;

#if ANGELSCRIPT_VERSION >= 23900
/** @brief Stores an enum value returned by the 64-bit engine API. */
using asIDBEnumValue = asINT64;
#else
/** @brief Stores an enum value returned by older versions of the engine API. */
using asIDBEnumValue = int;
#endif

/**
 * @brief Carries a successful result or a borrowed error message.
 * @tparam T Payload type for successful results.
 * @warning Keep the error text alive for any result that references it.
 */
template <typename T> struct asIDBExpected
{
  private:
    std::variant<std::string_view, T> data;

  public:
    /** @brief Creates a failed result with a generic diagnostic. */
    constexpr asIDBExpected() : data("unknown error")
    {
    }

    /**
     * @brief Creates a failed result that borrows its diagnostic text.
     * @param[in] v Error message to expose to the caller.
     */
    constexpr asIDBExpected(const std::string_view v) : data(std::in_place_index<0>, v)
    {
    }

    /**
     * @brief Creates a successful result by moving the payload.
     * @param[in,out] v Value used to initialize the result.
     */
    constexpr asIDBExpected(T&& v) : data(std::in_place_index<1>, std::move(v))
    {
    }

    /**
     * @brief Creates a successful result by copying the payload.
     * @param[in] v Value used to initialize the result.
     */
    constexpr asIDBExpected(const T& v) : data(std::in_place_index<1>, v)
    {
    }

    /**
     * @brief Converts a standalone error into a failed result of this payload type.
     * @param[in] v Error wrapper whose diagnostic view is retained.
     */
    constexpr asIDBExpected(asIDBExpected<void>&& v);

    asIDBExpected(const asIDBExpected<T>&) = default;
    asIDBExpected(asIDBExpected<T>&&) = default;
    asIDBExpected& operator=(const asIDBExpected<T>&) = default;
    asIDBExpected& operator=(asIDBExpected<T>&&) = default;

    /**
     * @brief Replaces the stored state by copying in a successful payload.
     * @param[in] v Value to store on success.
     * @return This result after assignment.
     */
    constexpr asIDBExpected& operator=(const T& v)
    {
        data = v;
        return *this;
    }

    /**
     * @brief Replaces the stored state by moving in a successful payload.
     * @param[in,out] v Value to store on success.
     * @return This result after assignment.
     */
    constexpr asIDBExpected& operator=(T&& v)
    {
        data = std::move(v);
        return *this;
    }

    constexpr bool has_value() const
    {
        return data.index() == 1;
    }
    constexpr explicit operator bool() const
    {
        return has_value();
    }

    /**
     * @brief Accesses the diagnostic associated with a failed operation.
     * @return A borrowed diagnostic view, which can be empty if the supplied message was empty.
     * @warning Call only when the result holds an error.
     */
    constexpr const std::string_view& error() const
    {
        return std::get<0>(data);
    }
    /**
     * @brief Accesses the successful payload for reading.
     * @return A reference to the payload stored in this result.
     * @warning Call only when the result holds a value. The reference depends on the stored payload's lifetime.
     */
    constexpr const T& value() const
    {
        return std::get<1>(data);
    }
    /**
     * @brief Accesses the successful payload for modification.
     * @return A mutable reference to the payload stored in this result.
     * @warning Call only when the result holds a value. The reference depends on the stored payload's lifetime.
     */
    constexpr T& value()
    {
        return std::get<1>(data);
    }
};

/**
 * @brief Carries an error for conversion to a result of any payload type.
 * @warning Keep the referenced diagnostic text alive while the wrapper or a result derived from it is in use.
 */
template <> struct asIDBExpected<void>
{
  private:
    std::string_view err;

  public:
    /** @brief Creates an error wrapper with a generic diagnostic. */
    constexpr asIDBExpected() : err("unknown error")
    {
    }

    /**
     * @brief Wraps a borrowed error message.
     * @param[in] v Diagnostic to retain as a view.
     */
    constexpr asIDBExpected(const std::string_view v) : err(v)
    {
    }

    /**
     * @brief Exposes the diagnostic for conversion to another result type.
     * @return The stored view, which can be empty if the supplied message was empty.
     */
    constexpr const std::string_view& error() const
    {
        return err;
    }
};

template <typename T>
constexpr asIDBExpected<T>::asIDBExpected(asIDBExpected<void>&& v) : data(std::in_place_index<0>, v.error())
{
}

template <class E> asIDBExpected(E) -> asIDBExpected<void>;

/**
 * @brief Stores an AngelScript value outside the context's original storage.
 * @note Construction copies primitive and value objects and retains references for handles and registered type
 *     metadata.
 * @warning The engine must remain valid while the stored value can be used or released.
 */
struct asIDBValue
{
  public:
    /** @brief Points to the borrowed engine used for value copies, releases, and type sizes. */
    asIScriptEngine* engine = nullptr;
    /** @brief Records the AngelScript type, or zero when this wrapper holds no value. */
    int typeId = 0;
    /** @brief Holds retained metadata for a registered type when available. */
    asITypeInfo* type = nullptr;

    /**
     * @brief Stores primitive bytes or the managed object pointer in overlapping storage.
     * @note Interpret the storage according to typeId. The typed primitive members overlay the bytes copied into
     *     u64, whose address GetPointer returns for primitive types.
     */
    union
    {
        asBYTE u8;
        asWORD u16;
        asDWORD u32;
        /** @brief Holds the backing bytes used to copy primitive values. */
        asQWORD u64;
        float flt;
        double dbl;
        /** @brief Points to the copied value object or the target of a retained handle. */
        void* obj;
    } value{};

    /** @brief Creates an empty wrapper with a zero type ID. */
    asIDBValue() = default;
    /**
     * @brief Captures an AngelScript value from its current storage.
     * @param[in] engine Engine that owns the type metadata and manages script objects.
     * @param[in] ptr Address of the source value, handle slot, or reference storage.
     * @param[in] typeId AngelScript type ID, or zero to create an empty wrapper.
     * @param[in] reference Whether to dereference ptr once before reading the value.
     */
    asIDBValue(asIScriptEngine* engine, void* ptr, int typeId, bool reference = false);
    /**
     * @brief Copies a stored value or retains another reference to a handle target.
     * @param[in] other Wrapper containing the source value.
     */
    asIDBValue(const asIDBValue& other);
    /**
     * @brief Transfers the stored value and clears the source's type ID.
     * @param[in,out] other Wrapper from which to take the value.
     */
    asIDBValue(asIDBValue&& other) noexcept;

    /**
     * @brief Copies a stored value into this wrapper or retains its handle target.
     * @param[in] other Wrapper containing the source value.
     * @return This wrapper after assignment.
     * @warning Release any existing value before assignment. The assignment does not release it.
     */
    asIDBValue& operator=(const asIDBValue& other);
    /**
     * @brief Takes ownership of another wrapper's stored value.
     * @param[in,out] other Source wrapper, which becomes empty when it contains a value.
     * @return This wrapper after assignment.
     * @warning Release any existing value before assignment. The assignment does not release it.
     */
    asIDBValue& operator=(asIDBValue&& other) noexcept;

    /** @brief Releases the held object and type references when present. */
    ~asIDBValue();
    /** @brief Releases the held object and type references and clears the stored value. */
    void Release();

    /**
     * @brief Checks whether the wrapper has a nonzero AngelScript type ID.
     * @note A typed null handle passes this check even though GetPointer() returns a null target by default.
     */
    bool IsValid() const
    {
        return typeId != 0;
    }

    /**
     * @brief Exposes the wrapper's primitive storage, object address, or handle slot.
     * @tparam T Type used to interpret the returned address.
     * @param[in] as_reference Whether to return a handle's slot instead of its target.
     * @return A borrowed address, or null if the wrapper is empty or the requested object pointer is null.
     */
    template <typename T> T* GetPointer(bool as_reference = false) const
    {
        if (typeId == 0)
            return nullptr;
        else if (typeId & asTYPEID_MASK_OBJECT)
        {
            if ((typeId & asTYPEID_OBJHANDLE) && as_reference)
                return reinterpret_cast<T*>(const_cast<void**>(&value.obj));
            return reinterpret_cast<T*>(value.obj);
        }
        return reinterpret_cast<T*>(const_cast<asQWORD*>(&value.u64));
    }

    /**
     * @brief Reports the engine's size for the recorded script type.
     * @return The type size in bytes, or zero if the wrapper is empty.
     */
    size_t GetSize() const
    {
        if (typeId == 0)
            return 0;
        else if (type)
            return type->GetSize();
        else
            return engine->GetSizeOfPrimitiveType(typeId);
    }

    /**
     * @brief Supplies the stored object or primitive to a prepared context argument.
     * @param[in,out] ctx Prepared context receiving the argument.
     * @param[in] index Zero-based argument position.
     * @note Unsupported types throw when C++ exceptions are enabled and otherwise leave the argument unchanged.
     */
    void SetArgument(asIScriptContext* ctx, asUINT index) const;
};

/**
 * @brief Discovers and executes AngelScript foreach methods on a borrowed object.
 * @warning Keep the object and engine metadata alive. Before executing iterator methods, check IsValid() and
 *     supply a context ready for nested execution. Begin(), Next(), End(), and Value() ignore the results of
 *     Prepare() and Execute(). Treat returned values as meaningful only after successful execution.
 * @warning Begin() and Next() require successful preparation and execution. If execution fails or suspends, or
 *     preparation fails, they can access unavailable return storage before the caller can check the context state.
 */
class asIDBObjectIteratorHelper
{
  public:
    /** @brief Points to the borrowed type that declares the iteration methods. */
    asITypeInfo* type;
    /** @brief Points to the object used as the receiver of each method. */
    void* obj;
    /** @brief Points to the methods for initialization, termination, and advancement. */
    asIScriptFunction *opForBegin, *opForEnd, *opForNext;
    /** @brief Lists the value-producing methods in foreach value index order. */
    std::vector<asIScriptFunction*> opForValues;

    /** @brief Points to the registered iterator type when it has metadata. */
    asITypeInfo* iteratorType = nullptr;
    /** @brief Records the type returned by the initialization method. */
    int iteratorTypeId = 0;

    /** @brief Carries a validation diagnostic when one was recorded. */
    std::string_view error;

    /**
     * @brief Finds the required iteration methods and the available value methods.
     * @param[in] type Engine metadata to search for foreach methods.
     * @param[in] obj Object to use as the receiver during iteration.
     */
    asIDBObjectIteratorHelper(asITypeInfo* type, void* obj);

    /**
     * @brief Tests whether a usable iteration setup was found.
     * @return True if the helper retained an opForBegin method after validation.
     */
    constexpr bool IsValid() const
    {
        return opForBegin != nullptr;
    }
    constexpr explicit operator bool() const
    {
        return IsValid();
    }

    /**
     * @brief Invokes opForBegin and captures its return as the initial iterator value.
     * @param[in,out] ctx Context used to prepare and execute the method.
     * @return The captured iterator value.
     */
    asIDBValue Begin(asIScriptContext* ctx) const;
    /**
     * @brief Executes the selected foreach value method and leaves its result on the context.
     * @param[in,out] ctx Context used to prepare and execute the method and read its return.
     * @param[in] val Current iterator passed as the first argument.
     * @param[in] index Zero-based position in opForValues, which must exist.
     * @warning Check that the context state is asEXECUTION_FINISHED before reading its return value.
     */
    void Value(asIScriptContext* ctx, const asIDBValue& val, size_t index) const;
    /**
     * @brief Executes opForNext to advance the iterator.
     * @param[in,out] ctx Context used to prepare and execute the method.
     * @param[in] val Current iterator passed as the first argument.
     * @return The captured next iterator value.
     */
    asIDBValue Next(asIScriptContext* ctx, const asIDBValue& val) const;
    /**
     * @brief Executes opForEnd to test the iterator for termination.
     * @param[in,out] ctx Context used to prepare and execute the method.
     * @param[in] val Current iterator passed as the first argument.
     * @return True when the method reports the end of iteration.
     */
    bool End(asIScriptContext* ctx, const asIDBValue& val) const;

    /**
     * @brief Counts iterations, stopping after at most 10,000 advances.
     * @param[in,out] ctx Context used to execute the foreach methods with its state pushed and popped.
     * @return Number of iterations counted, or zero if the iterator starts at the end.
     */
    size_t CalculateLength(asIScriptContext* ctx) const;

  private:
    bool Validate();
};

/* -*- mode: c; c-file-style: "k&r" -*-

  strnatcmp.c -- Perform 'natural order' comparisons of strings in C.
  Copyright (C) 2000, 2004 by Martin Pool <mbp sourcefrog net>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/
/**
 * @brief Orders strings using numeric runs, with optional ASCII case folding.
 * @tparam case_sensitive Whether to distinguish ASCII letter case.
 */
template <bool case_sensitive = true> struct asIDBNatCmp
{
    /**
     * @brief Recognizes ASCII digits for numeric runs.
     * @param[in] a Byte to classify.
     * @return True for bytes from '0' through '9'.
     */
    static constexpr bool nat_isdigit(char a)
    {
        return a >= '0' && a <= '9';
    }

    /**
     * @brief Recognizes the ASCII whitespace skipped by the natural comparison.
     * @param[in] a Byte to classify.
     * @return True for space, tab, carriage return, or newline.
     */
    static constexpr bool nat_isspace(char a)
    {
        return a == ' ' || a == '\n' || a == '\r' || a == '\t';
    }

    /**
     * @brief Folds ASCII lowercase letters for case-insensitive comparison.
     * @param[in] a Byte to fold.
     * @return Its uppercase form for ASCII lowercase letters, or the byte unchanged.
     */
    static constexpr char nat_toupper(char a)
    {
        if (a >= 'a' && a <= 'z')
            return a - ('a' - 'A');
        return a;
    }

    /**
     * @brief Orders digit runs by length, using the first differing digit to break equal-length ties.
     * @param[in] a Beginning of the first digit run.
     * @param[in] b Beginning of the second digit run.
     * @return Negative if the first run sorts earlier, positive if later, or zero for equivalent runs.
     */
    static constexpr int compare_right(const char* a, const char* b)
    {
        int bias = 0;

        /* The longest run of digits wins.  That aside, the greatest
       value wins, but we can't know that it will until we've scanned
       both numbers to know that they have the same magnitude, so we
       remember it in BIAS. */
        for (;; a++, b++)
        {
            if (!nat_isdigit(*a) && !nat_isdigit(*b))
                return bias;
            else if (!nat_isdigit(*a))
                return -1;
            else if (!nat_isdigit(*b))
                return +1;
            else if (*a < *b)
            {
                if (!bias)
                    bias = -1;
            }
            else if (*a > *b)
            {
                if (!bias)
                    bias = +1;
            }
            else if (!*a && !*b)
                return bias;
        }

        return 0;
    }

    /**
     * @brief Orders digit runs by the first differing digit, or by length if their common prefix matches.
     * @param[in] a Beginning of the first digit run.
     * @param[in] b Beginning of the second digit run.
     * @return Negative if the first run sorts earlier, positive if later, or zero for equivalent runs.
     */
    static constexpr int compare_left(const char* a, const char* b)
    {
        /* Compare two left-aligned numbers: the first to have a
           different value wins. */
        for (;; a++, b++)
        {
            if (!nat_isdigit(*a) && !nat_isdigit(*b))
                return 0;
            else if (!nat_isdigit(*a))
                return -1;
            else if (!nat_isdigit(*b))
                return +1;
            else if (*a < *b)
                return -1;
            else if (*a > *b)
                return +1;
        }

        return 0;
    }

    /**
     * @brief Compares NUL-terminated strings using natural ordering of numeric runs.
     * @param[in] a First string to compare.
     * @param[in] b Second string to compare.
     * @return Negative if the first string sorts earlier, positive if later, or zero for equivalent strings.
     */
    constexpr inline int operator()(const char* a, const char* b) const
    {
        int ai, bi;
        char ca, cb;
        int fractional, result;

        ai = bi = 0;
        while (1)
        {
            ca = a[ai];
            cb = b[bi];

            /* skip over leading spaces or zeros */
            while (nat_isspace(ca))
                ca = a[++ai];

            while (nat_isspace(cb))
                cb = b[++bi];

            /* process run of digits */
            if (nat_isdigit(ca) && nat_isdigit(cb))
            {
                fractional = (ca == '0' || cb == '0');

                if (fractional)
                {
                    if ((result = compare_left(a + ai, b + bi)) != 0)
                        return result;
                }
                else
                {
                    if ((result = compare_right(a + ai, b + bi)) != 0)
                        return result;
                }
            }

            if (!ca && !cb)
            {
                /* The strings compare the same.  Perhaps the caller
                       will want to call strcmp to break the tie. */
                return 0;
            }

            if constexpr (!case_sensitive)
            {
                ca = nat_toupper(ca);
                cb = nat_toupper(cb);
            }

            if (ca < cb)
                return -1;
            else if (ca > cb)
                return +1;

            ++ai;
            ++bi;
        }
    }

    /**
     * @brief Uses natural ordering to test whether the first string sorts earlier.
     * @param[in] a First string to compare.
     * @param[in] b Second string to compare.
     * @return 1 if the first string sorts earlier, or 0 otherwise.
     * @warning The comparison reads through a NUL terminator without observing view lengths.
     */
    constexpr inline int operator()(const std::string_view& a, const std::string_view& b) const
    {
        return asIDBNatCmp<case_sensitive>()(a.data(), b.data()) < 0;
    }

    /**
     * @brief Uses natural ordering to test whether the first string sorts earlier.
     * @param[in] a First string to compare.
     * @param[in] b Second string to compare.
     * @return 1 if the first string sorts earlier, or 0 otherwise.
     */
    constexpr inline int operator()(const std::string& a, const std::string& b) const
    {
        return asIDBNatCmp<case_sensitive>()(a.c_str(), b.c_str()) < 0;
    }
};

/** @brief Selects natural comparison with ASCII case folding. */
using asIDBNatICmp = asIDBNatCmp<false>;

/**
 * @brief Provides a predicate for sorting strings in natural order.
 * @tparam case_sensitive Whether to distinguish ASCII letter case.
 */
template <bool case_sensitive = true> struct asIDBNatLess
{
    /**
     * @brief Tests whether the first string precedes the second in natural order.
     * @param[in] a First NUL-terminated string to compare.
     * @param[in] b Second NUL-terminated string to compare.
     * @return True if the first string sorts earlier.
     */
    constexpr inline bool operator()(const char* a, const char* b) const
    {
        return asIDBNatCmp<case_sensitive>()(a, b) < 0;
    }

    /**
     * @brief Tests whether the first string precedes the second in natural order.
     * @param[in] a First string to compare.
     * @param[in] b Second string to compare.
     * @return True if the first string sorts earlier.
     * @warning The comparison reads through a NUL terminator without observing view lengths.
     */
    constexpr inline bool operator()(const std::string_view& a, const std::string_view& b) const
    {
        return asIDBNatCmp<case_sensitive>()(a.data(), b.data()) < 0;
    }

    /**
     * @brief Tests whether the first string precedes the second in natural order.
     * @param[in] a First string to compare.
     * @param[in] b Second string to compare.
     * @return True if the first string sorts earlier.
     */
    constexpr inline bool operator()(const std::string& a, const std::string& b) const
    {
        return asIDBNatCmp<case_sensitive>()(a.c_str(), b.c_str()) < 0;
    }
};

/** @brief Selects the natural less-than predicate with ASCII case folding. */
using asIDBNatILess = asIDBNatLess<false>;

/*
MIT License

Copyright (c) 2019 Tobias Locker

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

Derived from the base64 library by the copyright holder named above.
*/

namespace base64
{

namespace detail
{

inline constexpr char padding_char{'='};

#if !defined(__LITTLE_ENDIAN__) && !defined(__BIG_ENDIAN__)
#if (defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__) ||                                             \
    (defined(__BYTE_ORDER) && __BYTE_ORDER == __BIG_ENDIAN) || (defined(_BYTE_ORDER) && _BYTE_ORDER == _BIG_ENDIAN) || \
    (defined(BYTE_ORDER) && BYTE_ORDER == BIG_ENDIAN) ||                                                               \
    (defined(__sun) && defined(__SVR4) && defined(_BIG_ENDIAN)) || defined(__ARMEB__) || defined(__THUMBEB__) ||       \
    defined(__AARCH64EB__) || defined(_MIBSEB) || defined(__MIBSEB) || defined(__MIBSEB__) || defined(_M_PPC)
#define __BIG_ENDIAN__
#elif (defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__) || /* gcc */                              \
    (defined(__BYTE_ORDER) && __BYTE_ORDER == __LITTLE_ENDIAN)                  /* linux header */                     \
    || (defined(_BYTE_ORDER) && _BYTE_ORDER == _LITTLE_ENDIAN) ||                                                      \
    (defined(BYTE_ORDER) && BYTE_ORDER == LITTLE_ENDIAN) /* mingw header */ ||                                         \
    (defined(__sun) && defined(__SVR4) && defined(_LITTLE_ENDIAN)) || /* solaris */                                    \
    defined(__ARMEL__) || defined(__THUMBEL__) || defined(__AARCH64EL__) || defined(_MIPSEL) || defined(__MIPSEL) ||   \
    defined(__MIPSEL__) || defined(_M_IX86) || defined(_M_X64) || defined(_M_IA64) || /* msvc for intel processors */  \
    defined(_M_ARM) /* msvc code on arm executes in little endian mode */
#define __LITTLE_ENDIAN__
#endif
#endif

#if !defined(__LITTLE_ENDIAN__) & !defined(__BIG_ENDIAN__)
#error "UNKNOWN Platform / endianness. Configure endianness explicitly."
#endif

std::array<char, 256> constexpr encode_table_0 = {
    'A', 'A', 'A', 'A', 'B', 'B', 'B', 'B', 'C', 'C', 'C', 'C', 'D', 'D', 'D', 'D', 'E', 'E', 'E', 'E', 'F', 'F',
    'F', 'F', 'G', 'G', 'G', 'G', 'H', 'H', 'H', 'H', 'I', 'I', 'I', 'I', 'J', 'J', 'J', 'J', 'K', 'K', 'K', 'K',
    'L', 'L', 'L', 'L', 'M', 'M', 'M', 'M', 'N', 'N', 'N', 'N', 'O', 'O', 'O', 'O', 'P', 'P', 'P', 'P', 'Q', 'Q',
    'Q', 'Q', 'R', 'R', 'R', 'R', 'S', 'S', 'S', 'S', 'T', 'T', 'T', 'T', 'U', 'U', 'U', 'U', 'V', 'V', 'V', 'V',
    'W', 'W', 'W', 'W', 'X', 'X', 'X', 'X', 'Y', 'Y', 'Y', 'Y', 'Z', 'Z', 'Z', 'Z', 'a', 'a', 'a', 'a', 'b', 'b',
    'b', 'b', 'c', 'c', 'c', 'c', 'd', 'd', 'd', 'd', 'e', 'e', 'e', 'e', 'f', 'f', 'f', 'f', 'g', 'g', 'g', 'g',
    'h', 'h', 'h', 'h', 'i', 'i', 'i', 'i', 'j', 'j', 'j', 'j', 'k', 'k', 'k', 'k', 'l', 'l', 'l', 'l', 'm', 'm',
    'm', 'm', 'n', 'n', 'n', 'n', 'o', 'o', 'o', 'o', 'p', 'p', 'p', 'p', 'q', 'q', 'q', 'q', 'r', 'r', 'r', 'r',
    's', 's', 's', 's', 't', 't', 't', 't', 'u', 'u', 'u', 'u', 'v', 'v', 'v', 'v', 'w', 'w', 'w', 'w', 'x', 'x',
    'x', 'x', 'y', 'y', 'y', 'y', 'z', 'z', 'z', 'z', '0', '0', '0', '0', '1', '1', '1', '1', '2', '2', '2', '2',
    '3', '3', '3', '3', '4', '4', '4', '4', '5', '5', '5', '5', '6', '6', '6', '6', '7', '7', '7', '7', '8', '8',
    '8', '8', '9', '9', '9', '9', '+', '+', '+', '+', '/', '/', '/', '/'};

std::array<char, 256> constexpr encode_table_1 = {
    'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V',
    'W', 'X', 'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r',
    's', 't', 'u', 'v', 'w', 'x', 'y', 'z', '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '+', '/', 'A', 'B',
    'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X',
    'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r', 's', 't',
    'u', 'v', 'w', 'x', 'y', 'z', '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '+', '/', 'A', 'B', 'C', 'D',
    'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z',
    'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r', 's', 't', 'u', 'v',
    'w', 'x', 'y', 'z', '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '+', '/', 'A', 'B', 'C', 'D', 'E', 'F',
    'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z', 'a', 'b',
    'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r', 's', 't', 'u', 'v', 'w', 'x',
    'y', 'z', '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '+', '/'};

} // namespace detail

/**
 * @brief Encodes a contiguous range of bytes using the Base64 alphabet and padding.
 * @tparam OutputBuffer Owning byte buffer type used for the result.
 * @tparam InputIterator Iterator into the contiguous input byte storage.
 * @param[in] begin Iterator to the first input byte.
 * @param[in] end Iterator one past the last input byte.
 * @return The encoded bytes, with '=' padding as needed.
 * @warning Pass a nonempty range because the implementation takes the addresses of the first input and output elements.
 */
template <class OutputBuffer, class InputIterator>
inline OutputBuffer encode_into(InputIterator begin, InputIterator end)
{
    typedef std::decay_t<decltype(*begin)> input_value_type;
    static_assert(std::is_same_v<input_value_type, char> || std::is_same_v<input_value_type, signed char> ||
                  std::is_same_v<input_value_type, unsigned char> || std::is_same_v<input_value_type, std::byte>);
    typedef typename OutputBuffer::value_type output_value_type;
    static_assert(std::is_same_v<output_value_type, char> || std::is_same_v<output_value_type, signed char> ||
                  std::is_same_v<output_value_type, unsigned char> || std::is_same_v<output_value_type, std::byte>);
    const size_t binarytextsize = end - begin;
    const size_t encodedsize = (binarytextsize / 3 + (binarytextsize % 3 > 0)) << 2;
    OutputBuffer encoded(encodedsize, detail::padding_char);

    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&*begin);
    char* currEncoding = reinterpret_cast<char*>(&encoded[0]);

    for (size_t i = binarytextsize / 3; i; --i)
    {
        const uint8_t t1 = *bytes++;
        const uint8_t t2 = *bytes++;
        const uint8_t t3 = *bytes++;
        *currEncoding++ = detail::encode_table_0[t1];
        *currEncoding++ = detail::encode_table_1[((t1 & 0x03) << 4) | ((t2 >> 4) & 0x0F)];
        *currEncoding++ = detail::encode_table_1[((t2 & 0x0F) << 2) | ((t3 >> 6) & 0x03)];
        *currEncoding++ = detail::encode_table_1[t3];
    }

    switch (binarytextsize % 3)
    {
    case 0:
    {
        break;
    }
    case 1:
    {
        const uint8_t t1 = bytes[0];
        *currEncoding++ = detail::encode_table_0[t1];
        *currEncoding++ = detail::encode_table_1[(t1 & 0x03) << 4];
        // *currEncoding++ = detail::padding_char;
        // *currEncoding++ = detail::padding_char;
        break;
    }
    case 2:
    {
        const uint8_t t1 = bytes[0];
        const uint8_t t2 = bytes[1];
        *currEncoding++ = detail::encode_table_0[t1];
        *currEncoding++ = detail::encode_table_1[((t1 & 0x03) << 4) | ((t2 >> 4) & 0x0F)];
        *currEncoding++ = detail::encode_table_1[(t2 & 0x0F) << 2];
        // *currEncoding++ = detail::padding_char;
        break;
    }
    default:
    {
#if __cpp_exceptions
        throw std::runtime_error{"Invalid base64 encoded data"};
#else
        break;
#endif
    }
    }

    return encoded;
}

/**
 * @brief Encodes the bytes of a view into a caller-selected buffer type.
 * @tparam OutputBuffer Owning byte buffer type used for the result.
 * @param[in] data Nonempty byte sequence to encode.
 * @return The Base64 representation with '=' padding as needed.
 */
template <class OutputBuffer> inline OutputBuffer encode_into(std::string_view data)
{
    return encode_into<OutputBuffer>(std::begin(data), std::end(data));
}

/**
 * @brief Encodes a byte sequence as Base64 text.
 * @param[in] data Nonempty byte sequence to encode.
 * @return The encoded text with '=' padding as needed.
 */
inline std::string to_base64(std::string_view data)
{
    return encode_into<std::string>(std::begin(data), std::end(data));
}
} // namespace base64

END_AS_NAMESPACE
