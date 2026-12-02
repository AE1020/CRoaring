/*
A C++ header for Roaring Bitmaps.
*/
#ifndef INCLUDE_ROARING_HH_
#define INCLUDE_ROARING_HH_

#include <algorithm>
#include <cstdarg>
#include <initializer_list>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>

#if !defined(ROARING_EXCEPTIONS)
// We assume that if __cpp_exceptions is given a positive integer
// value, then exceptions are enabled.
#if __cpp_exceptions
#define ROARING_EXCEPTIONS 1
#else
#define ROARING_EXCEPTIONS 0
#endif
#endif

#ifndef ROARING_TERMINATE
#if ROARING_EXCEPTIONS
#define ROARING_TERMINATE(_s) throw std::runtime_error(_s)
#else
#define ROARING_TERMINATE(_s) std::terminate()
#endif
#endif

// A failed allocation that a wrapper can't report through a result (a
// constructor, a copy, an operator returning a bitmap): std::bad_alloc, as
// the standard library throws, or std::terminate() without exceptions.
#ifndef ROARING_THROW_BAD_ALLOC
#if ROARING_EXCEPTIONS
#define ROARING_THROW_BAD_ALLOC() throw std::bad_alloc()
#else
#define ROARING_THROW_BAD_ALLOC() std::terminate()
#endif
#endif

// On a method that can fail to allocate: it may throw std::bad_alloc with
// exceptions, and is noexcept without them.
#if ROARING_EXCEPTIONS
#define ROARING_THROWS
#else
#define ROARING_THROWS noexcept
#endif

#define ROARING_API_NOT_IN_GLOBAL_NAMESPACE  // see remarks in roaring.h
#include <roaring/roaring.h>
#undef ROARING_API_NOT_IN_GLOBAL_NAMESPACE

#include <roaring/roaring_array.h>  // roaring::internal array functions used

// std::expected requires C++23 and a standard library that provides it.
#ifdef __has_include
#if __has_include(<version>)
#include <version>
#endif
#endif
#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L
#include <expected>
#define ROARING_HAS_STD_EXPECTED 1
#endif

namespace roaring {  // `using namespace` inside applies to this scope only

using namespace api;  // roaring.h C APIs are put in roaring::api in C++

#ifdef ROARING_HAS_STD_EXPECTED
/**
 * The error returned by getIndexExpected() when the value is not in the
 * bitmap.
 */
enum class IndexError { NotFound };
#endif

class RoaringSetBitBiDirectionalIterator;

/** DEPRECATED, use `RoaringSetBitBiDirectionalIterator`. */
using RoaringSetBitForwardIterator = RoaringSetBitBiDirectionalIterator;

/**
 * A bit of context usable with `*Bulk()` functions.
 *
 * A context may only be used with a single bitmap, and any modification to a
 * bitmap (other than modifications performed with `Bulk()` functions with the
 * context passed) will invalidate any contexts associated with that bitmap.
 */
class BulkContext {
   public:
    friend class Roaring;
    using roaring_bitmap_bulk_context_t = roaring_bulk_context_t;
    BulkContext() : context_{} {}  // context_{} zero-initializes the context

    BulkContext(const BulkContext &) = delete;
    BulkContext &operator=(const BulkContext &) = delete;
    BulkContext(BulkContext &&) noexcept = default;
    BulkContext &operator=(BulkContext &&) noexcept = default;

   private:
    roaring_bitmap_bulk_context_t context_;
};

namespace detail {
// The result of a C function that returns false if an allocation fails on a
// fallible bitmap: thrown with exceptions, returned without them.
inline bool reported(bool ok) ROARING_THROWS {
#if ROARING_EXCEPTIONS
    if (!ok) {
        ROARING_THROW_BAD_ALLOC();
    }
#endif
    return ok;
}
}  // namespace detail

class Roaring {
    // With exceptions, a failed allocation must come back from the C function
    // to be thrown, so the bitmap is fallible.  Without them it keeps its
    // setting: off, unless its owner turns it on (see setFallible()).
    void initFallible() noexcept {
#if ROARING_EXCEPTIONS
        roaring_bitmap_set_fallible(&roaring, true);
#endif
    }

   public:
    /**
     * Create an empty bitmap in the existing memory for the class.
     * The bitmap will be in the "clear" state with no auxiliary allocations.
     */
    Roaring() : roaring{} {
        // The empty constructor roaring{} silences warnings from pedantic
        // static analyzers.
        roaring_bitmap_init_cleared(&roaring);
        initFallible();
    }

    /**
     * Construct a bitmap from a list of 32-bit integer values.
     * May throw std::bad_alloc.
     */
    Roaring(size_t n, const uint32_t *data) : Roaring() {
        if (!addMany(n, data)) {
            ROARING_THROW_BAD_ALLOC();
        }
    }

    /**
     * Construct a bitmap from an initializer list.
     * May throw std::bad_alloc.
     */
    Roaring(std::initializer_list<uint32_t> l) : Roaring() {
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
    explicit Roaring(roaring_bitmap_t *s) noexcept : roaring(*s) {
        roaring_free(s);  // deallocate the passed-in pointer
        initFallible();
    }

    /**
     * Copy constructor.  The copy gets r's fallible setting, as
     * roaring_bitmap_copy() gives its result.
     * May throw std::bad_alloc.
     */
    Roaring(const Roaring &r) : Roaring() {
        // First, so that a failure is handled as r's would be.
        setFallible(r.getFallible());
        if (!roaring_bitmap_overwrite(&roaring, &r.roaring) ||
            !roaring_bitmap_set_copy_on_write(
                &roaring, roaring_bitmap_get_copy_on_write(&r.roaring))) {
            ROARING_THROW_BAD_ALLOC();
        }
    }

    /**
     * Move constructor. The moved-from object remains valid but empty, i.e.
     * it behaves as though it was just freshly constructed.
     */
    Roaring(Roaring &&r) noexcept : roaring(r.roaring) {
        //
        // !!! This clones the bits of the roaring structure to a new location
        // and then overwrites the old bits...assuming that this will still
        // work.  There are scenarios where this could break; e.g. if some of
        // those bits were pointers into the structure memory itself.  If such
        // things were possible, a roaring_bitmap_move() API would be needed.
        //
        roaring_bitmap_init_cleared(&r.roaring);
        r.initFallible();
    }

    /**
     * Construct a bitmap from a list of uint32_t values.
     * May throw std::bad_alloc.
     */
    static Roaring bitmapOf(size_t n, ...) {
        Roaring ans;
        va_list vl;
        va_start(vl, n);
        for (size_t i = 0; i < n; i++) {
            if (!ans.add(va_arg(vl, uint32_t))) {
                va_end(vl);
                ROARING_THROW_BAD_ALLOC();
            }
        }
        va_end(vl);
        return ans;
    }

    /**
     * Copies the content of the provided bitmap, and
     * discard the current content.  This bitmap keeps its fallible setting,
     * as with roaring_bitmap_overwrite().
     * May throw std::bad_alloc, leaving this bitmap valid but maybe empty.
     */
    Roaring &operator=(const Roaring &r) {
        if (!roaring_bitmap_overwrite(&roaring, &r.roaring) ||
            !roaring_bitmap_set_copy_on_write(
                &roaring, roaring_bitmap_get_copy_on_write(&r.roaring))) {
            ROARING_THROW_BAD_ALLOC();
        }
        return *this;
    }

    /**
     * Moves the content of the provided bitmap, and
     * discard the current content.
     */
    Roaring &operator=(Roaring &&r) noexcept {
        roaring_bitmap_clear(&roaring);  // free this class's allocations

        // !!! See notes in the Move Constructor regarding roaring_bitmap_move()
        //
        roaring = r.roaring;
        roaring_bitmap_init_cleared(&r.roaring);
        r.initFallible();

        return *this;
    }

    /**
     * Assignment from an initializer list.
     */
    Roaring &operator=(std::initializer_list<uint32_t> l) {
        // Delegate to move assignment operator
        *this = Roaring(l);
        return *this;
    }

    /**
     * Construct a bitmap from a list of uint32_t values.
     * E.g., bitmapOfList({1,2,3}).
     */
    static Roaring bitmapOfList(std::initializer_list<uint32_t> l) {
        Roaring ans;
        if (!ans.addMany(l.size(), l.begin())) {
            ROARING_THROW_BAD_ALLOC();
        }
        return ans;
    }

    /**
     * Whether a failed allocation is reported, instead of aborting the
     * program.
     *
     * With exceptions (ROARING_EXCEPTIONS) it is on, and a failure throws
     * std::bad_alloc.  The bitmap is then left as the comment of the C
     * function the method calls says: as it was (the strong guarantee), or
     * valid with its changes partly made (the basic guarantee).
     *
     * Without exceptions it is off, so a failure aborts.  Turned on, a method
     * that returns bool returns false, leaving the bitmap as above, and a
     * method with no such result to report it in (a constructor, an operator,
     * addChecked(), removeChecked()) calls std::terminate().  To survive a
     * failed construction without exceptions, build the bitmap with the C
     * functions, which return NULL, and adopt it with
     * Roaring(roaring_bitmap_t *).
     */
    void setFallible(bool fallible) noexcept {
        roaring_bitmap_set_fallible(&roaring, fallible);
    }

    bool getFallible() const noexcept {
        return roaring_bitmap_get_fallible(&roaring);
    }

    /**
     * Add value x
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool add(uint32_t x) ROARING_THROWS {
        return detail::reported(roaring_bitmap_add(&roaring, x));
    }

    /**
     * Add value x
     * Returns true if a new value was added, false if the value was already
     * existing.  May throw std::bad_alloc.
     */
    bool addChecked(uint32_t x) ROARING_THROWS {
        bool inserted = false;
        if (!roaring_bitmap_insert(&roaring, x, &inserted)) {
            ROARING_THROW_BAD_ALLOC();
        }
        return inserted;
    }

    /**
     * Add all values in range [min, max)
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool addRange(const uint64_t min, const uint64_t max) ROARING_THROWS {
        return detail::reported(roaring_bitmap_add_range(&roaring, min, max));
    }

    /**
     * Add all values in range [min, max]
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool addRangeClosed(const uint32_t min, const uint32_t max) ROARING_THROWS {
        return detail::reported(
            roaring_bitmap_add_range_closed(&roaring, min, max));
    }

    /**
     * Add value n_args from pointer vals
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool addMany(size_t n_args, const uint32_t *vals) ROARING_THROWS {
        return detail::reported(
            roaring_bitmap_add_many(&roaring, n_args, vals));
    }

    /**
     * Add value val, using context from a previous insert for speed
     * optimization.
     *
     * `context` will be used to store information between calls to make bulk
     * operations faster. `context` should be default-initialized before the
     * first call to this function.
     *
     * Returns true, unless an allocation fails: see setFallible().  The
     * context stays usable after a failure.
     */
    bool addBulk(BulkContext &context, uint32_t x) ROARING_THROWS {
        return detail::reported(
            roaring_bitmap_add_bulk(&roaring, &context.context_, x));
    }

    /**
     * Check if item x is present, using context from a previous insert or
     * search for speed optimization.
     *
     * `context` will be used to store information between calls to make bulk
     * operations faster. `context` should be default-initialized before the
     * first call to this function.
     */
    bool containsBulk(BulkContext &context, uint32_t x) const noexcept {
        return roaring_bitmap_contains_bulk(&roaring, &context.context_, x);
    }

    /**
     * Remove value x
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool remove(uint32_t x) ROARING_THROWS {
        return detail::reported(roaring_bitmap_remove(&roaring, x));
    }

    /**
     * Remove value x
     * Returns true if a new value was removed, false if the value was not
     * existing.  May throw std::bad_alloc.
     */
    bool removeChecked(uint32_t x) ROARING_THROWS {
        bool erased = false;
        if (!roaring_bitmap_erase(&roaring, x, &erased)) {
            ROARING_THROW_BAD_ALLOC();
        }
        return erased;
    }

    /**
     * Remove all values in range [min, max)
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool removeRange(uint64_t min, uint64_t max) ROARING_THROWS {
        return detail::reported(
            roaring_bitmap_remove_range(&roaring, min, max));
    }

    /**
     * Remove all values in range [min, max]
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool removeRangeClosed(uint32_t min, uint32_t max) ROARING_THROWS {
        return detail::reported(
            roaring_bitmap_remove_range_closed(&roaring, min, max));
    }

    /**
     * Keep only values in the half-open interval [min, max).
     * Equivalent to two consecutive removeRange calls.
     * Returns true, unless an allocation fails: see setFallible().  Then
     * the first removal may have been made.
     */
    bool mask(uint64_t min, uint64_t max) ROARING_THROWS {
        if (!removeRange(0, min)) {
            return false;
        }
        if (!isEmpty()) {
            return removeRange(max, (uint64_t)maximum() + 1);
        }
        return true;
    }

    /**
     * Keep only values in the closed interval [min, max].
     * Equivalent to two consecutive removeRangeClosed calls.
     * Returns true, unless an allocation fails: see setFallible().  Then
     * the first removal may have been made.
     */
    bool maskClosed(uint32_t min, uint32_t max) ROARING_THROWS {
        if (min > 0 && !removeRangeClosed(0, min - 1)) {
            return false;
        }
        if (!isEmpty() && max < maximum()) {
            return removeRangeClosed(max + 1, maximum());
        }
        return true;
    }

    /**
     * Clears the bitmap.
     */
    void clear() { roaring_bitmap_clear(&roaring); }

    /**
     * Returns the greatest value in the set, or 0 if the set is empty.
     */
    uint32_t maximum() const noexcept {
        return roaring_bitmap_maximum(&roaring);
    }

    /**
     * Returns the smallest value in the set, or UINT32_MAX if the set is empty.
     */
    uint32_t minimum() const noexcept {
        return roaring_bitmap_minimum(&roaring);
    }

    /**
     * Check if value x is present
     */
    bool contains(uint32_t x) const noexcept {
        return roaring_bitmap_contains(&roaring, x);
    }

    /**
     * Check if all values from x (included) to y (excluded) are present
     */
    bool containsRange(const uint64_t x, const uint64_t y) const noexcept {
        return roaring_bitmap_contains_range(&roaring, x, y);
    }

    /**
     * Check if all values from x (included) to y (included) are present.
     */
    bool containsRangeClosed(const uint32_t x,
                             const uint32_t y) const noexcept {
        return roaring_bitmap_contains_range_closed(&roaring, x, y);
    }

    /**
     * Compute the intersection between the current bitmap and the provided
     * bitmap, writing the result in the current bitmap. The provided bitmap
     * is not modified.
     *
     * Performance hint: if you are computing the intersection between several
     * bitmaps, two-by-two, it is best to start with the smallest bitmap.
     *
     * May throw std::bad_alloc, leaving this bitmap valid and holding some
     * of its old values (see roaring_bitmap_and_inplace()).
     */
    Roaring &operator&=(const Roaring &r) ROARING_THROWS {
        if (!roaring_bitmap_and_inplace(&roaring, &r.roaring)) {
            ROARING_THROW_BAD_ALLOC();
        }
        return *this;
    }

    /**
     * Compute the difference between the current bitmap and the provided
     * bitmap, writing the result in the current bitmap. The provided bitmap
     * is not modified, unless it is the current one (`r -= r` empties it).
     *
     * May throw std::bad_alloc, leaving this bitmap valid and holding some
     * of its old values (see roaring_bitmap_andnot_inplace()).
     */
    Roaring &operator-=(const Roaring &r) ROARING_THROWS {
        if (!roaring_bitmap_andnot_inplace(&roaring, &r.roaring)) {
            ROARING_THROW_BAD_ALLOC();
        }
        return *this;
    }

    /**
     * Compute the union between the current bitmap and the provided bitmap,
     * writing the result in the current bitmap. The provided bitmap is not
     * modified.
     *
     * See also the fastunion function to aggregate many bitmaps more quickly.
     *
     * May throw std::bad_alloc (see roaring_bitmap_or_inplace() for what
     * this bitmap then holds).
     */
    Roaring &operator|=(const Roaring &r) ROARING_THROWS {
        if (!roaring_bitmap_or_inplace(&roaring, &r.roaring)) {
            ROARING_THROW_BAD_ALLOC();
        }
        return *this;
    }

    /**
     * Compute the symmetric union between the current bitmap and the provided
     * bitmap, writing the result in the current bitmap. The provided bitmap
     * is not modified, unless it is the current one (`r ^= r` empties it).
     *
     * May throw std::bad_alloc (see roaring_bitmap_xor_inplace() for what
     * this bitmap then holds).
     */
    Roaring &operator^=(const Roaring &r) ROARING_THROWS {
        if (!roaring_bitmap_xor_inplace(&roaring, &r.roaring)) {
            ROARING_THROW_BAD_ALLOC();
        }
        return *this;
    }

    /**
     * Exchange the content of this bitmap with another.
     */
    void swap(Roaring &r) noexcept { std::swap(r.roaring, roaring); }

    /**
     * Get the cardinality of the bitmap (number of elements).
     */
    uint64_t cardinality() const noexcept {
        return roaring_bitmap_get_cardinality(&roaring);
    }

    /**
     * Returns true if the bitmap is empty (cardinality is zero).
     */
    bool isEmpty() const noexcept { return roaring_bitmap_is_empty(&roaring); }

    /**
     * Returns true if the bitmap is full (cardinality is uint32_t max + 1).
     * we put std::numeric_limits<>::max/min in parentheses
     * to avoid a clash with the Windows.h header under Windows.
     */
    bool isFull() const noexcept {
        return roaring_bitmap_get_cardinality(&roaring) ==
               ((uint64_t)(std::numeric_limits<uint32_t>::max)()) + 1;
    }

    /**
     * Returns true if the bitmap is subset of the other.
     */
    bool isSubset(const Roaring &r) const noexcept {
        return roaring_bitmap_is_subset(&roaring, &r.roaring);
    }

    /**
     * Returns true if the bitmap is strict subset of the other.
     */
    bool isStrictSubset(const Roaring &r) const noexcept {
        return roaring_bitmap_is_strict_subset(&roaring, &r.roaring);
    }

    /**
     * Convert the bitmap to an array. Write the output to "ans", caller is
     * responsible to ensure that there is enough memory allocated
     * (e.g., ans = new uint32[mybitmap.cardinality()];)
     */
    void toUint32Array(uint32_t *ans) const noexcept {
        roaring_bitmap_to_uint32_array(&roaring, ans);
    }
    /**
     * Write to "ans" a sorted slice of the bitmap's values: skip the first
     * "offset" values and copy up to "limit" of the values that follow. This
     * is the paginated form of toUint32Array(). The caller must ensure that
     * "ans" has room for at least "limit" values.
     */
    void rangeUint32Array(uint32_t *ans, size_t offset,
                          size_t limit) const noexcept {
        roaring_bitmap_range_uint32_array(&roaring, offset, limit, ans);
    }

    /**
     * Return true if the two bitmaps contain the same elements.
     */
    bool operator==(const Roaring &r) const noexcept {
        return roaring_bitmap_equals(&roaring, &r.roaring);
    }

    /**
     * Compute the negation of the roaring bitmap within the half-open interval
     * [range_start, range_end). Areas outside the interval are unchanged.
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool flip(uint64_t range_start, uint64_t range_end) ROARING_THROWS {
        return detail::reported(
            roaring_bitmap_flip_inplace(&roaring, range_start, range_end));
    }

    /**
     * Compute the negation of the roaring bitmap within the closed interval
     * [range_start, range_end]. Areas outside the interval are unchanged.
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool flipClosed(uint32_t range_start, uint32_t range_end) ROARING_THROWS {
        return detail::reported(roaring_bitmap_flip_inplace_closed(
            &roaring, range_start, range_end));
    }

    /**
     * Remove run-length encoding even when it is more space efficient.
     * Return whether a change was applied.  May throw std::bad_alloc.
     */
    bool removeRunCompression() ROARING_THROWS {
        bool changed = false;
        if (!roaring_bitmap_erase_run_compression(&roaring, &changed)) {
            ROARING_THROW_BAD_ALLOC();
        }
        return changed;
    }

    /**
     * Validate the structure of a bitmap read from an untrusted source.
     * Returns false and sets *reason (when not null) if it is invalid.
     */
    bool internal_validate(const char **reason = nullptr) const noexcept {
        return api::roaring_bitmap_internal_validate(&roaring, reason);
    }

    /**
     * Convert array and bitmap containers to run containers when it is more
     * efficient; also convert from run containers when more space efficient.
     *
     * Adding or removing single values (for example with add() or remove())
     * does not convert a run container back to an array or bitmap container
     * when its runs stop being the most compact encoding. Such a container can
     * then use more memory and serialized space than needed: in the worst
     * case, the runs of one 65536-value chunk can take about 128 KiB where a
     * bitmap container takes 8 KiB. Calling runOptimize() again after such
     * modifications recovers that space.
     *
     * Returns true if the result has at least one run container.  Additional
     * savings might be possible by calling shrinkToFit().
     */
    bool runOptimize() noexcept {
        return roaring_bitmap_run_optimize(&roaring);
    }

    /**
     * If needed, reallocate memory to shrink the memory usage. Returns
     * the number of bytes saved. Containers shared with other copy-on-write
     * bitmaps are skipped.
     */
    size_t shrinkToFit() noexcept {
        return roaring_bitmap_shrink_to_fit(&roaring);
    }

    /**
     * Iterate over the bitmap elements. The function iterator is called once
     * for all the values with ptr (can be NULL) as the second parameter of
     * each call.
     *
     * roaring_iterator is simply a pointer to a function that returns bool
     * (true means that the iteration should continue while false means that it
     * should stop), and takes (uint32_t,void*) as inputs.
     */
    void iterate(roaring_iterator iterator, void *ptr) const {
        roaring_iterate(&roaring, iterator, ptr);
    }

    /**
     * Selects the value at index rnk in the bitmap, where the smallest value
     * is at index 0.
     *
     * If the size of the roaring bitmap is strictly greater than rank, then
     * this function returns true and sets element to the element of given rank.
     * Otherwise, it returns false.
     */
    bool select(uint32_t rnk, uint32_t *element) const noexcept {
        return roaring_bitmap_select(&roaring, rnk, element);
    }

    /**
     * Computes the size of the intersection between two bitmaps.
     */
    uint64_t and_cardinality(const Roaring &r) const noexcept {
        return roaring_bitmap_and_cardinality(&roaring, &r.roaring);
    }

    /**
     * Check whether the two bitmaps intersect.
     */
    bool intersect(const Roaring &r) const noexcept {
        return roaring_bitmap_intersect(&roaring, &r.roaring);
    }

    /**
     * Computes the Jaccard index between two bitmaps. (Also known as the
     * Tanimoto distance,
     * or the Jaccard similarity coefficient)
     *
     * The Jaccard index is undefined if both bitmaps are empty.
     */
    double jaccard_index(const Roaring &r) const noexcept {
        return roaring_bitmap_jaccard_index(&roaring, &r.roaring);
    }

    /**
     * Computes the size of the union between two bitmaps.
     */
    uint64_t or_cardinality(const Roaring &r) const noexcept {
        return roaring_bitmap_or_cardinality(&roaring, &r.roaring);
    }

    /**
     * Computes the size of the difference (andnot) between two bitmaps.
     */
    uint64_t andnot_cardinality(const Roaring &r) const noexcept {
        return roaring_bitmap_andnot_cardinality(&roaring, &r.roaring);
    }

    /**
     * Computes the size of the symmetric difference (xor) between two
     * bitmaps.
     */
    uint64_t xor_cardinality(const Roaring &r) const noexcept {
        return roaring_bitmap_xor_cardinality(&roaring, &r.roaring);
    }

    /**
     * Returns the number of integers that are smaller or equal to x.
     * Thus the rank of the smallest element is one.  If
     * x is smaller than the smallest element, this function will return 0.
     * The rank and select functions differ in convention: this function returns
     * 1 when ranking the smallest value, but the select function returns the
     * smallest value when using index 0.
     */
    uint64_t rank(uint32_t x) const noexcept {
        return roaring_bitmap_rank(&roaring, x);
    }

    /**
     * Get `rank()` values in bulk. The values in `[begin .. end)` must be in
     * Ascending order. possible implementation: for(auto* iter = begin; iter !=
     * end; ++iter) *(ans++) = rank(*iter);
     */
    void rank_many(const uint32_t *begin, const uint32_t *end,
                   uint64_t *ans) const noexcept {
        return roaring_bitmap_rank_many(&roaring, begin, end, ans);
    }

    /**
     * Returns the index of x in the set, index start from 0.
     * If the set doesn't contain x , this function will return -1.
     * The difference with rank function is that this function will return -1
     * when x isn't in the set, but the rank function will return a
     * non-negative number.
     */
    int64_t getIndex(uint32_t x) const noexcept {
        return roaring_bitmap_get_index(&roaring, x);
    }

    /**
     * Write a bitmap to a char buffer. This is meant to be compatible with
     * the Java and Go versions. Returns how many bytes were written which
     * should be getSizeInBytes().
     *
     * Setting the portable flag to false enable a custom format that
     * can save space compared to the portable format (e.g., for very
     * sparse bitmaps).
     *
     * Boost users can serialize bitmaps in this manner:
     *
     *       BOOST_SERIALIZATION_SPLIT_FREE(Roaring)
     *       namespace boost {
     *       namespace serialization {
     *
     *       template <class Archive>
     *       void save(Archive& ar, const Roaring& bitmask,
     *          const unsigned int version) {
     *         std::size_t expected_size_in_bytes = bitmask.getSizeInBytes();
     *         std::vector<char> buffer(expected_size_in_bytes);
     *         std::size_t       size_in_bytes = bitmask.write(buffer.data());
     *
     *         ar& size_in_bytes;
     *         ar& boost::serialization::make_binary_object(buffer.data(),
     *             size_in_bytes);
     *      }
     *      template <class Archive>
     *      void load(Archive& ar, Roaring& bitmask,
     *          const unsigned int version) {
     *         std::size_t size_in_bytes = 0;
     *         ar& size_in_bytes;
     *         std::vector<char> buffer(size_in_bytes);
     *         ar&  boost::serialization::make_binary_object(buffer.data(),
     *            size_in_bytes);
     *         bitmask = Roaring::readSafe(buffer.data(), size_in_bytes);
     *      }
     *      }  // namespace serialization
     *      }  // namespace boost
     */
    size_t write(char *buf, bool portable = true) const noexcept {
        if (portable) {
            return roaring_bitmap_portable_serialize(&roaring, buf);
        } else {
            return roaring_bitmap_serialize(&roaring, buf);
        }
    }

    /**
     * Read a bitmap from a serialized version. This is meant to be compatible
     * with the Java and Go versions.
     *
     * Setting the portable flag to false enable a custom format that
     * can save space compared to the portable format (e.g., for very
     * sparse bitmaps).
     *
     * This function is unsafe in the sense that if you provide bad data,
     * many, many bytes could be read. See also readSafe.
     *
     * The function may throw std::runtime_error if a bitmap could not be read,
     * for malformed data or a failed allocation (the C function doesn't say
     * which). Note that even if it does not throw, the bitmap could still be
     * unusable if the loaded data does not match the portable Roaring
     * specification: you should ensure that the data you load come from a
     * serialized bitmap.
     */
    static Roaring read(const char *buf, bool portable = true) {
        roaring_bitmap_t *r = portable
                                  ? roaring_bitmap_portable_deserialize(buf)
                                  : roaring_bitmap_deserialize(buf);
        if (r == NULL) {
            ROARING_TERMINATE("failed alloc while reading");
        }
        return Roaring(r);
    }

    /**
     * Read a bitmap from a serialized version, reading no more than maxbytes
     * bytes.  This is meant to be compatible with the Java and Go versions.
     * The function itself is safe in the sense that it will not cause buffer
     * overflows. However, for correct operations, it is assumed that the bitmap
     * read was once serialized from a valid bitmap. If you provided an
     * incorrect input (garbage), then the bitmap read may not be in a valid
     * state and following operations may not lead to sensible results. It is
     * your responsability to ensure that the input bytes follow the format
     * specification if you want a usable bitmap:
     * https://github.com/RoaringBitmap/RoaringFormatSpec
     * In particular, the serialized array containers need to be in sorted
     * order, and the run containers should be in sorted non-overlapping order.
     * This is is guaranteed to happen when serializing an existing bitmap, but
     * not for random inputs. Note that this function assumes that your bitmap
     * was serialized in *portable* mode (which is the default with the 'write'
     * method).
     *
     * The function may throw std::runtime_error if a bitmap could not be read,
     * for malformed data or a failed allocation (the C function doesn't say
     * which). Note that even if it does not throw, the bitmap could still be
     * unusable if the loaded data does not match the portable Roaring
     * specification: you should ensure that the data you load come from a
     * serialized bitmap.
     */
    static Roaring readSafe(const char *buf, size_t maxbytes) {
        roaring_bitmap_t *r =
            roaring_bitmap_portable_deserialize_safe(buf, maxbytes);
        if (r == NULL) {
            ROARING_TERMINATE("failed alloc while reading");
        }
        return Roaring(r);
    }

    /**
     * Compute how many bytes would be read by readSafe.  Returns 0 if the
     * serialized data is invalid.
     * This is meant to be compatible with the Java and Go versions.
     */
    static size_t serializedSizeInBytesSafe(const char *buf, size_t maxbytes) {
        return roaring_bitmap_portable_deserialize_size(buf, maxbytes);
    }

    /**
     * How many bytes are required to serialize this bitmap (meant to be
     * compatible with Java and Go versions)
     *
     * Setting the portable flag to false enable a custom format that
     * can save space compared to the portable format (e.g., for very
     * sparse bitmaps).
     */
    size_t getSizeInBytes(bool portable = true) const noexcept {
        if (portable) {
            return roaring_bitmap_portable_size_in_bytes(&roaring);
        } else {
            return roaring_bitmap_size_in_bytes(&roaring);
        }
    }

    /**
     * For advanced users.
     * This function may throw std::runtime_error.
     */
    static Roaring frozenView(const char *buf, size_t length) {
        const roaring_bitmap_t *s = roaring_bitmap_frozen_view(buf, length);
        if (s == NULL) {
            ROARING_TERMINATE("failed to read frozen bitmap");
        }
        Roaring r;
        r.roaring = *s;
        r.initFallible();
        return r;
    }

    /**
     * For advanced users; see roaring_bitmap_portable_deserialize_frozen.
     * This function may throw std::runtime_error.
     */
    static Roaring portableDeserializeFrozen(const char *buf) {
        const roaring_bitmap_t *s =
            roaring_bitmap_portable_deserialize_frozen(buf);
        if (s == NULL) {
            ROARING_TERMINATE("failed to read portable frozen bitmap");
        }
        Roaring r;
        r.roaring = *s;
        r.initFallible();
        return r;
    }

    /**
     * For advanced users.
     */
    void writeFrozen(char *buf) const noexcept {
        roaring_bitmap_frozen_serialize(&roaring, buf);
    }

    /**
     * For advanced users.
     */
    size_t getFrozenSizeInBytes() const noexcept {
        return roaring_bitmap_frozen_size_in_bytes(&roaring);
    }

    /**
     * Computes the intersection between two bitmaps and returns new bitmap.
     * The current bitmap and the provided bitmap are unchanged.
     *
     * Performance hint: if you are computing the intersection between several
     * bitmaps, two-by-two, it is best to start with the smallest bitmap.
     * Consider also using the operator &= to avoid needlessly creating
     * many temporary bitmaps.
     * This function may throw std::bad_alloc.
     */
    Roaring operator&(const Roaring &o) const {
        roaring_bitmap_t *r = roaring_bitmap_and(&roaring, &o.roaring);
        if (r == NULL) {
            ROARING_THROW_BAD_ALLOC();
        }
        return Roaring(r);
    }

    /**
     * Computes the difference between two bitmaps and returns new bitmap.
     * The current bitmap and the provided bitmap are unchanged.
     * This function may throw std::bad_alloc.
     */
    Roaring operator-(const Roaring &o) const {
        roaring_bitmap_t *r = roaring_bitmap_andnot(&roaring, &o.roaring);
        if (r == NULL) {
            ROARING_THROW_BAD_ALLOC();
        }
        return Roaring(r);
    }

    /**
     * Computes the union between two bitmaps and returns new bitmap.
     * The current bitmap and the provided bitmap are unchanged.
     * This function may throw std::bad_alloc.
     */
    Roaring operator|(const Roaring &o) const {
        roaring_bitmap_t *r = roaring_bitmap_or(&roaring, &o.roaring);
        if (r == NULL) {
            ROARING_THROW_BAD_ALLOC();
        }
        return Roaring(r);
    }

    /**
     * Computes the symmetric union between two bitmaps and returns new bitmap.
     * The current bitmap and the provided bitmap are unchanged.
     * This function may throw std::bad_alloc.
     */
    Roaring operator^(const Roaring &o) const {
        roaring_bitmap_t *r = roaring_bitmap_xor(&roaring, &o.roaring);
        if (r == NULL) {
            ROARING_THROW_BAD_ALLOC();
        }
        return Roaring(r);
    }

    /**
     * Whether or not we apply copy and write.  Turning it off unshares any
     * shared containers; if that fails, it stays on.
     * Returns true, unless an allocation fails: see setFallible().
     */
    bool setCopyOnWrite(bool val) ROARING_THROWS {
        return detail::reported(
            roaring_bitmap_set_copy_on_write(&roaring, val));
    }

    /**
     * Print the content of the bitmap
     */
    void printf() const noexcept { roaring_bitmap_printf(&roaring); }

    /**
     * Print the content of the bitmap into a string
     * May throw std::bad_alloc.
     */
    std::string toString() const ROARING_THROWS {
        // A loop rather than iterate(), so that a std::bad_alloc from the
        // string doesn't have to unwind through C code.
        std::string str{};  // The empty constructor silences warnings from
                            // pedantic static analyzers.
        char first_char = '{';
        roaring_uint32_iterator_t it;
        roaring_iterator_init(&roaring, &it);
        for (; it.has_value; roaring_uint32_iterator_advance(&it)) {
            str += first_char;
            str += std::to_string(it.current_value);
            first_char = ',';
        }
        if (first_char == '{') {
            str = '{';
        }
        str += '}';
        return str;
    }

    /**
     * Whether or not copy and write is active.
     */
    bool getCopyOnWrite() const noexcept {
        return roaring_bitmap_get_copy_on_write(&roaring);
    }

    /**
     * Computes the logical or (union) between "n" bitmaps (referenced by a
     * pointer).
     * This function may throw std::bad_alloc.
     */
    static Roaring fastunion(size_t n, const Roaring **inputs) {
        const roaring_bitmap_t **x =
            roaring_typed_malloc_n(const roaring_bitmap_t *, n);
        if (x == NULL) {
            ROARING_THROW_BAD_ALLOC();
        }
        for (size_t k = 0; k < n; ++k) x[k] = &inputs[k]->roaring;

        roaring_bitmap_t *c_ans = roaring_bitmap_or_many(n, x);
        if (c_ans == NULL) {
            roaring_free(x);
            ROARING_THROW_BAD_ALLOC();
        }
        Roaring ans(c_ans);
        roaring_free(x);
        return ans;
    }

    /**
     * Destructor.  By contract, calling roaring_bitmap_clear() is enough to
     * release all auxiliary memory used by the structure.
     */
    ~Roaring() {
        if (!(roaring.high_low_container.flags & ROARING_FLAG_FROZEN)) {
            roaring_bitmap_clear(&roaring);
        } else {
            // The roaring member variable copies the `roaring_bitmap_t` and
            // nested `roaring_array_t` structures by value and is freed in the
            // constructor, however the underlying memory arena used for the
            // container data is not freed with it. Here we derive the arena
            // pointer from the second arena allocation in
            // `roaring_bitmap_frozen_view` and free it as well.
            roaring_bitmap_free(
                (roaring_bitmap_t *)((char *)
                                         roaring.high_low_container.containers -
                                     sizeof(roaring_bitmap_t)));
        }
    }

    friend class RoaringSetBitBiDirectionalIterator;
    typedef RoaringSetBitBiDirectionalIterator const_iterator;
    typedef RoaringSetBitBiDirectionalIterator const_bidirectional_iterator;

    /**
     * Returns an iterator that can be used to access the position of the set
     * bits. The running time complexity of a full scan is proportional to the
     * number of set bits: be aware that if you have long strings of 1s, this
     * can be very inefficient.
     *
     * It can be much faster to use the toArray method if you want to retrieve
     * the set bits.
     */
    const_iterator begin() const;

    /**
     * Returns a past-the-end iterator bound to this bitmap.
     * Decrementing it yields the last value.
     *
     * Returned by value, like begin(). Each call is independent and refers
     * to this bitmap.
     */
    const_iterator end() const;

    roaring_bitmap_t roaring;
};

/**
 * Used to go through the set bits. Not optimally fast, but convenient.
 */
class RoaringSetBitBiDirectionalIterator final {
   public:
    typedef std::bidirectional_iterator_tag iterator_category;
    typedef uint32_t *pointer;
    typedef uint32_t &reference_type;
    typedef uint32_t value_type;
    typedef int32_t difference_type;
    typedef RoaringSetBitBiDirectionalIterator type_of_iterator;

    explicit RoaringSetBitBiDirectionalIterator(const Roaring &parent,
                                                bool exhausted = false) {
        if (exhausted) {
            i.parent = &parent.roaring;
            i.container_index = INT32_MAX;
            i.has_value = false;
            i.current_value = UINT32_MAX;
        } else {
            roaring_iterator_init(&parent.roaring, &i);
        }
    }

    /**
     * Provides the location of the set bit.
     */
    value_type operator*() const { return i.current_value; }

    bool operator<(const type_of_iterator &o) const {
        if (!i.has_value) return false;
        if (!o.i.has_value) return true;
        return i.current_value < *o;
    }

    bool operator<=(const type_of_iterator &o) const {
        if (!o.i.has_value) return true;
        if (!i.has_value) return false;
        return i.current_value <= *o;
    }

    bool operator>(const type_of_iterator &o) const {
        if (!o.i.has_value) return false;
        if (!i.has_value) return true;
        return i.current_value > *o;
    }

    bool operator>=(const type_of_iterator &o) const {
        if (!i.has_value) return true;
        if (!o.i.has_value) return false;
        return i.current_value >= *o;
    }

    type_of_iterator &operator++() {  // ++i, must returned inc. value
        roaring_uint32_iterator_advance(&i);
        return *this;
    }

    type_of_iterator operator++(int) {  // i++, must return orig. value
        RoaringSetBitBiDirectionalIterator orig(*this);
        roaring_uint32_iterator_advance(&i);
        return orig;
    }

    /**
     * Move the iterator to the first value >= val.
     * Return true if there is such a value.
     */
    bool move_equalorlarger(value_type val) {
        return roaring_uint32_iterator_move_equalorlarger(&i, val);
    }

    /** DEPRECATED, use `move_equalorlarger`.*/
    CROARING_DEPRECATED void equalorlarger(uint32_t val) {
        roaring_uint32_iterator_move_equalorlarger(&i, val);
    }

    /**
     * Reads up to ${count} ranges into ${buf}. Returns the number of ranges
     * read. See roaring_uint32_iterator_read_ranges for full semantics.
     */
    size_t read_ranges(roaring_uint32_range_closed_t *buf, size_t count) {
        return roaring_uint32_iterator_read_ranges(&i, buf, count);
    }

    /**
     * Reads up to ${count} ranges in reverse into ${buf}. Returns the number
     * of ranges read. See roaring_uint32_iterator_read_prev_ranges for full
     * semantics.
     */
    size_t read_prev_ranges(roaring_uint32_range_closed_t *buf, size_t count) {
        return roaring_uint32_iterator_read_prev_ranges(&i, buf, count);
    }

    type_of_iterator &operator--() {  // prefix --
        roaring_uint32_iterator_previous(&i);
        return *this;
    }

    type_of_iterator operator--(int) {  // postfix --
        RoaringSetBitBiDirectionalIterator orig(*this);
        roaring_uint32_iterator_previous(&i);
        return orig;
    }

    bool operator==(const RoaringSetBitBiDirectionalIterator &o) const {
        return i.current_value == *o && i.has_value == o.i.has_value;
    }

    bool operator!=(const RoaringSetBitBiDirectionalIterator &o) const {
        return i.current_value != *o || i.has_value != o.i.has_value;
    }

    roaring_uint32_iterator_t i{};  // The empty constructor silences warnings
                                    // from pedantic static analyzers.
};

inline RoaringSetBitBiDirectionalIterator Roaring::begin() const {
    return RoaringSetBitBiDirectionalIterator(*this);
}

inline RoaringSetBitBiDirectionalIterator Roaring::end() const {
    return RoaringSetBitBiDirectionalIterator(*this, true);
}

}  // namespace roaring

#endif /* INCLUDE_ROARING_HH_ */
