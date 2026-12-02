/**
 * The C++ wrappers built without exceptions (ROARING_EXCEPTIONS is 0): by
 * default a failed allocation aborts as it always has; with setFallible(true)
 * the methods that return bool return false on a failed allocation, leaving
 * the bitmap valid (and as it was, where the C function gives the strong
 * guarantee), and nothing leaks.
 */
#undef ROARING_EXCEPTIONS  // the build may define it as 1
#define ROARING_EXCEPTIONS 0

#include <cstdint>
#include <type_traits>
#include <utility>

#include <roaring/roaring.hh>
#include <roaring/roaring64.hh>

#include "config.h"
#include "test.h"
#include "test_memory_hook.h"

using roaring::BulkContext;
using roaring::Roaring;
using roaring::Roaring64;

static_assert(noexcept(std::declval<Roaring &>().add(1)),
              "without exceptions, add() is noexcept");
static_assert(noexcept(std::declval<Roaring64 &>().add(1)),
              "without exceptions, add() is noexcept");

static Roaring make_test_bitmap() {
    Roaring r;
    for (uint32_t i = 0; i < 100; i++) {
        r.add(i * 3);
    }
    for (uint32_t i = 0; i < 20000; i++) {
        r.add((1u << 16) + i * 3);
    }
    r.addRange(2u << 16, (2u << 16) + 1000);
    r.runOptimize();
    return r;
}

static Roaring64 make_test_bitmap64() {
    Roaring64 r;
    for (uint64_t i = 0; i < 100; i++) {
        r.add(i * 3);
    }
    for (uint64_t i = 0; i < 20000; i++) {
        r.add((1ULL << 40) + i * 3);
    }
    r.addRange(2ULL << 48, (2ULL << 48) + 1000);
    r.runOptimize();
    return r;
}

enum class Guarantee { Strong, Basic };

// Fails each allocation `op(r)` makes, in turn, on a fallible bitmap.  It
// must return false, leaving r valid (and as it was for the strong
// guarantee), or true with the result it gives without failures; nothing may
// leak.
template <typename Bitmap>
static void check_reports_cleanly(Bitmap (*make)(), bool (*op)(Bitmap &),
                                  Guarantee guarantee) {
    test_track_memory();
    for (size_t n = 1;; n++) {
        bool ok;
        size_t made;
        {
            Bitmap r = make();
            r.setFallible(true);
            const Bitmap before = r;
            Bitmap expected = r;
            assert_true(op(expected));

            test_fail_allocations(n, n);
            ok = op(r);
            made = test_memory()->allocations;
            test_fail_allocations(0, 0);

            assert_true(r.internal_validate());
            if (ok) {
                assert_true(r == expected);
            } else if (guarantee == Guarantee::Strong) {
                assert_true(r == before);
            }
        }
        assert_int_equal(test_memory()->blocks, 0);
        if (made < n) {
            assert_true(ok);
            break;  // every allocation it makes has been failed once
        }
    }
    test_reset_memory_hook();
}

DEFINE_TEST(test_not_fallible_by_default) {
    Roaring r;
    assert_false(r.getFallible());
    Roaring64 r64;
    assert_false(r64.getFallible());
}

DEFINE_TEST(test_roaring_reports_false) {
    using R = Roaring;
    auto check = [](bool (*op)(R &), Guarantee g) {
        check_reports_cleanly<R>(make_test_bitmap, op, g);
    };
    check([](R &r) { return r.add(5u << 16); }, Guarantee::Strong);
    check([](R &r) { return r.add(1); }, Guarantee::Strong);
    check([](R &r) { return r.remove((2u << 16) + 500); }, Guarantee::Strong);
    check([](R &r) { return r.addRange((3u << 16) + 5, (5u << 16) + 7); },
          Guarantee::Basic);
    check(
        [](R &r) {
            const uint32_t vals[] = {4, 70001, 5u << 16, 6u << 16};
            return r.addMany(4, vals);
        },
        Guarantee::Basic);
    check(
        [](R &r) {
            BulkContext context;
            return r.addBulk(context, 8u << 16) &&
                   r.addBulk(context, (8u << 16) + 1);
        },
        Guarantee::Basic);
    check([](R &r) { return r.removeRange(250, 70000); }, Guarantee::Basic);
    check([](R &r) { return r.flip(100, 3u << 16); }, Guarantee::Basic);
    check([](R &r) { return r.mask(150, 2u << 16); }, Guarantee::Basic);
}

DEFINE_TEST(test_roaring64_reports_false) {
    using R = Roaring64;
    auto check = [](bool (*op)(R &), Guarantee g) {
        check_reports_cleanly<R>(make_test_bitmap64, op, g);
    };
    check([](R &r) { return r.add(5ULL << 50); }, Guarantee::Strong);
    check([](R &r) { return r.add(1); }, Guarantee::Strong);
    check([](R &r) { return r.remove((2ULL << 48) + 500); }, Guarantee::Strong);
    check(
        [](R &r) {
            return r.addRange((3ULL << 48) + 5, (3ULL << 48) + (3u << 16));
        },
        Guarantee::Basic);
    check(
        [](R &r) {
            const uint64_t vals[] = {4, 70001, 5ULL << 50, 6ULL << 50};
            return r.addMany(4, vals);
        },
        Guarantee::Basic);
    check([](R &r) { return r.removeRange(250, 70000); }, Guarantee::Basic);
    check([](R &r) { return r.flip((1ULL << 40) - 9, (1ULL << 40) + 9); },
          Guarantee::Basic);
}

int main() {
    const struct CMUnitTest tests[] = {
        cmocka_unit_test(test_not_fallible_by_default),
        cmocka_unit_test_teardown(test_roaring_reports_false,
                                  test_reset_memory_hook_teardown),
        cmocka_unit_test_teardown(test_roaring64_reports_false,
                                  test_reset_memory_hook_teardown),
    };
    return cmocka_run_group_tests(tests, NULL, NULL);
}
