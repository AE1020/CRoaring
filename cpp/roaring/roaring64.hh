/**
 * A C++ header for ART-based 64-bit Roaring Bitmaps.
 *
 * Reference (format specification) :
 * https://github.com/RoaringBitmap/RoaringFormatSpec#extention-for-64-bit-implementations
 */
#ifndef INCLUDE_ROARING_ROARING64_HH_
#define INCLUDE_ROARING_ROARING64_HH_

#include <algorithm>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <utility>

#include <roaring/roaring64.h>

#include "roaring.hh"

namespace roaring {

/**
 * Const bidirectional iterator over a Roaring64.
 */
class Roaring64ConstIterator {
   public:
    typedef std::bidirectional_iterator_tag iterator_category;
    typedef uint64_t value_type;
    typedef std::ptrdiff_t difference_type;
    typedef void pointer;
    typedef uint64_t reference;

    /**
     * Create an iterator over a bitmap.
     * Begin if `first` is true, otherwise end.
     */

    explicit Roaring64ConstIterator(const api::roaring64_bitmap_t* r,
                                    bool first = true)
        : parent(r), it(first ? api::roaring64_iterator_create(r) : nullptr) {
        if (first && it == nullptr) {
            ROARING_THROW_BAD_ALLOC();
        }
    }

    Roaring64ConstIterator() : parent(nullptr), it(nullptr) {}

    Roaring64ConstIterator(const Roaring64ConstIterator& o)
        : parent(o.parent),
          it(o.it == nullptr ? nullptr : api::roaring64_iterator_copy(o.it)) {
        if (o.it != nullptr && it == nullptr) {
            ROARING_THROW_BAD_ALLOC();
        }
    }

    // On a failed allocation this iterator is unchanged.
    Roaring64ConstIterator& operator=(const Roaring64ConstIterator& o) {
        if (this != &o) {
            api::roaring64_iterator_t* copy = nullptr;
            if (o.it != nullptr) {
                copy = api::roaring64_iterator_copy(o.it);
                if (copy == nullptr) {
                    ROARING_THROW_BAD_ALLOC();
                }
            }
            if (it != nullptr) {
                api::roaring64_iterator_free(it);
            }
            parent = o.parent;
            it = copy;
        }
        return *this;
    }

    Roaring64ConstIterator(Roaring64ConstIterator&& o) noexcept
        : parent(o.parent), it(o.it) {
        o.it = nullptr;
    }

    Roaring64ConstIterator& operator=(Roaring64ConstIterator&& o) noexcept {
        if (this != &o) {
            if (it != nullptr) {
                api::roaring64_iterator_free(it);
            }
            parent = o.parent;
            it = o.it;
            o.it = nullptr;
        }
        return *this;
    }

    ~Roaring64ConstIterator() {
        if (it != nullptr) {
            api::roaring64_iterator_free(it);
        }
    }

    /** Returns the current value. Precondition: the iterator is not at end. */
    uint64_t operator*() const { return api::roaring64_iterator_value(it); }

    Roaring64ConstIterator& operator++() {
        if (it != nullptr && api::roaring64_iterator_has_value(it)) {
            api::roaring64_iterator_advance(it);
        }
        return *this;
    }

    /** Postfix increment. Returns the pre-increment position. */
    Roaring64ConstIterator operator++(int) {
        Roaring64ConstIterator orig(*this);
        ++(*this);
        return orig;
    }

    Roaring64ConstIterator& operator--() {
        if (it == nullptr) {
            // End holds no handle yet; create one at the parent's last value
            it = api::roaring64_iterator_create_last(parent);
            if (it == nullptr) {
                ROARING_THROW_BAD_ALLOC();
            }
        } else {
            api::roaring64_iterator_previous(it);
        }
        return *this;
    }

    /** Postfix decrement. Returns the pre-decrement position. */
    Roaring64ConstIterator operator--(int) {
        Roaring64ConstIterator orig(*this);
        --(*this);
        return orig;
    }

    bool operator==(const Roaring64ConstIterator& o) const {
        bool a = atEnd();
        bool b = o.atEnd();
        if (a || b) {
            return a == b;
        }
        return api::roaring64_iterator_value(it) ==
               api::roaring64_iterator_value(o.it);
    }

    bool operator!=(const Roaring64ConstIterator& o) const {
        return !(*this == o);
    }

   private:
    bool atEnd() const {
        return it == nullptr || !api::roaring64_iterator_has_value(it);
    }

    const api::roaring64_bitmap_t* parent;
    api::roaring64_iterator_t* it;
};

class Roaring64 {
    typedef api::roaring64_bitmap_t roaring64_bitmap_t;

    // As in Roaring: with exceptions the bitmap is fallible, so that a failed
    // allocation comes back to be thrown.  Without them it keeps its setting.
    void initFallible() noexcept {
#if ROARING_EXCEPTIONS
        api::roaring64_bitmap_set_fallible(roaring, true);
#endif
    }

   public:
    /**
     * Create an empty bitmap.
     * May throw std::bad_alloc.
     */
    Roaring64() : roaring(api::roaring64_bitmap_create()) {
        if (roaring == nullptr) {
            ROARING_THROW_BAD_ALLOC();
        }
        initFallible();
    }

    /**
     * Construct a bitmap from a list of 64-bit integer values.
     * May throw std::bad_alloc.
     */
    Roaring64(size_t n, const uint64_t* data) : Roaring64() {
        if (!addMany(n, data)) {
            ROARING_THROW_BAD_ALLOC();
        }
    }

    /**
     * Construct a bitmap from an initializer list.
     * May throw std::bad_alloc.
     */
    Roaring64(std::initializer_list<uint64_t> l) : Roaring64() {
        if (!addMany(l.size(), l.begin())) {
            ROARING_THROW_BAD_ALLOC();
        }
    }

    /**
     * Construct a roaring object by taking control of a malloc()'d C struct.
     *
     * Passing a NULL pointer is unsafe.
     * The pointer to the C struct will be invalid after the call.
     */
    explicit Roaring64(roaring64_bitmap_t* s) noexcept : roaring(s) {
        initFallible();
    }

    /**
     * Copy constructor.  The copy gets r's fallible setting, as
     * roaring64_bitmap_copy() gives its result.
     * May throw std::bad_alloc.
     */
    Roaring64(const Roaring64& r)
        : roaring(api::roaring64_bitmap_copy(r.roaring)) {
        if (roaring == nullptr) {
            ROARING_THROW_BAD_ALLOC();
        }
    }

    /**
     * Move constructor. The moved-from bitmap is left in a null state and may
     * only be destroyed or assigned to.
     */
    Roaring64(Roaring64&& r) noexcept : roaring(r.roaring) {
        r.roaring = nullptr;
    }

    /**
     * Copy assignment operator.  This bitmap keeps its fallible setting.
     * May throw std::bad_alloc, leaving this bitmap as it was.
     */
    Roaring64& operator=(const Roaring64& r) {
        if (this != &r) {
            if (roaring != nullptr && !getFallible()) {
                // A failure aborts, as for this bitmap.
                api::roaring64_bitmap_overwrite(roaring, r.roaring);
                return *this;
            }
            // Copied into a new bitmap with this one's setting, so that a
            // failure leaves this bitmap as it was.
            Roaring64 copy;
            if (roaring != nullptr) {
                copy.setFallible(getFallible());
            }
            if (!api::roaring64_bitmap_overwrite(copy.roaring, r.roaring)) {
                ROARING_THROW_BAD_ALLOC();
            }
            std::swap(roaring, copy.roaring);
        }
        return *this;
    }

    /**
     * Move assignment operator.
     */
    Roaring64& operator=(Roaring64&& r) noexcept {
        if (this != &r) {
            if (roaring != nullptr) {
                api::roaring64_bitmap_free(roaring);
            }
            roaring = r.roaring;
            r.roaring = nullptr;
        }
        return *this;
    }

    ~Roaring64() {
        if (roaring != nullptr) {
            api::roaring64_bitmap_free(roaring);
        }
    }

    /**
     * Construct a bitmap from a list of uint64_t values.
     */
    static Roaring64 bitmapOf(size_t n, ...) {
        Roaring64 ans;
        va_list vl;
        va_start(vl, n);
        for (size_t i = 0; i < n; i++) {
            if (!ans.add(va_arg(vl, uint64_t))) {
                va_end(vl);
                ROARING_THROW_BAD_ALLOC();
            }
        }
        va_end(vl);
        return ans;
    }

    /**
     * Construct a bitmap from a list of uint64_t values.
     * E.g., bitmapOfList({1,2,3}).
     */
    static Roaring64 bitmapOfList(std::initializer_list<uint64_t> l) {
        Roaring64 ans;
        if (!ans.addMany(l.size(), l.begin())) {
            ROARING_THROW_BAD_ALLOC();
        }
        return ans;
    }

    /**
     * Whether a failed allocation is reported, instead of aborting the
     * program: see Roaring::setFallible(), which works the same way.
     */
    void setFallible(bool fallible) noexcept {
        api::roaring64_bitmap_set_fallible(roaring, fallible);
    }

    bool getFallible() const noexcept {
        return api::roaring64_bitmap_get_fallible(roaring);
    }

    /**
     * Adds value x.
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool add(uint64_t x) ROARING_THROWS {
        return detail::reported(api::roaring64_bitmap_add(roaring, x));
    }

    /**
     * Adds value x.
     * Returns true if a new value was added, false if the value was already
     * present.  May throw std::bad_alloc.
     */
    bool addChecked(uint64_t x) ROARING_THROWS {
        bool inserted = false;
        if (!api::roaring64_bitmap_insert(roaring, x, &inserted)) {
            ROARING_THROW_BAD_ALLOC();
        }
        return inserted;
    }

    /**
     * Adds all values in the half-open interval [min, max).
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool addRange(uint64_t min, uint64_t max) ROARING_THROWS {
        return detail::reported(
            api::roaring64_bitmap_add_range(roaring, min, max));
    }

    /**
     * Adds all values in the closed interval [min, max].
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool addRangeClosed(uint64_t min, uint64_t max) ROARING_THROWS {
        return detail::reported(
            api::roaring64_bitmap_add_range_closed(roaring, min, max));
    }

    /**
     * Adds 'n_args' values from the contiguous memory range starting at 'vals'.
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool addMany(size_t n_args, const uint64_t* vals) ROARING_THROWS {
        return detail::reported(
            api::roaring64_bitmap_add_many(roaring, n_args, vals));
    }

    /**
     * Removes value x.
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool remove(uint64_t x) ROARING_THROWS {
        return detail::reported(api::roaring64_bitmap_remove(roaring, x));
    }

    /**
     * Removes value x.
     * Returns true if the value was removed, false if the value was not
     * present.  May throw std::bad_alloc.
     */
    bool removeChecked(uint64_t x) ROARING_THROWS {
        bool erased = false;
        if (!api::roaring64_bitmap_erase(roaring, x, &erased)) {
            ROARING_THROW_BAD_ALLOC();
        }
        return erased;
    }

    /**
     * Removes all values in the half-open interval [min, max).
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool removeRange(uint64_t min, uint64_t max) ROARING_THROWS {
        return detail::reported(
            api::roaring64_bitmap_remove_range(roaring, min, max));
    }

    /**
     * Removes all values in the closed interval [min, max].
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool removeRangeClosed(uint64_t min, uint64_t max) ROARING_THROWS {
        return detail::reported(
            api::roaring64_bitmap_remove_range_closed(roaring, min, max));
    }

    /**
     * Clears the bitmap.
     */
    void clear() noexcept { api::roaring64_bitmap_clear(roaring); }

    /**
     * Returns the largest value in the set, or 0 if empty.
     */
    uint64_t maximum() const noexcept {
        return api::roaring64_bitmap_maximum(roaring);
    }

    /**
     * Returns the smallest value in the set, or UINT64_MAX if the set is empty.
     */
    uint64_t minimum() const noexcept {
        return api::roaring64_bitmap_minimum(roaring);
    }

    /**
     * Check if value x is present
     */
    bool contains(uint64_t x) const noexcept {
        return api::roaring64_bitmap_contains(roaring, x);
    }

    /**
     * Returns true if all values in the half-open interval [min, max) are
     * present. An empty interval is always contained.
     */
    bool containsRange(uint64_t min, uint64_t max) const noexcept {
        return api::roaring64_bitmap_contains_range(roaring, min, max);
    }

    /**
     * Returns true if all values in the closed interval [min, max] are present.
     * An empty interval is always contained.
     */
    bool containsRangeClosed(uint64_t min, uint64_t max) const noexcept {
        return api::roaring64_bitmap_contains_range_closed(roaring, min, max);
    }

    /**
     * Compute the intersection of the current bitmap and the provided bitmap,
     * writing the result in the current bitmap. The provided bitmap is not
     * modified.

     *
     * May throw std::bad_alloc, leaving this bitmap valid and holding some
     * of its old values (see roaring64_bitmap_and_inplace()).
     */
    Roaring64& operator&=(const Roaring64& r) ROARING_THROWS {
        if (!api::roaring64_bitmap_and_inplace(roaring, r.roaring)) {
            ROARING_THROW_BAD_ALLOC();
        }
        return *this;
    }

    /**
     * Compute the difference between the current bitmap and the provided
     * bitmap, writing the result in the current bitmap. The provided bitmap is
     * not modified, unless it is the current one (`r -= r` empties it).

     *
     * May throw std::bad_alloc, leaving this bitmap valid and holding some
     * of its old values (see roaring64_bitmap_andnot_inplace()).
     */
    Roaring64& operator-=(const Roaring64& r) ROARING_THROWS {
        if (!api::roaring64_bitmap_andnot_inplace(roaring, r.roaring)) {
            ROARING_THROW_BAD_ALLOC();
        }
        return *this;
    }

    /**
     * Compute the union of the current bitmap and the provided bitmap, writing
     * the result in the current bitmap. The provided bitmap is not modified.

     *
     * May throw std::bad_alloc (see roaring64_bitmap_or_inplace() for what
     * this bitmap then holds).
     */
    Roaring64& operator|=(const Roaring64& r) ROARING_THROWS {
        if (!api::roaring64_bitmap_or_inplace(roaring, r.roaring)) {
            ROARING_THROW_BAD_ALLOC();
        }
        return *this;
    }

    /**
     * Compute the XOR of the current bitmap and the provided bitmap, writing
     * the result in the current bitmap. The provided bitmap is not modified,
     * unless it is the current one (`r ^= r` empties it).

     *
     * May throw std::bad_alloc (see roaring64_bitmap_xor_inplace() for what
     * this bitmap then holds).
     */
    Roaring64& operator^=(const Roaring64& r) ROARING_THROWS {
        if (!api::roaring64_bitmap_xor_inplace(roaring, r.roaring)) {
            ROARING_THROW_BAD_ALLOC();
        }
        return *this;
    }

    /**
     * Exchange the content of this bitmap with another.
     */
    void swap(Roaring64& r) noexcept { std::swap(roaring, r.roaring); }

    /**
     * Get the cardinality of the bitmap (number of elements).
     */
    uint64_t cardinality() const noexcept {
        return api::roaring64_bitmap_get_cardinality(roaring);
    }

    /**
     * Returns true if the bitmap is empty (cardinality is zero).
     */
    bool isEmpty() const noexcept {
        return api::roaring64_bitmap_is_empty(roaring);
    }

    /**
     * Iterates over the values in increasing order, calling iterator once for
     * each value until it returns false. To visit all values, the iterator
     * function should always return true.
     *
     * The roaring_iterator64 parameter is a pointer to a function that
     * returns bool (true means that the iteration should continue while false
     * means that it should stop), and takes (uint64_t element, void* ptr) as
     * inputs.
     */
    void iterate(api::roaring_iterator64 iterator, void* ptr) const {
        api::roaring64_bitmap_iterate(roaring, iterator, ptr);
    }

    /**
     * Selects the value at index rnk in the bitmap, where the smallest value
     * is at index 0. If rnk < cardinality(), returns true and sets *element to
     * the value of the given rank. Otherwise, returns false.
     */
    bool select(uint64_t rnk, uint64_t* element) const noexcept {
        return api::roaring64_bitmap_select(roaring, rnk, element);
    }

    /**
     * Returns the number of values that are smaller or equal to x. Thus the
     * rank of the smallest value is one. The rank and select functions differ
     * in convention: this function returns 1 when ranking the smallest value,
     * but the select function returns the smallest value when using index 0.
     */
    uint64_t rank(uint64_t x) const noexcept {
        return api::roaring64_bitmap_rank(roaring, x);
    }

    /**
     * Returns the index of x in the set, where the smallest value is at index
     * 0, or -1 if the set does not contain x. Unlike rank(), this tells
     * whether x is present.
     *
     * The result is only meaningful if the bitmap has fewer than 2^63
     * elements. When std::expected is available (C++23), getIndexExpected()
     * has no such limit.
     */
    int64_t getIndex(uint64_t x) const noexcept {
        uint64_t index;
        if (!api::roaring64_bitmap_get_index(roaring, x, &index)) {
            return -1;
        }
        return static_cast<int64_t>(index);
    }

#ifdef ROARING_HAS_STD_EXPECTED
    /**
     * Returns the index of x in the set, where the smallest value is at index
     * 0, or IndexError::NotFound if the set does not contain x. Unlike
     * getIndex(), the index is unsigned, so it is correct for any number of
     * elements. Only available when the standard library provides
     * std::expected (C++23).
     */
    std::expected<uint64_t, IndexError> getIndexExpected(
        uint64_t x) const noexcept {
        uint64_t index;
        if (!api::roaring64_bitmap_get_index(roaring, x, &index)) {
            return std::unexpected(IndexError::NotFound);
        }
        return index;
    }
#endif

    /**
     * Returns true if the bitmap is a subset of the other.
     */
    bool isSubset(const Roaring64& r) const noexcept {
        return api::roaring64_bitmap_is_subset(roaring, r.roaring);
    }

    /**
     * Returns true if the bitmap is a strict subset of the other.
     */
    bool isStrictSubset(const Roaring64& r) const noexcept {
        return api::roaring64_bitmap_is_strict_subset(roaring, r.roaring);
    }

    /**
     * Computes the size of the intersection between two bitmaps.
     */
    uint64_t and_cardinality(const Roaring64& r) const noexcept {
        return api::roaring64_bitmap_and_cardinality(roaring, r.roaring);
    }

    /**
     * Check whether the two bitmaps intersect.
     */
    bool intersect(const Roaring64& r) const noexcept {
        return api::roaring64_bitmap_intersect(roaring, r.roaring);
    }

    /**
     * Computes the Jaccard index between two bitmaps (also known as the
     * Tanimoto distance or the Jaccard similarity coefficient). The Jaccard
     * index is undefined if both bitmaps are empty.
     */
    double jaccard_index(const Roaring64& r) const noexcept {
        return api::roaring64_bitmap_jaccard_index(roaring, r.roaring);
    }

    /**
     * Computes the size of the union between two bitmaps.
     */
    uint64_t or_cardinality(const Roaring64& r) const noexcept {
        return api::roaring64_bitmap_or_cardinality(roaring, r.roaring);
    }

    /**
     * Computes the size of the difference (andnot) between two bitmaps.
     */
    uint64_t andnot_cardinality(const Roaring64& r) const noexcept {
        return api::roaring64_bitmap_andnot_cardinality(roaring, r.roaring);
    }

    /**
     * Computes the size of the symmetric difference (xor) between two
     * bitmaps.
     */
    uint64_t xor_cardinality(const Roaring64& r) const noexcept {
        return api::roaring64_bitmap_xor_cardinality(roaring, r.roaring);
    }

    /**
     * Return true if the two bitmaps contain the same elements.
     */
    bool operator==(const Roaring64& r) const noexcept {
        return api::roaring64_bitmap_equals(roaring, r.roaring);
    }

    /**
     * Computes the intersection between two bitmaps and returns new bitmap.
     * The current bitmap and the provided bitmap are unchanged.
     * May throw std::bad_alloc.
     */
    Roaring64 operator&(const Roaring64& o) const {
        roaring64_bitmap_t* result =
            api::roaring64_bitmap_and(roaring, o.roaring);
        if (result == nullptr) {
            ROARING_THROW_BAD_ALLOC();
        }
        return Roaring64(result);
    }

    /**
     * Computes the difference between two bitmaps and returns new bitmap.
     * The current bitmap and the provided bitmap are unchanged.
     * May throw std::bad_alloc.
     */
    Roaring64 operator-(const Roaring64& o) const {
        roaring64_bitmap_t* result =
            api::roaring64_bitmap_andnot(roaring, o.roaring);
        if (result == nullptr) {
            ROARING_THROW_BAD_ALLOC();
        }
        return Roaring64(result);
    }

    /**
     * Computes the union between two bitmaps and returns new bitmap.
     * The current bitmap and the provided bitmap are unchanged.
     * May throw std::bad_alloc.
     */
    Roaring64 operator|(const Roaring64& o) const {
        roaring64_bitmap_t* result =
            api::roaring64_bitmap_or(roaring, o.roaring);
        if (result == nullptr) {
            ROARING_THROW_BAD_ALLOC();
        }
        return Roaring64(result);
    }

    /**
     * Computes the symmetric union between two bitmaps and returns new bitmap.
     * The current bitmap and the provided bitmap are unchanged.
     * May throw std::bad_alloc.
     */
    Roaring64 operator^(const Roaring64& o) const {
        roaring64_bitmap_t* result =
            api::roaring64_bitmap_xor(roaring, o.roaring);
        if (result == nullptr) {
            ROARING_THROW_BAD_ALLOC();
        }
        return Roaring64(result);
    }

    /**
     * Computes the negation of the bitmap within the half-open interval
     * [min, max). Areas outside the interval are unchanged.
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool flip(uint64_t min, uint64_t max) ROARING_THROWS {
        return detail::reported(
            api::roaring64_bitmap_flip_inplace(roaring, min, max));
    }

    /**
     * Computes the negation of the bitmap within the closed interval
     * [min, max]. Areas outside the interval are unchanged.
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool flipClosed(uint64_t min, uint64_t max) ROARING_THROWS {
        return detail::reported(
            api::roaring64_bitmap_flip_closed_inplace(roaring, min, max));
    }

    /**
     * Remove run-length encoding even when it is more space efficient.
     * Return whether a change was applied.  May throw std::bad_alloc.
     */
    bool removeRunCompression() ROARING_THROWS {
        bool changed = false;
        if (!api::roaring64_bitmap_erase_run_compression(roaring, &changed)) {
            ROARING_THROW_BAD_ALLOC();
        }
        return changed;
    }

    /**
     * Convert array and bitmap containers to run containers when it is more
     * efficient; also convert from run containers when more space efficient.
     * Returns true if the result has at least one run container.
     * Additional savings might be possible by calling shrinkToFit().
     */
    bool runOptimize() noexcept {
        return api::roaring64_bitmap_run_optimize(roaring);
    }

    /**
     * If needed, reallocate memory to shrink the memory usage.
     * Returns the number of bytes saved.
     */
    size_t shrinkToFit() noexcept {
        return api::roaring64_bitmap_shrink_to_fit(roaring);
    }

    /**
     * How many bytes are required to serialize this bitmap.
     */
    size_t getSizeInBytes() const noexcept {
        return api::roaring64_bitmap_portable_size_in_bytes(roaring);
    }

    /**
     * Write a bitmap to a char buffer, which should refer to at least
     * getSizeInBytes() allocated bytes. Returns how many bytes were written.
     * Only the portable format is supported.
     *
     * Writing needs a small working array: if allocating it fails, returns 0
     * (see setFallible()).
     */
    size_t write(char* buf) const ROARING_THROWS {
        size_t written = api::roaring64_bitmap_portable_serialize(roaring, buf);
#if ROARING_EXCEPTIONS
        if (written == 0) {  // a serialized bitmap is never empty
            ROARING_THROW_BAD_ALLOC();
        }
#endif
        return written;
    }

    /**
     * Read a bitmap from a serialized version, placing no limit on how many
     * bytes are read. See also readSafe. May throw std::runtime_error, for
     * malformed data or a failed allocation.
     */
    static Roaring64 read(const char* buf) { return readSafe(buf, SIZE_MAX); }

    /**
     * Read a bitmap from a serialized version, reading no more than maxbytes
     * bytes. The result is usable only if the input follows the format
     * specification. May throw std::runtime_error, for malformed data or a
     * failed allocation (the C function doesn't say which).
     */
    static Roaring64 readSafe(const char* buf, size_t maxbytes) {
        roaring64_bitmap_t* result =
            api::roaring64_bitmap_portable_deserialize_safe(buf, maxbytes);
        if (result == nullptr) {
            ROARING_TERMINATE("failed alloc while reading");
        }
        return Roaring64(result);
    }

    /**
     * Compute how many bytes would be read by readSafe. Returns 0 if the
     * serialized data is invalid.
     */
    static size_t serializedSizeInBytesSafe(const char* buf, size_t maxbytes) {
        return api::roaring64_bitmap_portable_deserialize_size(buf, maxbytes);
    }

    /**
     * Read a bitmap from a portable serialized buffer as a read-only view of
     * the container payloads. See
     * roaring64_bitmap_portable_deserialize_frozen(): the buffer must outlive
     * the returned bitmap, which must not be modified, and untrusted input
     * should be checked with internal_validate() before use.
     *
     * Terminates (ROARING_TERMINATE) if the buffer cannot be read, which
     * covers both a malformed buffer and an allocation failure.
     */
    static Roaring64 readSafeFrozen(const char* buf, size_t maxbytes) {
        roaring64_bitmap_t* result =
            api::roaring64_bitmap_portable_deserialize_frozen(buf, maxbytes);
        if (result == nullptr) {
            ROARING_TERMINATE("failed to read frozen portable bitmap");
        }
        return Roaring64(result);
    }

    /**
     * Validate the structure of a bitmap read from an untrusted source.
     * Returns false and sets *reason (when not null) if it is invalid.
     */
    bool internal_validate(const char** reason = nullptr) const noexcept {
        return api::roaring64_bitmap_internal_validate(roaring, reason);
    }

    typedef Roaring64ConstIterator const_iterator;

    /**
     * Return an iterator over the bitmap values, ordered from smallest to
     * largest.
     */
    const_iterator begin() const { return const_iterator(roaring, true); }

    /**
     * Return a past-the-end iterator. Decrementing it yields the last value.
     */
    const_iterator end() const { return const_iterator(roaring, false); }

    /**
     * Write the values of the bitmap, in sorted order, to `ans`. The caller is
     * responsible for allocating space for cardinality() values.
     */
    void toArray(uint64_t* ans) const noexcept {
        api::roaring64_bitmap_to_uint64_array(roaring, ans);
    }

   private:
    roaring64_bitmap_t* roaring;
};

}  // namespace roaring

#endif  // INCLUDE_ROARING_ROARING64_HH_
