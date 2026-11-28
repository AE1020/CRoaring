/*
 * mixed_xor.c
 */

#include <assert.h>
#include <string.h>

#define ROARING_USE_SHORTHANDS 1  // see stripinc() in amalgamation.sh
#include <roaring/bitset_util.h>
#include <roaring/containers/containers.h>
#include <roaring/containers/convert.h>
#include <roaring/containers/mixed_xor.h>
#include <roaring/containers/perfparameters.h>

BEGIN_ROARING_EXPORTS
#ifdef __cplusplus
namespace roaring {
namespace internal {
#endif

/* Compute the xor of src_1 and src_2 and return the result.
 * *result_is_bitset is set true iff the result is a bitset  */
Fallible(container_t *)
    array_bitset_container_xor(const array_container_t *src_1,
                               const bitset_container_t *src_2,
                               bool *result_is_bitset) {
    container_t *dst;
    bitset_container_t *result;
    return_if_none (
        result = bitset_container_create()
    );
    bitset_container_copy(src_2, result);
    result->cardinality = (int32_t)bitset_flip_list_withcard(
        result->words, result->cardinality, src_1->array, src_1->cardinality);

    // do required type conversions.
    if (result->cardinality <= DEFAULT_MAX_SIZE) {
        if (is_none(dst = array_container_from_bitset(result))) {
            bitset_container_free(result);
            return nullptr;
        }
        bitset_container_free(result);
        *result_is_bitset = false;
        return dst;
    }
    dst = result;
    *result_is_bitset = true;
    return dst;
}

/* Compute the xor of src_1 and src_2 and write the result to
 * dst. It is allowed for src_2 to be dst.  This version does not
 * update the cardinality of dst (it is set to BITSET_UNKNOWN_CARDINALITY).
 */

void array_bitset_container_lazy_xor(const array_container_t *src_1,
                                     const bitset_container_t *src_2,
                                     bitset_container_t *dst) {
    if (src_2 != dst) bitset_container_copy(src_2, dst);
    bitset_flip_list(dst->words, src_1->array, src_1->cardinality);
    dst->cardinality = BITSET_UNKNOWN_CARDINALITY;
}

/* Compute the xor of src_1 and src_2 and return the result. Result may be
 * either a bitset or an array container (*result_is_bitset says which).
 */

Fallible(container_t *)
    run_bitset_container_xor(const run_container_t *src_1,
                             const bitset_container_t *src_2,
                             bool *result_is_bitset) {
    container_t *dst;
    bitset_container_t *result;
    return_if_none (
        result = bitset_container_create()
    );

    bitset_container_copy(src_2, result);
    for (int32_t rlepos = 0; rlepos < src_1->n_runs; ++rlepos) {
        rle16_t rle = src_1->runs[rlepos];
        bitset_flip_range(result->words, rle.value,
                          rle.value + rle.length + UINT32_C(1));
    }
    result->cardinality = bitset_container_compute_cardinality(result);

    if (result->cardinality <= DEFAULT_MAX_SIZE) {
        if (is_none(dst = array_container_from_bitset(result))) {
            bitset_container_free(result);
            return nullptr;
        }
        bitset_container_free(result);
        *result_is_bitset = false;
        return dst;
    }
    dst = result;
    *result_is_bitset = true;
    return dst;
}

/* lazy xor.  Dst is initialized and may be equal to src_2.
 *  Result is left as a bitset container, even if actual
 *  cardinality would dictate an array container.
 */

void run_bitset_container_lazy_xor(const run_container_t *src_1,
                                   const bitset_container_t *src_2,
                                   bitset_container_t *dst) {
    if (src_2 != dst) bitset_container_copy(src_2, dst);
    for (int32_t rlepos = 0; rlepos < src_1->n_runs; ++rlepos) {
        rle16_t rle = src_1->runs[rlepos];
        bitset_flip_range(dst->words, rle.value,
                          rle.value + rle.length + UINT32_C(1));
    }
    dst->cardinality = BITSET_UNKNOWN_CARDINALITY;
}

/* The result can be any kind of container (*result_type says which).
 */

Fallible(container_t *) array_run_container_xor(const array_container_t *src_1,
                                                const run_container_t *src_2,
                                                typecode_t *result_type) {
    container_t *dst;
    // semi following Java XOR implementation as of May 2016
    // the C OR implementation works quite differently and can return a run
    // container
    // TODO could optimize for full run containers.

    // use of lazy following Java impl.
    const int arbitrary_threshold = 32;
    if (src_1->cardinality < arbitrary_threshold) {
        run_container_t *ans;
        return_if_none (
            ans = run_container_create()
        );
        // keeps runs.
        if (is_none(array_run_container_lazy_xor(src_1, src_2, ans))) {
            run_container_free(ans);
            return nullptr;
        }
        uint8_t typecode_after;
        dst = convert_run_to_efficient_container_and_free(ans, &typecode_after);
        *result_type = cast(typecode_t, typecode_after);
        return dst;
    }

    int card = run_container_cardinality(src_2);
    if (card <= DEFAULT_MAX_SIZE) {
        // Java implementation works with the array, xoring the run elements via
        // iterator
        array_container_t *temp;
        return_if_none (
            temp = array_container_from_run(src_2)
        );
        bool result_is_bitset;
        if (is_none(dst = array_array_container_xor(temp, src_1,
                                                    &result_is_bitset))) {
            array_container_free(temp);
            return nullptr;
        }
        array_container_free(temp);
        *result_type =
            result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;

    } else {  // guess that it will end up as a bitset
        bitset_container_t *result;
        return_if_none (
            result = bitset_container_from_run(src_2)
        );
        bool result_is_bitset;
        if (is_none(dst = bitset_array_container_ixor(result, src_1,
                                                      &result_is_bitset))) {
            bitset_container_free(result);
            return nullptr;
        }
        // any necessary type conversion has been done by the ixor
        *result_type =
            result_is_bitset ? BITSET_CONTAINER_TYPE : ARRAY_CONTAINER_TYPE;
    }
    return dst;
}

/* Dst is a valid run container. (Can it be src_2? Let's say not.)
 * Leaves result as run container, even if other options are
 * smaller.
 */

Fallible(bool) array_run_container_lazy_xor(const array_container_t *src_1,
                                            const run_container_t *src_2,
                                            run_container_t *dst) {
    return_if_none (
        run_container_grow(dst, src_1->cardinality + src_2->n_runs, false)
    );
    int32_t rlepos = 0;
    int32_t arraypos = 0;
    dst->n_runs = 0;

    while ((rlepos < src_2->n_runs) && (arraypos < src_1->cardinality)) {
        if (src_2->runs[rlepos].value <= src_1->array[arraypos]) {
            run_container_smart_append_exclusive(dst, src_2->runs[rlepos].value,
                                                 src_2->runs[rlepos].length);
            rlepos++;
        } else {
            run_container_smart_append_exclusive(dst, src_1->array[arraypos],
                                                 0);
            arraypos++;
        }
    }
    while (arraypos < src_1->cardinality) {
        run_container_smart_append_exclusive(dst, src_1->array[arraypos], 0);
        arraypos++;
    }
    while (rlepos < src_2->n_runs) {
        run_container_smart_append_exclusive(dst, src_2->runs[rlepos].value,
                                             src_2->runs[rlepos].length);
        rlepos++;
    }
    return true;
}

/* The result can be any kind of container (*result_type says which).
 */

Fallible(container_t *) run_run_container_xor(const run_container_t *src_1,
                                              const run_container_t *src_2,
                                              typecode_t *result_type) {
    container_t *dst;
    run_container_t *ans;
    return_if_none (
        ans = run_container_create()
    );
    if (is_none(run_container_xor(src_1, src_2, ans))) {
        run_container_free(ans);
        return nullptr;
    }
    uint8_t typecode_after;
    dst = convert_run_to_efficient_container_and_free(ans, &typecode_after);
    *result_type = cast(typecode_t, typecode_after);
    return dst;
}

/*
 * Java implementation (as of May 2016) for array_run, run_run
 * and  bitset_run don't do anything different for inplace.
 * Could adopt the mixed_union.c approach instead (ie, using
 * smart_append_exclusive)
 *
 */

Fallible(container_t *)
    array_array_container_xor(const array_container_t *src_1,
                              const array_container_t *src_2,
                              bool *result_is_bitset) {
    container_t *dst;
    int totalCardinality =
        src_1->cardinality + src_2->cardinality;  // upper bound
    if (totalCardinality <= DEFAULT_MAX_SIZE) {
        return_if_none (
            dst = array_container_create_given_capacity(totalCardinality)
        );
        assert_not_none (  // dst was created with room for both
            array_container_xor(src_1, src_2, downcast dst)
        );
        *result_is_bitset = false;
        return dst;
    }
    return_if_none (
        dst = bitset_container_from_array(src_1)
    );
    *result_is_bitset = true;
    bitset_container_t *ourbitset = downcast dst;
    ourbitset->cardinality = (uint32_t)bitset_flip_list_withcard(
        ourbitset->words, src_1->cardinality, src_2->array, src_2->cardinality);
    if (ourbitset->cardinality <= DEFAULT_MAX_SIZE) {  // need to convert!
        if (is_none(dst = array_container_from_bitset(ourbitset))) {
            bitset_container_free(ourbitset);
            return nullptr;
        }
        bitset_container_free(ourbitset);
        *result_is_bitset = false;
    }
    return dst;
}

Fallible(container_t *)
    array_array_container_lazy_xor(const array_container_t *src_1,
                                   const array_container_t *src_2,
                                   bool *result_is_bitset) {
    container_t *dst;
    int totalCardinality = src_1->cardinality + src_2->cardinality;
    //
    // We assume that operations involving bitset containers will be faster than
    // operations involving solely array containers, except maybe when array
    // containers are small. Indeed, for example, it is cheap to compute the
    // exclusive union between an array and a bitset container, generally more
    // so than between a large array and another array. So it is advantageous to
    // favour bitset containers during the computation. Of course, if we convert
    // array containers eagerly to bitset containers, we may later need to
    // revert the bitset containers to array containerr to satisfy the Roaring
    // format requirements, but such one-time conversions at the end may not be
    // overly expensive. We arrived to this design based on extensive
    // benchmarking on unions. For XOR/exclusive union, we simply followed the
    // heuristic used by the unions (see  mixed_union.c). Further tuning is
    // possible.
    //
    if (totalCardinality <= ARRAY_LAZY_LOWERBOUND) {
        return_if_none (
            dst = array_container_create_given_capacity(totalCardinality)
        );
        assert_not_none (  // dst was created with room for both
            array_container_xor(src_1, src_2, downcast dst)
        );
        *result_is_bitset = false;
        return dst;
    }
    return_if_none (
        dst = bitset_container_from_array(src_1)
    );
    *result_is_bitset = true;
    if (dst != NULL) {
        bitset_container_t *ourbitset = downcast dst;
        bitset_flip_list(ourbitset->words, src_2->array, src_2->cardinality);
        ourbitset->cardinality = BITSET_UNKNOWN_CARDINALITY;
    }
    return dst;
}

/* Compute the xor of src_1 and src_2 and return the result. *result_is_bitset
 * is set to "result is a bitset"
 */

Fallible(container_t *)
    bitset_bitset_container_xor(const bitset_container_t *src_1,
                                const bitset_container_t *src_2,
                                bool *result_is_bitset) {
    container_t *dst;
    bitset_container_t *ans;
    return_if_none (
        ans = bitset_container_create()
    );
    int card = bitset_container_xor(src_1, src_2, ans);
    if (card <= DEFAULT_MAX_SIZE) {
        if (is_none(dst = array_container_from_bitset(ans))) {
            bitset_container_free(ans);
            return nullptr;
        }
        bitset_container_free(ans);
        *result_is_bitset = false;
    } else {
        dst = ans;
        *result_is_bitset = true;
    }
    return dst;
}

/* Compute the xor of src_1 and src_2 and return the result. It will modify
 * src_1 and return it if the result is a bitset. Otherwise, it will free src_1
 * and return a new array container. In both cases, the caller is responsible
 * for deallocating the result. Sets *result_is_bitset true iff the result is a
 * bitset  */

Fallible(container_t *)
    bitset_array_container_ixor(bitset_container_t *src_1,
                                const array_container_t *src_2,
                                bool *result_is_bitset) {
    container_t *dst = src_1;
    src_1->cardinality = (uint32_t)bitset_flip_list_withcard(
        src_1->words, src_1->cardinality, src_2->array, src_2->cardinality);

    if (src_1->cardinality <= DEFAULT_MAX_SIZE) {
        if (is_none(dst = array_container_from_bitset(src_1))) {
            src_1->cardinality = (uint32_t)bitset_flip_list_withcard(
                src_1->words, src_1->cardinality, src_2->array,
                src_2->cardinality);  // undo, src_1 unchanged
            return nullptr;
        }
        bitset_container_free(src_1);
        *result_is_bitset = false;
    } else {
        *result_is_bitset = true;
    }
    return dst;
}

/* a bunch of in-place, some of which may not *really* be inplace.
 * TODO: write actual inplace routine if efficiency warrants it
 * Anything inplace with a bitset is a good candidate
 */

Fallible(container_t *)
    bitset_bitset_container_ixor(bitset_container_t *src_1,
                                 const bitset_container_t *src_2,
                                 bool *result_is_bitset) {
    container_t *dst;
    int card = bitset_container_xor(src_1, src_2, src_1);
    if (card <= DEFAULT_MAX_SIZE) {
        if (is_none(dst = array_container_from_bitset(src_1))) {
            bitset_container_xor(src_1, src_2, src_1);  // undo, src_1 unchanged
            return nullptr;
        }
        bitset_container_free(src_1);
        *result_is_bitset = false;
    } else {
        dst = src_1;
        *result_is_bitset = true;
    }
    return dst;
}

Fallible(container_t *)
    array_bitset_container_ixor(array_container_t *src_1,
                                const bitset_container_t *src_2,
                                bool *result_is_bitset) {
    container_t *dst;
    return_if_none (
        dst = array_bitset_container_xor(src_1, src_2, result_is_bitset)
    );
    array_container_free(src_1);
    return dst;
}

/* Compute the xor of src_1 and src_2 and return the result. Result may be
 * either a bitset or an array container (*result_is_bitset says which).
 */

Fallible(container_t *)
    run_bitset_container_ixor(run_container_t *src_1,
                              const bitset_container_t *src_2,
                              bool *result_is_bitset) {
    container_t *dst;
    return_if_none (
        dst = run_bitset_container_xor(src_1, src_2, result_is_bitset)
    );
    run_container_free(src_1);
    return dst;
}

Fallible(container_t *) bitset_run_container_ixor(bitset_container_t *src_1,
                                                  const run_container_t *src_2,
                                                  bool *result_is_bitset) {
    container_t *dst;
    return_if_none (
        dst = run_bitset_container_xor(src_2, src_1, result_is_bitset)
    );
    bitset_container_free(src_1);
    return dst;
}

/* The result can be any kind of container (*result_type says which).
 */

Fallible(container_t *) array_run_container_ixor(array_container_t *src_1,
                                                 const run_container_t *src_2,
                                                 typecode_t *result_type) {
    container_t *dst;
    return_if_none (
        dst = array_run_container_xor(src_1, src_2, result_type)
    );
    array_container_free(src_1);
    return dst;
}

Fallible(container_t *) run_array_container_ixor(run_container_t *src_1,
                                                 const array_container_t *src_2,
                                                 typecode_t *result_type) {
    container_t *dst;
    return_if_none (
        dst = array_run_container_xor(src_2, src_1, result_type)
    );
    run_container_free(src_1);
    return dst;
}

Fallible(container_t *)
    array_array_container_ixor(array_container_t *src_1,
                               const array_container_t *src_2,
                               bool *result_is_bitset) {
    container_t *dst;
    return_if_none (
        dst = array_array_container_xor(src_1, src_2, result_is_bitset)
    );
    array_container_free(src_1);
    return dst;
}

Fallible(container_t *)
    run_run_container_ixor(run_container_t *src_1, const run_container_t *src_2,
                           typecode_t *result_type) {
    container_t *dst;
    return_if_none (
        dst = run_run_container_xor(src_1, src_2, result_type)
    );
    run_container_free(src_1);
    return dst;
}

#ifdef __cplusplus
}  // namespace internal {
}  // namespace roaring {
#endif
END_ROARING_EXPORTS
