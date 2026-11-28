/*
 * mixed_union.h
 *
 * This header declares union operations between different Roaring container
 * types, such as array, bitset, and run containers. These mixed-operation
 * helpers are used when the two input containers do not share the same
 * representation and the result may need to stay in, or be converted to, a
 * representation chosen according to the data.
 *
 * The file includes regular, lazy, and inplace variants so callers can select
 * between fully maintained results and faster deferred-maintenance paths.
 */

#ifndef INCLUDE_CONTAINERS_MIXED_UNION_H_
#define INCLUDE_CONTAINERS_MIXED_UNION_H_

/* These functions appear to exclude cases where the
 * inputs have the same type and the output is guaranteed
 * to have the same type as the inputs.  Eg, bitset unions
 */

#include <roaring/containers/array.h>
#include <roaring/containers/bitset.h>
#include <roaring/containers/run.h>

BEGIN_ROARING_EXPORTS
#ifdef __cplusplus
namespace roaring {
namespace internal {
#endif

/* Compute the union of src_1 and src_2 and write the result to
 * dst. It is allowed for src_2 to be dst.   */
void array_bitset_container_union(const array_container_t *src_1,
                                  const bitset_container_t *src_2,
                                  bitset_container_t *dst);

/* Compute the union of src_1 and src_2 and write the result to
 * dst. It is allowed for src_2 to be dst.  This version does not
 * update the cardinality of dst (it is set to BITSET_UNKNOWN_CARDINALITY). */
void array_bitset_container_lazy_union(const array_container_t *src_1,
                                       const bitset_container_t *src_2,
                                       bitset_container_t *dst);

/* Compute the union between src_1 and src_2 and return the result. If
 * *result_is_bitset is set true, the result is a bitset_container_t otherwise
 * is a array_container_t. In case of failure, the result will be NULL.
 */
Fallible(container_t *)
    array_array_container_union(const array_container_t *src_1,
                                const array_container_t *src_2,
                                bool *result_is_bitset);

/* Compute the union between src_1 and src_2.  If *result_is_bitset is set
 * true, the result is a new bitset_container_t, otherwise it is an
 * array_container_t.  An array result is written into src_1 when it fits, and
 * src_1 is returned; otherwise a new container is returned.  In case of
 * failure, NULL is returned.
 */
Fallible(container_t *)
    array_array_container_inplace_union(array_container_t *src_1,
                                        const array_container_t *src_2,
                                        bool *result_is_bitset);

/*
 * Same as array_array_container_union except that it will more eagerly produce
 * a bitset.
 */
Fallible(container_t *)
    array_array_container_lazy_union(const array_container_t *src_1,
                                     const array_container_t *src_2,
                                     bool *result_is_bitset);

/*
 * Same as array_array_container_inplace_union except that it will more eagerly
 * produce a bitset.
 */
Fallible(container_t *)
    array_array_container_lazy_inplace_union(array_container_t *src_1,
                                             const array_container_t *src_2,
                                             bool *result_is_bitset);

/* Compute the union of src_1 and src_2 and write the result to
 * dst. We assume that dst is a
 * valid container. The result might need to be further converted to array or
 * bitset container,
 * the caller is responsible for the eventual conversion.
 *
 * Returns none (false) if an allocation fails, in which case dst is unchanged.
 */
Fallible(bool) array_run_container_union(const array_container_t *src_1,
                                         const run_container_t *src_2,
                                         run_container_t *dst);

/* Compute the union of src_1 and src_2 and write the result to
 * src2. The result might need to be further converted to array or
 * bitset container,
 * the caller is responsible for the eventual conversion.
 *
 * Returns none (false) if growing src_2 fails, in which case src_2 is
 * unchanged.
 */
Fallible(bool) array_run_container_inplace_union(const array_container_t *src_1,
                                                 run_container_t *src_2);

/* Compute the union of src_1 and src_2 and write the result to
 * dst. It is allowed for dst to be src_2.
 * If run_container_is_full(src_1) is true, you must not be calling this
 *function.
 **/
void run_bitset_container_union(const run_container_t *src_1,
                                const bitset_container_t *src_2,
                                bitset_container_t *dst);

/* Compute the union of src_1 and src_2 and write the result to
 * dst. It is allowed for dst to be src_2.  This version does not
 * update the cardinality of dst (it is set to BITSET_UNKNOWN_CARDINALITY).
 * If run_container_is_full(src_1) is true, you must not be calling this
 * function.
 * */
void run_bitset_container_lazy_union(const run_container_t *src_1,
                                     const bitset_container_t *src_2,
                                     bitset_container_t *dst);

#ifdef __cplusplus
}  // namespace internal {
}  // namespace roaring {
#endif
END_ROARING_EXPORTS

#endif /* INCLUDE_CONTAINERS_MIXED_UNION_H_ */
