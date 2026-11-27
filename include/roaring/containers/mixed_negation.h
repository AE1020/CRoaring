/*
 * mixed_negation.h
 *
 * This header declares negation (complement) operations for Roaring
 * containers, both over the full 16-bit container domain and over specified
 * subranges. Depending on the input representation and the density of the
 * complement, the result may need to switch between array, bitset, and run
 * containers.
 *
 * The file includes both allocating and inplace-oriented variants so callers
 * can choose between simple result construction and reuse of an existing
 * container when that is practical.
 */

#ifndef INCLUDE_CONTAINERS_MIXED_NEGATION_H_
#define INCLUDE_CONTAINERS_MIXED_NEGATION_H_

#include <roaring/containers/array.h>
#include <roaring/containers/bitset.h>
#include <roaring/containers/run.h>

BEGIN_ROARING_EXPORTS
#ifdef __cplusplus
namespace roaring {
namespace internal {
#endif

/* Negation across the entire range of the container.
 * Compute the  negation of src  and write the result
 * to *dst. The complement of a
 * sufficiently sparse set will always be dense and a hence a bitmap
 * We assume that dst is pre-allocated and a valid bitset container
 * There can be no in-place version.
 */
void array_container_negation(const array_container_t *src,
                              bitset_container_t *dst);

/* Negation across the entire range of the container
 * Compute the  negation of src  and return the result.
 * *result_is_bitset is set true for a bitset result,
 * otherwise the result is an array container.
 * In case of failure, the result will be NULL.
 */
container_t *bitset_container_negation(const bitset_container_t *src,
                                       bool *result_is_bitset);

/* inplace version */
/*
 * Same as bitset_container_negation except that if the output is to
 * be a
 * bitset_container_t, then src is modified and no allocation is made.
 * If the output is to be an array_container_t, then caller is responsible
 * to free the container.
 */
container_t *bitset_container_negation_inplace(bitset_container_t *src,
                                               bool *result_is_bitset);

/* Negation across the entire range of container
 * Compute the  negation of src  and return the result.
 * *result_type is set to one of the *_TYPECODES as defined in containers.h
 * In case of failure, the result will be NULL.
 */
container_t *run_container_negation(const run_container_t *src,
                                    typecode_t *result_type);

/*
 * Same as run_container_negation except that if the output is to
 * be a
 * run_container_t, and has the capacity to hold the result,
 * then src is modified and no allocation is made.
 */
container_t *run_container_negation_inplace(run_container_t *src,
                                            typecode_t *result_type);

/* Negation across a range of the container.
 * Compute the  negation of src  and return the result.
 * Sets *result_is_bitset true if the result is a bitset container
 * and false for an array container.
 */
container_t *array_container_negation_range(const array_container_t *src,
                                            const int range_start,
                                            const int range_end,
                                            bool *result_is_bitset);

/* Even when the result would fit, it is unclear how to make an
 * inplace version without inefficient copying.  Thus this routine
 * may be a wrapper for the non-in-place version
 */
container_t *array_container_negation_range_inplace(array_container_t *src,
                                                    const int range_start,
                                                    const int range_end,
                                                    bool *result_is_bitset);

/* Negation across a range of the container.
 * Compute the negation of src and return the result. Unlike
 * array_container_negation_range, the result may be a run container: the
 * negation of a sparse array over a large range has few runs. *result_type
 * is set to the typecode of the result.
 */
container_t *array_container_negation_range_to_any(const array_container_t *src,
                                                   const int range_start,
                                                   const int range_end,
                                                   typecode_t *result_type);

/* Negation across a range of the container
 * Compute the  negation of src  and return the result.
 * *result_is_bitset is set true for a bitset result,
 * otherwise the result is an array container.
 * In case of failure, the result will be NULL.
 */
container_t *bitset_container_negation_range(const bitset_container_t *src,
                                             const int range_start,
                                             const int range_end,
                                             bool *result_is_bitset);

/* inplace version */
/*
 * Same as bitset_container_negation except that if the output is to
 * be a
 * bitset_container_t, then src is modified and no allocation is made.
 * If the output is to be an array_container_t, then caller is responsible
 * to free the container.
 */
container_t *bitset_container_negation_range_inplace(bitset_container_t *src,
                                                     const int range_start,
                                                     const int range_end,
                                                     bool *result_is_bitset);

/* Negation across a range of container
 * Compute the  negation of src  and return the result.
 * *result_type is set to one of the *_TYPECODES as defined in containers.h
 * In case of failure, the result will be NULL.
 */
container_t *run_container_negation_range(const run_container_t *src,
                                          const int range_start,
                                          const int range_end,
                                          typecode_t *result_type);

/*
 * Same as run_container_negation except that if the output is to
 * be a
 * run_container_t, and has the capacity to hold the result,
 * then src is modified and no allocation is made.
 */
container_t *run_container_negation_range_inplace(run_container_t *src,
                                                  const int range_start,
                                                  const int range_end,
                                                  typecode_t *result_type);

#ifdef __cplusplus
}  // namespace internal {
}  // namespace roaring {
#endif
END_ROARING_EXPORTS

#endif /* INCLUDE_CONTAINERS_MIXED_NEGATION_H_ */
