/*
 * container_defs.h
 *
 * Unlike containers.h (which is a file aggregating all the container includes,
 * like array.h, bitset.h, and run.h) this is a file included BY those headers
 * to do things like define the container base class `container_t`.
 */

#ifndef INCLUDE_CONTAINERS_CONTAINER_DEFS_H_
#define INCLUDE_CONTAINERS_CONTAINER_DEFS_H_

#ifdef __cplusplus
#include <type_traits>  // used by casting helper for compile-time check
#endif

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
 * This macro abstracts that.
 */
#if ROARING_CPP_ENHANCED  // means no `extern "C"` in BEGIN_ROARING_EXPORTS
#define DECLARE_CROARING_CONTAINER(name) \
    struct croaring_##name##_s : public croaring_container_t {
#else  // Note: container_t* is just void* in C builds
#define DECLARE_CROARING_CONTAINER(name) struct croaring_##name##_s {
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

/**
 * Since container_t* is not void* in C++, "dangerous" casts are not needed to
 * downcast; only a static_cast<> is needed.  Define a macro for static casting
 * which helps make casts more visible, and catches problems at compile-time
 * when building the C sources in C++ mode:
 *
 *     void some_func(container_t **c, ...) {  // double pointer, not single
 *         array_container_t *ac1 = (array_container_t *)(c);  // uncaught!!
 *
 *         array_container_t *ac2 = CAST(array_container_t *, c)  // C++ errors
 *         array_container_t *ac3 = CAST_array(c);  // shorthand for #2, errors
 *     }
 *
 * Trickier to do is a cast from `container**` to `array_container_t**`.  This
 * needs a reinterpret_cast<>, which sacrifices safety...so a template is used
 * leveraging <type_traits> to make sure it's legal in the C++ build.
 */
#if ROARING_CPP_ENHANCED
#define CAST(type, value) static_cast<type>(value)
#define movable_CAST(type, value) movable_CAST_HELPER<type>(value)

template <typename PPDerived, typename Base>
PPDerived movable_CAST_HELPER(Base **ptr_to_ptr) {
    typedef typename std::remove_pointer<PPDerived>::type PDerived;
    typedef typename std::remove_pointer<PDerived>::type Derived;
    static_assert(std::is_base_of<Base, Derived>::value,
                  "use movable_CAST() for container_t** => xxx_container_t**");
    return reinterpret_cast<Derived **>(ptr_to_ptr);
}
#else
#define CAST(type, value) ((type)value)
#define movable_CAST(type, value) ((type)value)
#endif

// Use for converting e.g. an `array_container_t**` to a `container_t**`
//
#define movable_CAST_base(c) movable_CAST(container_t **, c)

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
