#include "datum.h"

#include <algorithm>
#include <atomic>
#include <array>
#include <bit>
#include <malloc.h>

#include <cstdlib>
#include <cstring>
#include <new>

#include "heap.h"
#include "pool.h"

#ifdef __SSE2__
#include <emmintrin.h>
#endif

namespace within {

namespace {
const Value kNull;

constexpr uint16_t kPooledCap = 16;
constexpr uint32_t kBulkType = 1u << 16;
size_t bagBlock(uint16_t cap) { return (size_t(cap) * (sizeof(Value) + sizeof(uint16_t)) + 7) & ~size_t(7); }
std::array<std::unique_ptr<Pool>, kPooledCap + 1>& bagPools() {
    static std::array<std::unique_ptr<Pool>, kPooledCap + 1> pools;
    return pools;
}
Pool& bagPool(uint16_t cap) {
    std::unique_ptr<Pool>& p = bagPools()[cap];
    if (!p) p = std::make_unique<Pool>(bagBlock(cap), 2048);
    return *p;
}
}  // namespace

void* Datum::bagAlloc(uint16_t cap) {
    if (cap <= kPooledCap) return bagPool(cap).alloc();
    void* m = std::malloc(size_t(cap) * (sizeof(Value) + sizeof(uint16_t)));
    if (!m) throw std::bad_alloc();
    return m;
}

void Datum::bagFree(void* mem, uint16_t cap) {
    if (!mem) return;
    if (cap <= kPooledCap)
        bagPool(cap).free(mem);
    else
        std::free(mem);
}

size_t Datum::bagPoolBytes() {
    size_t n = 0;
    for (auto& p : bagPools())
        if (p) n += p->chunkBytes();
    return n;
}

size_t Datum::bagPoolBytes(uint16_t cap) {
    return cap <= kPooledCap && bagPools()[cap] ? bagPools()[cap]->chunkBytes() : 0;
}

namespace {
// slotOf is a binary search per level of the type chain, and getField asks it for every named read. The answer
// (a slot, or none) only changes when a type is built or declares a var, which bumps the generation.
std::atomic<uint32_t> gSlotGen{1};
struct SlotCacheEntry {
    const ObjType* type = nullptr;
    const DmString* name = nullptr;
    uint32_t gen = 0;
    uint16_t slot = 0;
};
constexpr size_t kSlotCacheSize = 4096;
thread_local SlotCacheEntry tSlotCache[kSlotCacheSize];
}  // namespace

ObjType::ObjType(ObjType* parent) : parent_(parent) {
    gSlotGen.fetch_add(1, std::memory_order_relaxed);
    if (parent_) {
        defaults_ = parent_->defaults_;
        keys_ = parent_->keys_;
    } else {
        defaults_ = std::make_shared<std::vector<Value>>();
        keys_ = std::make_shared<std::vector<uint32_t>>();
    }
    sync();
}

void ObjType::sync() {
    dflt_ = defaults_->data();
    keyp_ = keys_->data();
    nslots_ = static_cast<uint16_t>(defaults_->size());
}

std::vector<Value>& ObjType::ownDefaults() {
    if (defaults_.use_count() > 1) defaults_ = std::make_shared<std::vector<Value>>(*defaults_);
    return *defaults_;
}

std::vector<uint32_t>& ObjType::ownKeys() {
    if (keys_.use_count() > 1) keys_ = std::make_shared<std::vector<uint32_t>>(*keys_);
    return *keys_;
}

void ObjType::seal() {
    if (defaults_.use_count() == 1) defaults_->shrink_to_fit();
    if (keys_.use_count() == 1) keys_->shrink_to_fit();
    own_.shrink_to_fit();
    sync();
}

void ObjType::dropDefaults() {
    defaults_ = nullptr;
    dflt_ = nullptr;
    nslots_ = 0;
}

ObjType::~ObjType() { gSlotGen.fetch_add(1, std::memory_order_relaxed); }

uint16_t ObjType::slotOf(const DmString* name) const {
    const uintptr_t h = (reinterpret_cast<uintptr_t>(this) >> 4) * 31 + (reinterpret_cast<uintptr_t>(name) >> 4);
    SlotCacheEntry& e = tSlotCache[h & (kSlotCacheSize - 1)];
    const uint32_t gen = gSlotGen.load(std::memory_order_relaxed);
    if (e.type == this && e.name == name && e.gen == gen) return e.slot;
    uint16_t found = kNoSlot;
    for (const ObjType* t = this; t; t = t->parent_) {
        auto it = std::lower_bound(t->own_.begin(), t->own_.end(), name,
                                   [](const Own& o, const DmString* n) { return o.name < n; });
        if (it != t->own_.end() && it->name == name) {
            found = it->slot;
            break;
        }
    }
    e.type = this;
    e.name = name;
    e.gen = gen;
    e.slot = found;
    return found;
}

uint16_t ObjType::declare(const Value& name, Value initial) {
    const DmString* s = name.str();
    uint16_t slot = slotOf(s);
    if (slot != kNoSlot) {
        setDefault(slot, std::move(initial));
        return slot;
    }
    slot = slotCount();
    ownDefaults().push_back(std::move(initial));
    ownKeys().push_back(s->id());
    sync();
    auto it = std::lower_bound(own_.begin(), own_.end(), s, [](const Own& o, const DmString* n) { return o.name < n; });
    own_.insert(it, Own{s, slot});
    gSlotGen.fetch_add(1, std::memory_order_relaxed);
    return slot;
}

void ObjType::setDefault(uint16_t slot, Value v) {
    if ((*defaults_)[slot].bits() == v.bits()) return;
    ownDefaults()[slot] = std::move(v);
    sync();
}

size_t ObjType::bytes() const {
    // Shared arrays are counted by the type that made them.
    size_t n = sizeof(*this) + own_.capacity() * sizeof(Own);
    if (!parent_ || defaults_ != parent_->defaults_) n += defaults_->capacity() * sizeof(Value) + sizeof(*defaults_);
    if (!parent_ || keys_ != parent_->keys_) n += keys_->capacity() * sizeof(uint32_t) + sizeof(*keys_);
    return n;
}

const DmString* ObjType::nameAt(uint16_t slot) const {
    for (const ObjType* t = this; t; t = t->parent_)
        for (const Own& o : t->own_)
            if (o.slot == slot) return o.name;
    return nullptr;
}

bool ObjType::isSubtypeOf(const ObjType* t) const {
    for (const ObjType* p = this; p; p = p->parent_)
        if (p == t) return true;
    return false;
}

int Datum::find(uint16_t slot) const {
    if (!mayHold(slot)) return -1;
    const uint16_t* s = slots();
#if defined(__SSE2__) && !defined(WITHIN_NO_POOL)
    if (n_ <= 16) {  // reads whole words of 8 slots, for which the pool leaves room
        if (!n_) return -1;
        const __m128i want = _mm_set1_epi16(static_cast<short>(slot));
        const auto equal = [&](int from) {
            const __m128i have = _mm_loadu_si128(reinterpret_cast<const __m128i*>(s + from));
            return static_cast<uint32_t>(_mm_movemask_epi8(_mm_cmpeq_epi16(have, want)));
        };
        uint32_t hits = equal(0);
        if (n_ > 8) hits |= equal(8) << 16;
        if (n_ < 16) hits &= (1u << 2 * n_) - 1;
        return hits ? std::countr_zero(hits) / 2 : -1;
    }
#endif
    if (n_ <= 8) {
        for (int i = 0; i < n_; ++i)
            if (s[i] == slot) return i;
        return -1;
    }
    int lo = 0, hi = n_ - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (s[mid] == slot) return mid;
        if (s[mid] < slot)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

const Value& Datum::get(uint16_t slot) const {
    int i = find(slot);
    if (i >= 0) {
        const Value& v = vals()[i];
        if (isMarker(v.bits())) [[unlikely]]
            return const_cast<Datum*>(this)->materialize(i);
        return v;
    }
    return slot < type_->slotCount() ? type_->defaultAt(slot) : kNull;
}

const Value& Datum::peek(uint16_t slot) const {
    int i = find(slot);
    if (i >= 0) {
        const Value& v = vals()[i];
        if (isSharedList(v.bits())) [[unlikely]]
            return Heap::get().sharedValue(static_cast<uint32_t>(v.bits() & 0xffffff));
        if (isPendingList(v.bits())) [[unlikely]]
            return const_cast<Datum*>(this)->materialize(i);
        return v;
    }
    return slot < type_->slotCount() ? type_->defaultAt(slot) : kNull;
}

uint64_t Datum::peekBits(uint16_t slot) const {
    int i = find(slot);
    if (i >= 0) return vals()[i].bits();
    return slot < type_->slotCount() ? type_->defaultAt(slot).bits() : 0;
}

uint32_t Datum::sharedIdAt(uint16_t slot) const {
    int i = find(slot);
    return i >= 0 && isSharedList(vals()[i].bits()) ? static_cast<uint32_t>(vals()[i].bits() & 0xffffff) : 0;
}

void Datum::setSharedList(uint16_t slot, uint32_t id) {
    set(slot, Value::fromBits((kSharedListTag << 56) | id));  // not heap, equal to no default: it takes a slot
}

Value& Datum::materialize(int i) {
    if (isSharedList(vals()[i].bits())) {
        uint32_t id = static_cast<uint32_t>(vals()[i].bits() & 0xffffff);
        Value copy = Heap::get().copyShared(id);
        noteChanged();  // what a reader saw was the shared list; the next change is to this one
        vals()[i] = std::move(copy);
        Heap::get().unshare(id);  // after the slot no longer names it
        return vals()[i];
    }
    Value list = Heap::get().listAt(static_cast<uint32_t>(vals()[i].bits() & 0xffffff));
    vals()[i] = std::move(list);  // the marker held nothing to release
    return vals()[i];
}

List* Datum::materializeId(uint32_t id) {
    for (uint16_t i = 0; i < n_; ++i)
        if (isPendingList(vals()[i].bits()) && (vals()[i].bits() & 0xffffff) == id) return materialize(i).list();
    return nullptr;
}

void Datum::setPendingList(uint16_t slot) {
    noteChanged();
    uint32_t id = Heap::get().reserveListId(this);
    Value marker = Value::fromBits((kPendingListTag << 56) | id);
    int i = find(slot);
    if (i < 0) {
        set(slot, marker);  // not equal to any default, so it takes a slot
        return;
    }
    uint64_t old = vals()[i].bits();
    vals()[i] = marker;
    if (isPendingList(old)) Heap::get().releasePendingListId(static_cast<uint32_t>(old & 0xffffff));
}

size_t Datum::bagBytes() const {
    if (!mem_) return 0;
    return cap_ <= kPooledCap ? bagBlock(cap_) : malloc_usable_size(mem_) + 8;
}

// Growth is by a few slots, not a doubling: most instances of a type end with the same few vars, and a bag
// that is half empty costs 10 bytes a slot for the life of the object. A type made in bulk goes from four straight to
// ten. Its instances are all placed before any is initialised, and the initialising writes a var or two more; growing
// each one then by realloc left its old block free in a pool nothing else draws on (110 MB of 80-byte blocks on a
// large world).
void Datum::growBag() {
    uint16_t next;
    if (cap_ == 4 && type_ && type_->made > kBulkType)
        next = 10;
    else
        next = cap_ < 16 ? static_cast<uint16_t>(cap_ + 4)
                         : static_cast<uint16_t>(std::min<uint32_t>(cap_ + (cap_ >> 1), 0xffffu));
    reserveBag(next);
}

void Datum::reserveBag(uint16_t cap) {
    if (cap <= cap_) return;
    void* m = bagAlloc(cap);
    if (n_) {
        std::memcpy(m, mem_, n_ * sizeof(Value));
        std::memcpy(reinterpret_cast<uint16_t*>(static_cast<char*>(m) + cap * sizeof(Value)), slots(),
                    n_ * sizeof(uint16_t));
    }
    bagFree(mem_, cap_);
    mem_ = m;
    cap_ = cap;
}

void Datum::reportChanged() {
    flags_ &= ~kWatched;
    Heap::get().noteWatched(this);
}

void Datum::reportGone() {
    const uint32_t was = flags_;
    flags_ &= ~(kAnimated | kFrozen);
    Heap& heap = Heap::get();
    if (was & kAnimated) heap.animatedGone().push_back(this);
    if ((was & kFrozen) && heap.hooks.frozenGone) heap.hooks.frozenGone(heap.hooks.ctx, this);
}

void Datum::atomVarTouched() {
    if (uint8_t(tag()) - 1u >= 4u) return;  // no atom
    const HeapHooks& h = Heap::get().hooks;
    if (h.atomVarTouched) h.atomVarTouched(h.ctx, this);
}

void Datum::set(uint16_t slot, Value v) {
    noteChanged();
    if (slot == watchSlot || slot == lightSlot) [[unlikely]]
        atomVarTouched();
    int i = find(slot);
    if (i >= 0) {
        uint64_t old = vals()[i].bits();
        vals()[i] = std::move(v);
        if (isPendingList(old)) Heap::get().releasePendingListId(static_cast<uint32_t>(old & 0xffffff));
        if (isSharedList(old)) [[unlikely]]
            Heap::get().unshare(static_cast<uint32_t>(old & 0xffffff));
        return;
    }
    // A plain value equal to the type's default is what a read finds anyway: not worth a slot.
    if (!v.isHeap() && slot < type_->slotCount() && v.bits() == type_->defaultAt(slot).bits()) return;
    if (n_ == cap_) growBag();
    uint16_t* s = slots();
    int at = static_cast<int>(std::lower_bound(s, s + n_, slot) - s);
    uint64_t* b = reinterpret_cast<uint64_t*>(vals());
    std::memmove(b + at + 1, b + at, (n_ - at) * sizeof(uint64_t));
    std::memmove(s + at + 1, s + at, (n_ - at) * sizeof(uint16_t));
    b[at] = v.releaseBits();
    s[at] = slot;
    flags_ |= writtenBit(slot);
    ++n_;
}

void Datum::retype(ObjType* t) {
    noteChanged();
    atomVarTouched();
    // The new type is in place before any dropped var can run a Del().
    uint16_t n = n_;
    void* old = mem_;
    uint16_t oldCap = cap_;
    type_ = t;
    flags_ &= 0xffff;
    mem_ = nullptr;
    n_ = cap_ = 0;
    for (uint16_t i = 0; i < n; ++i) {
        uint64_t bits = reinterpret_cast<uint64_t*>(old)[n - 1 - i];
        if (isPendingList(bits))
            Heap::get().releasePendingListId(static_cast<uint32_t>(bits & 0xffffff));
        else if (isSharedList(bits))
            Heap::get().unshare(static_cast<uint32_t>(bits & 0xffffff));
        else
            Value::fromBits(bits);
    }
    bagFree(old, oldCap);
}

void Datum::eachSlot(void (*fn)(void* ctx, Value& slot), void* ctx) {
    ++watchEpoch;
    Value* v = vals();
    for (uint16_t i = 0; i < n_; ++i) fn(ctx, v[i]);
}

}  // namespace within
