#include "list.h"

#include <algorithm>
#include <bit>
#include <malloc.h>

#include <cstdlib>
#include <cstring>
#include <new>
#include <utility>
#include <vector>

#include "assoc.h"
#include "heap.h"

#ifdef __SSE2__
#include <emmintrin.h>
#endif

namespace within {

namespace {

constexpr uint64_t kAbsent = AssocTable::kAbsent;

Value& asValue(uint64_t& bits) { return reinterpret_cast<Value&>(bits); }

uint32_t hashBits(uint64_t b) {
    b *= 0x9e3779b97f4a7c15ULL;
    return static_cast<uint32_t>(b ^ (b >> 32));
}

}  // namespace

// --- AssocTable -----------------------------------------------------------------------------------

AssocTable::~AssocTable() {
    std::free(entries_);
    std::free(index_);
}

size_t AssocTable::bytes() const {
    size_t n = sizeof(AssocTable) + 16;
    if (entries_) n += malloc_usable_size(entries_) + 8;
    if (index_) n += malloc_usable_size(index_) + 8;
    return n;
}

int64_t AssocTable::find(uint64_t key) const {
    if (!index_) {
        for (uint32_t i = 0; i < used_; ++i)
            if (entries_[i].count && entries_[i].key == key) return i;
        return -1;
    }
    for (uint32_t i = hashBits(key) & indexMask_;; i = (i + 1) & indexMask_) {
        uint32_t e = index_[i];
        if (e == kEmpty) return -1;
        if (e != kDeleted && entries_[e].key == key) return e;
    }
}

void AssocTable::rebuild(uint32_t minEntries) {
    uint32_t w = 0;
    for (uint32_t r = 0; r < used_; ++r)
        if (entries_[r].count) entries_[w++] = entries_[r];
    used_ = w;
    uint32_t cap = std::max<uint32_t>(4, cap_);
    while (cap < minEntries) cap += (cap >> 1) + 1;
    if (cap != cap_) {
        auto* e = static_cast<Entry*>(std::realloc(entries_, cap * sizeof(Entry)));
        if (!e) throw std::bad_alloc();
        entries_ = e;
        cap_ = cap;
    }
    std::free(index_);
    index_ = nullptr;
    if (cap <= kLinearMax) return;
    uint32_t slots = 16;
    while (slots < cap * 2) slots *= 2;
    index_ = static_cast<uint32_t*>(std::malloc(slots * sizeof(uint32_t)));
    if (!index_) throw std::bad_alloc();
    std::memset(index_, 0xff, slots * sizeof(uint32_t));
    indexMask_ = slots - 1;
    for (uint32_t e = 0; e < used_; ++e) link(e);
}

void AssocTable::link(uint32_t e) {
    uint32_t i = hashBits(entries_[e].key) & indexMask_;
    while (index_[i] < kDeleted) i = (i + 1) & indexMask_;
    index_[i] = e;
}

AssocTable::Entry& AssocTable::add(uint64_t key) {
    if (used_ == cap_) rebuild(live_ + 1);
    uint32_t e = used_++;
    entries_[e] = Entry{key, kAbsent, 0};
    ++live_;
    if (index_) link(e);
    return entries_[e];
}

void AssocTable::erase(int64_t e) {
    if (index_) {
        for (uint32_t i = hashBits(entries_[e].key) & indexMask_;; i = (i + 1) & indexMask_) {
            if (index_[i] == static_cast<uint32_t>(e)) {
                index_[i] = kDeleted;
                break;
            }
        }
    }
    entries_[e].count = 0;
    --live_;
}

void List::setView(Role r, const Value& owner) {
    Value keep = owner;
    role_ = r;
    Heap::get().setViewOwner(this, keep.releaseBits());
}

Value List::viewOwner() const {
    Value held = Value::fromBits(Heap::get().viewOwnerBits(this));
    Value copy = held;
    held.releaseBits();
    return copy;
}

size_t List::elementBytes() const { return mem_ ? malloc_usable_size(mem_) + 8 : 0; }
size_t List::assocBytes() const { return assoc_ ? assoc_->bytes() : 0; }

// --- List -----------------------------------------------------------------------------------------

void List::grow(uint32_t need) {
    if (head_) {
        std::memmove(mem_, mem_ + head_, len_ * sizeof(uint64_t));
        head_ = 0;
        if (need <= cap_) return;
    }
    uint32_t cap = std::max<uint32_t>({4, need, cap_ + (cap_ >> 1)});
    auto* m = static_cast<uint64_t*>(std::realloc(mem_, cap * sizeof(uint64_t)));
    if (!m) throw std::bad_alloc();
    mem_ = m;
    cap_ = cap;
}

void List::reserve(uint32_t n) {
    if (head_ + n > cap_) grow(n);
}

void List::assocAdded(const Value& key) {
    int64_t e = assoc_->find(key.bits());
    AssocTable::Entry& en = e < 0 ? assoc_->add(key.bits()) : assoc_->at(e);
    ++en.count;
}

void List::assocRemoved(const Value& key) {
    int64_t e = assoc_->find(key.bits());
    if (e < 0) return;
    AssocTable::Entry& en = assoc_->at(e);
    uint64_t val = assoc_->swapVal(en, kAbsent);
    if (--en.count == 0) assoc_->erase(e);
    if (val != kAbsent) Value::fromBits(val);  // releases now, after the table is consistent
}

void List::trackedTouched() const {
    const HeapHooks& h = Heap::get().hooks;
    if (h.listTouched) h.listTouched(h.ctx, this);
}

void List::touchedMarked() {
    if (flags_ & (kTracked | kHooked)) trackedTouched();
    noteChanged();
}

void List::reportChanged() {
    flags_ &= ~kWatched;
    Heap::get().noteWatched(this);
}

void List::insert(uint32_t i, Value v) {
    touched();
    if (head_ + len_ == cap_) grow(len_ + 1);
    if (assoc_) assocAdded(v);
    uint64_t* d = mem_ + head_;
    std::memmove(d + i + 1, d + i, (len_ - i) * sizeof(uint64_t));
    d[i] = v.releaseBits();
    ++len_;
}

void List::set(uint32_t i, Value v) {
    touched();
    uint64_t* d = mem_ + head_;
    if (d[i] == v.bits()) return;
    Value old = Value::fromBits(d[i]);
    if (assoc_) assocAdded(v);
    d[i] = v.releaseBits();
    if (assoc_) assocRemoved(old);
}

bool List::removeAt(uint32_t i) {
    touched();
    if (i >= len_) return false;
    uint64_t* d = mem_ + head_;
    Value old = Value::fromBits(d[i]);
    if (i < len_ - 1 - i) {  // nearer the front: shift the head up by one instead of the tail down
        if (i) std::memmove(d + 1, d, i * sizeof(uint64_t));
        ++head_;
    } else {
        std::memmove(d + i, d + i + 1, (len_ - i - 1) * sizeof(uint64_t));
    }
    if (--len_ == 0) head_ = 0;
    if (assoc_) assocRemoved(old);
    return true;
}

bool List::removeLast(const Value& v) {
    int64_t i = lastIndexOf(v);
    return i >= 0 && removeAt(static_cast<uint32_t>(i));
}

uint32_t List::cut(uint32_t from, uint32_t to) {
    touched();
    to = std::min(to, len_);
    if (from >= to) return 0;
    uint32_t n = to - from;
    uint64_t* d = mem_ + head_;
    // The list is consistent before any Del() can run and look at it.
    std::vector<uint64_t> doomed(d + from, d + to);
    std::memmove(d + from, d + to, (len_ - to) * sizeof(uint64_t));
    len_ -= n;
    if (len_ == 0) head_ = 0;
    if (assoc_) {
        for (uint32_t k = n; k-- > 0;) assocRemoved(asValue(doomed[k]));
    }
    Heap::get().releaseBackToFront(doomed.data(), n);
    return n;
}

void List::resize(uint32_t n) {
    touched();
    if (n < len_) {
        cut(n, len_);
        return;
    }
    reserve(n);
    while (len_ < n) append(Value());
}

#ifdef __SSE2__
namespace {
// One 64-bit word looked for among four: bit i is set where the i-th is it.
struct Four {
    __m128i want;
    explicit Four(uint64_t b) : want(_mm_set1_epi64x(static_cast<long long>(b))) {}
    uint32_t in(const uint64_t* at) const {
        const __m128i a = _mm_cmpeq_epi32(want, _mm_loadu_si128(reinterpret_cast<const __m128i*>(at)));
        const __m128i b = _mm_cmpeq_epi32(want, _mm_loadu_si128(reinterpret_cast<const __m128i*>(at + 2)));
        const __m128 low = _mm_shuffle_ps(_mm_castsi128_ps(a), _mm_castsi128_ps(b), _MM_SHUFFLE(2, 0, 2, 0));
        const __m128 high = _mm_shuffle_ps(_mm_castsi128_ps(a), _mm_castsi128_ps(b), _MM_SHUFFLE(3, 1, 3, 1));
        return static_cast<uint32_t>(_mm_movemask_ps(_mm_and_ps(low, high)));
    }
};
}  // namespace
#endif

int64_t List::indexOf(const Value& v) const {
    if (assoc_ && assoc_->find(v.bits()) < 0) return -1;
    const uint64_t b = v.bits();
    const uint64_t* d = mem_ + head_;
    uint32_t i = 0;
#ifdef __SSE2__
    for (const Four want(b); len_ - i >= 8; i += 8)
        if (const uint32_t hits = want.in(d + i) | want.in(d + i + 4) << 4) return i + std::countr_zero(hits);
#endif
    for (; i < len_; ++i)
        if (d[i] == b) return i;
    return -1;
}

int64_t List::lastIndexOf(const Value& v) const {
    if (assoc_ && assoc_->find(v.bits()) < 0) return -1;
    const uint64_t b = v.bits();
    const uint64_t* d = mem_ + head_;
    const uint64_t* p = d + len_;
#ifdef __SSE2__
    for (const Four want(b); p - d >= 8; p -= 8)
        if (const uint32_t hits = want.in(p - 8) | want.in(p - 4) << 4) return p - 9 + std::bit_width(hits) - d;
#endif
    while (p != d)
        if (*--p == b) return p - d;
    return -1;
}

Value List::assocGet(const Value& key) const {
    if (!assoc_) return Value();
    int64_t e = assoc_->find(key.bits());
    if (e < 0) return Value();
    uint64_t val = assoc_->at(e).val;
    return val == kAbsent ? Value() : asValue(assoc_->at(e).val);
}

bool List::assocHas(const Value& key) const {
    if (!assoc_) return false;
    int64_t e = assoc_->find(key.bits());
    return e >= 0 && assoc_->at(e).val != kAbsent;
}

void List::assocSet(const Value& key, Value value) {
    touched();
    if (!assoc_) {
        // The table doubles as the membership index, so a new key costs no element scan,
        // which would be quadratic on big keyed lists.
        assoc_ = new AssocTable();
        for (uint32_t i = 0; i < len_; ++i) assocAdded(at(i));
    }
    int64_t e = assoc_->find(key.bits());
    if (e < 0) {
        append(key);
        e = assoc_->find(key.bits());
    }
    uint64_t old = assoc_->swapVal(assoc_->at(e), value.releaseBits());
    if (old != kAbsent) Value::fromBits(old);
}

void List::eachSlot(void (*fn)(void* ctx, Value& slot), void* ctx) {
    Value* d = data();
    uint32_t lost = 0;
    for (uint32_t i = 0; i < len_; ++i) {
        uint64_t before = d[i].bits();
        fn(ctx, d[i]);
        lost += role_ == kAlist && d[i].isNull() && d[i].bits() != before;
        if (assoc_ && d[i].bits() != before) {
            assocAdded(d[i]);
            int64_t e = assoc_->find(before);
            if (e >= 0) {
                AssocTable::Entry& en = assoc_->at(e);
                uint64_t val = assoc_->swapVal(en, kAbsent);
                if (--en.count == 0) assoc_->erase(e);
                if (val != kAbsent) Heap::get().deferRelease(Value::fromBits(val));
            }
        }
    }
    if (!assoc_) return;
    for (uint32_t i = 0; i < assoc_->used(); ++i) {
        AssocTable::Entry& en = assoc_->at(i);
        if (!en.count || en.val == kAbsent) continue;
        fn(ctx, asValue(en.val));
    }
    for (uint32_t i = len_; lost && i-- > 0;)  // an alist keeps no entry for a key that is gone
        if (at(i).isNull()) removeAt(i), --lost;
}

}  // namespace within
