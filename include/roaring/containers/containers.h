/*
 * containers.h
 *
 * This header is the central internal interface for Roaring container
 * operations. It ties together the concrete container types (array, bitset,
 * run, and shared containers), their type codes, common helper functions, and
 * the mixed-operation headers used to combine different representations.
 *
 * In practice, it acts as the dispatch layer that lets higher-level bitmap
 * code manipulate containers through a uniform interface while still selecting
 * type-specific implementations when needed.
 */
#ifndef CONTAINERS_CONTAINERS_H
#define CONTAINERS_CONTAINERS_H

#include <assert.h>
#include <stdbool.h>
#include <stdio.h>

#include <roaring/bitset_util.h>
#include <roaring/containers/array.h>
#include <roaring/containers/bitset.h>
#include <roaring/containers/convert.h>
#include <roaring/containers/mixed_andnot.h>
#include <roaring/containers/mixed_equal.h>
#include <roaring/containers/mixed_intersection.h>
#include <roaring/containers/mixed_negation.h>
#include <roaring/containers/mixed_subset.h>
#include <roaring/containers/mixed_union.h>
#include <roaring/containers/mixed_xor.h>
#include <roaring/containers/run.h>

BEGIN_ROARING_EXPORTS
#ifdef __cplusplus
namespace roaring {
namespace internal {
#endif

/**
 * A shared container is a wrapper around a container
 * with reference counting.
 */
DECLARE_CROARING_CONTAINER(shared_container_t)
container_t *container;
uint8_t typecode;
croaring_refcount_t counter;  // to be managed atomically
END_DECLARE_CROARING_CONTAINER(shared_container_t)

#ifdef __cplusplus
}
}  // namespace roaring { namespace internal {
#endif
END_ROARING_EXPORTS

#if !defined(ROARING_AMALGAMATION)
/**
 * When using things like `cast()` or `downcast` w/NEEDFUL_CPP_ENHANCED, they
 * can call hooks on combinations of To/From casted types.  We can do runtime
 * checks on container invariants in those hooks.
 *
 * https://needful.metaeducation.com/cast#hooks
 */
#if NEEDFUL_CAST_CALLS_HOOKS && ROARING_CONTAINERS_STORE_TYPE
namespace needful {
using namespace roaring::internal;

template <typename F>  // F is the generic "From" type, being cast to array
struct CastHook<const F *, const array_container_t *> {  // matches mutable too
    static const bool legal = false;  // filter on F for more than downcasts

    static void Validate_Bits(const F *p) {
        if (not p) return;

        const array_container_t *c = c_cast(const array_container_t *, p);
        if (c->container_type != ARRAY_CONTAINER_TYPE) {
            fprintf(stderr, "Invalid cast to array_container_t* (type %u)\n",
                    c->container_type);
            abort();
        }
    }
};

template <typename F>  // F is the generic "From" type, being cast to run
struct CastHook<const F *, const run_container_t *> {  // matches mutable too
    static const bool legal = false;  // filter on F for more than downcasts

    static void Validate_Bits(const F *p) {
        if (not p) return;

        const run_container_t *c = c_cast(const run_container_t *, p);
        if (c->container_type != RUN_CONTAINER_TYPE) {
            fprintf(stderr, "Invalid cast to run_container_t* (type %u)\n",
                    c->container_type);
            abort();
        }
    }
};

template <typename F>  // F is the generic "From" type, being cast to bitset
struct CastHook<const F *, const bitset_container_t *> {  // matches mutable too
    static const bool legal = false;  // filter on F for more than downcasts

    static void Validate_Bits(const F *p) {
        if (not p) return;

        const bitset_container_t *c = c_cast(const bitset_container_t *, p);
        if (c->container_type != BITSET_CONTAINER_TYPE) {
            fprintf(stderr, "Invalid cast to bitset_container_t* (type %u)\n",
                    c->container_type);
            abort();
        }
    }
};

template <typename F>                                     // [A]
struct CastHook<const F *, const shared_container_t *> {  // matches mutable too
    static const bool legal = false;  // filter on F for more than downcasts

    static void Validate_Bits(const F *p) {
        if (not p) return;

        const shared_container_t *c = c_cast(const shared_container_t *, p);
        if (c->container_type != SHARED_CONTAINER_TYPE) {
            fprintf(stderr, "Invalid cast to shared_container_t* (type %u)\n",
                    c->container_type);
            abort();
        }
    }
};

}  // namespace needful
#endif  // NEEDFUL_CAST_CALLS_HOOKS
#endif

BEGIN_ROARING_EXPORTS
#ifdef __cplusplus
namespace roaring {
namespace internal {
#endif

/*
 * With copy_on_write = true
 *  Create a new shared container if the typecode is not SHARED_CONTAINER_TYPE,
 * otherwise, increase the count
 * If copy_on_write = false, then clone.
 * Return NULL in case of failure.
 **/
Fallible(container_t *)
    get_copy_of_container(container_t *container, uint8_t *typecode,
                          bool copy_on_write);

/* Frees a shared container (actually decrement its counter and only frees when
 * the counter falls to zero). */
void shared_container_free(shared_container_t *container);

/* extract a copy from the shared container, freeing the shared container if
there is just one instance left,
clone instances when the counter is higher than one

If the clone fails, the result is none, and the caller still holds its
reference to the shared container (*typecode is unchanged).
*/
Fallible(container_t *)
    shared_container_extract_copy(shared_container_t *container,
                                  uint8_t *typecode);

/* access to container underneath */
static inline const container_t *container_unwrap_shared(
    const container_t *candidate_shared_container, uint8_t *type) {
    if (*type == SHARED_CONTAINER_TYPE) {
        *type =
            cast(shared_container_t *, candidate_shared_container)->typecode;
        assert(*type != SHARED_CONTAINER_TYPE);
        return cast(shared_container_t *, candidate_shared_container)
            ->container;
    } else {
        return candidate_shared_container;
    }
}

/* access to container underneath */
static inline container_t *container_mutable_unwrap_shared(container_t *c,
                                                           uint8_t *type) {
    if (*type == SHARED_CONTAINER_TYPE) {  // the passed in container is shared
        *type = cast(shared_container_t *, c)->typecode;
        assert(*type != SHARED_CONTAINER_TYPE);
        return cast(shared_container_t *, c)->container;  // enclosed container
    } else {
        return c;  // wasn't shared, so return as-is
    }
}

/* access to container underneath and queries its type */
static inline uint8_t get_container_type(const container_t *c, uint8_t type) {
    if (type == SHARED_CONTAINER_TYPE) {
        return cast(shared_container_t *, c)->typecode;
    } else {
        return type;
    }
}

/**
 * Copies a container, requires a typecode. This allocates new memory, caller
 * is responsible for deallocation. If the container is not shared, then it is
 * physically cloned. Sharable containers are not cloneable.
 */
Fallible(container_t *)
    container_clone(const container_t *container, uint8_t typecode);

/* access to container underneath, cloning it if needed */
static inline Fallible(container_t *)
    get_writable_copy_if_shared(container_t *c, uint8_t *type) {
    if (*type == SHARED_CONTAINER_TYPE) {  // shared, return enclosed container
        return shared_container_extract_copy(downcast c, type);
    } else {
        return c;  // not shared, so return as-is
    }
}

/**
 * End of shared container code
 */

static const char *container_names[] = {"bitset", "array", "run", "shared"};
static const char *shared_container_names[] = {
    "bitset (shared)", "array (shared)", "run (shared)"};

// no matter what the initial container was, convert it to a bitset
// if a new container is produced, caller responsible for freeing the previous
// one
// container should not be a shared container
static inline Fallible(bitset_container_t *)
    container_to_bitset(container_t *c, uint8_t typecode) {
    switch (typecode) {
        case BITSET_CONTAINER_TYPE:
            return downcast c;  // nothing to do
        case ARRAY_CONTAINER_TYPE:
            return bitset_container_from_array(downcast c);
        case RUN_CONTAINER_TYPE:
            return bitset_container_from_run(downcast c);
        default:
            needful_unreachable;
    }
}

/**
 * Get the container name from the typecode
 * (unused at time of writing)
 */
/*static inline const char *get_container_name(uint8_t typecode) {
    switch (typecode) {
        case BITSET_CONTAINER_TYPE:
            return container_names[0];
        case ARRAY_CONTAINER_TYPE:
            return container_names[1];
        case RUN_CONTAINER_TYPE:
            return container_names[2];
        case SHARED_CONTAINER_TYPE:
            return container_names[3];
        default:
            needful_unreachable;
    }
}*/

static inline const char *get_full_container_name(const container_t *c,
                                                  uint8_t typecode) {
    switch (typecode) {
        case BITSET_CONTAINER_TYPE:
            return container_names[0];
        case ARRAY_CONTAINER_TYPE:
            return container_names[1];
        case RUN_CONTAINER_TYPE:
            return container_names[2];
        case SHARED_CONTAINER_TYPE:
            switch (cast(shared_container_t *, c)->typecode) {
                case BITSET_CONTAINER_TYPE:
                    return shared_container_names[0];
                case ARRAY_CONTAINER_TYPE:
                    return shared_container_names[1];
                case RUN_CONTAINER_TYPE:
                    return shared_container_names[2];
                case SHARED_CONTAINER_TYPE:  // can't store shared in shared
                default:
                    needful_unreachable;
            }
            break;
        default:
            needful_unreachable;
    }
}

/**
 * Get the container cardinality (number of elements), requires a  typecode
 */
static inline int container_get_cardinality(const container_t *c,
                                            uint8_t typecode) {
    c = container_unwrap_shared(c, &typecode);
    switch (typecode) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_cardinality(downcast c);
        case ARRAY_CONTAINER_TYPE:
            return array_container_cardinality(downcast c);
        case RUN_CONTAINER_TYPE:
            return run_container_cardinality(downcast c);
        default:
            needful_unreachable;
    }
}

// returns true if a container is known to be full. Note that a lazy bitset
// container
// might be full without us knowing
static inline bool container_is_full(const container_t *c, uint8_t typecode) {
    c = container_unwrap_shared(c, &typecode);
    switch (typecode) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_cardinality(downcast c) == (1 << 16);
        case ARRAY_CONTAINER_TYPE:
            return array_container_cardinality(downcast c) == (1 << 16);
        case RUN_CONTAINER_TYPE:
            return run_container_is_full(downcast c);
        default:
            needful_unreachable;
    }
}

static inline int container_shrink_to_fit(container_t *c, uint8_t type) {
    // Other bitmaps, maybe on other threads, read a shared container's array:
    // only its sole holder may move it.
    if (type == SHARED_CONTAINER_TYPE &&
        !croaring_refcount_is_unique(&cast(shared_container_t *, c)->counter)) {
        return 0;
    }
    c = container_mutable_unwrap_shared(c, &type);
    switch (type) {
        case BITSET_CONTAINER_TYPE:
            return 0;  // no shrinking possible
        case ARRAY_CONTAINER_TYPE:
            return array_container_shrink_to_fit(downcast c);
        case RUN_CONTAINER_TYPE:
            return run_container_shrink_to_fit(downcast c);
        default:
            needful_unreachable;
    }
}

/**
 * make a container with a run of ones
 */
/* initially always use a run container, even if an array might be
 * marginally
 * smaller */
static inline Fallible(container_t *)
    container_range_of_ones(uint32_t range_start, uint32_t range_end,
                            uint8_t *result_type) {
    assert(range_end >= range_start);
    uint64_t cardinality = range_end - range_start + 1;
    if (cardinality <= 2) {
        *result_type = ARRAY_CONTAINER_TYPE;
        return array_container_create_range(range_start, range_end);
    } else {
        *result_type = RUN_CONTAINER_TYPE;
        return run_container_create_range(range_start, range_end);
    }
}

/*  Create a container with all the values between in [min,max) at a
    distance k*step from min. */
static inline Fallible(container_t *)
    container_from_range(uint8_t *type, uint32_t min, uint32_t max,
                         uint16_t step) {
    if (step == 0) return nullptr;  // being paranoid
    if (step == 1) {
        return container_range_of_ones(min, max, type);
        // Note: the result is not always a run (need to check the cardinality)
        //*type = RUN_CONTAINER_TYPE;
        // return run_container_create_range(min, max);
    }
    int size = (max - min + step - 1) / step;
    if (size <= DEFAULT_MAX_SIZE) {  // array container
        array_container_t *array;
        return_if_none (
            array = array_container_create_given_capacity(size)
        );
        assert_not_none (  // capacity is enough, so the array never grows
            array_container_add_from_range(array, min, max, step)
        );
        assert(array->cardinality == size);
        *type = ARRAY_CONTAINER_TYPE;
        return array;
    } else {  // bitset container
        bitset_container_t *bitset;
        return_if_none (
            bitset = bitset_container_create()
        );
        bitset_container_add_from_range(bitset, min, max, step);
        assert(bitset->cardinality == size);
        *type = BITSET_CONTAINER_TYPE;
        return bitset;
    }
}

/**
 * "repair" the container after lazy operations.
 *
 * Returns none if converting a bitset to an array fails, in which case c is
 * unchanged except that its cardinality has been computed.
 */
static inline Fallible(container_t *)
    container_repair_after_lazy(container_t *c, uint8_t *type) {
    assert(*type != SHARED_CONTAINER_TYPE);
    container_t *result = NULL;
    switch (*type) {
        case BITSET_CONTAINER_TYPE: {
            bitset_container_t *bc = downcast c;
            bc->cardinality = bitset_container_compute_cardinality(bc);
            if (bc->cardinality <= DEFAULT_MAX_SIZE) {
                return_if_none (
                    result = array_container_from_bitset(bc)
                );
                bitset_container_free(bc);
                *type = ARRAY_CONTAINER_TYPE;
                return result;
            }
            return c;
        }
        case ARRAY_CONTAINER_TYPE:
            return c;  // nothing to do
        case RUN_CONTAINER_TYPE:
            result =
                convert_run_to_efficient_container_and_free(downcast c, type);
            return result;
        default:
            needful_unreachable;
    }
}

/**
 * Writes the underlying array to buf, outputs how many bytes were written.
 * This is meant to be byte-by-byte compatible with the Java and Go versions of
 * Roaring.
 * The number of bytes written should be
 * container_write(container, buf).
 *
 */
static inline int32_t container_write(const container_t *c, uint8_t typecode,
                                      char *buf) {
    c = container_unwrap_shared(c, &typecode);
    switch (typecode) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_write(downcast c, buf);
        case ARRAY_CONTAINER_TYPE:
            return array_container_write(downcast c, buf);
        case RUN_CONTAINER_TYPE:
            return run_container_write(downcast c, buf);
        default:
            needful_unreachable;
    }
}

/**
 * Get the container size in bytes under portable serialization (see
 * container_write), requires a
 * typecode
 */
static inline int32_t container_size_in_bytes(const container_t *c,
                                              uint8_t typecode) {
    c = container_unwrap_shared(c, &typecode);
    switch (typecode) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_size_in_bytes(downcast c);
        case ARRAY_CONTAINER_TYPE:
            return array_container_size_in_bytes(downcast c);
        case RUN_CONTAINER_TYPE:
            return run_container_size_in_bytes(downcast c);
        default:
            needful_unreachable;
    }
}

/**
 * print the container (useful for debugging), requires a  typecode
 */
void container_printf(const container_t *container, uint8_t typecode);

/**
 * print the content of the container as a comma-separated list of 32-bit values
 * starting at base, requires a  typecode
 */
void container_printf_as_uint32_array(const container_t *container,
                                      uint8_t typecode, uint32_t base);

bool container_internal_validate(const container_t *container, uint8_t typecode,
                                 const char **reason);

/**
 * Checks whether a container is not empty, requires a  typecode
 */
static inline bool container_nonzero_cardinality(const container_t *c,
                                                 uint8_t typecode) {
    c = container_unwrap_shared(c, &typecode);
    switch (typecode) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_const_nonzero_cardinality(downcast c);
        case ARRAY_CONTAINER_TYPE:
            return array_container_nonzero_cardinality(downcast c);
        case RUN_CONTAINER_TYPE:
            return run_container_nonzero_cardinality(downcast c);
        default:
            needful_unreachable;
    }
}

/**
 * Recover memory from a container, requires a  typecode
 */
void container_free(container_t *container, uint8_t typecode);

/**
 * Convert a container to an array of values, requires a  typecode as well as a
 * "base" (most significant values)
 * Returns number of ints added.
 */
static inline int container_to_uint32_array(uint32_t *output,
                                            const container_t *c,
                                            uint8_t typecode, uint32_t base) {
    c = container_unwrap_shared(c, &typecode);
    switch (typecode) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_to_uint32_array(output, downcast c, base);
        case ARRAY_CONTAINER_TYPE:
            return array_container_to_uint32_array(output, downcast c, base);
        case RUN_CONTAINER_TYPE:
            return run_container_to_uint32_array(output, downcast c, base);
        default:
            needful_unreachable;
    }
}

/**
 * Add a value to a container, requires a  typecode, fills in new_typecode and
 * return (possibly different) container.
 * This function may allocate a new container, and caller is responsible for
 * memory deallocation
 *
 * Returns none if an allocation fails, in which case c is unchanged.
 */
static inline Fallible(container_t *)
    container_add(container_t *c, uint16_t val,
                  uint8_t typecode,  // !!! should be second argument?
                  uint8_t *new_typecode) {
    assert(typecode != SHARED_CONTAINER_TYPE);
    switch (typecode) {
        case BITSET_CONTAINER_TYPE:
            bitset_container_set(downcast c, val);
            *new_typecode = BITSET_CONTAINER_TYPE;
            return c;
        case ARRAY_CONTAINER_TYPE: {
            array_container_t *ac = downcast c;
            int added;
            return_if_none (
                array_container_try_add(ac, val, DEFAULT_MAX_SIZE, &added)
            );
            if (added != -1) {
                *new_typecode = ARRAY_CONTAINER_TYPE;
                return ac;
            } else {
                bitset_container_t *bitset;
                return_if_none (
                    bitset = bitset_container_from_array(ac)
                );
                bitset_container_add(bitset, val);
                *new_typecode = BITSET_CONTAINER_TYPE;
                return bitset;
            }
        } break;
        case RUN_CONTAINER_TYPE: {
            run_container_t *rc = downcast c;
            return_if_none (
                run_container_add(rc, val, NULL)
            );
            if (rc->n_runs > RUN_CONTAINER_MAX_EFFICIENT_RUNS) {
                // too many runs: an array or a bitset is smaller
                return convert_run_to_efficient_container(rc, new_typecode);
            }
            *new_typecode = RUN_CONTAINER_TYPE;
            return c;
        }
        default:
            *new_typecode = SHARED_CONTAINER_TYPE;  // for compiler warning
            needful_unreachable;
    }
}

/**
 * Remove a value from a container, requires a  typecode, fills in new_typecode
 * and
 * return (possibly different) container.
 * This function may allocate a new container, and caller is responsible for
 * memory deallocation
 *
 * Returns none if an allocation fails, in which case c is unchanged.
 */
static inline Fallible(container_t *)
    container_remove(container_t *c, uint16_t val,
                     uint8_t typecode,  // !!! should be second argument?
                     uint8_t *new_typecode) {
    assert(typecode != SHARED_CONTAINER_TYPE);
    switch (typecode) {
        case BITSET_CONTAINER_TYPE:
            if (bitset_container_remove(downcast c, val)) {
                int card = bitset_container_cardinality(downcast c);
                if (card <= DEFAULT_MAX_SIZE) {
                    container_t *result;
                    if (is_none(result =
                                    array_container_from_bitset(downcast c))) {
                        bitset_container_add(downcast c, val);  // undo
                        return nullptr;
                    }
                    *new_typecode = ARRAY_CONTAINER_TYPE;
                    return result;
                }
            }
            *new_typecode = typecode;
            return c;
        case ARRAY_CONTAINER_TYPE:
            *new_typecode = typecode;
            array_container_remove(downcast c, val);
            return c;
        case RUN_CONTAINER_TYPE: {
            run_container_t *rc = downcast c;
            // removing a value from the middle of a run splits it in two
            return_if_none (
                run_container_remove(rc, val, NULL)
            );
            if (rc->n_runs > RUN_CONTAINER_MAX_EFFICIENT_RUNS) {
                // too many runs: an array or a bitset is smaller
                return convert_run_to_efficient_container(rc, new_typecode);
            }
            *new_typecode = RUN_CONTAINER_TYPE;
            return c;
        }
        default:
            needful_unreachable;
    }
}

/**
 * Check whether a value is in a container, requires a typecode
 */
inline bool container_contains(
    const container_t *c, uint16_t val,
    uint8_t typecode  // !!! should be second argument?
) {
    if (typecode == SHARED_CONTAINER_TYPE) {
        typecode = cast(shared_container_t *, c)->typecode;
        assert(typecode != SHARED_CONTAINER_TYPE);
        c = cast(shared_container_t *, c)->container;
    }

    switch (typecode) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_get(downcast c, val);
        case ARRAY_CONTAINER_TYPE:
            return array_container_contains(downcast c, val);
        case RUN_CONTAINER_TYPE:
            return run_container_contains(downcast c, val);
        case SHARED_CONTAINER_TYPE:
            needful_unreachable;  // separate assert line for shared-in-shared
        default:
            needful_unreachable;
    }
}

/**
 * Check whether a range of values from range_start (included) to range_end
 * (excluded) is in a container, requires a typecode
 */
static inline bool container_contains_range(
    const container_t *c, uint32_t range_start, uint32_t range_end,
    uint8_t typecode  // !!! should be second argument?
) {
    c = container_unwrap_shared(c, &typecode);
    switch (typecode) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_get_range(downcast c, range_start,
                                              range_end);
        case ARRAY_CONTAINER_TYPE:
            return array_container_contains_range(downcast c, range_start,
                                                  range_end);
        case RUN_CONTAINER_TYPE:
            return run_container_contains_range(downcast c, range_start,
                                                range_end);
        default:
            needful_unreachable;
    }
}

/**
 * Returns true if the two containers have the same content. Note that
 * two containers having different types can be "equal" in this sense.
 */
static inline bool container_equals(const container_t *c1, uint8_t type1,
                                    const container_t *c2, uint8_t type2) {
    c1 = container_unwrap_shared(c1, &type1);
    c2 = container_unwrap_shared(c2, &type2);
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
            return bitset_container_equals(downcast c1, downcast c2);

        case CONTAINER_PAIR(BITSET, RUN):
            return run_container_equals_bitset(downcast c2, downcast c1);

        case CONTAINER_PAIR(RUN, BITSET):
            return run_container_equals_bitset(downcast c1, downcast c2);

        case CONTAINER_PAIR(BITSET, ARRAY):
            // java would always return false?
            return array_container_equal_bitset(downcast c2, downcast c1);

        case CONTAINER_PAIR(ARRAY, BITSET):
            // java would always return false?
            return array_container_equal_bitset(downcast c1, downcast c2);

        case CONTAINER_PAIR(ARRAY, RUN):
            return run_container_equals_array(downcast c2, downcast c1);

        case CONTAINER_PAIR(RUN, ARRAY):
            return run_container_equals_array(downcast c1, downcast c2);

        case CONTAINER_PAIR(ARRAY, ARRAY):
            return array_container_equals(downcast c1, downcast c2);

        case CONTAINER_PAIR(RUN, RUN):
            return run_container_equals(downcast c1, downcast c2);

        default:
            needful_unreachable;
    }
}

/**
 * Returns true if the container c1 is a subset of the container c2. Note that
 * c1 can be a subset of c2 even if they have a different type.
 */
static inline bool container_is_subset(const container_t *c1, uint8_t type1,
                                       const container_t *c2, uint8_t type2) {
    c1 = container_unwrap_shared(c1, &type1);
    c2 = container_unwrap_shared(c2, &type2);
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
            return bitset_container_is_subset(downcast c1, downcast c2);

        case CONTAINER_PAIR(BITSET, RUN):
            return bitset_container_is_subset_run(downcast c1, downcast c2);

        case CONTAINER_PAIR(RUN, BITSET):
            return run_container_is_subset_bitset(downcast c1, downcast c2);

        case CONTAINER_PAIR(BITSET, ARRAY):
            return false;  // by construction, size(c1) > size(c2)

        case CONTAINER_PAIR(ARRAY, BITSET):
            return array_container_is_subset_bitset(downcast c1, downcast c2);

        case CONTAINER_PAIR(ARRAY, RUN):
            return array_container_is_subset_run(downcast c1, downcast c2);

        case CONTAINER_PAIR(RUN, ARRAY):
            return run_container_is_subset_array(downcast c1, downcast c2);

        case CONTAINER_PAIR(ARRAY, ARRAY):
            return array_container_is_subset(downcast c1, downcast c2);

        case CONTAINER_PAIR(RUN, RUN):
            return run_container_is_subset(downcast c1, downcast c2);

        default:
            needful_unreachable;
    }
}

// macro-izations possibilities for generic non-inplace binary-op dispatch

/**
 * Compute intersection between two containers, generate a new container (having
 * type result_type), requires a typecode. This allocates new memory, caller
 * is responsible for deallocation.
 */
static inline Fallible(container_t *)
    container_and(const container_t *c1, uint8_t type1, const container_t *c2,
                  uint8_t type2, uint8_t *result_type) {
    c1 = container_unwrap_shared(c1, &type1);
    c2 = container_unwrap_shared(c2, &type2);
    container_t *result = NULL;
    bool result_is_bitset;
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
            return_if_none (
                result = bitset_bitset_container_intersection(downcast c1,
                                                              downcast c2,
                                                              &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, ARRAY):
            return_if_none (
                result = array_container_create()
            );
            if (is_none(array_container_intersection(downcast c1, downcast c2,
                                                     downcast result))) {
                array_container_free(downcast result);
                return nullptr;
            }
            *result_type = ARRAY_CONTAINER_TYPE;  // never bitset
            return result;

        case CONTAINER_PAIR(RUN, RUN):
            return_if_none (
                result = run_container_create()
            );
            if (is_none(run_container_intersection(downcast c1, downcast c2,
                                                   downcast result))) {
                run_container_free(downcast result);
                return nullptr;
            }
            return convert_run_to_efficient_container_and_free(downcast result,
                                                               result_type);

        case CONTAINER_PAIR(BITSET, ARRAY):
            return_if_none (
                result = array_container_create()
            );
            if (is_none(array_bitset_container_intersection(
                    downcast c2, downcast c1, downcast result))) {
                array_container_free(downcast result);
                return nullptr;
            }
            *result_type = ARRAY_CONTAINER_TYPE;  // never bitset
            return result;

        case CONTAINER_PAIR(ARRAY, BITSET):
            return_if_none (
                result = array_container_create()
            );
            *result_type = ARRAY_CONTAINER_TYPE;  // never bitset
            if (is_none(array_bitset_container_intersection(
                    downcast c1, downcast c2, downcast result))) {
                array_container_free(downcast result);
                return nullptr;
            }
            return result;

        case CONTAINER_PAIR(BITSET, RUN):
            return_if_none (
                result = run_bitset_container_intersection(downcast c2,
                                                           downcast c1,
                                                           &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, BITSET):
            return_if_none (
                result = run_bitset_container_intersection(downcast c1,
                                                           downcast c2,
                                                           &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, RUN):
            return_if_none (
                result = array_container_create()
            );
            *result_type = ARRAY_CONTAINER_TYPE;  // never bitset
            if (is_none(array_run_container_intersection(
                    downcast c1, downcast c2, downcast result))) {
                array_container_free(downcast result);
                return nullptr;
            }
            return result;

        case CONTAINER_PAIR(RUN, ARRAY):
            return_if_none (
                result = array_container_create()
            );
            *result_type = ARRAY_CONTAINER_TYPE;  // never bitset
            if (is_none(array_run_container_intersection(
                    downcast c2, downcast c1, downcast result))) {
                array_container_free(downcast result);
                return nullptr;
            }
            return result;

        default:
            needful_unreachable;
    }
}

/**
 * Compute the size of the intersection between two containers.
 */
static inline int container_and_cardinality(const container_t *c1,
                                            uint8_t type1,
                                            const container_t *c2,
                                            uint8_t type2) {
    c1 = container_unwrap_shared(c1, &type1);
    c2 = container_unwrap_shared(c2, &type2);
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
            return bitset_container_and_justcard(downcast c1, downcast c2);

        case CONTAINER_PAIR(ARRAY, ARRAY):
            return array_container_intersection_cardinality(downcast c1,
                                                            downcast c2);

        case CONTAINER_PAIR(RUN, RUN):
            return run_container_intersection_cardinality(downcast c1,
                                                          downcast c2);

        case CONTAINER_PAIR(BITSET, ARRAY):
            return array_bitset_container_intersection_cardinality(downcast c2,
                                                                   downcast c1);

        case CONTAINER_PAIR(ARRAY, BITSET):
            return array_bitset_container_intersection_cardinality(downcast c1,
                                                                   downcast c2);

        case CONTAINER_PAIR(BITSET, RUN):
            return run_bitset_container_intersection_cardinality(downcast c2,
                                                                 downcast c1);

        case CONTAINER_PAIR(RUN, BITSET):
            return run_bitset_container_intersection_cardinality(downcast c1,
                                                                 downcast c2);

        case CONTAINER_PAIR(ARRAY, RUN):
            return array_run_container_intersection_cardinality(downcast c1,
                                                                downcast c2);

        case CONTAINER_PAIR(RUN, ARRAY):
            return array_run_container_intersection_cardinality(downcast c2,
                                                                downcast c1);

        default:
            needful_unreachable;
    }
}

/**
 * Check whether two containers intersect.
 */
static inline bool container_intersect(const container_t *c1, uint8_t type1,
                                       const container_t *c2, uint8_t type2) {
    c1 = container_unwrap_shared(c1, &type1);
    c2 = container_unwrap_shared(c2, &type2);
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
            return bitset_container_intersect(downcast c1, downcast c2);

        case CONTAINER_PAIR(ARRAY, ARRAY):
            return array_container_intersect(downcast c1, downcast c2);

        case CONTAINER_PAIR(RUN, RUN):
            return run_container_intersect(downcast c1, downcast c2);

        case CONTAINER_PAIR(BITSET, ARRAY):
            return array_bitset_container_intersect(downcast c2, downcast c1);

        case CONTAINER_PAIR(ARRAY, BITSET):
            return array_bitset_container_intersect(downcast c1, downcast c2);

        case CONTAINER_PAIR(BITSET, RUN):
            return run_bitset_container_intersect(downcast c2, downcast c1);

        case CONTAINER_PAIR(RUN, BITSET):
            return run_bitset_container_intersect(downcast c1, downcast c2);

        case CONTAINER_PAIR(ARRAY, RUN):
            return array_run_container_intersect(downcast c1, downcast c2);

        case CONTAINER_PAIR(RUN, ARRAY):
            return array_run_container_intersect(downcast c2, downcast c1);

        default:
            needful_unreachable;
    }
}

/**
 * container_iand(), except that when the result is a new container, c1 is
 * not freed: the caller must free it.
 *
 * Returns none if an allocation fails, in which case c1 may have been
 * changed and left invalid (a bitset too small to be one), for the caller to
 * free (with type1) rather than keep.
 */
static inline Fallible(container_t *)
    container_iand_impl(container_t *c1, uint8_t type1, const container_t *c2,
                        uint8_t type2, uint8_t *result_type) {
    assert(type1 != SHARED_CONTAINER_TYPE);
    c2 = container_unwrap_shared(c2, &type2);
    container_t *result = NULL;
    bool result_is_bitset;
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
            return_if_none (
                result = bitset_bitset_container_intersection_inplace(
                    downcast c1, downcast c2, &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, ARRAY):
            array_container_intersection_inplace(downcast c1, downcast c2);
            *result_type = ARRAY_CONTAINER_TYPE;
            return c1;

        case CONTAINER_PAIR(RUN, RUN):
            return_if_none (
                result = run_container_create()
            );
            if (is_none(run_container_intersection(downcast c1, downcast c2,
                                                   downcast result))) {
                run_container_free(downcast result);
                return nullptr;
            }
            // as of January 2016, Java code used non-in-place intersection for
            // two runcontainers
            return convert_run_to_efficient_container_and_free(downcast result,
                                                               result_type);

        case CONTAINER_PAIR(BITSET, ARRAY):  // c1 bitmap, in-place impossible
            return_if_none (
                result = array_container_create()
            );
            if (is_none(array_bitset_container_intersection(
                    downcast c2, downcast c1, downcast result))) {
                array_container_free(downcast result);
                return nullptr;
            }
            *result_type = ARRAY_CONTAINER_TYPE;  // never bitset
            return result;

        case CONTAINER_PAIR(ARRAY, BITSET):
            *result_type = ARRAY_CONTAINER_TYPE;  // never bitset
            assert_not_none (  // result is c1, which never needs to grow
                array_bitset_container_intersection(downcast c1, downcast c2,
                                                    downcast c1)
            );
            return c1;

        case CONTAINER_PAIR(BITSET, RUN):
            return_if_none (
                c1 = run_bitset_container_intersection_inplace(
                    downcast c2, downcast c1, &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return c1;

        case CONTAINER_PAIR(RUN, BITSET):
            return_if_none (
                result = run_bitset_container_intersection(downcast c1,
                                                           downcast c2,
                                                           &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, RUN):
            return_if_none (
                result = array_container_create()
            );
            *result_type = ARRAY_CONTAINER_TYPE;  // never bitset
            if (is_none(array_run_container_intersection(
                    downcast c1, downcast c2, downcast result))) {
                array_container_free(downcast result);
                return nullptr;
            }
            return result;

        case CONTAINER_PAIR(RUN, ARRAY):
            return_if_none (
                result = array_container_create()
            );
            *result_type = ARRAY_CONTAINER_TYPE;  // never bitset
            if (is_none(array_run_container_intersection(
                    downcast c2, downcast c1, downcast result))) {
                array_container_free(downcast result);
                return nullptr;
            }
            return result;

        default:
            needful_unreachable;
    }
}

/**
 * Compute intersection between two containers, with result in the first
 container if possible. If the returned pointer is identical to c1,
 then the container has been modified. If the returned pointer is different
 from c1, then a new container has been created and c1 has been freed.
 The type of the first container may change. Returns the modified
 (and possibly new) container.
 *
 * Returns none if an allocation fails, in which case c1 has been freed.
 * Undoing an in-place intersection would need what it removed, so a caller
 * with a basic guarantee to keep drops the container instead.
*/
static inline Fallible(container_t *)
    container_iand(container_t *c1, uint8_t type1, const container_t *c2,
                   uint8_t type2, uint8_t *result_type) {
    container_t *result;
    tolerate_none (
        result = container_iand_impl(c1, type1, c2, type2, result_type)
    );
    // Also when result is none: as with container_iandnot(), a caller never
    // gets c1 back after a failure, when it might be too small to keep.
    if (result != c1) {
        container_free(c1, type1);
    }
    return result;
}

/**
 * Compute union between two containers, generate a new container (having type
 * result_type), requires a typecode. This allocates new memory, caller
 * is responsible for deallocation.
 */
static inline Fallible(container_t *)
    container_or(const container_t *c1, uint8_t type1, const container_t *c2,
                 uint8_t type2, uint8_t *result_type) {
    c1 = container_unwrap_shared(c1, &type1);
    c2 = container_unwrap_shared(c2, &type2);
    container_t *result = NULL;
    bool result_is_bitset;
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
            return_if_none (
                result = bitset_container_create()
            );
            bitset_container_or(downcast c1, downcast c2, downcast result);
            *result_type = BITSET_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, ARRAY):
            return_if_none (
                result = array_array_container_union(downcast c1, downcast c2,
                                                     &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, RUN):
            return_if_none (
                result = run_container_create()
            );
            if (is_none(run_container_union(downcast c1, downcast c2,
                                            downcast result))) {
                run_container_free(downcast result);
                return nullptr;
            }
            *result_type = RUN_CONTAINER_TYPE;
            // todo: could be optimized since will never convert to array
            result = convert_run_to_efficient_container_and_free(
                downcast result, result_type);
            return result;

        case CONTAINER_PAIR(BITSET, ARRAY):
            return_if_none (
                result = bitset_container_create()
            );
            array_bitset_container_union(downcast c2, downcast c1,
                                         downcast result);
            *result_type = BITSET_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, BITSET):
            return_if_none (
                result = bitset_container_create()
            );
            array_bitset_container_union(downcast c1, downcast c2,
                                         downcast result);
            *result_type = BITSET_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(BITSET, RUN):
            if (run_container_is_full(downcast c2)) {
                return_if_none (
                    result = run_container_create()
                );
                *result_type = RUN_CONTAINER_TYPE;
                if (is_none(run_container_copy(downcast c2, downcast result))) {
                    run_container_free(downcast result);
                    return nullptr;
                }
                return result;
            }
            return_if_none (
                result = bitset_container_create()
            );
            run_bitset_container_union(downcast c2, downcast c1,
                                       downcast result);
            *result_type = BITSET_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, BITSET):
            if (run_container_is_full(downcast c1)) {
                return_if_none (
                    result = run_container_create()
                );
                *result_type = RUN_CONTAINER_TYPE;
                if (is_none(run_container_copy(downcast c1, downcast result))) {
                    run_container_free(downcast result);
                    return nullptr;
                }
                return result;
            }
            return_if_none (
                result = bitset_container_create()
            );
            run_bitset_container_union(downcast c1, downcast c2,
                                       downcast result);
            *result_type = BITSET_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, RUN):
            return_if_none (
                result = run_container_create()
            );
            if (is_none(array_run_container_union(downcast c1, downcast c2,
                                                  downcast result))) {
                run_container_free(downcast result);
                return nullptr;
            }
            result = convert_run_to_efficient_container_and_free(
                downcast result, result_type);
            return result;

        case CONTAINER_PAIR(RUN, ARRAY):
            return_if_none (
                result = run_container_create()
            );
            if (is_none(array_run_container_union(downcast c2, downcast c1,
                                                  downcast result))) {
                run_container_free(downcast result);
                return nullptr;
            }
            result = convert_run_to_efficient_container_and_free(
                downcast result, result_type);
            return result;

        default:
            needful_unreachable;
    }
}

/**
 * Compute union between two containers, generate a new container (having type
 * result_type), requires a typecode. This allocates new memory, caller
 * is responsible for deallocation.
 *
 * This lazy version delays some operations such as the maintenance of the
 * cardinality. It requires repair later on the generated containers.
 */
static inline Fallible(container_t *)
    container_lazy_or(const container_t *c1, uint8_t type1,
                      const container_t *c2, uint8_t type2,
                      uint8_t *result_type) {
    c1 = container_unwrap_shared(c1, &type1);
    c2 = container_unwrap_shared(c2, &type2);
    container_t *result = NULL;
    bool result_is_bitset;
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
            return_if_none (
                result = bitset_container_create()
            );
            bitset_container_or_nocard(downcast c1, downcast c2,
                                       downcast result);  // is lazy
            *result_type = BITSET_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, ARRAY):
            return_if_none (
                result = array_array_container_lazy_union(downcast c1,
                                                          downcast c2,
                                                          &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, RUN):
            return_if_none (
                result = run_container_create()
            );
            if (is_none(run_container_union(downcast c1, downcast c2,
                                            downcast result))) {
                run_container_free(downcast result);
                return nullptr;
            }
            *result_type = RUN_CONTAINER_TYPE;
            // we are being lazy
            result = convert_run_to_efficient_container_and_free(
                downcast result, result_type);

            return result;

        case CONTAINER_PAIR(BITSET, ARRAY):
            return_if_none (
                result = bitset_container_create()
            );
            array_bitset_container_lazy_union(downcast c2, downcast c1,
                                              downcast result);  // is lazy
            *result_type = BITSET_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, BITSET):
            return_if_none (
                result = bitset_container_create()
            );
            array_bitset_container_lazy_union(downcast c1, downcast c2,
                                              downcast result);  // is lazy
            *result_type = BITSET_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(BITSET, RUN):
            if (run_container_is_full(downcast c2)) {
                return_if_none (
                    result = run_container_create()
                );
                *result_type = RUN_CONTAINER_TYPE;
                if (is_none(run_container_copy(downcast c2, downcast result))) {
                    run_container_free(downcast result);
                    return nullptr;
                }
                return result;
            }
            return_if_none (
                result = bitset_container_create()
            );
            run_bitset_container_lazy_union(downcast c2, downcast c1,
                                            downcast result);  // is lazy
            *result_type = BITSET_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, BITSET):
            if (run_container_is_full(downcast c1)) {
                return_if_none (
                    result = run_container_create()
                );
                *result_type = RUN_CONTAINER_TYPE;
                if (is_none(run_container_copy(downcast c1, downcast result))) {
                    run_container_free(downcast result);
                    return nullptr;
                }
                return result;
            }
            return_if_none (
                result = bitset_container_create()
            );
            run_bitset_container_lazy_union(downcast c1, downcast c2,
                                            downcast result);  // is lazy
            *result_type = BITSET_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, RUN):
            return_if_none (
                result = run_container_create()
            );
            if (is_none(array_run_container_union(downcast c1, downcast c2,
                                                  downcast result))) {
                run_container_free(downcast result);
                return nullptr;
            }
            *result_type = RUN_CONTAINER_TYPE;
            // next line skipped since we are lazy
            // result = convert_run_to_efficient_container(result, result_type);
            return result;

        case CONTAINER_PAIR(RUN, ARRAY):
            return_if_none (
                result = run_container_create()
            );
            if (is_none(array_run_container_union(  // TODO make lazy
                    downcast c2, downcast c1, downcast result))) {
                run_container_free(downcast result);
                return nullptr;
            }
            *result_type = RUN_CONTAINER_TYPE;
            // next line skipped since we are lazy
            // result = convert_run_to_efficient_container(result, result_type);
            return result;

        default:
            needful_unreachable;
    }
}

/**
 * Compute the union between two containers, with result in the first container.
 * If the returned pointer is identical to c1, then the container has been
 * modified.
 * If the returned pointer is different from c1, then a new container has been
 * created and the caller is responsible for freeing it.
 * The type of the first container may change. Returns the modified
 * (and possibly new) container
 *
 * Returns none if an allocation fails, in which case c1 is unchanged and
 * still the caller's.
 */
static inline Fallible(container_t *)
    container_ior(container_t *c1, uint8_t type1, const container_t *c2,
                  uint8_t type2, uint8_t *result_type) {
    assert(type1 != SHARED_CONTAINER_TYPE);
    c2 = container_unwrap_shared(c2, &type2);
    container_t *result = NULL;
    bool result_is_bitset;
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
            bitset_container_or(downcast c1, downcast c2, downcast c1);
#if CROARING_OR_BITSET_CONVERSION_TO_FULL
            if (cast(bitset_container_t *, c1)->cardinality == (1 << 16)) {
                tolerate_none (  // if the run can't be made, c1 is still valid
                    result = run_container_create_range(0, (1 << 16))
                );
                if (result != NULL) {
                    *result_type = RUN_CONTAINER_TYPE;
                    return result;
                }
            }
#endif
            *result_type = BITSET_CONTAINER_TYPE;
            return c1;

        case CONTAINER_PAIR(ARRAY, ARRAY):
            return_if_none (
                result = array_array_container_inplace_union(downcast c1,
                                                             downcast c2,
                                                             &result_is_bitset)
            );
            needful_possibly(result == c1);  // no new container if in-place
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, RUN):
            return_if_none (
                run_container_union_inplace(downcast c1, downcast c2)
            );
            return convert_run_to_efficient_container(downcast c1, result_type);

        case CONTAINER_PAIR(BITSET, ARRAY):
            array_bitset_container_union(downcast c2, downcast c1, downcast c1);
            *result_type = BITSET_CONTAINER_TYPE;  // never array
            return c1;

        case CONTAINER_PAIR(ARRAY, BITSET):  // c1 array, in-place impossible
            return_if_none (
                result = bitset_container_create()
            );
            *result_type = BITSET_CONTAINER_TYPE;
            array_bitset_container_union(downcast c1, downcast c2,
                                         downcast result);
            return result;

        case CONTAINER_PAIR(BITSET, RUN):
            if (run_container_is_full(downcast c2)) {
                return_if_none (
                    result = run_container_create()
                );
                *result_type = RUN_CONTAINER_TYPE;
                if (is_none(run_container_copy(downcast c2, downcast result))) {
                    run_container_free(downcast result);
                    return nullptr;
                }
                return result;
            }
            run_bitset_container_union(downcast c2, downcast c1,
                                       downcast c1);  // allowed
            *result_type = BITSET_CONTAINER_TYPE;
            return c1;

        case CONTAINER_PAIR(RUN, BITSET):
            if (run_container_is_full(downcast c1)) {
                *result_type = RUN_CONTAINER_TYPE;
                return c1;
            }
            return_if_none (
                result = bitset_container_create()
            );
            run_bitset_container_union(downcast c1, downcast c2,
                                       downcast result);
            *result_type = BITSET_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, RUN):
            return_if_none (
                result = run_container_create()
            );
            if (is_none(array_run_container_union(downcast c1, downcast c2,
                                                  downcast result))) {
                run_container_free(downcast result);
                return nullptr;
            }
            result = convert_run_to_efficient_container_and_free(
                downcast result, result_type);
            return result;

        case CONTAINER_PAIR(RUN, ARRAY):
            return_if_none (
                array_run_container_inplace_union(downcast c2, downcast c1)
            );
            c1 = convert_run_to_efficient_container(downcast c1, result_type);
            return c1;

        default:
            needful_unreachable;
    }
}

/**
 * Compute the union between two containers, with result in the first container.
 * If the returned pointer is identical to c1, then the container has been
 * modified.
 * If the returned pointer is different from c1, then a new container has been
 * created and the caller is responsible for freeing it.
 * The type of the first container may change. Returns the modified
 * (and possibly new) container
 *
 * This lazy version delays some operations such as the maintenance of the
 * cardinality. It requires repair later on the generated containers.
 *
 * Returns none if an allocation fails, in which case c1 is unchanged and
 * still the caller's.
 */
static inline Fallible(container_t *)
    container_lazy_ior(container_t *c1, uint8_t type1, const container_t *c2,
                       uint8_t type2, uint8_t *result_type) {
    assert(type1 != SHARED_CONTAINER_TYPE);
    // c1 = get_writable_copy_if_shared(c1,&type1);
    c2 = container_unwrap_shared(c2, &type2);
    container_t *result = NULL;
    bool result_is_bitset;
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
#if CROARING_LAZY_OR_BITSET_CONVERSION_TO_FULL
            // if we have two bitsets, we might as well compute the cardinality
            bitset_container_or(downcast c1, downcast c2, downcast c1);
            // it is possible that two bitsets can lead to a full container
            if (cast(bitset_container_t *, c1)->cardinality == (1 << 16)) {
                tolerate_none (  // if the run can't be made, c1 is still valid
                    result = run_container_create_range(0, (1 << 16))
                );
                if (result != NULL) {
                    *result_type = RUN_CONTAINER_TYPE;
                    return result;
                }
            }
#else
            bitset_container_or_nocard(downcast c1, downcast c2, downcast c1);

#endif
            *result_type = BITSET_CONTAINER_TYPE;
            return c1;

        case CONTAINER_PAIR(ARRAY, ARRAY):
            return_if_none (
                result = array_array_container_lazy_inplace_union(
                    downcast c1, downcast c2, &result_is_bitset)
            );
            needful_possibly(result == c1);  // no new container if in-place
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, RUN):
            return_if_none (
                run_container_union_inplace(downcast c1, downcast c2)
            );
            *result_type = RUN_CONTAINER_TYPE;
            return convert_run_to_efficient_container(downcast c1, result_type);

        case CONTAINER_PAIR(BITSET, ARRAY):
            array_bitset_container_lazy_union(downcast c2, downcast c1,
                                              downcast c1);  // is lazy
            *result_type = BITSET_CONTAINER_TYPE;            // never array
            return c1;

        case CONTAINER_PAIR(ARRAY, BITSET):  // c1 array, in-place impossible
            return_if_none (
                result = bitset_container_create()
            );
            *result_type = BITSET_CONTAINER_TYPE;
            array_bitset_container_lazy_union(downcast c1, downcast c2,
                                              downcast result);  // is lazy
            return result;

        case CONTAINER_PAIR(BITSET, RUN):
            if (run_container_is_full(downcast c2)) {
                return_if_none (
                    result = run_container_create()
                );
                *result_type = RUN_CONTAINER_TYPE;
                if (is_none(run_container_copy(downcast c2, downcast result))) {
                    run_container_free(downcast result);
                    return nullptr;
                }
                return result;
            }
            run_bitset_container_lazy_union(downcast c2, downcast c1,
                                            downcast c1);  // allowed //  lazy
            *result_type = BITSET_CONTAINER_TYPE;
            return c1;

        case CONTAINER_PAIR(RUN, BITSET):
            if (run_container_is_full(downcast c1)) {
                *result_type = RUN_CONTAINER_TYPE;
                return c1;
            }
            return_if_none (
                result = bitset_container_create()
            );
            run_bitset_container_lazy_union(downcast c1, downcast c2,
                                            downcast result);  // lazy
            *result_type = BITSET_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, RUN):
            return_if_none (
                result = run_container_create()
            );
            if (is_none(array_run_container_union(downcast c1, downcast c2,
                                                  downcast result))) {
                run_container_free(downcast result);
                return nullptr;
            }
            *result_type = RUN_CONTAINER_TYPE;
            // next line skipped since we are lazy
            // result = convert_run_to_efficient_container_and_free(result,
            // result_type);
            return result;

        case CONTAINER_PAIR(RUN, ARRAY):
            return_if_none (
                array_run_container_inplace_union(downcast c2, downcast c1)
            );
            *result_type = RUN_CONTAINER_TYPE;
            // next line skipped since we are lazy
            // result = convert_run_to_efficient_container_and_free(result,
            // result_type);
            return c1;

        default:
            needful_unreachable;
    }
}

/**
 * Compute symmetric difference (xor) between two containers, generate a new
 * container (having type result_type), requires a typecode. This allocates new
 * memory, caller is responsible for deallocation.
 */
static inline Fallible(container_t *)
    container_xor(const container_t *c1, uint8_t type1, const container_t *c2,
                  uint8_t type2, uint8_t *result_type) {
    c1 = container_unwrap_shared(c1, &type1);
    c2 = container_unwrap_shared(c2, &type2);
    container_t *result = NULL;
    bool result_is_bitset;
    typecode_t typecode;
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
            return_if_none (
                result = bitset_bitset_container_xor(downcast c1, downcast c2,
                                                     &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, ARRAY):
            return_if_none (
                result = array_array_container_xor(downcast c1, downcast c2,
                                                   &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, RUN):
            return_if_none (
                result = run_run_container_xor(downcast c1, downcast c2,
                                               &typecode)
            );
            *result_type = typecode;
            return result;

        case CONTAINER_PAIR(BITSET, ARRAY):
            return_if_none (
                result = array_bitset_container_xor(downcast c2, downcast c1,
                                                    &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, BITSET):
            return_if_none (
                result = array_bitset_container_xor(downcast c1, downcast c2,
                                                    &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(BITSET, RUN):
            return_if_none (
                result = run_bitset_container_xor(downcast c2, downcast c1,
                                                  &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, BITSET):
            return_if_none (
                result = run_bitset_container_xor(downcast c1, downcast c2,
                                                  &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, RUN):
            return_if_none (
                result = array_run_container_xor(downcast c1, downcast c2,
                                                 &typecode)
            );
            *result_type = typecode;
            return result;

        case CONTAINER_PAIR(RUN, ARRAY):
            return_if_none (
                result = array_run_container_xor(downcast c2, downcast c1,
                                                 &typecode)
            );
            *result_type = typecode;
            return result;

        default:
            needful_unreachable;
    }
}

/* Applies an offset to the non-empty container 'c'.
 * The results are stored in new containers returned via 'lo' and 'hi', for the
 * low and high halves of the result (where the low half matches the original
 * key and the high one corresponds to values for the following key). Either one
 * of 'lo' and 'hi' are allowed to be 'NULL', but not both. Whenever one of them
 * is not 'NULL', it should point to a 'NULL' container. Whenever one of them is
 * 'NULL' the shifted elements for that part will not be computed. If either of
 * the resulting containers turns out to be empty, the pointed container will
 * remain 'NULL'.  If an allocation fails, both are left 'NULL' and the result
 * is none (false).
 */
static inline Fallible(bool)
    container_add_offset(const container_t *c, uint8_t type, container_t **lo,
                         container_t **hi, uint16_t offset) {
    assert(offset != 0);
    assert(container_nonzero_cardinality(c, type));
    assert(lo != NULL || hi != NULL);
    assert(lo == NULL || *lo == NULL);
    assert(hi == NULL || *hi == NULL);

    switch (type) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_offset(downcast c, lo, hi, offset);
        case ARRAY_CONTAINER_TYPE:
            return array_container_offset(downcast c, lo, hi, offset);
        case RUN_CONTAINER_TYPE:
            return run_container_offset(downcast c, lo, hi, offset);
        default:
            needful_unreachable;
    }
}

/**
 * Compute xor between two containers, generate a new container (having type
 * result_type), requires a typecode. This allocates new memory, caller
 * is responsible for deallocation.
 *
 * This lazy version delays some operations such as the maintenance of the
 * cardinality. It requires repair later on the generated containers.
 */
static inline Fallible(container_t *)
    container_lazy_xor(const container_t *c1, uint8_t type1,
                       const container_t *c2, uint8_t type2,
                       uint8_t *result_type) {
    c1 = container_unwrap_shared(c1, &type1);
    c2 = container_unwrap_shared(c2, &type2);
    container_t *result = NULL;
    bool result_is_bitset;
    typecode_t typecode;
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
            return_if_none (
                result = bitset_container_create()
            );
            bitset_container_xor_nocard(downcast c1, downcast c2,
                                        downcast result);  // is lazy
            *result_type = BITSET_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, ARRAY):
            return_if_none (
                result = array_array_container_lazy_xor(downcast c1,
                                                        downcast c2,
                                                        &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, RUN):
            // nothing special done yet.
            return_if_none (
                result = run_run_container_xor(downcast c1, downcast c2,
                                               &typecode)
            );
            *result_type = typecode;
            return result;

        case CONTAINER_PAIR(BITSET, ARRAY):
            return_if_none (
                result = bitset_container_create()
            );
            *result_type = BITSET_CONTAINER_TYPE;
            array_bitset_container_lazy_xor(downcast c2, downcast c1,
                                            downcast result);
            return result;

        case CONTAINER_PAIR(ARRAY, BITSET):
            return_if_none (
                result = bitset_container_create()
            );
            *result_type = BITSET_CONTAINER_TYPE;
            array_bitset_container_lazy_xor(downcast c1, downcast c2,
                                            downcast result);
            return result;

        case CONTAINER_PAIR(BITSET, RUN):
            return_if_none (
                result = bitset_container_create()
            );
            run_bitset_container_lazy_xor(downcast c2, downcast c1,
                                          downcast result);
            *result_type = BITSET_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, BITSET):
            return_if_none (
                result = bitset_container_create()
            );
            run_bitset_container_lazy_xor(downcast c1, downcast c2,
                                          downcast result);
            *result_type = BITSET_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, RUN):
            return_if_none (
                result = run_container_create()
            );
            if (is_none(array_run_container_lazy_xor(downcast c1, downcast c2,
                                                     downcast result))) {
                run_container_free(downcast result);
                return nullptr;
            }
            *result_type = RUN_CONTAINER_TYPE;
            // next line skipped since we are lazy
            // result = convert_run_to_efficient_container(result, result_type);
            return result;

        case CONTAINER_PAIR(RUN, ARRAY):
            return_if_none (
                result = run_container_create()
            );
            if (is_none(array_run_container_lazy_xor(downcast c2, downcast c1,
                                                     downcast result))) {
                run_container_free(downcast result);
                return nullptr;
            }
            *result_type = RUN_CONTAINER_TYPE;
            // next line skipped since we are lazy
            // result = convert_run_to_efficient_container(result, result_type);
            return result;

        default:
            needful_unreachable;
    }
}

/**
 * Compute the xor between two containers, with result in the first container.
 * If the returned pointer is identical to c1, then the container has been
 * modified.
 * If the returned pointer is different from c1, then a new container has been
 * created. The original container is freed by container_ixor.
 * The type of the first container may change. Returns the modified (and
 * possibly new) container.
 *
 * Returns none if an allocation fails, in which case c1 is unchanged and
 * not freed.
 */
static inline Fallible(container_t *)
    container_ixor(container_t *c1, uint8_t type1, const container_t *c2,
                   uint8_t type2, uint8_t *result_type) {
    assert(type1 != SHARED_CONTAINER_TYPE);
    c2 = container_unwrap_shared(c2, &type2);
    container_t *result = NULL;
    bool result_is_bitset;
    typecode_t typecode;
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
            return_if_none (
                result = bitset_bitset_container_ixor(downcast c1, downcast c2,
                                                      &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, ARRAY):
            return_if_none (
                result = array_array_container_ixor(downcast c1, downcast c2,
                                                    &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, RUN):
            return_if_none (
                result = run_run_container_ixor(downcast c1, downcast c2,
                                                &typecode)
            );
            *result_type = typecode;
            return result;

        case CONTAINER_PAIR(BITSET, ARRAY):
            return_if_none (
                result = bitset_array_container_ixor(downcast c1, downcast c2,
                                                     &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, BITSET):
            return_if_none (
                result = array_bitset_container_ixor(downcast c1, downcast c2,
                                                     &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(BITSET, RUN):
            return_if_none (
                result = bitset_run_container_ixor(downcast c1, downcast c2,
                                                   &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;

            return result;

        case CONTAINER_PAIR(RUN, BITSET):
            return_if_none (
                result = run_bitset_container_ixor(downcast c1, downcast c2,
                                                   &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, RUN):
            return_if_none (
                result = array_run_container_ixor(downcast c1, downcast c2,
                                                  &typecode)
            );
            *result_type = typecode;
            return result;

        case CONTAINER_PAIR(RUN, ARRAY):
            return_if_none (
                result = run_array_container_ixor(downcast c1, downcast c2,
                                                  &typecode)
            );
            *result_type = typecode;
            return result;

        default:
            needful_unreachable;
    }
}

/**
 * Compute the xor between two containers, with result in the first container.
 * If the returned pointer is identical to c1, then the container has been
 * modified.
 * If the returned pointer is different from c1, then a new container has been
 * created. The original container is freed by container_lazy_ixor.
 * The type of the first container may change. Returns the modified
 * (and possibly new) container
 *
 * This lazy version delays some operations such as the maintenance of the
 * cardinality. It requires repair later on the generated containers.
 *
 * Returns none if an allocation fails, in which case c1 is unchanged and
 * not freed.
 */
static inline Fallible(container_t *)
    container_lazy_ixor(container_t *c1, uint8_t type1, const container_t *c2,
                        uint8_t type2, uint8_t *result_type) {
    assert(type1 != SHARED_CONTAINER_TYPE);
    // c1 = get_writable_copy_if_shared(c1,&type1);
    c2 = container_unwrap_shared(c2, &type2);
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
            bitset_container_xor_nocard(downcast c1, downcast c2,
                                        downcast c1);  // is lazy
            *result_type = BITSET_CONTAINER_TYPE;
            return c1;

        // TODO: other cases being lazy, esp. when we know inplace not likely
        // could see the corresponding code for union
        default:
            // we may have a dirty bitset (without a precomputed cardinality)
            // and calling container_ixor on it might be unsafe.
            if (type1 == BITSET_CONTAINER_TYPE) {
                bitset_container_t *bc = downcast c1;
                if (bc->cardinality == BITSET_UNKNOWN_CARDINALITY) {
                    bc->cardinality = bitset_container_compute_cardinality(bc);
                }
            }
            return container_ixor(c1, type1, c2, type2, result_type);
    }
}

/**
 * Compute difference (andnot) between two containers, generate a new
 * container (having type result_type), requires a typecode. This allocates new
 * memory, caller is responsible for deallocation.
 */
static inline Fallible(container_t *)
    container_andnot(const container_t *c1, uint8_t type1,
                     const container_t *c2, uint8_t type2,
                     uint8_t *result_type) {
    c1 = container_unwrap_shared(c1, &type1);
    c2 = container_unwrap_shared(c2, &type2);
    container_t *result = NULL;
    bool result_is_bitset;
    typecode_t typecode;
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
            return_if_none (
                result = bitset_bitset_container_andnot(downcast c1,
                                                        downcast c2,
                                                        &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, ARRAY):
            return_if_none (
                result = array_container_create()
            );
            if (is_none(array_array_container_andnot(downcast c1, downcast c2,
                                                     downcast result))) {
                array_container_free(downcast result);
                return nullptr;
            }
            *result_type = ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, RUN):
            if (run_container_is_full(downcast c2)) {
                return_if_none (
                    result = array_container_create()
                );
                *result_type = ARRAY_CONTAINER_TYPE;
                return result;
            }
            return_if_none (
                result = run_run_container_andnot(downcast c1, downcast c2,
                                                  &typecode)
            );
            *result_type = typecode;
            return result;

        case CONTAINER_PAIR(BITSET, ARRAY):
            return_if_none (
                result = bitset_array_container_andnot(downcast c1, downcast c2,
                                                       &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, BITSET):
            return_if_none (
                result = array_container_create()
            );
            if (is_none(array_bitset_container_andnot(downcast c1, downcast c2,
                                                      downcast result))) {
                array_container_free(downcast result);
                return nullptr;
            }
            *result_type = ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(BITSET, RUN):
            if (run_container_is_full(downcast c2)) {
                return_if_none (
                    result = array_container_create()
                );
                *result_type = ARRAY_CONTAINER_TYPE;
                return result;
            }
            return_if_none (
                result = bitset_run_container_andnot(downcast c1, downcast c2,
                                                     &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, BITSET):
            return_if_none (
                result = run_bitset_container_andnot(downcast c1, downcast c2,
                                                     &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, RUN):
            if (run_container_is_full(downcast c2)) {
                return_if_none (
                    result = array_container_create()
                );
                *result_type = ARRAY_CONTAINER_TYPE;
                return result;
            }
            return_if_none (
                result = array_container_create()
            );
            if (is_none(array_run_container_andnot(downcast c1, downcast c2,
                                                   downcast result))) {
                array_container_free(downcast result);
                return nullptr;
            }
            *result_type = ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, ARRAY):
            return_if_none (
                result = run_array_container_andnot(downcast c1, downcast c2,
                                                    &typecode)
            );
            *result_type = typecode;
            return result;

        default:
            needful_unreachable;
    }
}

/**
 * Compute the andnot between two containers, with result in the first
 * container.
 * If the returned pointer is identical to c1, then the container has been
 * modified.
 * If the returned pointer is different from c1, then a new container has been
 * created. The original container is freed by container_iandnot.
 * The type of the first container may change. Returns the modified (and
 * possibly new) container.
 *
 * Returns none if an allocation fails, in which case c1 has been freed.
 * Undoing an andnot would need what it removed, so a caller with a basic
 * guarantee to keep drops the container instead.
 */
static inline Fallible(container_t *)
    container_iandnot(container_t *c1, uint8_t type1, const container_t *c2,
                      uint8_t type2, uint8_t *result_type) {
    assert(type1 != SHARED_CONTAINER_TYPE);
    c2 = container_unwrap_shared(c2, &type2);
    container_t *result = NULL;
    bool result_is_bitset;
    typecode_t typecode;
    switch (PAIR_CONTAINER_TYPES(type1, type2)) {
        case CONTAINER_PAIR(BITSET, BITSET):
            return_if_none (
                result = bitset_bitset_container_iandnot(downcast c1,
                                                         downcast c2,
                                                         &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, ARRAY):
            array_array_container_iandnot(downcast c1, downcast c2);
            *result_type = ARRAY_CONTAINER_TYPE;
            return c1;

        case CONTAINER_PAIR(RUN, RUN):
            return_if_none (
                result = run_run_container_iandnot(downcast c1, downcast c2,
                                                   &typecode)
            );
            *result_type = typecode;
            return result;

        case CONTAINER_PAIR(BITSET, ARRAY):
            return_if_none (
                result = bitset_array_container_iandnot(downcast c1,
                                                        downcast c2,
                                                        &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, BITSET):
            *result_type = ARRAY_CONTAINER_TYPE;
            array_bitset_container_iandnot(downcast c1, downcast c2);
            return c1;

        case CONTAINER_PAIR(BITSET, RUN):
            return_if_none (
                result = bitset_run_container_iandnot(downcast c1, downcast c2,
                                                      &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(RUN, BITSET):
            return_if_none (
                result = run_bitset_container_iandnot(downcast c1, downcast c2,
                                                      &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;

        case CONTAINER_PAIR(ARRAY, RUN):
            *result_type = ARRAY_CONTAINER_TYPE;
            array_run_container_iandnot(downcast c1, downcast c2);
            return c1;

        case CONTAINER_PAIR(RUN, ARRAY):
            return_if_none (
                result = run_array_container_iandnot(downcast c1, downcast c2,
                                                     &typecode)
            );
            *result_type = typecode;
            return result;

        default:
            needful_unreachable;
    }
}

/**
 * Visit all values x of the container once, passing (base+x,ptr)
 * to iterator. You need to specify a container and its type.
 * Returns true if the iteration should continue.
 */
static inline bool container_iterate(const container_t *c, uint8_t type,
                                     uint32_t base, roaring_iterator iterator,
                                     void *ptr) {
    c = container_unwrap_shared(c, &type);
    switch (type) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_iterate(downcast c, base, iterator, ptr);
        case ARRAY_CONTAINER_TYPE:
            return array_container_iterate(downcast c, base, iterator, ptr);
        case RUN_CONTAINER_TYPE:
            return run_container_iterate(downcast c, base, iterator, ptr);
        default:
            needful_unreachable;
    }
}

static inline bool container_iterate64(const container_t *c, uint8_t type,
                                       uint32_t base,
                                       roaring_iterator64 iterator,
                                       uint64_t high_bits, void *ptr) {
    c = container_unwrap_shared(c, &type);
    switch (type) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_iterate64(downcast c, base, iterator,
                                              high_bits, ptr);
        case ARRAY_CONTAINER_TYPE:
            return array_container_iterate64(downcast c, base, iterator,
                                             high_bits, ptr);
        case RUN_CONTAINER_TYPE:
            return run_container_iterate64(downcast c, base, iterator,
                                           high_bits, ptr);
        default:
            needful_unreachable;
    }
}

static inline Fallible(container_t *)
    container_not(const container_t *c, uint8_t type, uint8_t *result_type) {
    c = container_unwrap_shared(c, &type);
    container_t *result = NULL;
    bool result_is_bitset;
    typecode_t typecode;
    switch (type) {
        case BITSET_CONTAINER_TYPE:
            return_if_none (
                result = bitset_container_negation(downcast c,
                                                   &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;
        case ARRAY_CONTAINER_TYPE:
            return_if_none (
                result = array_container_negation_range_to_any(downcast c, 0,
                                                               1 << 16,
                                                               &typecode)
            );
            *result_type = typecode;
            return result;
        case RUN_CONTAINER_TYPE:
            return_if_none (
                result = run_container_negation(downcast c, &typecode)
            );
            *result_type = typecode;
            return result;

        default:
            needful_unreachable;
    }
}

static inline Fallible(container_t *)
    container_not_range(const container_t *c, uint8_t type,
                        uint32_t range_start, uint32_t range_end,
                        uint8_t *result_type) {
    c = container_unwrap_shared(c, &type);
    container_t *result = NULL;
    bool result_is_bitset;
    typecode_t typecode;
    switch (type) {
        case BITSET_CONTAINER_TYPE:
            return_if_none (
                result = bitset_container_negation_range(downcast c,
                                                         range_start, range_end,
                                                         &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;
        case ARRAY_CONTAINER_TYPE:
            return_if_none (
                result = array_container_negation_range_to_any(downcast c,
                                                               range_start,
                                                               range_end,
                                                               &typecode)
            );
            *result_type = typecode;
            return result;
        case RUN_CONTAINER_TYPE:
            return_if_none (
                result = run_container_negation_range(downcast c, range_start,
                                                      range_end, &typecode)
            );
            *result_type = typecode;
            return result;
        default:
            needful_unreachable;
    }
}

/**
 * Negate all values of a container, with the result in the container itself
 * if possible.  If the returned pointer is different from c, then a new
 * container has been created and c has been freed.
 * The type of the container may change.
 *
 * Returns none if an allocation fails, in which case c is unchanged and not
 * freed.
 */
static inline Fallible(container_t *)
    container_inot(container_t *c, uint8_t type, uint8_t *result_type) {
    assert(type != SHARED_CONTAINER_TYPE);
    container_t *result = NULL;
    bool result_is_bitset;
    typecode_t typecode;
    switch (type) {
        case BITSET_CONTAINER_TYPE:
            return_if_none (
                result = bitset_container_negation_inplace(downcast c,
                                                           &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;
        case ARRAY_CONTAINER_TYPE:
            // will never be inplace
            return_if_none (
                result = array_container_negation_range_to_any(downcast c, 0,
                                                               1 << 16,
                                                               &typecode)
            );
            *result_type = typecode;
            array_container_free(downcast c);
            return result;
        case RUN_CONTAINER_TYPE:
            return_if_none (
                result = run_container_negation_inplace(downcast c, &typecode)
            );
            *result_type = typecode;
            return result;
        default:
            needful_unreachable;
    }
}

/**
 * Negate the values in [range_start, range_end) of a container, with the
 * result in the container itself if possible.  If the returned pointer is
 * different from c, then a new container has been created and c has been
 * freed.
 * The type of the container may change.
 *
 * Returns none if an allocation fails, in which case c is unchanged and not
 * freed.
 */
static inline Fallible(container_t *)
    container_inot_range(container_t *c, uint8_t type, uint32_t range_start,
                         uint32_t range_end, uint8_t *result_type) {
    assert(type != SHARED_CONTAINER_TYPE);
    container_t *result = NULL;
    bool result_is_bitset;
    typecode_t typecode;
    switch (type) {
        case BITSET_CONTAINER_TYPE:
            return_if_none (
                result = bitset_container_negation_range_inplace(
                    downcast c, range_start, range_end, &result_is_bitset)
            );
            *result_type =
                result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
            return result;
        case ARRAY_CONTAINER_TYPE:
            return_if_none (
                result = array_container_negation_range_to_any(downcast c,
                                                               range_start,
                                                               range_end,
                                                               &typecode)
            );
            *result_type = typecode;
            array_container_free(downcast c);
            return result;
        case RUN_CONTAINER_TYPE:
            return_if_none (
                result = run_container_negation_range_inplace(downcast c,
                                                              range_start,
                                                              range_end,
                                                              &typecode)
            );
            *result_type = typecode;
            return result;

        default:
            needful_unreachable;
    }
}

/**
 * If the element of given rank is in this container, supposing that
 * the first
 * element has rank start_rank, then the function returns true and
 * sets element
 * accordingly.
 * Otherwise, it returns false and update start_rank.
 */
static inline bool container_select(const container_t *c, uint8_t type,
                                    uint32_t *start_rank, uint32_t rank,
                                    uint32_t *element) {
    c = container_unwrap_shared(c, &type);
    switch (type) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_select(downcast c, start_rank, rank,
                                           element);
        case ARRAY_CONTAINER_TYPE:
            return array_container_select(downcast c, start_rank, rank,
                                          element);
        case RUN_CONTAINER_TYPE:
            return run_container_select(downcast c, start_rank, rank, element);
        default:
            needful_unreachable;
    }
}

static inline uint16_t container_maximum(const container_t *c, uint8_t type) {
    c = container_unwrap_shared(c, &type);
    switch (type) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_maximum(downcast c);
        case ARRAY_CONTAINER_TYPE:
            return array_container_maximum(downcast c);
        case RUN_CONTAINER_TYPE:
            return run_container_maximum(downcast c);
        default:
            needful_unreachable;
    }
}

static inline uint16_t container_minimum(const container_t *c, uint8_t type) {
    c = container_unwrap_shared(c, &type);
    switch (type) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_minimum(downcast c);
        case ARRAY_CONTAINER_TYPE:
            return array_container_minimum(downcast c);
        case RUN_CONTAINER_TYPE:
            return run_container_minimum(downcast c);
        default:
            needful_unreachable;
    }
}

// number of values smaller or equal to x
static inline int container_rank(const container_t *c, uint8_t type,
                                 uint16_t x) {
    c = container_unwrap_shared(c, &type);
    switch (type) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_rank(downcast c, x);
        case ARRAY_CONTAINER_TYPE:
            return array_container_rank(downcast c, x);
        case RUN_CONTAINER_TYPE:
            return run_container_rank(downcast c, x);
        default:
            needful_unreachable;
    }
}

// number of values in [min, max], with min <= max <= 0xFFFF
static inline int container_range_cardinality(const container_t *c,
                                              uint8_t type, uint32_t min,
                                              uint32_t max) {
    c = container_unwrap_shared(c, &type);
    switch (type) {
        case BITSET_CONTAINER_TYPE: {
            const bitset_container_t *bitset = downcast c;
            // For a wide range, count the values outside it instead.
            if (max - min >= (1 << 15) &&
                bitset->cardinality != BITSET_UNKNOWN_CARDINALITY) {
                int outside = 0;
                if (min > 0) {
                    outside +=
                        bitset_lenrange_cardinality(bitset->words, 0, min - 1);
                }
                if (max < 0xFFFF) {
                    outside += bitset_lenrange_cardinality(
                        bitset->words, max + 1, 0xFFFF - max - 1);
                }
                return bitset->cardinality - outside;
            }
            return bitset_lenrange_cardinality(bitset->words, min, max - min);
        }
        case ARRAY_CONTAINER_TYPE: {
            const array_container_t *array = downcast c;
            int below =
                min > 0 ? array_container_rank(array, (uint16_t)(min - 1)) : 0;
            return array_container_rank(array, (uint16_t)max) - below;
        }
        case RUN_CONTAINER_TYPE: {
            const run_container_t *run = downcast c;
            int sum = 0;
            for (int32_t i = 0; i < run->n_runs; i++) {
                uint32_t start = run->runs[i].value;
                uint32_t end = start + run->runs[i].length;
                if (start > max) break;
                if (end < min) continue;
                sum += (int)((end < max ? end : max) -
                             (start > min ? start : min) + 1);
            }
            return sum;
        }
        default:
            needful_unreachable;
    }
    needful_unreachable;
}

// bulk version of container_rank(); return number of consumed elements
static inline uint32_t container_rank_many(const container_t *c, uint8_t type,
                                           uint64_t start_rank,
                                           const uint32_t *begin,
                                           const uint32_t *end, uint64_t *ans) {
    c = container_unwrap_shared(c, &type);
    switch (type) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_rank_many(downcast c, start_rank, begin,
                                              end, ans);
        case ARRAY_CONTAINER_TYPE:
            return array_container_rank_many(downcast c, start_rank, begin, end,
                                             ans);
        case RUN_CONTAINER_TYPE:
            return run_container_rank_many(downcast c, start_rank, begin, end,
                                           ans);
        default:
            needful_unreachable;
    }
}

// return the index of x, if not exsist return -1
static inline int container_get_index(const container_t *c, uint8_t type,
                                      uint16_t x) {
    c = container_unwrap_shared(c, &type);
    switch (type) {
        case BITSET_CONTAINER_TYPE:
            return bitset_container_get_index(downcast c, x);
        case ARRAY_CONTAINER_TYPE:
            return array_container_get_index(downcast c, x);
        case RUN_CONTAINER_TYPE:
            return run_container_get_index(downcast c, x);
        default:
            needful_unreachable;
    }
}

/**
 * Add all values in range [min, max] to a given container.
 *
 * If the returned pointer is different from $container, then a new container
 * has been created and the caller is responsible for freeing it.
 * The type of the first container may change. Returns the modified
 * (and possibly new) container.
 *
 * Returns none if an allocation fails, in which case c is unchanged.
 */
static inline Fallible(container_t *)
    container_add_range(container_t *c, uint8_t type, uint32_t min,
                        uint32_t max, uint8_t *result_type) {
    // NB: when selecting new container type, we perform only inexpensive checks
    switch (type) {
        case BITSET_CONTAINER_TYPE: {
            bitset_container_t *bitset = downcast c;

            int32_t union_cardinality = 0;
            union_cardinality += bitset->cardinality;
            union_cardinality += max - min + 1;
            union_cardinality -=
                bitset_lenrange_cardinality(bitset->words, min, max - min);

            if (union_cardinality == INT32_C(0x10000)) {
                *result_type = RUN_CONTAINER_TYPE;
                return run_container_create_range(0, INT32_C(0x10000));
            } else {
                *result_type = BITSET_CONTAINER_TYPE;
                bitset_set_lenrange(bitset->words, min, max - min);
                bitset->cardinality = union_cardinality;
                return bitset;
            }
        }
        case ARRAY_CONTAINER_TYPE: {
            array_container_t *array = downcast c;

            int32_t nvals_greater =
                count_greater(array->array, array->cardinality, (uint16_t)max);
            int32_t nvals_less =
                count_less(array->array, array->cardinality - nvals_greater,
                           (uint16_t)min);
            int32_t union_cardinality =
                nvals_less + (max - min + 1) + nvals_greater;

            if (union_cardinality == INT32_C(0x10000)) {
                *result_type = RUN_CONTAINER_TYPE;
                return run_container_create_range(0, INT32_C(0x10000));
            } else if (union_cardinality <= DEFAULT_MAX_SIZE) {
                *result_type = ARRAY_CONTAINER_TYPE;
                return_if_none (
                    array_container_add_range_nvals(array, min, max, nvals_less,
                                                    nvals_greater)
                );
                return array;
            } else {
                *result_type = BITSET_CONTAINER_TYPE;
                bitset_container_t *bitset;
                return_if_none (
                    bitset = bitset_container_from_array(array)
                );
                bitset_set_lenrange(bitset->words, min, max - min);
                bitset->cardinality = union_cardinality;
                return bitset;
            }
        }
        case RUN_CONTAINER_TYPE: {
            run_container_t *run = downcast c;

            int32_t nruns_greater =
                rle16_count_greater(run->runs, run->n_runs, (uint16_t)max);
            int32_t nruns_less = rle16_count_less(
                run->runs, run->n_runs - nruns_greater, (uint16_t)min);

            int32_t nruns_after = nruns_less + 1 + nruns_greater;

            if (nruns_after <= RUN_CONTAINER_MAX_EFFICIENT_RUNS) {
                return_if_none (
                    run_container_add_range_nruns(run, min, max, nruns_less,
                                                  nruns_greater)
                );
                *result_type = RUN_CONTAINER_TYPE;
                return run;
            } else {
                return container_from_run_range(run, min, max, result_type);
            }
        }
        default:
            needful_unreachable;
    }
}

/*
 * Removes all elements in range [min, max].
 * Returns one of:
 *   - the original container, untouched, with *empty set true if no elements
 *     would be left (the caller frees it)
 *   - pointer to the original container
 *   - pointer to a newly-allocated container (if it is more efficient)
 *
 * If the returned pointer is different from $container, then a new container
 * has been created and the caller is responsible for freeing the original
 * container.
 *
 * Returns none if an allocation fails, in which case the container is
 * unchanged.
 */
static inline Fallible(container_t *)
    container_remove_range(container_t *c, uint8_t type, uint32_t min,
                           uint32_t max, uint8_t *result_type, bool *empty) {
    switch (type) {
        case BITSET_CONTAINER_TYPE: {
            bitset_container_t *bitset = downcast c;

            int32_t result_cardinality =
                bitset->cardinality -
                bitset_lenrange_cardinality(bitset->words, min, max - min);

            if (result_cardinality == 0) {
                *empty = true;
                return c;
            }
            *empty = false;
            if (result_cardinality <= DEFAULT_MAX_SIZE) {
                array_container_t *result;  // before modifying the bitset
                return_if_none (
                    result = array_container_create_given_capacity(
                        result_cardinality)
                );
                bitset_reset_range(bitset->words, min, max + 1);
                bitset->cardinality = result_cardinality;
                array_container_fill_from_bitset(bitset, result);
                *result_type = ARRAY_CONTAINER_TYPE;
                return result;
            } else {
                *result_type = BITSET_CONTAINER_TYPE;
                bitset_reset_range(bitset->words, min, max + 1);
                bitset->cardinality = result_cardinality;
                return bitset;
            }
        }
        case ARRAY_CONTAINER_TYPE: {
            array_container_t *array = downcast c;

            int32_t nvals_greater =
                count_greater(array->array, array->cardinality, (uint16_t)max);
            int32_t nvals_less =
                count_less(array->array, array->cardinality - nvals_greater,
                           (uint16_t)min);
            int32_t result_cardinality = nvals_less + nvals_greater;

            if (result_cardinality == 0) {
                *empty = true;
                return c;
            } else {
                *empty = false;
                *result_type = ARRAY_CONTAINER_TYPE;
                array_container_remove_range(
                    array, nvals_less, array->cardinality - result_cardinality);
                return array;
            }
        }
        case RUN_CONTAINER_TYPE: {
            run_container_t *run = downcast c;

            if (run->n_runs == 0) {
                *empty = true;
                return c;
            }
            if (min <= run_container_minimum(run) &&
                max >= run_container_maximum(run)) {
                *empty = true;
                return c;
            }

            return_if_none (
                run_container_remove_range(run, min, max)
            );
            *empty = false;
            return convert_run_to_efficient_container(run, result_type);
        }
        default:
            needful_unreachable;
    }
}

#ifdef __cplusplus
using api::roaring_container_iterator_t;
#endif

/**
 * Initializes the iterator at the first entry in the container.
 */
roaring_container_iterator_t container_init_iterator(const container_t *c,
                                                     uint8_t typecode,
                                                     uint16_t *value);

/**
 * Initializes the iterator at the last entry in the container.
 */
roaring_container_iterator_t container_init_iterator_last(const container_t *c,
                                                          uint8_t typecode,
                                                          uint16_t *value);

/**
 * Moves the iterator to the next entry. Returns true and sets `value` if a
 * value is present.
 */
CROARING_ALLOW_UNALIGNED
inline bool container_iterator_next(const container_t *c, uint8_t typecode,
                                    roaring_container_iterator_t *it,
                                    uint16_t *value) {
    switch (typecode) {
        case BITSET_CONTAINER_TYPE: {
            const bitset_container_t *bc = downcast c;
            it->index++;

            uint32_t wordindex = it->index / 64;
            if (wordindex >= BITSET_CONTAINER_SIZE_IN_WORDS) {
                return false;
            }

            uint64_t word =
                bc->words[wordindex] & (UINT64_MAX << (it->index % 64));
            // next part could be optimized/simplified
            while (word == 0 &&
                   (wordindex + 1 < BITSET_CONTAINER_SIZE_IN_WORDS)) {
                wordindex++;
                word = bc->words[wordindex];
            }
            if (word != 0) {
                it->index = wordindex * 64 + roaring_trailing_zeroes(word);
                *value = it->index;
                return true;
            }
            return false;
        }
        case ARRAY_CONTAINER_TYPE: {
            const array_container_t *ac = downcast c;
            it->index++;
            if (it->index < ac->cardinality) {
                *value = ac->array[it->index];
                return true;
            }
            return false;
        }
        case RUN_CONTAINER_TYPE: {
            if (*value == UINT16_MAX) {  // Avoid overflow to zero
                return false;
            }

            const run_container_t *rc = downcast c;
            uint32_t limit =
                rc->runs[it->index].value + rc->runs[it->index].length;
            if (*value < limit) {
                (*value)++;
                return true;
            }

            it->index++;
            if (it->index < rc->n_runs) {
                *value = rc->runs[it->index].value;
                return true;
            }
            return false;
        }
        default:
            needful_unreachable;
    }
}

/**
 * Moves the iterator to the previous entry. Returns true and sets `value` if a
 * value is present.
 */
CROARING_ALLOW_UNALIGNED
inline bool container_iterator_prev(const container_t *c, uint8_t typecode,
                                    roaring_container_iterator_t *it,
                                    uint16_t *value) {
    switch (typecode) {
        case BITSET_CONTAINER_TYPE: {
            if (--it->index < 0) {
                return false;
            }

            const bitset_container_t *bc = downcast c;
            int32_t wordindex = it->index / 64;
            uint64_t word =
                bc->words[wordindex] & (UINT64_MAX >> (63 - (it->index % 64)));

            while (word == 0 && --wordindex >= 0) {
                word = bc->words[wordindex];
            }
            if (word == 0) {
                return false;
            }

            it->index = (wordindex * 64) + (63 - roaring_leading_zeroes(word));
            *value = it->index;
            return true;
        }
        case ARRAY_CONTAINER_TYPE: {
            if (--it->index < 0) {
                return false;
            }
            const array_container_t *ac = downcast c;
            *value = ac->array[it->index];
            return true;
        }
        case RUN_CONTAINER_TYPE: {
            if (*value == 0) {
                return false;
            }

            const run_container_t *rc = downcast c;
            (*value)--;
            if (*value >= rc->runs[it->index].value) {
                return true;
            }

            if (--it->index < 0) {
                return false;
            }

            *value = rc->runs[it->index].value + rc->runs[it->index].length;
            return true;
        }
        default:
            needful_unreachable;
    }
}

/**
 * Moves the iterator to the smallest entry that is greater than or equal to
 * `val`. Returns true and sets `value_out` if a value is present. `value_out`
 * should be initialized to a value.
 */
bool container_iterator_lower_bound(const container_t *c, uint8_t typecode,
                                    roaring_container_iterator_t *it,
                                    uint16_t *value_out, uint16_t val);

/**
 * Reads up to `count` entries from the container, and writes them into `buf`
 * as `high16 | entry`. Returns true and sets `value_out` if a value is present
 * after reading the entries. Sets `consumed` to the number of values read.
 * `count` should be greater than zero.
 */
bool container_iterator_read_into_uint32(const container_t *c, uint8_t typecode,
                                         roaring_container_iterator_t *it,
                                         uint32_t high16, uint32_t *buf,
                                         uint32_t count, uint32_t *consumed,
                                         uint16_t *value_out);

/**
 * Reads up to `count` entries from the container, and writes them into `buf`
 * as `high48 | entry`. Returns true and sets `value_out` if a value is present
 * after reading the entries. Sets `consumed` to the number of values read.
 * `count` should be greater than zero.
 */
bool container_iterator_read_into_uint64(const container_t *c, uint8_t typecode,
                                         roaring_container_iterator_t *it,
                                         uint64_t high48, uint64_t *buf,
                                         uint32_t count, uint32_t *consumed,
                                         uint16_t *value_out);

/**
 * Reads up to `count` entries backward from the container, writing them into
 * `buf` as `high16 | entry` in descending order. Returns true and sets
 * `value_out` if a value is present before the entries read. Sets `consumed`
 * to the number of values read. `count` should be greater than zero.
 *
 * `value_out` must be initialized to the current value yielded by the iterator.
 */
bool container_iterator_read_backward_into_uint32(
    const container_t *c, uint8_t typecode, roaring_container_iterator_t *it,
    uint32_t high16, uint32_t *buf, uint32_t count, uint32_t *consumed,
    uint16_t *value_out);

/**
 * Reads up to `count` entries backward from the container, writing them into
 * `buf` as `high48 | entry` in descending order. Returns true and sets
 * `value_out` if a value is present before the entries read. Sets `consumed`
 * to the number of values read. `count` should be greater than zero.
 *
 * `value_out` must be initialized to the current value yielded by the iterator.
 */
bool container_iterator_read_backward_into_uint64(
    const container_t *c, uint8_t typecode, roaring_container_iterator_t *it,
    uint64_t high48, uint64_t *buf, uint32_t count, uint32_t *consumed,
    uint16_t *value_out);

/**
 * Skips the next `skip_count` entries in the container iterator. Returns true
 * and sets `value_out` if a value is present after skipping. Returns false if
 * the end of the container is reached during the skip operation. Sets
 * consumed_count to the number of values actually skipped (which may be less
 * than skip_count if the end of the container is reached).
 *
 * value_out must be initialized to the previous value yielded by the iterator.
 *
 * skip_count must be greater than zero.
 */
bool container_iterator_skip(const container_t *c, uint8_t typecode,
                             roaring_container_iterator_t *it,
                             uint32_t skip_count, uint32_t *consumed_count,
                             uint16_t *value_out);

/**
 * Skips the previous `skip_count` entries in the container iterator (moves
 * backwards). Returns true and sets `value_out` if a value is present after
 * skipping backwards. Returns false if the beginning of the container is
 * reached during the skip operation. Sets consumed_count to the number of
 * values actually skipped backwards (which may be less than skip_count if
 * the beginning of the container is reached).
 *
 * value_out must be initialized to the current value yielded by the iterator.
 *
 * skip_count must be greater than zero.
 */
bool container_iterator_skip_backward(const container_t *c, uint8_t typecode,
                                      roaring_container_iterator_t *it,
                                      uint32_t skip_count,
                                      uint32_t *consumed_count,
                                      uint16_t *value_out);

/**
 * Finds the end of the consecutive run starting at the current iterator
 * position within a container. Returns the low16 of the last consecutive
 * value. If there are more values in the container after the run,
 * *has_more is set to true, the iterator is positioned at the next value,
 * and *value is updated to that value. Otherwise *has_more is set to false.
 *
 * *value must be the low 16 bits of the current value at the iterator's
 * position on entry.
 */
uint16_t container_iterator_find_run_end(const container_t *c, uint8_t typecode,
                                         roaring_container_iterator_t *it,
                                         uint16_t *value, bool *has_more);

/**
 * Finds the start of the consecutive run ending at the current iterator
 * position within a container. Returns the low16 of the first consecutive
 * value. If there are more values in the container before the run,
 * *has_more is set to true, the iterator is positioned at the previous value,
 * and *value is updated to that value. Otherwise *has_more is set to false.
 *
 * *value must be the low 16 bits of the current value at the iterator's
 * position on entry.
 */
uint16_t container_iterator_find_run_start(const container_t *c,
                                           uint8_t typecode,
                                           roaring_container_iterator_t *it,
                                           uint16_t *value, bool *has_more);

#ifdef __cplusplus
}  // namespace internal {
}  // namespace roaring {
#endif
END_ROARING_EXPORTS

#endif
