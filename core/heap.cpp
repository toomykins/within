#include "heap.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <csignal>
#include <malloc.h>
#include <memory>
#include <cstdlib>
#include <cstring>
#include <new>
#include <stdexcept>
#include <thread>

#include "assoc.h"
#include "atom.h"
#include "datum.h"
#include "devenv.h"

namespace within {

Heap* Heap::current_ = nullptr;

namespace detail {
void onZero(HeapObject* o) { Heap::get().onZero(o); }
}  // namespace detail

bool truthySlow(const Value& v) noexcept {
    switch (v.tag()) {
        case Tag::Null:
        case Tag::Gone: return false;
        case Tag::Number: return v.num() != 0.0f;
        case Tag::String: return v.str()->len() != 0;
        default: return true;
    }
}

// --- IdTable --------------------------------------------------------------------------------------

IdTable::~IdTable() {
    for (HeapObject** c : chunks_) std::free(c);
}

void IdTable::ensure(uint32_t id) {
    HeapObject**& c = chunks_[id >> kChunkBits];
    if (!c) {
        c = static_cast<HeapObject**>(std::calloc(kChunkSize, sizeof(HeapObject*)));
        if (!c) throw std::bad_alloc();
    }
}

uint32_t IdTable::alloc(HeapObject* o) {
    uint32_t id;
    if (!freeIds_.empty()) {
        id = freeIds_.back();
        freeIds_.pop_back();
    } else {
        if (next_ == kNone) {
            ensure(next_);
            ++next_;
            ++holes_;
        }
        if (next_ > kMaxId) throw std::length_error("id table full");
        id = next_;
        ensure(id);
        ++next_;
    }
    chunks_[id >> kChunkBits][id & kChunkMask] = o;
    return id;
}

void IdTable::free(uint32_t id) {
    chunks_[id >> kChunkBits][id & kChunkMask] = nullptr;
    freeIds_.push_back(id);
}

void IdTable::place(uint32_t id, HeapObject* o) {
    ensure(id);
    while (next_ < id) {
        ensure(next_);
        freeIds_.push_back(next_++);
    }
    if (id == next_) next_ = id + 1;
    chunks_[id >> kChunkBits][id & kChunkMask] = o;
}

void IdTable::reserveZero() {
    if (next_ != 0) return;
    ensure(0);
    next_ = 1;
    ++holes_;
}

size_t IdTable::bytes() const {
    size_t n = sizeof(*this) + freeIds_.capacity() * sizeof(uint32_t);
    for (HeapObject** c : chunks_)
        if (c) n += kChunkSize * sizeof(HeapObject*);
    return n;
}

// --- Heap -----------------------------------------------------------------------------------------

Heap::Heap() : strings_(stringIds_), listPool_(sizeof(List)) {
    assert(current_ == nullptr);
    current_ = this;
    table(Tag::List).reserveZero();
    registerDatumKind(Tag::Datum, sizeof(Datum));
    registerDatumKind(Tag::Image, sizeof(Datum));  // /image and /mutable_appearance: ids of their own
    registerDatumKind(Tag::Savefile, sizeof(Datum));
    registerDatumKind(Tag::Obj, sizeof(Atom));
    registerDatumKind(Tag::Mob, sizeof(Atom));
    registerDatumKind(Tag::Turf, sizeof(Atom));
    registerDatumKind(Tag::World, sizeof(Datum));  // the /world object: its own ids, off the datum table
    registerDatumKind(Tag::Area, sizeof(Atom));
    registerDatumKind(Tag::Client, sizeof(Datum));  // a /client: counted like a datum, with an id space of its own
}

Heap::~Heap() {
    // Everything still alive is a cycle or a pinned object: reclaim storage, run no DM.
    if (IdTable* t = tables_[idx(Tag::List)].get())
        for (uint32_t id = 0; id < t->bound(); ++id)
            if (auto* l = static_cast<List*>(t->get(id))) {
                delete l->assoc_;
                std::free(l->mem_);
                listPool_.free(l);
            }
    for (size_t k = 0; k < datumPools_.size(); ++k) {
        if (!datumPools_[k] || !tables_[k]) continue;
        IdTable& t = *tables_[k];
        for (uint32_t id = 0; id < t.bound(); ++id)
            if (auto* d = static_cast<Datum*>(t.get(id))) {
                Datum::bagFree(d->mem_, d->cap_);
                datumPools_[k]->free(d);
            }
    }
    for (SharedEntry& e : shared_)
        if (e.list.isList()) {
            List* l = e.list.list();
            std::free(l->mem_);
            listPool_.free(l);
            e.list.releaseBits();
        }
    current_ = nullptr;
}

IdTable& Heap::table(Tag t) {
    std::unique_ptr<IdTable>& p = tables_[idx(t)];
    if (!p) p = std::make_unique<IdTable>();
    return *p;
}

HeapObject* Heap::byId(Tag t, uint32_t id) {
    if (t == Tag::String) return stringIds_.get(id);
    if (idx(t) >= tables_.size()) return nullptr;  // an id from the wire names any tag byte
    IdTable* p = tables_[idx(t)].get();
    if (!p) return nullptr;
    if (t == Tag::List) [[unlikely]]
        if (p->pendingOwner(id)) return materializeListId(id);
    return p->get(id);
}

List* Heap::materializeListId(uint32_t id) {
    Datum* owner = table(Tag::List).pendingOwner(id);
    return owner ? owner->materializeId(id) : nullptr;
}

void Heap::compactDatum(Datum* d, CompactStats& st) {
    if (d->deleted()) return;
    auto* raw = reinterpret_cast<uint64_t*>(d->mem_);
    Value* vals = d->vals();
    for (uint16_t i = 0; i < d->n_; ++i) {
        if (!vals[i].isList()) continue;
        List* l = vals[i].list();
        // Only this var holds it, and it holds nothing: no other reference, view, tracker or table.
        if (l->rc != 1 || l->len_ || l->mem_ || l->assoc_ || l->role_ || (l->flags_ & (List::kTracked | List::kHooked)))
            continue;
        uint32_t lid = l->id();
        d->noteChanged();
        l->noteChanged();
        listPool_.free(l);
        table(Tag::List).setPending(lid, d);
        raw[i] = (Datum::kPendingListTag << 56) | lid;
        ++st.pending;
    }
}

Heap::CompactStats Heap::compactLists() {
    CompactStats st;
    for (size_t k = 0; k < datumPools_.size(); ++k) {
        if (!datumPools_[k] || !tables_[k]) continue;
        IdTable& t = *tables_[k];
        for (uint32_t id = 0, end = t.bound(); id < end; ++id)
            if (auto* d = static_cast<Datum*>(t.get(id))) compactDatum(d, st);
    }
    trimLists(st);
    return st;
}

void Heap::trimLists(CompactStats& st) {
    IdTable& lt = table(Tag::List);
    for (uint32_t id = 0, end = lt.bound(); id < end; ++id) {
        auto* l = static_cast<List*>(lt.get(id));
        if (!l || !l->mem_ || l->head_ || l->cap_ <= l->len_) continue;
        size_t before = malloc_usable_size(l->mem_);
        if (l->len_ == 0) {
            std::free(l->mem_);
            l->mem_ = nullptr;
            l->cap_ = 0;
            st.trimmedBytes += before;
            continue;
        }
        auto* m = static_cast<uint64_t*>(std::realloc(l->mem_, size_t(l->len_) * sizeof(uint64_t)));
        if (!m) continue;
        l->mem_ = m;
        l->cap_ = l->len_;
        st.trimmedBytes += before > malloc_usable_size(m) ? before - malloc_usable_size(m) : 0;
    }
}

Value Heap::newList(uint32_t reserve) {
    auto* l = static_cast<List*>(listPool_.alloc());
    std::memset(static_cast<void*>(l), 0, sizeof(List));
    uint32_t id;
    try {
        id = table(Tag::List).alloc(l);
    } catch (...) {  // the id table is full
        listPool_.free(l);
        throw;
    }
    l->setIdKind(id, Tag::List);
    if (reserve) l->reserve(reserve);
    return Value::of(l);
}

void Heap::registerDatumKind(Tag tag, size_t size) {
    datumPools_[idx(tag)] = std::make_unique<Pool>(size);
    table(tag);
    datumSizes_[idx(tag)] = size;
}

Pool& Heap::datumPool(Tag t) { return *datumPools_[idx(t)]; }

Value Heap::newDatum(ObjType* type, Tag tag) {
    auto* d = static_cast<Datum*>(datumPool(tag).alloc());
    std::memset(static_cast<void*>(d), 0, datumSizes_[idx(tag)]);
    d->type_ = type;
    if (type) ++type->made;
    uint32_t id;
    try {
        id = table(tag).alloc(d);
    } catch (...) {  // the id table is full
        datumPool(tag).free(d);
        throw;
    }
    d->setIdKind(id, tag);
    ++liveDatums_;
    ++heldDatums_;
    return Value::of(d);
}

uint32_t Heap::shareList(const List& src) {
    if (src.size() == 0 || src.hasAssoc()) return 0;
    uint64_t h = 0xcbf29ce484222325ull;
    for (const Value& e : src) h = (h ^ e.bits()) * 0x100000001b3ull;
    auto range = sharedByHash_.equal_range(h);
    for (auto it = range.first; it != range.second; ++it) {
        const List* l = shared_[it->second].list.list();
        if (l->size() != src.size()) continue;
        uint32_t i = 0;
        while (i < l->size() && l->at(i).bits() == src.at(i).bits()) ++i;
        if (i == l->size()) {
            ++shared_[it->second].users;
            return it->second;
        }
    }
    auto* l = static_cast<List*>(listPool_.alloc());
    std::memset(static_cast<void*>(l), 0, sizeof(List));
    l->setIdKind(0, Tag::List);
    Value lv = Value::of(l);
    l->reserve(src.size());
    for (const Value& e : src) l->append(e);
    uint32_t id;
    if (!sharedFree_.empty()) {
        id = sharedFree_.back();
        sharedFree_.pop_back();
    } else {
        id = static_cast<uint32_t>(shared_.size());
        shared_.emplace_back();
    }
    shared_[id] = SharedEntry{std::move(lv), h, 1};
    sharedByHash_.emplace(h, id);
    return id;
}

void Heap::unshare(uint32_t id) {
    SharedEntry& e = shared_[id];
    if (--e.users) return;
    auto range = sharedByHash_.equal_range(e.hash);
    for (auto it = range.first; it != range.second; ++it)
        if (it->second == id) {
            sharedByHash_.erase(it);
            break;
        }
    sharedFree_.push_back(id);
    Value dead = std::move(e.list);  // its elements go through the pending stack
    e.list = Value();
}

Value Heap::copyShared(uint32_t id) {
    const List* src = shared_[id].list.list();
    Value copy = newList(src->size());
    for (const Value& e : *src) copy.list()->append(e);
    copy.list()->setView(List::kOverlays, Value());
    return copy;
}

Value Heap::listAt(uint32_t id) {
    auto* l = static_cast<List*>(listPool_.alloc());
    std::memset(static_cast<void*>(l), 0, sizeof(List));
    l->setIdKind(id, Tag::List);
    table(Tag::List).set(id, l);
    return Value::of(l);
}

void Heap::onZero(HeapObject* o) {
    size_t base = pending_.size();
    dispatchZero(o);
    drain(base);
}

void Heap::drain(size_t base) {
    while (pending_.size() > base) {
        if (Datum::isPendingList(pending_.back())) [[unlikely]] {
            releasePendingListId(static_cast<uint32_t>(pending_.back() & 0xffffff));
            pending_.pop_back();
            continue;
        }
        if (Datum::isSharedList(pending_.back())) [[unlikely]] {
            uint32_t id = static_cast<uint32_t>(pending_.back() & 0xffffff);
            pending_.pop_back();
            unshare(id);
            continue;
        }
        Value v = Value::fromBits(pending_.back());
        pending_.pop_back();
        HeapObject* o = v.ptr();
        if (!v.isHeap()) continue;
        v.releaseBits();
        if (detail::decrefIsZero(o)) dispatchZero(o);
    }
}

void Heap::releaseBackToFront(const uint64_t* slots, size_t n) {
    size_t base = pending_.size();
    pending_.insert(pending_.end(), slots, slots + n);
    drain(base);
}

void Heap::dispatchZero(HeapObject* o) {
    switch (o->tag()) {
        case Tag::String: {
            auto* s = static_cast<DmString*>(o);
            if (!s->pinned()) strings_.destroy(s);
            return;
        }
        case Tag::List: freeList(static_cast<List*>(o)); return;
        case Tag::Area: return;
        case Tag::Turf:
        case Tag::Client:
            if (!static_cast<Datum*>(o)->deleted()) return;
            break;
        case Tag::Mob:
            if (static_cast<Atom*>(o)->clientLinked() && !static_cast<Atom*>(o)->deleted()) return;
            break;
        default: break;
    }
    auto* d = static_cast<Datum*>(o);
    if (d->deleted()) {
        freeDatum(d);
        return;
    }
    d->rc = kDyingRc;
    if (hooks.datumZero && d->type()->vmHandlesZero)
        hooks.datumZero(hooks.ctx, d);
    else
        teardown(d, 0);
}

void Heap::freeList(List* l) {
    if ((l->flags_ & List::kTracked) && hooks.listFreed) hooks.listFreed(hooks.ctx, l);
    if (l->id()) table(Tag::List).free(l->id());  // a shared entry's list is in no table
    const uint64_t* d = l->mem_ + l->head_;
    if (l->role_) pending_.push_back(takeViewOwner(l));
    pending_.insert(pending_.end(), d, d + l->len_);
    if (AssocTable* a = l->assoc_) {
        // Values go in descending order of their key's id: a string's id, a datum's id, a number's bits. Ascending
        // here: LIFO.
        std::vector<std::pair<uint32_t, uint64_t>> vals;
        for (uint32_t i = 0; i < a->used(); ++i) {
            const AssocTable::Entry& e = a->at(i);
            if (!e.count || e.val == ~0ULL) continue;
            uint32_t rank = (e.key >> 63) ? reinterpret_cast<const HeapObject*>(e.key & 0x00ffffffffffffffULL)->id()
                                          : static_cast<uint32_t>(e.key);
            vals.emplace_back(rank, e.val);
        }
        std::stable_sort(vals.begin(), vals.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
        for (auto& kv : vals) pending_.push_back(kv.second);
        delete a;
    }
    std::free(l->mem_);
    l->noteChanged();
    listPool_.free(l);
}

void Heap::freeDatum(Datum* d) {
    d->noteChanged();
    d->noteGone();
    datumPool(d->tag()).free(d);
    --heldDatums_;
}

void Heap::destroyDatum(Datum* d, uint32_t holds) {
    size_t base = pending_.size();
    teardown(d, holds);
    drain(base);
}

// Leaves the vars on pending_ for the enclosing drain. That loop, not this function, is what keeps a
// long chain off the C stack.
void Heap::teardown(Datum* d, uint32_t holds) {
    if (d->deleted()) return;
    d->noteChanged();
    d->noteGone();
    d->flags_ |= Datum::kDeleted;
    d->atomVarTouched();  // an atom's vars are about to read as its type's
    --liveDatums_;
    if (d->rc >= kDyingRc) d->rc -= kDyingRc;  // what remains are real references taken during Del()
    detail::incref(d);                         // keep it through the walk
    table(d->tag()).free(d->id());
    if (hooks.datumDestroying) hooks.datumDestroying(hooks.ctx, d);
    if (d->rc > holds + 1) sweepReferences(d, holds + 1);

    // Vars go in descending name-id order: ascending here, since pending_ pops from the back.
    if (d->n_) {
        const uint64_t* v = reinterpret_cast<const uint64_t*>(d->mem_);
        const uint16_t* sl = d->slots();
        uint16_t n = d->n_;
        bool sorted = true;
        for (uint16_t i = 1; i < n && sorted; ++i) sorted = d->type_->keyAt(sl[i - 1]) <= d->type_->keyAt(sl[i]);
        if (sorted) {
            pending_.insert(pending_.end(), v, v + n);
        } else {
            std::vector<std::pair<uint32_t, uint64_t>> byKey(n);
            for (uint16_t i = 0; i < n; ++i) byKey[i] = {d->type_->keyAt(sl[i]), v[i]};
            std::stable_sort(byKey.begin(), byKey.end(),
                             [](const auto& a, const auto& b) { return a.first < b.first; });
            for (auto& kv : byKey) pending_.push_back(kv.second);
        }
    }
    Datum::bagFree(d->mem_, d->cap_);
    d->mem_ = nullptr;
    d->n_ = d->cap_ = 0;

    if (detail::decrefIsZero(d)) freeDatum(d);
}

namespace {

struct SweepCtx {
    uint64_t bits;
    HeapObject* target;
    uint32_t until;
};

void sweepSlot(void* c, Value& slot) {
    auto* s = static_cast<SweepCtx*>(c);
    if (slot.bits() == s->bits && s->target->rc > s->until) slot = Value();
}

// Threads that share a search with the one that asks for it, which waits until all of it is done. They sleep in between,
// and one that wakes late finds nothing left to do.
class Helpers {
public:
    static Helpers& get() {
        static Helpers h;
        return h;
    }
    bool any() const { return !threads_.empty(); }
    // Calls fn(ctx, i) for each i below n, in any order and on any of the threads.
    void run(uint32_t n, void (*fn)(void*, uint32_t), void* ctx) {
        fn_ = fn, ctx_ = ctx, n_ = n;
        next_.store(0);
        open_.store(true);
        round_.fetch_add(1);
        round_.notify_all();
        work();
        open_.store(false);
        while (inside_.load() != 0) std::this_thread::yield();
    }

private:
    Helpers() {
        unsigned n = std::min(std::thread::hardware_concurrency() / 2, 8u);
        if (const char* e = devEnv("WITHIN_SWEEP_THREADS")) n = std::min(unsigned(std::atoi(e)), 64u);
        // Signals are for the threads that were there before.
        sigset_t all, old;
        sigfillset(&all);
        for (int s : {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT}) sigdelset(&all, s);
        pthread_sigmask(SIG_BLOCK, &all, &old);
        try {
            for (unsigned i = 1; i < n; ++i) threads_.emplace_back([this] { loop(); });
        } catch (const std::system_error&) {}  // then with fewer
        pthread_sigmask(SIG_SETMASK, &old, nullptr);
    }
    ~Helpers() {
        stop_.store(true);
        round_.fetch_add(1);
        round_.notify_all();
        for (std::thread& t : threads_) t.join();
    }
    void work() {
        for (uint32_t i; (i = next_.fetch_add(1)) < n_;) fn_(ctx_, i);
    }
    void loop() {
        for (uint32_t seen = 0;;) {
            round_.wait(seen);
            seen = round_.load();
            if (stop_.load()) return;
            inside_.fetch_add(1);
            if (open_.load()) work();
            inside_.fetch_sub(1);
        }
    }

    std::vector<std::thread> threads_;
    void (*fn_)(void*, uint32_t) = nullptr;
    void* ctx_ = nullptr;
    uint32_t n_ = 0;
    std::atomic<uint32_t> next_{0}, round_{0}, inside_{0};
    std::atomic<bool> open_{false}, stop_{false};
};

}  // namespace

// Whether eachSlot() has a slot of o to show that holds these bits.
bool Heap::holds(const HeapObject* o, uint64_t bits) {
    auto among = [bits](const uint64_t* v, uint32_t n) {
        for (uint32_t i = 0; i < n; ++i)
            if (v[i] == bits) return true;
        return false;
    };
    if (o->tag() != Tag::List) {
        auto* d = static_cast<const Datum*>(o);
        return among(static_cast<const uint64_t*>(d->mem_), d->n_);
    }
    auto* l = static_cast<const List*>(o);
    if (among(l->mem_ + l->head_, l->len_)) return true;
    if (l->assoc_ && l->assoc_->valued())
        for (uint32_t i = 0; i < l->assoc_->used(); ++i)
            if (l->assoc_->at(i).count && l->assoc_->at(i).val == bits) return true;
    return false;
}

// The ids among n that holds() is true for, in the order the walk takes them: up from `from`, or down from it.
void Heap::holdersAmong(size_t k, uint32_t from, uint32_t n, bool down, uint64_t bits,
                        std::vector<uint32_t>& out) const {
    constexpr uint32_t kAhead = 12;
    const IdTable& table = *tables_[k];
    const HeapObject* soon[kAhead];
    auto at = [&](uint32_t i) { return table.get(down ? from - i : from + i); };
    auto fetch = [&](uint32_t i) {
        const HeapObject* o = i < n ? at(i) : nullptr;
        if (o) __builtin_prefetch(o);
        return o;
    };
    for (uint32_t i = 0; i < kAhead; ++i) soon[i] = fetch(i);
    for (uint32_t i = 0; i < n; ++i) {
        // What is met next is on its way: first the object, then its slots.
        if (const HeapObject* o = soon[(i + kAhead / 2) % kAhead])
            __builtin_prefetch(k == idx(Tag::List)
                                   ? static_cast<const List*>(o)->mem_ + static_cast<const List*>(o)->head_
                                   : static_cast<const Datum*>(o)->mem_);
        const HeapObject* o = soon[i % kAhead];
        soon[i % kAhead] = fetch(i + kAhead);
        if (o && holds(o, bits)) out.push_back(down ? from - i : from + i);
    }
}

void Heap::sweepReferences(HeapObject* target, uint32_t until) {
    auto t0 = std::chrono::steady_clock::now();
    SweepCtx ctx{Value::adopt(target).releaseBits(), target, until};
    size_t base = pending_.size();

    auto done = [&] { return target->rc <= until; };
    // Its own table entry is gone, and a self-reference would otherwise force a full walk to find.
    if (datumPools_[idx(target->tag())]) {
        uint32_t before = target->rc;
        static_cast<Datum*>(target)->eachSlot(sweepSlot, &ctx);
        if (target->rc != before) static_cast<Datum*>(target)->noteChanged();
    }
    if (!done() && hooks.visitRoots) hooks.visitRoots(hooks.ctx, sweepSlot, &ctx);
    // Nothing can observe a sweep before drain(). Only invalidate lists where a slot actually lost the target.
    if (!done())
        eachShared([&](List* l) {
            uint32_t before = target->rc;
            l->eachSlot(sweepSlot, &ctx);
            if (target->rc != before) l->touched();
        });
    if (!done()) ++tableWalks_;

    constexpr size_t kLists = idx(Tag::List), kTurfs = idx(Tag::Turf);
    std::vector<std::pair<uint32_t, uint64_t>> dropped;  // what each list held under the target, by the list's id
    auto visit = [&](size_t k, uint32_t id) {
        HeapObject* o = tables_[k]->get(id);
        if (!o || !holds(o, ctx.bits)) return;
        uint32_t before = target->rc;
        if (k == kLists) {
            size_t queued = pending_.size();
            static_cast<List*>(o)->eachSlot(sweepSlot, &ctx);
            for (; pending_.size() > queued; pending_.pop_back()) dropped.emplace_back(id, pending_.back());
        } else {
            static_cast<Datum*>(o)->eachSlot(sweepSlot, &ctx);
        }
        if (target->rc != before) {
            sweepHints_[sweepHintPos_++ % kSweepHints] = uint64_t(k) << 32 | id;
            if (k == kLists)
                static_cast<List*>(o)->touched();
            else
                static_cast<Datum*>(o)->noteChanged();
        }
    };
    // Whoever held a reference last time tends to hold the next one (a registry list, a loop's snapshot).
    for (uint64_t h : sweepHints_) {
        if (done()) break;
        if (h == ~0ULL || !tables_[h >> 32]) continue;
        ++sweepEntries_;
        visit(h >> 32, static_cast<uint32_t>(h));
    }
    // The small tables first, each to its end: the objects, mobs, images and datums of a game are a fraction of its
    // lists and turfs, and hold most of what is deleted. Lists run newest first: what refers to an object is usually
    // younger than it.
    std::vector<size_t> scan;
    for (size_t k = 0; k < tables_.size(); ++k)
        if (tables_[k] && datumPools_[k] && k != kTurfs) scan.push_back(k);
    std::stable_sort(scan.begin(), scan.end(),
                     [&](size_t a, size_t b) { return tables_[a]->bound() < tables_[b]->bound(); });
    scan.push_back(kLists);
    if (tables_[kTurfs] && datumPools_[kTurfs]) scan.push_back(kTurfs);
    for (size_t k : scan) {
        uint32_t end = tables_[k]->bound(), n = 0;
        // Looking takes most of the time and changes nothing, so parts of a big table are looked at side by side. What
        // was found is then let go of in the order of the walk, up to where the last reference went.
        constexpr uint32_t kPart = 4096, kFirstParts = 4, kMostParts = 256;
        const bool down = k == kLists;
        for (uint32_t parts = 1; n < end && !done(); parts = std::min(std::max(parts * 4, kFirstParts), kMostParts)) {
            const uint32_t many = std::min(parts * kPart, end - n);
            std::vector<std::vector<uint32_t>> found((many + kPart - 1) / kPart);
            auto look = [&](uint32_t p) {
                const uint32_t first = n + p * kPart;
                holdersAmong(k, down ? end - 1 - first : first, std::min(kPart, n + many - first), down, ctx.bits,
                             found[p]);
            };
            if (found.size() > 1 && Helpers::get().any())
                Helpers::get().run(
                    uint32_t(found.size()), [](void* f, uint32_t p) { (*static_cast<decltype(look)*>(f))(p); }, &look);
            else
                for (uint32_t p = 0; p < found.size(); ++p) look(p);
            uint32_t to = n + many;
            for (const auto& part : found)
                for (uint32_t id : part) {
                    if (done()) break;
                    visit(k, id);
                    if (done()) to = (down ? end - 1 - id : id) + 1;
                }
            n = to;
        }
        sweepEntries_ += n;
    }
    // What the lists held under the target goes in ascending order of the lists' ids. Descending here: LIFO.
    std::sort(dropped.begin(), dropped.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (auto& d : dropped) pending_.push_back(d.second);
    drain(base);
    ++sweeps_;
    sweepNanos_ += static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
}

}  // namespace within
