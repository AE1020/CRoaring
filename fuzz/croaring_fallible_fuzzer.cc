// A fuzzer for the failure guarantees: it runs sequences of operations on a
// few 32-bit and 64-bit bitmaps, failing allocations as the input says, and
// checks every call against a model that doesn't use CRoaring:
//
// - Each bitmap has a plain bitset of its values, over a bounded universe.
// - The input chooses each operation, its operands and arguments, the
//   fallible settings, copy-on-write (for all the 32-bit bitmaps at once, as
//   the header requires), and a failure schedule: none, the n-th allocation
//   of the call, or every allocation from the n-th on (as real exhaustion
//   does).  Failures are only scheduled when the bitmap that
//   decides how the call fails is fallible: otherwise aborting is right.
// - After each call every bitmap must validate.  A call that succeeded must
//   match the model.  One that failed must leave what its comment promises:
//   the bitmap as it was (strong), its values as they were (strong in value),
//   or changes that are some of those the call would have made (basic).  The
//   model is then resynced to the bitmap, and the run goes on with it.
// - Bitmaps a call only reads must be unchanged, results must inherit their
//   first input's fallible setting, and after everything is freed no block
//   may be left (a leak).
//
// Build for OSS-Fuzz with fuzz/build.sh, or locally with libFuzzer:
//
//     clang++ -g -O1 -fsanitize=fuzzer,address,undefined -Iinclude -I. \
//         fuzz/croaring_fallible_fuzzer.cc <CRoaring sources or library>
//
// Define CROARING_FALLIBLE_FUZZER_MAIN to build a driver that runs random
// inputs (or the files given) without libFuzzer.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fuzzer/FuzzedDataProvider.h>
#include <vector>

#include <roaring/roaring.h>
#include <roaring/roaring64.h>

#include "tests/test_memory_hook.h"

namespace {

#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            fprintf(stderr, "CHECK failed: %s (%s:%d): ", #cond, __FILE__, \
                    __LINE__);                                             \
            fprintf(stderr, __VA_ARGS__);                                  \
            fprintf(stderr, "\n");                                         \
            abort();                                                       \
        }                                                                  \
    } while (0)

//=//// MODELS ///////////////////////////////////////////////////////////=//

// The values of a bitmap as a bitset over [0, bits).
struct Model {
    std::vector<uint64_t> w;
    explicit Model(size_t bits = 0) : w((bits + 63) / 64) {}
    size_t bits() const { return w.size() * 64; }
    bool get(size_t i) const { return (w[i / 64] >> (i % 64)) & 1; }
    void set(size_t i, bool v) {
        if (v) {
            w[i / 64] |= UINT64_C(1) << (i % 64);
        } else {
            w[i / 64] &= ~(UINT64_C(1) << (i % 64));
        }
    }
    bool operator==(const Model& o) const { return w == o.w; }
    bool operator!=(const Model& o) const { return w != o.w; }
    Model operator^(const Model& o) const {
        Model r = *this;
        for (size_t i = 0; i < w.size(); i++) r.w[i] ^= o.w[i];
        return r;
    }
    Model operator&(const Model& o) const {
        Model r = *this;
        for (size_t i = 0; i < w.size(); i++) r.w[i] &= o.w[i];
        return r;
    }
    Model operator|(const Model& o) const {
        Model r = *this;
        for (size_t i = 0; i < w.size(); i++) r.w[i] |= o.w[i];
        return r;
    }
    Model andnot(const Model& o) const {
        Model r = *this;
        for (size_t i = 0; i < w.size(); i++) r.w[i] &= ~o.w[i];
        return r;
    }
    bool subset_of(const Model& o) const {
        for (size_t i = 0; i < w.size(); i++) {
            if (w[i] & ~o.w[i]) return false;
        }
        return true;
    }
    bool empty() const {
        for (uint64_t x : w) {
            if (x) return false;
        }
        return true;
    }
};

// 32-bit values: 16 containers, generated mostly in the first 8 so that
// offsets have room.
constexpr uint32_t kKeys32 = 16;
constexpr size_t kBits32 = size_t(kKeys32) << 16;

// 64-bit values: containers at these high 48 bits.  Two groups each make a
// node with up to 8 children, to grow and shrink between node types, and the
// rest share prefixes in other ways (a far one, the top).
constexpr uint64_t kHigh48[] = {0,
                                1,
                                2,
                                3,
                                4,
                                5,
                                6,
                                7,
                                0x100,
                                0x101,
                                0x10000,
                                0x10001,
                                0x10002,
                                0x10003,
                                0x10004,
                                0x10005,
                                0x10006,
                                0x10007,
                                1ULL << 32,
                                (1ULL << 32) + 1,
                                0xFFFFFFFFFFFFULL};
constexpr size_t kKeys64 = sizeof(kHigh48) / sizeof(kHigh48[0]);
constexpr size_t kBits64 = kKeys64 << 16;

uint64_t value64(size_t index) {
    return (kHigh48[index >> 16] << 16) | (index & 0xFFFF);
}
// The model index of v, or SIZE_MAX if it is outside the universe.
size_t index64(uint64_t v) {
    uint64_t high = v >> 16;
    for (size_t k = 0; k < kKeys64; k++) {
        if (kHigh48[k] == high) return (k << 16) | (v & 0xFFFF);
    }
    return SIZE_MAX;
}

bool collect32(uint32_t v, void* param) {
    Model* m = static_cast<Model*>(param);
    CHECK(v < m->bits(), "32-bit value %u outside the universe", v);
    m->set(v, true);
    return true;
}
Model model_of(const roaring_bitmap_t* r) {
    Model m(kBits32);
    roaring_iterate(r, collect32, &m);
    return m;
}

bool collect64(uint64_t v, void* param) {
    Model* m = static_cast<Model*>(param);
    size_t i = index64(v);
    CHECK(i != SIZE_MAX, "64-bit value %llx outside the universe",
          (unsigned long long)v);
    m->set(i, true);
    return true;
}
Model model_of(const roaring64_bitmap_t* r) {
    Model m(kBits64);
    roaring64_bitmap_iterate(r, collect64, &m);
    return m;
}

void check_valid(const roaring_bitmap_t* r) {
    const char* reason = nullptr;
    CHECK(roaring_bitmap_internal_validate(r, &reason), "invalid: %s",
          reason ? reason : "?");
}
void check_valid(const roaring64_bitmap_t* r) {
    const char* reason = nullptr;
    CHECK(roaring64_bitmap_internal_validate(r, &reason), "invalid: %s",
          reason ? reason : "?");
}

//=//// FAILURE SCHEDULES ////////////////////////////////////////////////=//

// Arms the allocator for one call, as the input says, if `allowed`.
struct Failures {
    bool armed = false;
    size_t first = 0;

    void arm(FuzzedDataProvider& fdp, bool allowed) {
        armed = false;
        uint8_t mode = fdp.ConsumeIntegralInRange<uint8_t>(0, 3);
        if (!allowed || mode == 0) {  // half the time, no failures
            test_fail_allocations(0, 0);
            return;
        }
        // Mostly early in the call: many calls only allocate a few times.
        first = fdp.ConsumeBool() ? fdp.ConsumeIntegralInRange<size_t>(1, 4)
                                  : fdp.ConsumeIntegralInRange<size_t>(1, 40);
        size_t last = mode == 3 ? SIZE_MAX : first;  // 3: exhaustion
        test_fail_allocations(first, last);
        armed = true;
    }
    // Disarms, and says whether an allocation was failed.
    bool disarm() {
        bool hit = armed && test_memory()->allocations >= first;
        test_fail_allocations(0, 0);
        armed = false;
        return hit;
    }
};

//=//// THE BITMAPS UNDER TEST ///////////////////////////////////////////=//

constexpr int kSlots32 = 4;
constexpr int kSlots64 = 3;

struct State {
    roaring_bitmap_t* b32[kSlots32];
    Model m32[kSlots32];
    roaring64_bitmap_t* b64[kSlots64];
    Model m64[kSlots64];
    // Copy-on-write is the same for all the 32-bit bitmaps: the header says
    // that bitmaps with and without it must not interact.
    bool cow32;
};

// What a failure may leave, for the bitmap the call modifies.
enum Guarantee {
    kStrong,   // exactly as it was
    kValue,    // the same values
    kBasic,    // changes that are some of those intended
    kSubset,   // only values it had (and/andnot may drop a container)
    kEmptied,  // valid and empty (64-bit overwrite)
};

const char* g_op = "";

// Checks a call that modified bitmap `b` (model `m`, `expected` the model of
// what it should hold), then resyncs `m` to it.
template <typename B>
void check_modified(const B* b, Model& m, const Model& expected, bool ok,
                    bool hit, Guarantee g) {
    check_valid(b);
    Model actual = model_of(b);
    CHECK(ok || hit, "%s reported a failure, but no allocation failed", g_op);
    if (ok) {
        CHECK(actual == expected, "%s succeeded with the wrong values", g_op);
    } else {
        switch (g) {
            case kStrong:
            case kValue:
                CHECK(actual == m, "%s failed and changed the values", g_op);
                break;
            case kBasic:
                CHECK((actual ^ m).subset_of(expected ^ m),
                      "%s failed and made changes it wasn't asked for", g_op);
                break;
            case kSubset:
                CHECK(actual.subset_of(m),
                      "%s failed and holds values it didn't have", g_op);
                break;
            case kEmptied:
                CHECK(actual.empty(), "%s failed and didn't leave it empty",
                      g_op);
                break;
        }
    }
    m = actual;
}

void check_unchanged(const State& s) {
    for (int i = 0; i < kSlots32; i++) {
        check_valid(s.b32[i]);
        CHECK(model_of(s.b32[i]) == s.m32[i], "%s changed 32-bit bitmap %d",
              g_op, i);
    }
    for (int i = 0; i < kSlots64; i++) {
        check_valid(s.b64[i]);
        CHECK(model_of(s.b64[i]) == s.m64[i], "%s changed 64-bit bitmap %d",
              g_op, i);
    }
}

uint32_t value32(FuzzedDataProvider& fdp, uint32_t keys = 8) {
    uint32_t key = fdp.ConsumeIntegralInRange<uint32_t>(0, keys - 1);
    return (key << 16) | fdp.ConsumeIntegral<uint16_t>();
}
size_t index64_from(FuzzedDataProvider& fdp) {
    size_t key = fdp.ConsumeIntegralInRange<size_t>(0, kKeys64 - 1);
    return (key << 16) | fdp.ConsumeIntegral<uint16_t>();
}

// A 64-bit range [lo, hi] within one container, or across two adjacent ones,
// so that it never covers values outside the universe.
void range64(FuzzedDataProvider& fdp, size_t* lo, size_t* hi) {
    size_t k = fdp.ConsumeIntegralInRange<size_t>(0, kKeys64 - 1);
    size_t k2 = k;
    if (k + 1 < kKeys64 && kHigh48[k + 1] == kHigh48[k] + 1 &&
        fdp.ConsumeBool()) {
        k2 = k + 1;
    }
    uint16_t a = fdp.ConsumeIntegral<uint16_t>();
    uint16_t b = fdp.ConsumeIntegral<uint16_t>();
    if (k == k2 && a > b) std::swap(a, b);
    *lo = (k << 16) | a;
    *hi = (k2 << 16) | b;
}

// An empty vector's data() may be NULL, and C forbids even NULL + 0.
template <typename T>
const T* data_of(const std::vector<T>& v) {
    static const T none = 0;
    return v.empty() ? &none : v.data();
}

//=//// 32-BIT OPERATIONS ////////////////////////////////////////////////=//

// A new 32-bit bitmap, and the function that made it, take slot `t`.
void replace32(State& s, int t, roaring_bitmap_t* r) {
    if (s.cow32) {
        roaring_bitmap_set_copy_on_write(r, true);  // a constructor's result
    } else {
        CHECK(!roaring_bitmap_get_copy_on_write(r),
              "%s made a copy-on-write "
              "bitmap from ones without it",
              g_op);
    }
    roaring_bitmap_free(s.b32[t]);
    s.b32[t] = r;
    s.m32[t] = model_of(r);
}

// Checks a call that returns a new 32-bit bitmap from inputs it only reads,
// with `first` the input whose setting decides; it replaces slot `t`.
void check_new32(State& s, int t, roaring_bitmap_t* r, const Model& expected,
                 bool hit, bool fallible, bool always_reports = false) {
    if (r == nullptr) {
        CHECK(hit, "%s returned NULL, but no allocation failed", g_op);
        CHECK(fallible || always_reports,
              "%s returned NULL for a bitmap "
              "that isn't fallible",
              g_op);
        check_unchanged(s);
        return;
    }
    check_valid(r);
    CHECK(model_of(r) == expected, "%s returned the wrong values", g_op);
    if (!always_reports) {
        CHECK(roaring_bitmap_get_fallible(r) == fallible,
              "%s's result has the wrong fallible setting", g_op);
    }
    check_unchanged(s);
    replace32(s, t, r);
}

void op32(State& s, FuzzedDataProvider& fdp, Failures& f) {
    int t = fdp.ConsumeIntegralInRange<int>(0, kSlots32 - 1);
    int o = fdp.ConsumeIntegralInRange<int>(0, kSlots32 - 1);
    roaring_bitmap_t* b = s.b32[t];
    const roaring_bitmap_t* other = s.b32[o];
    bool fallible = roaring_bitmap_get_fallible(b);
    Model& m = s.m32[t];
    Model mo = s.m32[o];
    Model expected = m;
    bool ok = true;

    switch (fdp.ConsumeIntegralInRange<int>(0, 30)) {
        case 0: {
            g_op = "add";
            uint32_t v = value32(fdp);
            expected.set(v, true);
            f.arm(fdp, fallible);
            ok = roaring_bitmap_add(b, v);
            check_modified(b, m, expected, ok, f.disarm(), kStrong);
            break;
        }
        case 1: {
            g_op = "remove";
            uint32_t v = value32(fdp);
            expected.set(v, false);
            f.arm(fdp, fallible);
            ok = roaring_bitmap_remove(b, v);
            check_modified(b, m, expected, ok, f.disarm(), kStrong);
            break;
        }
        case 2: {
            g_op = "insert";
            uint32_t v = value32(fdp);
            bool absent = !m.get(v);
            expected.set(v, true);
            f.arm(fdp, fallible);
            bool inserted = true;
            ok = roaring_bitmap_insert(b, v, &inserted);
            bool hit = f.disarm();
            CHECK(inserted == (ok ? absent : true),
                  "insert's inserted is wrong");
            check_modified(b, m, expected, ok, hit, kStrong);
            break;
        }
        case 3: {
            g_op = "erase";
            uint32_t v = value32(fdp);
            bool present = m.get(v);
            expected.set(v, false);
            f.arm(fdp, fallible);
            bool erased = true;
            ok = roaring_bitmap_erase(b, v, &erased);
            bool hit = f.disarm();
            CHECK(erased == (ok ? present : true), "erase's erased is wrong");
            check_modified(b, m, expected, ok, hit, kStrong);
            break;
        }
        case 4:
        case 5: {
            bool adding = fdp.ConsumeBool();
            g_op = adding ? "add_range" : "remove_range";
            uint32_t a = value32(fdp, kKeys32), z = value32(fdp, kKeys32);
            if (a > z) std::swap(a, z);
            for (uint32_t v = a; v < z; v++) expected.set(v, adding);
            f.arm(fdp, fallible);
            ok = adding ? roaring_bitmap_add_range(b, a, z)
                        : roaring_bitmap_remove_range(b, a, z);
            check_modified(b, m, expected, ok, f.disarm(), kBasic);
            break;
        }
        case 6:
        case 7: {
            bool adding = fdp.ConsumeBool();
            g_op = adding ? "add_many" : "remove_many";
            std::vector<uint32_t> vals(fdp.ConsumeIntegralInRange<int>(0, 40));
            for (uint32_t& v : vals) {
                v = value32(fdp);
                expected.set(v, adding);
            }
            f.arm(fdp, fallible);
            ok = adding ? roaring_bitmap_add_many(b, vals.size(), data_of(vals))
                        : roaring_bitmap_remove_many(b, vals.size(),
                                                     data_of(vals));
            check_modified(b, m, expected, ok, f.disarm(), kBasic);
            break;
        }
        case 8: {
            g_op = "add_bulk";
            roaring_bulk_context_t context = {};
            int n = fdp.ConsumeIntegralInRange<int>(1, 30);
            f.arm(fdp, fallible);
            for (int i = 0; i < n && ok; i++) {
                uint32_t v = value32(fdp);
                expected.set(v, true);
                ok = roaring_bitmap_add_bulk(b, &context, v);
            }
            check_modified(b, m, expected, ok, f.disarm(), kBasic);
            break;
        }
        case 9: {
            g_op = "flip_inplace";
            uint32_t a = value32(fdp, kKeys32), z = value32(fdp, kKeys32);
            if (a > z) std::swap(a, z);
            for (uint32_t v = a; v < z; v++) expected.set(v, !m.get(v));
            f.arm(fdp, fallible);
            ok = roaring_bitmap_flip_inplace(b, a, z);
            check_modified(b, m, expected, ok, f.disarm(), kBasic);
            break;
        }
        case 10:
        case 11:
        case 12:
        case 13: {
            int which = fdp.ConsumeIntegralInRange<int>(0, 3);
            const char* names[] = {"and_inplace", "or_inplace", "xor_inplace",
                                   "andnot_inplace"};
            g_op = names[which];
            expected = which == 0   ? m & mo
                       : which == 1 ? m | mo
                       : which == 2 ? m ^ mo
                                    : m.andnot(mo);
            f.arm(fdp, fallible);
            ok = which == 0   ? roaring_bitmap_and_inplace(b, other)
                 : which == 1 ? roaring_bitmap_or_inplace(b, other)
                 : which == 2 ? roaring_bitmap_xor_inplace(b, other)
                              : roaring_bitmap_andnot_inplace(b, other);
            check_modified(b, m, expected, ok, f.disarm(),
                           which == 0 || which == 3 ? kSubset : kBasic);
            if (o != t) {
                CHECK(model_of(other) == s.m32[o], "%s changed r2", g_op);
            }
            break;
        }
        case 14: {
            bool is_or = fdp.ConsumeBool();
            g_op = is_or ? "lazy_or_inplace" : "lazy_xor_inplace";
            expected = is_or ? m | mo : m ^ mo;
            f.arm(fdp, fallible);
            ok = is_or ? roaring_bitmap_lazy_or_inplace(b, other,
                                                        fdp.ConsumeBool())
                       : roaring_bitmap_lazy_xor_inplace(b, other);
            if (ok) {
                ok = roaring_bitmap_repair_after_lazy(b);
            }
            bool hit = f.disarm();
            if (!ok) {  // a lazy result must be repaired before it is read
                CHECK(roaring_bitmap_repair_after_lazy(b), "repair failed");
            }
            check_modified(b, m, expected, ok, hit, kBasic);
            break;
        }
        case 15: {
            g_op = "run_optimize";
            f.arm(fdp, true);  // never fails, whatever the setting
            roaring_bitmap_run_optimize(b);
            f.disarm();
            check_modified(b, m, m, true, false, kValue);
            break;
        }
        case 16: {
            g_op = "erase_run_compression";
            f.arm(fdp, fallible);
            bool changed;
            ok = roaring_bitmap_erase_run_compression(b, &changed);
            check_modified(b, m, m, ok, f.disarm(), kValue);
            break;
        }
        case 17: {
            g_op = "unshare";
            f.arm(fdp, fallible);
            bool unshared;
            ok = roaring_bitmap_unshare(b, &unshared);
            bool hit = f.disarm();
            if (ok) {
                CHECK(!roaring_contains_shared(b), "unshare left a share");
            }
            check_modified(b, m, m, ok, hit, kValue);
            break;
        }
        case 18: {
            g_op = "set_copy_on_write";  // on every bitmap, to keep them alike
            s.cow32 = fdp.ConsumeBool();
            for (int i = 0; i < kSlots32; i++) {
                roaring_bitmap_t* x = s.b32[i];
                bool x_fallible = roaring_bitmap_get_fallible(x);
                f.arm(fdp, x_fallible && !s.cow32);  // only off can fail
                ok = roaring_bitmap_set_copy_on_write(x, s.cow32);
                bool hit = f.disarm();
                CHECK(roaring_bitmap_get_copy_on_write(x) ==
                          (ok ? s.cow32 : true),
                      "copy-on-write setting wrong after set_copy_on_write");
                check_modified(x, s.m32[i], s.m32[i], ok, hit, kValue);
                if (!ok) {  // finish, so the bitmaps stay alike
                    CHECK(roaring_bitmap_set_copy_on_write(x, s.cow32),
                          "set_copy_on_write failed without failures");
                }
            }
            break;
        }
        case 19: {
            g_op = "set_fallible";
            roaring_bitmap_set_fallible(b, fdp.ConsumeBool());
            break;
        }
        case 20: {
            g_op = "copy";  // shares containers when copy-on-write is on
            bool from = roaring_bitmap_get_fallible(other);
            f.arm(fdp, from);
            roaring_bitmap_t* r = roaring_bitmap_copy(other);
            check_new32(s, t, r, mo, f.disarm(), from);
            break;
        }
        case 21: {
            g_op = "overwrite";
            f.arm(fdp, fallible);
            ok = roaring_bitmap_overwrite(b, other);
            bool hit = f.disarm();
            check_modified(b, m, mo, ok, hit, kEmptied);
            break;
        }
        case 22:
        case 23:
        case 24: {
            int which = fdp.ConsumeIntegralInRange<int>(0, 3);
            const char* names[] = {"and", "or", "xor", "andnot"};
            g_op = names[which];
            expected = which == 0   ? m & mo
                       : which == 1 ? m | mo
                       : which == 2 ? m ^ mo
                                    : m.andnot(mo);
            f.arm(fdp, fallible);
            roaring_bitmap_t* r = which == 0   ? roaring_bitmap_and(b, other)
                                  : which == 1 ? roaring_bitmap_or(b, other)
                                  : which == 2
                                      ? roaring_bitmap_xor(b, other)
                                      : roaring_bitmap_andnot(b, other);
            check_new32(s, t, r, expected, f.disarm(), fallible);
            break;
        }
        case 25: {
            g_op = "flip";
            uint32_t a = value32(fdp, kKeys32), z = value32(fdp, kKeys32);
            if (a > z) std::swap(a, z);
            for (uint32_t v = a; v < z; v++) expected.set(v, !m.get(v));
            f.arm(fdp, fallible);
            roaring_bitmap_t* r = roaring_bitmap_flip(b, a, z);
            check_new32(s, t, r, expected, f.disarm(), fallible);
            break;
        }
        case 26: {
            g_op = "add_offset";
            size_t lo = SIZE_MAX, hi = 0;  // keep the result in the universe
            for (size_t i = 0; i < kBits32; i++) {
                if (m.get(i)) {
                    lo = std::min(lo, i);
                    hi = i;
                }
            }
            int64_t offset = 0;
            if (lo != SIZE_MAX) {
                offset = fdp.ConsumeIntegralInRange<int64_t>(
                    -(int64_t)hi - 70000, (int64_t)(kBits32 - 1 - hi));
            }
            expected = Model(kBits32);
            for (size_t i = 0; i < kBits32; i++) {
                int64_t v = (int64_t)i + offset;
                if (m.get(i) && v >= 0) expected.set((size_t)v, true);
            }
            f.arm(fdp, fallible);
            roaring_bitmap_t* r = roaring_bitmap_add_offset(b, offset);
            check_new32(s, t, r, expected, f.disarm(), fallible);
            break;
        }
        case 27: {
            bool is_or = fdp.ConsumeBool();
            g_op = is_or ? "lazy_or" : "lazy_xor";
            expected = is_or ? m | mo : m ^ mo;
            f.arm(fdp, fallible);
            roaring_bitmap_t* r =
                is_or ? roaring_bitmap_lazy_or(b, other, fdp.ConsumeBool())
                      : roaring_bitmap_lazy_xor(b, other);
            if (r != nullptr && !roaring_bitmap_repair_after_lazy(r)) {
                roaring_bitmap_free(r);  // repaired with r1's setting
                r = nullptr;
            }
            check_new32(s, t, r, expected, f.disarm(), fallible);
            break;
        }
        case 28: {
            int which = fdp.ConsumeIntegralInRange<int>(0, 2);
            const char* names[] = {"or_many", "xor_many", "or_many_heap"};
            g_op = names[which];
            const roaring_bitmap_t* all[kSlots32];
            int n = fdp.ConsumeIntegralInRange<int>(1, kSlots32);
            all[0] = b;
            expected = m;
            for (int i = 1; i < n; i++) {
                int k = fdp.ConsumeIntegralInRange<int>(0, kSlots32 - 1);
                all[i] = s.b32[k];
                expected =
                    which == 1 ? expected ^ s.m32[k] : expected | s.m32[k];
            }
            f.arm(fdp, fallible);
            roaring_bitmap_t* r = which == 0 ? roaring_bitmap_or_many(n, all)
                                  : which == 1
                                      ? roaring_bitmap_xor_many(n, all)
                                      : roaring_bitmap_or_many_heap(n, all);
            check_new32(s, t, r, expected, f.disarm(), fallible);
            break;
        }
        case 29: {
            g_op = "portable_deserialize_safe";
            std::vector<char> buf(roaring_bitmap_portable_size_in_bytes(other));
            roaring_bitmap_portable_serialize(other, buf.data());
            f.arm(fdp, true);  // no input bitmap: reports NULL
            roaring_bitmap_t* r = roaring_bitmap_portable_deserialize_safe(
                buf.data(), buf.size());
            check_new32(s, t, r, mo, f.disarm(), true, true);
            break;
        }
        case 30: {
            bool range = fdp.ConsumeBool();
            g_op = range ? "from_range" : "of_ptr";
            f.arm(fdp, true);  // no input bitmap: reports NULL
            roaring_bitmap_t* r;
            expected = Model(kBits32);
            if (range) {
                uint32_t a = value32(fdp), z = value32(fdp, kKeys32);
                uint32_t step =
                    fdp.ConsumeBool()
                        ? fdp.ConsumeIntegralInRange<uint32_t>(1, 9)
                        : fdp.ConsumeIntegralInRange<uint32_t>(1, 200000);
                if (a > z) std::swap(a, z);
                for (uint64_t v = a; v < z; v += step) expected.set(v, true);
                r = roaring_bitmap_from_range(a, z, step);
                if (a == z) {  // an empty range gives NULL, not a bitmap
                    f.disarm();
                    CHECK(r == nullptr, "from_range of nothing gave a bitmap");
                    return;
                }
            } else {
                std::vector<uint32_t> vals(
                    fdp.ConsumeIntegralInRange<int>(0, 40));
                for (uint32_t& v : vals) {
                    v = value32(fdp);
                    expected.set(v, true);
                }
                r = roaring_bitmap_of_ptr(vals.size(), data_of(vals));
            }
            bool hit = f.disarm();
            if (r != nullptr) {
                CHECK(!roaring_bitmap_get_fallible(r),
                      "%s's result isn't aborting by default", g_op);
                roaring_bitmap_set_fallible(r, fallible);  // keep the slot's
            }
            check_new32(s, t, r, expected, hit, fallible, true);
            break;
        }
    }
}

//=//// 64-BIT OPERATIONS ////////////////////////////////////////////////=//

void check_new64(State& s, int t, roaring64_bitmap_t* r, const Model& expected,
                 bool hit, bool fallible, bool no_input = false) {
    if (r == nullptr) {
        CHECK(hit, "%s returned NULL, but no allocation failed", g_op);
        CHECK(fallible || no_input,
              "%s returned NULL for a bitmap that isn't fallible", g_op);
        check_unchanged(s);
        return;
    }
    check_valid(r);
    CHECK(model_of(r) == expected, "%s returned the wrong values", g_op);
    if (!no_input) {
        CHECK(roaring64_bitmap_get_fallible(r) == fallible,
              "%s's result has the wrong fallible setting", g_op);
    }
    check_unchanged(s);
    roaring64_bitmap_free(s.b64[t]);
    s.b64[t] = r;
    s.m64[t] = model_of(r);
}

void op64(State& s, FuzzedDataProvider& fdp, Failures& f) {
    int t = fdp.ConsumeIntegralInRange<int>(0, kSlots64 - 1);
    int o = fdp.ConsumeIntegralInRange<int>(0, kSlots64 - 1);
    roaring64_bitmap_t* b = s.b64[t];
    const roaring64_bitmap_t* other = s.b64[o];
    bool fallible = roaring64_bitmap_get_fallible(b);
    Model& m = s.m64[t];
    Model mo = s.m64[o];
    Model expected = m;
    bool ok = true;

    switch (fdp.ConsumeIntegralInRange<int>(0, 19)) {
        case 0:
        case 1: {
            bool adding = fdp.ConsumeBool();
            g_op = adding ? "64 add" : "64 remove";
            size_t i = index64_from(fdp);
            expected.set(i, adding);
            f.arm(fdp, fallible);
            ok = adding ? roaring64_bitmap_add(b, value64(i))
                        : roaring64_bitmap_remove(b, value64(i));
            check_modified(b, m, expected, ok, f.disarm(), kStrong);
            break;
        }
        case 2: {
            g_op = "64 insert";
            size_t i = index64_from(fdp);
            bool absent = !m.get(i);
            expected.set(i, true);
            f.arm(fdp, fallible);
            bool inserted = true;
            ok = roaring64_bitmap_insert(b, value64(i), &inserted);
            bool hit = f.disarm();
            CHECK(inserted == (ok ? absent : true),
                  "64 insert's inserted is wrong");
            check_modified(b, m, expected, ok, hit, kStrong);
            break;
        }
        case 3: {
            g_op = "64 erase";
            size_t i = index64_from(fdp);
            bool present = m.get(i);
            expected.set(i, false);
            f.arm(fdp, fallible);
            bool erased = true;
            ok = roaring64_bitmap_erase(b, value64(i), &erased);
            bool hit = f.disarm();
            CHECK(erased == (ok ? present : true),
                  "64 erase's erased is wrong");
            check_modified(b, m, expected, ok, hit, kStrong);
            break;
        }
        case 4: {
            bool adding = fdp.ConsumeBool();
            g_op = adding ? "64 add_range_closed" : "64 remove_range_closed";
            size_t lo, hi;
            range64(fdp, &lo, &hi);
            for (size_t i = lo; i <= hi; i++) expected.set(i, adding);
            f.arm(fdp, fallible);
            ok = adding ? roaring64_bitmap_add_range_closed(b, value64(lo),
                                                            value64(hi))
                        : roaring64_bitmap_remove_range_closed(b, value64(lo),
                                                               value64(hi));
            check_modified(b, m, expected, ok, f.disarm(), kBasic);
            break;
        }
        case 5: {
            bool adding = fdp.ConsumeBool();
            g_op = adding ? "64 add_many" : "64 remove_many";
            std::vector<uint64_t> vals(fdp.ConsumeIntegralInRange<int>(0, 40));
            for (uint64_t& v : vals) {
                size_t i = index64_from(fdp);
                v = value64(i);
                expected.set(i, adding);
            }
            f.arm(fdp, fallible);
            ok =
                adding
                    ? roaring64_bitmap_add_many(b, vals.size(), data_of(vals))
                    : roaring64_bitmap_remove_many(b, vals.size(), vals.data());
            check_modified(b, m, expected, ok, f.disarm(), kBasic);
            break;
        }
        case 6: {
            bool adding = fdp.ConsumeBool();
            g_op = adding ? "64 add_bulk" : "64 remove_bulk";
            roaring64_bulk_context_t context = {};
            int n = fdp.ConsumeIntegralInRange<int>(1, 30);
            f.arm(fdp, fallible);
            for (int k = 0; k < n && ok; k++) {
                size_t i = index64_from(fdp);
                expected.set(i, adding);
                ok = adding ? roaring64_bitmap_add_bulk(b, &context, value64(i))
                            : roaring64_bitmap_remove_bulk(b, &context,
                                                           value64(i));
            }
            check_modified(b, m, expected, ok, f.disarm(), kBasic);
            break;
        }
        case 7: {
            g_op = "64 flip_closed_inplace";
            size_t lo, hi;
            range64(fdp, &lo, &hi);
            for (size_t i = lo; i <= hi; i++) expected.set(i, !m.get(i));
            f.arm(fdp, fallible);
            ok = roaring64_bitmap_flip_closed_inplace(b, value64(lo),
                                                      value64(hi));
            check_modified(b, m, expected, ok, f.disarm(), kBasic);
            break;
        }
        case 8:
        case 9: {
            int which = fdp.ConsumeIntegralInRange<int>(0, 3);
            const char* names[] = {"64 and_inplace", "64 or_inplace",
                                   "64 xor_inplace", "64 andnot_inplace"};
            g_op = names[which];
            expected = which == 0   ? m & mo
                       : which == 1 ? m | mo
                       : which == 2 ? m ^ mo
                                    : m.andnot(mo);
            f.arm(fdp, fallible);
            ok = which == 0   ? roaring64_bitmap_and_inplace(b, other)
                 : which == 1 ? roaring64_bitmap_or_inplace(b, other)
                 : which == 2 ? roaring64_bitmap_xor_inplace(b, other)
                              : roaring64_bitmap_andnot_inplace(b, other);
            check_modified(b, m, expected, ok, f.disarm(),
                           which == 0 || which == 3 ? kSubset : kBasic);
            break;
        }
        case 10: {
            g_op = "64 run_optimize";
            f.arm(fdp, true);  // never fails
            roaring64_bitmap_run_optimize(b);
            f.disarm();
            check_modified(b, m, m, true, false, kValue);
            break;
        }
        case 11: {
            g_op = "64 erase_run_compression";
            f.arm(fdp, fallible);
            bool changed;
            ok = roaring64_bitmap_erase_run_compression(b, &changed);
            check_modified(b, m, m, ok, f.disarm(), kValue);
            break;
        }
        case 12: {
            g_op = "64 set_fallible";
            roaring64_bitmap_set_fallible(b, fdp.ConsumeBool());
            break;
        }
        case 13: {
            g_op = "64 overwrite";
            f.arm(fdp, fallible);
            ok = roaring64_bitmap_overwrite(b, other);
            check_modified(b, m, mo, ok, f.disarm(), kEmptied);
            break;
        }
        case 14: {
            g_op = "64 shrink_to_fit";
            f.arm(fdp, true);  // gives back what it can
            roaring64_bitmap_shrink_to_fit(b);
            f.disarm();
            check_modified(b, m, m, true, false, kValue);
            break;
        }
        case 15:
        case 16: {
            int which = fdp.ConsumeIntegralInRange<int>(0, 4);
            const char* names[] = {"64 and", "64 or", "64 xor", "64 andnot",
                                   "64 copy"};
            g_op = names[which];
            expected = which == 0   ? m & mo
                       : which == 1 ? m | mo
                       : which == 2 ? m ^ mo
                       : which == 3 ? m.andnot(mo)
                                    : m;
            f.arm(fdp, fallible);
            roaring64_bitmap_t* r =
                which == 0   ? roaring64_bitmap_and(b, other)
                : which == 1 ? roaring64_bitmap_or(b, other)
                : which == 2 ? roaring64_bitmap_xor(b, other)
                : which == 3 ? roaring64_bitmap_andnot(b, other)
                             : roaring64_bitmap_copy(b);
            check_new64(s, o, r, expected, f.disarm(), fallible);
            break;
        }
        case 17: {
            g_op = "64 flip_closed";
            size_t lo, hi;
            range64(fdp, &lo, &hi);
            for (size_t i = lo; i <= hi; i++) expected.set(i, !m.get(i));
            f.arm(fdp, fallible);
            roaring64_bitmap_t* r =
                roaring64_bitmap_flip_closed(b, value64(lo), value64(hi));
            check_new64(s, o, r, expected, f.disarm(), fallible);
            break;
        }
        case 18: {
            g_op = "64 serialize and deserialize";
            size_t size = roaring64_bitmap_portable_size_in_bytes(b);
            std::vector<char> buf(size);
            f.arm(fdp, fallible);
            size_t written = roaring64_bitmap_portable_serialize(b, buf.data());
            bool hit = f.disarm();
            CHECK(written == size || (written == 0 && hit && fallible),
                  "64 serialize wrote %zu of %zu", written, size);
            check_unchanged(s);
            if (written == 0) break;
            f.arm(fdp, true);  // no input bitmap: reports NULL
            roaring64_bitmap_t* r =
                roaring64_bitmap_portable_deserialize_safe(buf.data(), size);
            hit = f.disarm();
            if (r != nullptr) {
                roaring64_bitmap_set_fallible(r, fallible);
            }
            check_new64(s, o, r, m, hit, fallible, true);
            break;
        }
        case 19: {
            g_op = "64 move_from_roaring32";
            int k = fdp.ConsumeIntegralInRange<int>(0, kSlots32 - 1);
            roaring_bitmap_t* r32 = s.b32[k];
            bool fallible32 = roaring_bitmap_get_fallible(r32);
            Model m32 = s.m32[k];
            expected = Model(kBits64);  // skipped unless every value fits
            bool fits = true;
            for (size_t v = 0; v < kBits32; v++) {
                if (!m32.get(v)) continue;
                size_t i = index64(v);
                if (i == SIZE_MAX) {
                    fits = false;
                    break;
                }
                expected.set(i, true);
            }
            if (!fits) break;
            f.arm(fdp, fallible32);
            roaring64_bitmap_t* r = roaring64_bitmap_move_from_roaring32(r32);
            bool hit = f.disarm();
            check_valid(r32);
            Model left = model_of(r32);
            if (r == nullptr) {
                CHECK(hit && fallible32, "move_from_roaring32 gave NULL");
                CHECK(left.subset_of(m32), "move_from_roaring32 added values");
            } else {
                CHECK(left.empty(), "move_from_roaring32 left values behind");
            }
            s.m32[k] = left;
            if (r != nullptr) {
                check_new64(s, t, r, expected, hit, fallible32);
            } else {
                check_unchanged(s);
            }
            break;
        }
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    FuzzedDataProvider fdp(data, size);
    test_track_memory();
    Failures f;
    State s;
    s.cow32 = fdp.ConsumeBool();
    for (int i = 0; i < kSlots32; i++) {
        s.b32[i] = roaring_bitmap_create();
        roaring_bitmap_set_copy_on_write(s.b32[i], s.cow32);
        roaring_bitmap_set_fallible(s.b32[i], fdp.ConsumeBool());
        s.m32[i] = Model(kBits32);
    }
    for (int i = 0; i < kSlots64; i++) {
        s.b64[i] = roaring64_bitmap_create();
        roaring64_bitmap_set_fallible(s.b64[i], fdp.ConsumeBool());
        s.m64[i] = Model(kBits64);
    }
    // Start from bitmaps with content of every kind, made without failures.
    for (int i = 0; i < kSlots32; i++) {
        int n = fdp.ConsumeIntegralInRange<int>(0, 6);
        for (int k = 0; k < n; k++) {
            uint32_t a = value32(fdp);
            uint32_t z = a + fdp.ConsumeIntegralInRange<uint32_t>(0, 70000);
            if (fdp.ConsumeBool()) {
                roaring_bitmap_add_range(s.b32[i], a, z);
            } else {
                for (uint32_t v = a; v < z; v += 1 + (z - a) / 64) {
                    roaring_bitmap_add(s.b32[i], v);
                }
            }
        }
        if (fdp.ConsumeBool()) roaring_bitmap_run_optimize(s.b32[i]);
        s.m32[i] = model_of(s.b32[i]);
    }
    for (int i = 0; i < kSlots64; i++) {
        int n = fdp.ConsumeIntegralInRange<int>(0, 6);
        for (int k = 0; k < n; k++) {
            size_t lo, hi;
            range64(fdp, &lo, &hi);
            if (fdp.ConsumeBool()) {
                roaring64_bitmap_add_range_closed(s.b64[i], value64(lo),
                                                  value64(hi));
            } else {
                for (size_t v = lo; v <= hi; v += 1 + (hi - lo) / 64) {
                    roaring64_bitmap_add(s.b64[i], value64(v));
                }
            }
        }
        if (fdp.ConsumeBool()) roaring64_bitmap_run_optimize(s.b64[i]);
        s.m64[i] = model_of(s.b64[i]);
    }
    for (int step = 0; step < 64 && fdp.remaining_bytes() > 0; step++) {
        if (fdp.ConsumeBool()) {
            op64(s, fdp, f);
        } else {
            op32(s, fdp, f);
        }
    }
    for (int i = 0; i < kSlots32; i++) roaring_bitmap_free(s.b32[i]);
    for (int i = 0; i < kSlots64; i++) roaring64_bitmap_free(s.b64[i]);
    CHECK(test_memory()->blocks == 0, "%zu blocks leaked",
          test_memory()->blocks);
    test_reset_memory_hook();
    return 0;
}

#ifdef CROARING_FALLIBLE_FUZZER_MAIN
// Without libFuzzer: run the files given, or random inputs.
int main(int argc, char** argv) {
    if (argc > 1) {
        for (int i = 1; i < argc; i++) {
            FILE* fp = fopen(argv[i], "rb");
            if (fp == NULL) continue;
            std::vector<uint8_t> buf;
            int c;
            while ((c = fgetc(fp)) != EOF) buf.push_back((uint8_t)c);
            fclose(fp);
            LLVMFuzzerTestOneInput(buf.data(), buf.size());
        }
        return 0;
    }
    uint32_t seed = 1;
    for (int run = 0; run < 2000; run++) {
        std::vector<uint8_t> buf(4096);
        for (uint8_t& x : buf)
            x = (uint8_t)((seed = seed * 1664525u + 1013904223u) >> 24);
        LLVMFuzzerTestOneInput(buf.data(), buf.size());
    }
    printf("ok\n");
    return 0;
}
#endif
