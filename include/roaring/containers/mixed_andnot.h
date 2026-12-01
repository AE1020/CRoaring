/*
 * mixed_andnot.h
 *
 * This header declares mixed-container difference operations of the form
 * `A \ B` (also called andnot) between Roaring container types such as array,
 * bitset, and run containers. These helpers are used when the operands have
 * different internal representations and the result may need to change
 * representation depending on density.
 *
 * The file includes both allocating and inplace-oriented variants so callers
 * can either materialize a fresh result or reuse storage when that is
 * efficient and semantically allowed.
 */
#ifndef INCLUDE_CONTAINERS_MIXED_ANDNOT_H_
#define INCLUDE_CONTAINERS_MIXED_ANDNOT_H_

#include <roaring/containers/array.h>
#include <roaring/containers/bitset.h>
#include <roaring/containers/run.h>

BEGIN_ROARING_EXPORTS
#ifdef __cplusplus
namespace roaring {
namespace internal {
#endif

/* Compute the andnot of src_1 and src_2 and write the result to
 * dst, a valid array container that could be the same as dst.
 *
 * Returns none (false) if growing dst fails, in which case dst is unchanged.
 * (When dst is src_1, it never needs to grow.)
 */
Fallible(bool) array_bitset_container_andnot(const array_container_t *src_1,
                                             const bitset_container_t *src_2,
                                             array_container_t *dst);

/* Compute the andnot of src_1 and src_2 and write the result to
 * src_1 */

void array_bitset_container_iandnot(array_container_t *src_1,
                                    const bitset_container_t *src_2);

/* Compute the andnot of src_1 and src_2 and return the result.
 * *result_is_bitset is set true for a bitset result, false for array
 */

Fallible(container_t *)
    bitset_array_container_andnot(const bitset_container_t *src_1,
                                  const array_container_t *src_2,
                                  bool *result_is_bitset);

/* Compute the andnot of src_1 and src_2 and return the result. It will modify
 * src_1 and return it if the result is a bitset. Otherwise, it will free src_1
 * and return a new array container. In both cases, the caller is responsible
 * for deallocating the result. Sets *result_is_bitset true iff the result is a
 * bitset.
 *
 * Returns none if an allocation fails, in which case src_1 has been freed
 * (it may already have been cut down too small to be a bitset).  */

Fallible(container_t *)
    bitset_array_container_iandnot(bitset_container_t *src_1,
                                   const array_container_t *src_2,
                                   bool *result_is_bitset);

/* Compute the andnot of src_1 and src_2 and return the result. Result may be
 * either a bitset or an array container (*result_is_bitset says which).
 */

Fallible(container_t *)
    run_bitset_container_andnot(const run_container_t *src_1,
                                const bitset_container_t *src_2,
                                bool *result_is_bitset);

/* Compute the andnot of src_1 and src_2 and return the result. Result may be
 * either a bitset or an array container (*result_is_bitset says which).
 *
 * Returns none if an allocation fails, in which case src_1 has been freed,
 * as the bitset versions must do.
 */

Fallible(container_t *)
    run_bitset_container_iandnot(run_container_t *src_1,
                                 const bitset_container_t *src_2,
                                 bool *result_is_bitset);

/* Compute the andnot of src_1 and src_2 and return the result. Result may be
 * either a bitset or an array container (*result_is_bitset says which).
 */

Fallible(container_t *)
    bitset_run_container_andnot(const bitset_container_t *src_1,
                                const run_container_t *src_2,
                                bool *result_is_bitset);

/* Compute the andnot of src_1 and src_2 and return the result. It will modify
 * src_1 and return it if the result is a bitset. Otherwise, it will free src_1
 * and return a new array container. In both cases, the caller is responsible
 * for deallocating the result. Sets *result_is_bitset true iff the result is a
 * bitset.
 *
 * Returns none if an allocation fails, in which case src_1 has been freed
 * (it may already have been cut down too small to be a bitset).  */

Fallible(container_t *)
    bitset_run_container_iandnot(bitset_container_t *src_1,
                                 const run_container_t *src_2,
                                 bool *result_is_bitset);

/* The result can be any type of container (*result_type says which).
 */

Fallible(container_t *)
    run_array_container_andnot(const run_container_t *src_1,
                               const array_container_t *src_2,
                               typecode_t *result_type);

/* Compute the andnot of src_1 and src_2 and return the result. It will modify
 * src_1 and return it if the result is a bitset. Otherwise, it will free src_1
 * and return a new array container. In both cases, the caller is responsible
 * for deallocating the result. *result_type says what kind of container the
 * result is.
 *
 * Returns none if an allocation fails, in which case src_1 has been freed,
 * as the bitset versions must do.
 */

Fallible(container_t *)
    run_array_container_iandnot(run_container_t *src_1,
                                const array_container_t *src_2,
                                typecode_t *result_type);

/* dst must be a valid array container, allowed to be src_1
 *
 * Returns none (false) if growing dst fails, in which case dst is unchanged.
 * (When dst is src_1, it never needs to grow.)
 */

Fallible(bool) array_run_container_andnot(const array_container_t *src_1,
                                          const run_container_t *src_2,
                                          array_container_t *dst);

/* dst does not indicate a valid container initially.  Eventually it
 * can become any kind of container.
 */

void array_run_container_iandnot(array_container_t *src_1,
                                 const run_container_t *src_2);

/* The result can be any kind of container (*result_type says which).
 */

Fallible(container_t *) run_run_container_andnot(const run_container_t *src_1,
                                                 const run_container_t *src_2,
                                                 typecode_t *result_type);

/* Compute the andnot of src_1 and src_2 and return the result. It will modify
 * src_1 and return it if the result is a bitset. Otherwise, it will free src_1
 * and return a new array container. In both cases, the caller is responsible
 * for deallocating the result. *result_type says what kind of container the
 * result is.
 *
 * Returns none if an allocation fails, in which case src_1 has been freed,
 * as the bitset versions must do.
 */

Fallible(container_t *) run_run_container_iandnot(run_container_t *src_1,
                                                  const run_container_t *src_2,
                                                  typecode_t *result_type);

/*
 * dst is a valid array container and may be the same as src_1
 *
 * Returns none (false) if growing dst fails, in which case dst is unchanged.
 */

Fallible(bool) array_array_container_andnot(const array_container_t *src_1,
                                            const array_container_t *src_2,
                                            array_container_t *dst);

/* inplace array-array andnot will always be able to reuse the space of
 * src_1 */
void array_array_container_iandnot(array_container_t *src_1,
                                   const array_container_t *src_2);

/* Compute the andnot of src_1 and src_2 and return the result.
 * *result_is_bitset is set to "result is a bitset"
 */

Fallible(container_t *)
    bitset_bitset_container_andnot(const bitset_container_t *src_1,
                                   const bitset_container_t *src_2,
                                   bool *result_is_bitset);

/* Compute the andnot of src_1 and src_2 and return the result. It will modify
 * src_1 and return it if the result is a bitset. Otherwise, it will free src_1
 * and return a new array container. In both cases, the caller is responsible
 * for deallocating the result. Sets *result_is_bitset true iff the result is a
 * bitset.
 *
 * Returns none if an allocation fails, in which case src_1 has been freed
 * (it may already have been cut down too small to be a bitset).  */

Fallible(container_t *)
    bitset_bitset_container_iandnot(bitset_container_t *src_1,
                                    const bitset_container_t *src_2,
                                    bool *result_is_bitset);

#ifdef __cplusplus
}  // namespace internal {
}  // namespace roaring {
#endif
END_ROARING_EXPORTS

#endif
