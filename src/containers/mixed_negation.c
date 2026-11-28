/*
 * mixed_negation.c
 *
 */

#include <assert.h>
#include <string.h>

#define ROARING_USE_SHORTHANDS 1  // see stripinc() in amalgamation.sh
#include <roaring/array_util.h>
#include <roaring/bitset_util.h>
#include <roaring/containers/containers.h>
#include <roaring/containers/convert.h>
#include <roaring/containers/mixed_negation.h>
#include <roaring/containers/run.h>

BEGIN_ROARING_EXPORTS
#ifdef __cplusplus
namespace roaring {
namespace internal {
#endif

// TODO: make simplified and optimized negation code across
// the full range.

/* Negation across the entire range of the container.
 * Compute the  negation of src  and write the result
 * to *dst. The complement of a
 * sufficiently sparse set will always be dense and a hence a bitmap
' * We assume that dst is pre-allocated and a valid bitset container
 * There can be no in-place version.
 */
void array_container_negation(const array_container_t *src,
                              bitset_container_t *dst) {
    uint64_t card = UINT64_C(1 << 16);
    bitset_container_set_all(dst);

    if (src->cardinality == 0) {
        return;
    }

    dst->cardinality = (int32_t)bitset_clear_list(dst->words, card, src->array,
                                                  (uint64_t)src->cardinality);
}

/* Negation across the entire range of the container
 * Compute the  negation of src  and return the result.
 * *result_is_bitset is set true for a bitset result,
 * otherwise the result is an array container.
 * In case of failure, the result will be NULL.
 */
Fallible(container_t *) bitset_container_negation(const bitset_container_t *src,
                                                  bool *result_is_bitset) {
    container_t *dst;
    return_if_none (
        dst = bitset_container_negation_range(src, 0, (1 << 16),
                                              result_is_bitset)
    );
    return dst;
}

/* inplace version */
/*
 * Same as bitset_container_negation except that if the output is to
 * be a
 * bitset_container_t, then src is modified and no allocation is made.
 * If the output is to be an array_container_t, then caller is responsible
 * to free the container.
 */
Fallible(container_t *)
    bitset_container_negation_inplace(bitset_container_t *src,
                                      bool *result_is_bitset) {
    container_t *dst;
    return_if_none (
        dst = bitset_container_negation_range_inplace(src, 0, (1 << 16),
                                                      result_is_bitset)
    );
    return dst;
}

/* Negation across the entire range of container
 * Compute the  negation of src  and return the result.
 * *result_type is set to one of the *_TYPECODES as defined in containers.h
 * In case of failure, the result will be NULL.
 */
Fallible(container_t *) run_container_negation(const run_container_t *src,
                                               typecode_t *result_type) {
    container_t *dst;
    return_if_none (
        dst = run_container_negation_range(src, 0, (1 << 16), result_type)
    );
    return dst;
}

/*
 * Same as run_container_negation except that if the output is to
 * be a
 * run_container_t, and has the capacity to hold the result,
 * then src is modified and no allocation is made.
 */
Fallible(container_t *)
    run_container_negation_inplace(run_container_t *src,
                                   typecode_t *result_type) {
    container_t *dst;
    return_if_none (
        dst = run_container_negation_range_inplace(src, 0, (1 << 16),
                                                   result_type)
    );
    return dst;
}

/* Negation across a range of the container.
 * Compute the  negation of src  and return the result.
 * Sets *result_is_bitset true if the result is a bitset container
 * and false for an array container.
 */
CROARING_ALLOW_UNALIGNED
Fallible(container_t *)
    array_container_negation_range(const array_container_t *src,
                                   const int range_start, const int range_end,
                                   bool *result_is_bitset) {
    container_t *dst;
    /* close port of the Java implementation */
    if (range_start >= range_end) {
        return_if_none (
            dst = array_container_clone(src)
        );
        *result_is_bitset = false;
        return dst;
    }

    int32_t start_index =
        binarySearch(src->array, src->cardinality, (uint16_t)range_start);
    if (start_index < 0) start_index = -start_index - 1;

    int32_t last_index =
        binarySearch(src->array, src->cardinality, (uint16_t)(range_end - 1));
    if (last_index < 0) last_index = -last_index - 2;

    const int32_t current_values_in_range = last_index - start_index + 1;
    const int32_t span_to_be_flipped = range_end - range_start;
    const int32_t new_values_in_range =
        span_to_be_flipped - current_values_in_range;
    const int32_t cardinality_change =
        new_values_in_range - current_values_in_range;
    const int32_t new_cardinality = src->cardinality + cardinality_change;

    if (new_cardinality > DEFAULT_MAX_SIZE) {
        bitset_container_t *temp;
        return_if_none (
            temp = bitset_container_from_array(src)
        );
        bitset_flip_range(temp->words, (uint32_t)range_start,
                          (uint32_t)range_end);
        temp->cardinality = new_cardinality;
        dst = temp;
        *result_is_bitset = true;
        return dst;
    }

    array_container_t *arr;
    return_if_none (
        arr = array_container_create_given_capacity(new_cardinality)
    );
    dst = arr;
    if (new_cardinality == 0) {
        arr->cardinality = new_cardinality;
        *result_is_bitset = false;
        return dst;
    }
    // copy stuff before the active area
    memcpy(arr->array, src->array, start_index * sizeof(uint16_t));

    // work on the range
    int32_t out_pos = start_index, in_pos = start_index;
    int32_t val_in_range = range_start;
    for (; val_in_range < range_end && in_pos <= last_index; ++val_in_range) {
        if ((uint16_t)val_in_range != src->array[in_pos]) {
            arr->array[out_pos++] = (uint16_t)val_in_range;
        } else {
            ++in_pos;
        }
    }
    for (; val_in_range < range_end; ++val_in_range)
        arr->array[out_pos++] = (uint16_t)val_in_range;

    // content after the active range
    memcpy(arr->array + out_pos, src->array + (last_index + 1),
           (src->cardinality - (last_index + 1)) * sizeof(uint16_t));
    arr->cardinality = new_cardinality;
    *result_is_bitset = false;
    return dst;
}

/* Even when the result would fit, it is unclear how to make an
 * inplace version without inefficient copying.
 */

Fallible(container_t *)
    array_container_negation_range_inplace(array_container_t *src,
                                           const int range_start,
                                           const int range_end,
                                           bool *result_is_bitset) {
    container_t *dst;
    return_if_none (
        dst = array_container_negation_range(src, range_start, range_end,
                                             result_is_bitset)
    );
    // TODO : try a real inplace version
    array_container_free(src);
    return dst;
}

// Appends the run [start, end] (inclusive) after the n runs, merging it with
// the last one when they touch. Returns the new number of runs.
static inline int32_t append_run(rle16_t *runs, int32_t n, uint32_t start,
                                 uint32_t end) {
    if (n > 0 &&
        (uint32_t)runs[n - 1].value + runs[n - 1].length + 1 == start) {
        runs[n - 1].length = (uint16_t)(end - runs[n - 1].value);
        return n;
    }
    runs[n].value = (uint16_t)start;
    runs[n].length = (uint16_t)(end - start);
    return n + 1;
}

CROARING_ALLOW_UNALIGNED
Fallible(container_t *)
    array_container_negation_range_to_any(const array_container_t *src,
                                          const int range_start,
                                          const int range_end,
                                          typecode_t *result_type) {
    container_t *dst;
    // The result has more than DEFAULT_MAX_SIZE values, so it would be a
    // bitset, but it has at most cardinality + 1 runs: when these runs take
    // less room than a bitset, we build them directly. In the range, the
    // runs are the gaps between the values; outside, the values themselves.
    if (range_end - range_start - src->cardinality > DEFAULT_MAX_SIZE &&
        run_container_serialized_size_in_bytes(src->cardinality + 1) <
            BITSET_CONTAINER_SIZE_IN_WORDS * (int32_t)sizeof(uint64_t)) {
        run_container_t *ans;
        if (is_none(ans = run_container_create_given_capacity(src->cardinality +
                                                              1))) {
            dst = NULL;
            *result_type = RUN_CONTAINER_TYPE;
            return dst;
        }
        const uint16_t *array = src->array;
        const int32_t card = src->cardinality;
        rle16_t *runs = ans->runs;
        int32_t n = 0, k = 0;
        for (; k < card && array[k] < range_start; k++) {
            n = append_run(runs, n, array[k], array[k]);
        }
        uint32_t next = (uint32_t)range_start;  // first value not yet decided
        for (; k < card && array[k] < range_end; k++) {
            if (array[k] > next) n = append_run(runs, n, next, array[k] - 1u);
            next = array[k] + 1u;
        }
        if (next < (uint32_t)range_end) {
            n = append_run(runs, n, next, (uint32_t)range_end - 1);
        }
        for (; k < card; k++) {
            n = append_run(runs, n, array[k], array[k]);
        }
        ans->n_runs = n;
        dst = ans;
        *result_type = RUN_CONTAINER_TYPE;
        return dst;
    }
    if (range_start == 0 && range_end == (1 << 16)) {
        // The negation of a whole array is always a bitset, built in one pass.
        bitset_container_t *ans;
        if (is_none(ans = bitset_container_create())) {
            dst = NULL;
            *result_type = BITSET_CONTAINER_TYPE;
            return dst;
        }
        array_container_negation(src, ans);
        dst = ans;
        *result_type = BITSET_CONTAINER_TYPE;
        return dst;
    }
    bool result_is_bitset;
    return_if_none (
        dst = array_container_negation_range(src, range_start, range_end,
                                             &result_is_bitset)
    );
    *result_type =
        result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
    return dst;
}

/* Negation across a range of the container
 * Compute the  negation of src  and return the result.
 * *result_is_bitset is set true for a bitset result,
 * otherwise the result is an array container.
 * In case of failure, the result will be NULL.
 */
Fallible(container_t *)
    bitset_container_negation_range(const bitset_container_t *src,
                                    const int range_start, const int range_end,
                                    bool *result_is_bitset) {
    container_t *dst;
    // TODO maybe consider density-based estimate
    // and sometimes build result directly as array, with
    // conversion back to bitset if wrong.  Or determine
    // actual result cardinality, then go directly for the known final cont.

    // keep computation using bitsets as long as possible.
    bitset_container_t *t;
    return_if_none (
        t = bitset_container_clone(src)
    );
    bitset_flip_range(t->words, (uint32_t)range_start, (uint32_t)range_end);
    t->cardinality = bitset_container_compute_cardinality(t);

    if (t->cardinality > DEFAULT_MAX_SIZE) {
        dst = t;
        *result_is_bitset = true;
    } else {
        if (is_none(dst = array_container_from_bitset(t))) {
            bitset_container_free(t);
            return nullptr;
        }
        bitset_container_free(t);
        *result_is_bitset = false;
    }
    return dst;
}

/* inplace version */
/*
 * Same as bitset_container_negation except that if the output is to
 * be a
 * bitset_container_t, then src is modified and no allocation is made.
 * If the output is to be an array_container_t, then caller is responsible
 * to free the container.
 */
Fallible(container_t *)
    bitset_container_negation_range_inplace(bitset_container_t *src,
                                            const int range_start,
                                            const int range_end,
                                            bool *result_is_bitset) {
    container_t *dst;
    bitset_flip_range(src->words, (uint32_t)range_start, (uint32_t)range_end);
    src->cardinality = bitset_container_compute_cardinality(src);
    if (src->cardinality > DEFAULT_MAX_SIZE) {
        dst = src;
        *result_is_bitset = true;
        return dst;
    }
    if (is_none(dst = array_container_from_bitset(src))) {
        bitset_flip_range(src->words, (uint32_t)range_start,
                          (uint32_t)range_end);  // undo, src unchanged
        src->cardinality = bitset_container_compute_cardinality(src);
        return nullptr;
    }
    bitset_container_free(src);
    *result_is_bitset = false;
    return dst;
}

/* Negation across a range of container
 * Compute the  negation of src  and return the result.
 * *result_type is set to one of the *_TYPECODES as defined in containers.h
 * In case of failure, the result will be NULL.
 */
CROARING_ALLOW_UNALIGNED
Fallible(container_t *)
    run_container_negation_range(const run_container_t *src,
                                 const int range_start, const int range_end,
                                 typecode_t *result_type) {
    container_t *dst;
    uint8_t return_typecode;

    // follows the Java implementation
    if (range_end <= range_start) {
        return_if_none (
            dst = run_container_clone(src)
        );
        *result_type = RUN_CONTAINER_TYPE;
        return dst;
    }

    run_container_t *ans;
    return_if_none (
        ans = run_container_create_given_capacity(src->n_runs + 1)
    );
    int k = 0;
    for (; k < src->n_runs && src->runs[k].value < range_start; ++k) {
        ans->runs[k] = src->runs[k];
        ans->n_runs++;
    }

    run_container_smart_append_exclusive(
        ans, (uint16_t)range_start, (uint16_t)(range_end - range_start - 1));

    for (; k < src->n_runs; ++k) {
        run_container_smart_append_exclusive(ans, src->runs[k].value,
                                             src->runs[k].length);
    }

    dst = convert_run_to_efficient_container(ans, &return_typecode);
    if (return_typecode != RUN_CONTAINER_TYPE) run_container_free(ans);

    *result_type = cast(typecode_t, return_typecode);
    return dst;
}

/*
 * Same as run_container_negation except that if the output is to
 * be a
 * run_container_t, and has the capacity to hold the result,
 * then src is modified and no allocation is made.
 */
Fallible(container_t *)
    run_container_negation_range_inplace(run_container_t *src,
                                         const int range_start,
                                         const int range_end,
                                         typecode_t *result_type) {
    container_t *dst;
    uint8_t return_typecode;

    if (range_end <= range_start) {
        dst = src;
        *result_type = RUN_CONTAINER_TYPE;
        return dst;
    }

    // TODO: efficient special case when range is 0 to 65535 inclusive

    if (src->capacity == src->n_runs) {
        // no excess room.  More checking to see if result can fit
        bool last_val_before_range = false;
        bool first_val_in_range = false;
        bool last_val_in_range = false;
        bool first_val_past_range = false;

        if (range_start > 0)
            last_val_before_range =
                run_container_contains(src, (uint16_t)(range_start - 1));
        first_val_in_range = run_container_contains(src, (uint16_t)range_start);

        if (last_val_before_range == first_val_in_range) {
            last_val_in_range =
                run_container_contains(src, (uint16_t)(range_end - 1));
            if (range_end != 0x10000)
                first_val_past_range =
                    run_container_contains(src, (uint16_t)range_end);

            if (last_val_in_range ==
                first_val_past_range) {  // no space for inplace
                return_if_none (
                    dst = run_container_negation_range(src, range_start,
                                                       range_end, result_type)
                );
                run_container_free(src);
                return dst;
            }
        }
    }
    // all other cases: result will fit

    run_container_t *ans = src;
    int my_nbr_runs = src->n_runs;

    ans->n_runs = 0;
    int k = 0;
    for (; (k < my_nbr_runs) && (src->runs[k].value < range_start); ++k) {
        // ans->runs[k] = src->runs[k]; (would be self-copy)
        ans->n_runs++;
    }

    // as with Java implementation, use locals to give self a buffer of depth 1
    rle16_t buffered = CROARING_MAKE_RLE16(0, 0);
    rle16_t next = buffered;
    if (k < my_nbr_runs) buffered = src->runs[k];

    run_container_smart_append_exclusive(
        ans, (uint16_t)range_start, (uint16_t)(range_end - range_start - 1));

    for (; k < my_nbr_runs; ++k) {
        if (k + 1 < my_nbr_runs) next = src->runs[k + 1];

        run_container_smart_append_exclusive(ans, buffered.value,
                                             buffered.length);
        buffered = next;
    }

    dst = convert_run_to_efficient_container(ans, &return_typecode);
    if (return_typecode != RUN_CONTAINER_TYPE) run_container_free(ans);

    *result_type = cast(typecode_t, return_typecode);
    return dst;
}

#ifdef __cplusplus
}  // namespace internal {
}  // namespace roaring {
#endif
END_ROARING_EXPORTS
