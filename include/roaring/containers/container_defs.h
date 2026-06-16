/*
 * container_defs.h
 *
 * Unlike containers.h (which is a file aggregating all the container includes,
 * like array.h, bitset.h, and run.h) this is a file included BY those headers
 * to do things like define the container base class `container_t`.
 */

#ifndef INCLUDE_CONTAINERS_CONTAINER_DEFS_H_
#define INCLUDE_CONTAINERS_CONTAINER_DEFS_H_

#include <roaring/portability.h>  // for BEGIN_ROARING_EXPORTS

// The preferences are a separate file to separate out tweakable parameters
#include <roaring/containers/perfparameters.h>

BEGIN_ROARING_EXPORTS
#ifdef __cplusplus
namespace roaring {
namespace internal {
#endif

/*
 * See croaring_container_t for notes on being void vs. an "empty base class".
 * This macro abstracts that, and the debugging feature of storing a container
 * type so Needful can do cast checks at runtime (if NEEDFUL_CAST_CALLS_HOOKS)
 */
#if ROARING_CPP_ENHANCED  // means no `extern "C"` in BEGIN_ROARING_EXPORTS
#if ROARING_CONTAINERS_STORE_TYPE
#define DECLARE_CROARING_CONTAINER(name)                       \
    struct croaring_##name##_s : public croaring_container_t { \
        croaring_typecode_t container_type;
#else
#define DECLARE_CROARING_CONTAINER(name) \
    struct croaring_##name##_s : public croaring_container_t {
#endif
#else  // Note: container_t* is just void* in C builds
#if ROARING_CONTAINERS_STORE_TYPE
#define DECLARE_CROARING_CONTAINER(name) \
    struct croaring_##name##_s {         \
        croaring_typecode_t container_type;
#else
#define DECLARE_CROARING_CONTAINER(name) struct croaring_##name##_s {
#endif
#endif

#ifdef __cplusplus  // will be namespaced inside roaring::internal
#define END_DECLARE_CROARING_CONTAINER(name)            \
    }                                                   \
    ;                                                   \
    typedef struct croaring_##name##_s croaring_##name; \
    typedef struct croaring_##name##_s name;  // e.g. bitset_container_t
#else
#define END_DECLARE_CROARING_CONTAINER(name) \
    }                                        \
    ;                                        \
    typedef struct croaring_##name##_s croaring_##name;
#endif

/*
 * The switch case statements follow
 * BITSET_CONTAINER_TYPE -- ARRAY_CONTAINER_TYPE -- RUN_CONTAINER_TYPE
 * so it makes more sense to number them 1, 2, 3 (in the vague hope that the
 * compiler might exploit this ordering).
 */
typedef enum croaring_typecode_e {
    CROARING_BITSET_CONTAINER_TYPE = 1,
    CROARING_ARRAY_CONTAINER_TYPE = 2,
    CROARING_RUN_CONTAINER_TYPE = 3,
    CROARING_SHARED_CONTAINER_TYPE = 4
} croaring_typecode_t;
#ifdef __cplusplus
typedef croaring_typecode_t typecode_t;  // namespaced in C++
const typecode_t BITSET_CONTAINER_TYPE = CROARING_BITSET_CONTAINER_TYPE;
const typecode_t ARRAY_CONTAINER_TYPE = CROARING_ARRAY_CONTAINER_TYPE;
const typecode_t RUN_CONTAINER_TYPE = CROARING_RUN_CONTAINER_TYPE;
const typecode_t SHARED_CONTAINER_TYPE = CROARING_SHARED_CONTAINER_TYPE;
#endif

#ifdef __cplusplus
}  // namespace internal {
}  // namespace roaring {
#endif
END_ROARING_EXPORTS

/**
 * Macros for pairing container type codes, suitable for switch statements.
 * Use PAIR_CONTAINER_TYPES() for the switch, CONTAINER_PAIR() for the cases:
 *
 *     switch (PAIR_CONTAINER_TYPES(type1, type2)) {
 *        case CONTAINER_PAIR(BITSET,ARRAY):
 *        ...
 *     }
 */
#define CROARING_PAIR_CONTAINER_TYPES(type1, type2) (4 * (type1) + (type2))

#define CROARING_CONTAINER_PAIR(name1, name2) \
    (4 * (name1##_CONTAINER_TYPE) + (name2##_CONTAINER_TYPE))

#endif /* INCLUDE_CONTAINERS_CONTAINER_DEFS_H_ */
