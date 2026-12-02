/**
 * The C++ wrappers under failing allocations, with exceptions: each failed
 * allocation must throw std::bad_alloc, leave the bitmap valid (and as it was,
 * where the C function gives the strong guarantee), and leak nothing.
 */
#include <cstdint>
#include <new>
#include <type_traits>
#include <utility>
#include <vector>

#include <roaring/roaring.hh>
#include <roaring/roaring64.hh>
#include <roaring/roaring64map.hh>

#include "config.h"
#include "test.h"
#include "test_memory_hook.h"

// Built with ROARING_EXCEPTIONS off (and maybe -fno-exceptions), nothing
// throws: cpp_fallible_noexcept_unit tests that build instead.
#if ROARING_EXCEPTIONS

using roaring::BulkContext;
using roaring::Roaring;
using roaring::Roaring64;
using roaring::Roaring64Map;

static_assert(!noexcept(std::declval<Roaring &>().add(1)),
              "with exceptions, add() may throw");
static_assert(!noexcept(std::declval<Roaring64 &>().add(1)),
              "with exceptions, add() may throw");
static_assert(std::is_nothrow_move_constructible<Roaring>::value,
              "moving never allocates");

// An array, a bitset and a run container.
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

static Roaring make_other_bitmap() {
    Roaring r;
    for (uint32_t i = 0; i < 50; i++) {
        r.add(i * 6);
    }
    r.addRange((1u << 16), (1u << 16) + 30000);
    r.add(7u << 16);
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

static Roaring64 make_other_bitmap64() {
    Roaring64 r;
    for (uint64_t i = 0; i < 50; i++) {
        r.add(i * 6);
    }
    r.addRange(1ULL << 40, (1ULL << 40) + 30000);
    r.add(7ULL << 32);
    return r;
}

enum class Guarantee { Strong, Basic };

// Fails each allocation `op(r, other)` makes, in turn.  It must either throw
// std::bad_alloc, leaving r valid (and as it was for the strong guarantee),
// or give the result it gives without failures; nothing may leak.
template <typename Bitmap, typename Op>
static void check_throws_cleanly(Bitmap (*make)(), Bitmap (*make_other)(),
                                 Op op, Guarantee guarantee) {
    test_track_memory();
    for (size_t n = 1;; n++) {
        bool threw = false;
        size_t made;
        {
            Bitmap r = make();
            const Bitmap other = make_other();
            const Bitmap before = r;
            Bitmap expected = r;
            op(expected, other);

            test_fail_allocations(n, n);
            try {
                op(r, other);
            } catch (const std::bad_alloc &) {
                threw = true;
            }
            made = test_memory()->allocations;
            test_fail_allocations(0, 0);

            assert_true(r.internal_validate());
            if (!threw) {
                assert_true(r == expected);
            } else if (guarantee == Guarantee::Strong) {
                assert_true(r == before);
            }
        }
        assert_int_equal(test_memory()->blocks, 0);
        if (made < n) {
            assert_false(threw);
            break;  // every allocation it makes has been failed once
        }
    }
    test_reset_memory_hook();
}

static void check32(void (*op)(Roaring &, const Roaring &),
                    Guarantee guarantee) {
    check_throws_cleanly<Roaring>(make_test_bitmap, make_other_bitmap, op,
                                  guarantee);
}

static void check64(void (*op)(Roaring64 &, const Roaring64 &),
                    Guarantee guarantee) {
    check_throws_cleanly<Roaring64>(make_test_bitmap64, make_other_bitmap64, op,
                                    guarantee);
}

DEFINE_TEST(test_roaring_is_fallible_with_exceptions) {
    Roaring r;
    assert_true(r.getFallible());
    Roaring64 r64;
    assert_true(r64.getFallible());
}

DEFINE_TEST(test_roaring_modifiers_throw_bad_alloc) {
    check32([](Roaring &r, const Roaring &) { r.add(5u << 16); },
            Guarantee::Strong);
    check32([](Roaring &r, const Roaring &) { r.add(1); }, Guarantee::Strong);
    check32([](Roaring &r, const Roaring &) { r.addChecked(9u << 16); },
            Guarantee::Strong);
    check32([](Roaring &r, const Roaring &) { r.remove((2u << 16) + 500); },
            Guarantee::Strong);
    check32(
        [](Roaring &r, const Roaring &) { r.removeChecked((2u << 16) + 500); },
        Guarantee::Strong);
    check32([](Roaring &r,
               const Roaring &) { r.addRange((3u << 16) + 5, (5u << 16) + 7); },
            Guarantee::Basic);
    check32(
        [](Roaring &r, const Roaring &) {
            const uint32_t vals[] = {4, 70001, 5u << 16, 6u << 16};
            r.addMany(4, vals);
        },
        Guarantee::Basic);
    check32(
        [](Roaring &r, const Roaring &) {
            BulkContext context;
            r.addBulk(context, 8u << 16);
            r.addBulk(context, (8u << 16) + 1);
        },
        Guarantee::Basic);
    check32([](Roaring &r, const Roaring &) { r.removeRange(250, 70000); },
            Guarantee::Basic);
    check32([](Roaring &r, const Roaring &) { r.flip(100, 3u << 16); },
            Guarantee::Basic);
    check32([](Roaring &r, const Roaring &) { r.mask(150, 2u << 16); },
            Guarantee::Basic);
    check32([](Roaring &r, const Roaring &) { r.removeRunCompression(); },
            Guarantee::Basic);
    check32(
        [](Roaring &r, const Roaring &) {
            r.setCopyOnWrite(true);
            Roaring shared(r);  // shares r's containers
            try {
                shared.setCopyOnWrite(false);
            } catch (const std::bad_alloc &) {
                assert_true(shared.getCopyOnWrite());  // some still shared
                assert_true(shared.internal_validate());
                throw;
            }
            assert_false(shared.getCopyOnWrite());
        },
        Guarantee::Strong);
}

DEFINE_TEST(test_roaring_set_ops_throw_bad_alloc) {
    check32([](Roaring &r, const Roaring &o) { r &= o; }, Guarantee::Basic);
    check32([](Roaring &r, const Roaring &o) { r -= o; }, Guarantee::Basic);
    check32([](Roaring &r, const Roaring &o) { r |= o; }, Guarantee::Basic);
    check32([](Roaring &r, const Roaring &o) { r ^= o; }, Guarantee::Basic);
    check32([](Roaring &r, const Roaring &o) { r = o; }, Guarantee::Basic);
}

// Operations that build a new bitmap leave r alone, whether or not they throw.
DEFINE_TEST(test_roaring_new_bitmaps_throw_bad_alloc) {
    check32(
        [](Roaring &r, const Roaring &) {
            Roaring copy(r);
            assert_true(copy == r);
        },
        Guarantee::Strong);
    check32(
        [](Roaring &r, const Roaring &o) {
            Roaring result = r & o;
            result = r - o;
            result = r | o;
            result = r ^ o;
        },
        Guarantee::Strong);
    check32(
        [](Roaring &r, const Roaring &o) {
            const Roaring *inputs[] = {&r, &o};
            Roaring result = Roaring::fastunion(2, inputs);
        },
        Guarantee::Strong);
    check32(
        [](Roaring &, const Roaring &) {
            Roaring a = Roaring::bitmapOf(3, 1u, 70000u, 5000000u);
            Roaring b{1, 70000, 5000000};
            assert_true(a == b);
        },
        Guarantee::Strong);
}

DEFINE_TEST(test_roaring64_modifiers_throw_bad_alloc) {
    check64([](Roaring64 &r, const Roaring64 &) { r.add(5ULL << 50); },
            Guarantee::Strong);
    check64([](Roaring64 &r, const Roaring64 &) { r.add(1); },
            Guarantee::Strong);
    check64([](Roaring64 &r, const Roaring64 &) { r.addChecked(9ULL << 50); },
            Guarantee::Strong);
    check64(
        [](Roaring64 &r, const Roaring64 &) { r.remove((2ULL << 48) + 500); },
        Guarantee::Strong);
    check64([](Roaring64 &r,
               const Roaring64 &) { r.removeChecked((2ULL << 48) + 500); },
            Guarantee::Strong);
    check64(
        [](Roaring64 &r, const Roaring64 &) {
            r.addRange((3ULL << 48) + 5, (3ULL << 48) + (3u << 16));
        },
        Guarantee::Basic);
    check64(
        [](Roaring64 &r, const Roaring64 &) {
            const uint64_t vals[] = {4, 70001, 5ULL << 50, 6ULL << 50};
            r.addMany(4, vals);
        },
        Guarantee::Basic);
    check64([](Roaring64 &r, const Roaring64 &) { r.removeRange(250, 70000); },
            Guarantee::Basic);
    check64(
        [](Roaring64 &r, const Roaring64 &) {
            r.flip((1ULL << 40) - 9, (1ULL << 40) + 9);
        },
        Guarantee::Basic);
    check64([](Roaring64 &r, const Roaring64 &) { r.removeRunCompression(); },
            Guarantee::Basic);
}

DEFINE_TEST(test_roaring64_set_ops_throw_bad_alloc) {
    check64([](Roaring64 &r, const Roaring64 &o) { r &= o; }, Guarantee::Basic);
    check64([](Roaring64 &r, const Roaring64 &o) { r -= o; }, Guarantee::Basic);
    check64([](Roaring64 &r, const Roaring64 &o) { r |= o; }, Guarantee::Basic);
    check64([](Roaring64 &r, const Roaring64 &o) { r ^= o; }, Guarantee::Basic);
    check64([](Roaring64 &r, const Roaring64 &o) { r = o; },
            Guarantee::Strong);  // copies before freeing
    check64(
        [](Roaring64 &r, const Roaring64 &o) {
            Roaring64 aborting = o;
            aborting.setFallible(false);
            r = aborting;  // throws, as r is fallible
            assert_true(r.getFallible());
        },
        Guarantee::Strong);
}

DEFINE_TEST(test_roaring64_new_bitmaps_throw_bad_alloc) {
    check64(
        [](Roaring64 &r, const Roaring64 &) {
            Roaring64 copy(r);
            assert_true(copy == r);
        },
        Guarantee::Strong);
    check64(
        [](Roaring64 &r, const Roaring64 &o) {
            Roaring64 result = r & o;
            result = r - o;
            result = r | o;
            result = r ^ o;
        },
        Guarantee::Strong);
    check64(
        [](Roaring64 &r, const Roaring64 &) {
            std::vector<char> buf(r.getSizeInBytes());
            assert_int_equal(r.write(buf.data()), buf.size());
        },
        Guarantee::Strong);
}

// A failed iterator allocation used to look like the end of the bitmap.
DEFINE_TEST(test_roaring64_iterators_throw_bad_alloc) {
    check64(
        [](Roaring64 &r, const Roaring64 &) {
            uint64_t count = 0;
            for (auto it = r.begin(); it != r.end(); ++it) {
                count++;
            }
            assert_int_equal(count, r.cardinality());
            auto first = r.begin();
            auto copy = first;
            copy = first;
            auto last = r.end();
            --last;
            assert_int_equal(*last, r.maximum());
        },
        Guarantee::Strong);
}

static Roaring64Map make_test_map() {
    Roaring64Map m;
    for (uint64_t i = 0; i < 5000; i++) {
        m.add(uint64_t((1ULL << 33) + i * 7));
        m.add(i * 11);
    }
    return m;
}

DEFINE_TEST(test_roaring64map_fastunion_throws_bad_alloc) {
    test_track_memory();
    for (size_t n = 1;; n++) {
        bool threw = false;
        size_t made;
        {
            const Roaring64Map a = make_test_map();
            Roaring64Map b;
            b.add(uint64_t(5));
            b.add(uint64_t((1ULL << 33) + 3));
            const Roaring64Map *inputs[] = {&a, &b};
            const Roaring64Map expected = a | b;

            Roaring64Map result;
            test_fail_allocations(n, n);
            try {
                result = Roaring64Map::fastunion(2, inputs);
            } catch (const std::bad_alloc &) {
                threw = true;
            }
            made = test_memory()->allocations;
            test_fail_allocations(0, 0);
            if (!threw) {
                assert_true(result == expected);
            }
        }
        assert_int_equal(test_memory()->blocks, 0);
        if (made < n) {
            assert_false(threw);
            break;
        }
    }
    test_reset_memory_hook();
}

DEFINE_TEST(test_roaring64map_set_copy_on_write_throws_bad_alloc) {
    test_track_memory();
    for (size_t n = 1;; n++) {
        bool threw = false;
        size_t made;
        {
            Roaring64Map a = make_test_map();
            a.setCopyOnWrite(true);
            Roaring64Map shared(a);  // shares a's containers

            test_fail_allocations(n, n);
            try {
                shared.setCopyOnWrite(false);
            } catch (const std::bad_alloc &) {
                threw = true;
            }
            made = test_memory()->allocations;
            test_fail_allocations(0, 0);

            assert_true(shared.getCopyOnWrite() == threw);
            assert_true(shared == a);
            // When it threw, every bitmap was left sharing, as the map says,
            // so turning it off again unshares them all.
            shared.setCopyOnWrite(false);
            shared.add(uint64_t(3));
            assert_false(a.contains(uint64_t(3)));
        }
        assert_int_equal(test_memory()->blocks, 0);
        if (made < n) {
            assert_false(threw);
            break;
        }
    }
    test_reset_memory_hook();
}

int main() {
    const struct CMUnitTest tests[] = {
        cmocka_unit_test(test_roaring_is_fallible_with_exceptions),
        cmocka_unit_test_teardown(test_roaring_modifiers_throw_bad_alloc,
                                  test_reset_memory_hook_teardown),
        cmocka_unit_test_teardown(test_roaring_set_ops_throw_bad_alloc,
                                  test_reset_memory_hook_teardown),
        cmocka_unit_test_teardown(test_roaring_new_bitmaps_throw_bad_alloc,
                                  test_reset_memory_hook_teardown),
        cmocka_unit_test_teardown(test_roaring64_modifiers_throw_bad_alloc,
                                  test_reset_memory_hook_teardown),
        cmocka_unit_test_teardown(test_roaring64_set_ops_throw_bad_alloc,
                                  test_reset_memory_hook_teardown),
        cmocka_unit_test_teardown(test_roaring64_new_bitmaps_throw_bad_alloc,
                                  test_reset_memory_hook_teardown),
        cmocka_unit_test_teardown(test_roaring64_iterators_throw_bad_alloc,
                                  test_reset_memory_hook_teardown),
        cmocka_unit_test_teardown(test_roaring64map_fastunion_throws_bad_alloc,
                                  test_reset_memory_hook_teardown),
        cmocka_unit_test_teardown(
            test_roaring64map_set_copy_on_write_throws_bad_alloc,
            test_reset_memory_hook_teardown),
    };
    return cmocka_run_group_tests(tests, NULL, NULL);
}

#else

int main() { return 0; }

#endif
