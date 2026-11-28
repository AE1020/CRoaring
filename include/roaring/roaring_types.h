/*
    Shared type definitions used across the CRoaring public API and internal
    components.

    This file centralizes common typedefs and small structs that are referenced
    by multiple headers, including iterator callback signatures, roaring array
    metadata, statistics structures, and compatibility types used to bridge the
    C and C++ builds.
*/

#ifndef ROARING_TYPES_H
#define ROARING_TYPES_H

#include <stdbool.h>
#include <stdint.h>

#include <roaring/portability.h>  // plus https://needful.metaeducation.com/

BEGIN_ROARING_EXPORTS
#ifdef __cplusplus
namespace roaring {
namespace internal {
#endif

/**
 * When building .c files as C++, there's added compile-time checking if the
 * container types are derived from a `container_t` base class.  Will behave
 * compatibly with C structs, due to the "Empty Base Class Optimization":
 *
 * https://en.cppreference.com/w/cpp/language/ebo
 */
#if ROARING_CPP_ENHANCED  // means no `extern "C"` in BEGIN_ROARING_EXPORTS
struct croaring_container_t {};  // w/extern "C" would warn C/C++ size mismatch
#else
typedef void croaring_container_t;  // so container_t* is just void* in C
#endif
typedef croaring_container_t container_t;  // namespaced in C++

#define ROARING_FLAG_COW UINT8_C(0x1)
#define ROARING_FLAG_FROZEN UINT8_C(0x2)
// 64-bit only: ART node arrays alias a frozen buffer (do not art_free).
#define ROARING_FLAG_FROZEN_ART UINT8_C(0x4)
// A failed allocation is reported to the caller instead of aborting (see
// roaring_bitmap_set_fallible()).  A setting of the bitmap's owner, not part
// of its contents: it is never serialized.
#define ROARING_FLAG_FALLIBLE UINT8_C(0x8)

#ifdef __cplusplus
}  // end namespace internal (but still in namespace roaring)
using internal::croaring_container_t;  // use scoped to this namespace block
namespace api {                        // begin API namespace
#endif

/**
 * Roaring arrays are array-based key-value pairs having containers as values
 * and 16-bit integer keys. A roaring bitmap  might be implemented as such.
 */

// parallel arrays.  Element sizes quite different.
// Alternative is array
// of structs.  Which would have better
// cache performance through binary searches?

typedef struct roaring_array_s {
    int32_t size;
    int32_t allocation_size;
    croaring_container_t **containers; /* use container_t in internal files */
    uint16_t *keys;
    uint8_t *typecodes;
    uint8_t flags;
} roaring_array_t;

typedef bool (*roaring_iterator)(uint32_t value, void *param);
typedef bool (*roaring_iterator64)(uint64_t value, void *param);

/**
 *  (For advanced users.)
 * The roaring_statistics_t can be used to collect detailed statistics about
 * the composition of a roaring bitmap.
 */
typedef struct roaring_statistics_s {
    uint32_t n_containers; /* number of containers */

    uint32_t n_array_containers;  /* number of array containers */
    uint32_t n_run_containers;    /* number of run containers */
    uint32_t n_bitset_containers; /* number of bitmap containers */

    uint32_t
        n_values_array_containers;    /* number of values in array containers */
    uint32_t n_values_run_containers; /* number of values in run containers */
    uint32_t
        n_values_bitset_containers; /* number of values in  bitmap containers */

    uint32_t n_bytes_array_containers;  /* number of allocated bytes in array
                                           containers */
    uint32_t n_bytes_run_containers;    /* number of allocated bytes in run
                                           containers */
    uint32_t n_bytes_bitset_containers; /* number of allocated bytes in  bitmap
                                           containers */

    uint32_t
        max_value; /* the maximal value, undefined if cardinality is zero */
    uint32_t
        min_value; /* the minimal value, undefined if cardinality is zero */

    CROARING_DEPRECATED
    uint64_t sum_value; /* deprecated always zero */

    uint64_t cardinality; /* total number of values stored in the bitmap */

    // and n_values_arrays, n_values_rle, n_values_bitmap
} roaring_statistics_t;

/**
 *  (For advanced users.)
 * The roaring64_statistics_t can be used to collect detailed statistics about
 * the composition of a roaring64 bitmap.
 */
typedef struct roaring64_statistics_s {
    uint64_t n_containers; /* number of containers */

    uint64_t n_array_containers;  /* number of array containers */
    uint64_t n_run_containers;    /* number of run containers */
    uint64_t n_bitset_containers; /* number of bitmap containers */

    uint64_t
        n_values_array_containers;    /* number of values in array containers */
    uint64_t n_values_run_containers; /* number of values in run containers */
    uint64_t
        n_values_bitset_containers; /* number of values in  bitmap containers */

    uint64_t n_bytes_array_containers;  /* number of allocated bytes in array
                                           containers */
    uint64_t n_bytes_run_containers;    /* number of allocated bytes in run
                                           containers */
    uint64_t n_bytes_bitset_containers; /* number of allocated bytes in  bitmap
                                           containers */

    uint64_t
        max_value; /* the maximal value, undefined if cardinality is zero */
    uint64_t
        min_value; /* the minimal value, undefined if cardinality is zero */

    uint64_t cardinality; /* total number of values stored in the bitmap */

    // and n_values_arrays, n_values_rle, n_values_bitmap
} roaring64_statistics_t;

/**
 * Roaring-internal type used to iterate within a roaring container.
 */
typedef struct roaring_container_iterator_s {
    // For bitset and array containers this is the index of the bit / entry.
    // For run containers this points at the run.
    int32_t index;
} roaring_container_iterator_t;

#ifdef __cplusplus
}  // namespace internal {
}  // namespace roaring {
#endif
END_ROARING_EXPORTS

/**
 * To support inlining for optimum performance, many Roaring internals are
 * exposed when you include roaring.h.  Leaked internals have names prefixed
 * by `croaring_` instead of `roaring_` to distinguish what's not "API".
 *
 * To avoid inline functions writing out things like `croaring_container_t`
 * longhand, building roaring.h as C will temporarily define shorthands as
 * macros.  Then they are undefined after roaring.h has finished its includes.
 *
 * See amalgamation.sh stripinc() for the full picture.
 */
#if !defined(ROARING_USE_SHORTHANDS)
#define ROARING_USE_SHORTHANDS 0
#endif
#if !defined(__cplusplus)  // C++ shorthands these via typedefs in namespace
#define container_t croaring_container_t
#define array_container_t croaring_array_container_t
#define bitset_container_t croaring_bitset_container_t
#define run_container_t croaring_run_container_t
#define shared_container_t croaring_shared_container_t

#define typecode_t croaring_typecode_t

#define BITSET_CONTAINER_TYPE CROARING_BITSET_CONTAINER_TYPE
#define ARRAY_CONTAINER_TYPE CROARING_ARRAY_CONTAINER_TYPE
#define RUN_CONTAINER_TYPE CROARING_RUN_CONTAINER_TYPE
#define SHARED_CONTAINER_TYPE CROARING_SHARED_CONTAINER_TYPE
#endif
#define PAIR_CONTAINER_TYPES CROARING_PAIR_CONTAINER_TYPES
#define CONTAINER_PAIR CROARING_CONTAINER_PAIR
#if ROARING_USE_SHORTHANDS
/* internal C code (or tests) may want these macros left defined */
#else
#define CROARING_UNDEF_CONTAINER_SHORTHANDS 1
#endif
#if !defined(NEEDFUL_CAST_SHORTHANDS) || !NEEDFUL_CAST_SHORTHANDS
#define c_cast needful_c_cast
#define cast needful_cast
#define downcast needful_downcast
#define CROARING_UNDEF_CAST_SHORTHANDS 1
#endif
#if !defined(NEEDFUL_FALLIBLE_SHORTHANDS) || !NEEDFUL_FALLIBLE_SHORTHANDS
#define is_none /* (_expr) */ needful_is_none
#define return_if_none /* (_expr_) */ needful_return_if_none
#define abort_if_none /* (_expr_) */ needful_abort_if_none
#define tolerate_none /* (_expr_) */ needful_tolerate_none
#define assert_not_none /* (_expr_) */ needful_assert_not_none
#define CROARING_UNDEF_FALLIBLE_SHORTHANDS 1
#endif

#endif /* ROARING_TYPES_H */
