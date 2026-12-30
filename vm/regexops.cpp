// /regex: the object, Find/Replace and the findtext/replacetext/splittext builtins that take one.
#include <algorithm>
#include <cmath>

#include "dmregex.h"
#include "ops.h"
#include "text.h"

namespace within::vm {

namespace {

struct RegexState {
    std::shared_ptr<dmre::Regex> re;
};

const DmString* nameOf(Interp& in, const char* n) {
    if (const DmString* s = in.heap.strings().find(n)) return s;
    return in.heap.strings().pinEngine(n);
}
Value getv(Interp& in, const Value& obj, const char* name) {
    Datum* d = obj.datum();
    uint16_t s = d->type()->slotOf(nameOf(in, name));
    return s == ObjType::kNoSlot ? Value() : d->get(s);
}
void setv(Interp& in, const Value& obj, const char* name, Value v) {
    Datum* d = obj.datum();
    uint16_t s = d->type()->slotOf(nameOf(in, name));
    if (s != ObjType::kNoSlot) d->set(s, std::move(v));
}

dmre::Regex* reOf(Interp& in, const Value& obj) {
    auto it = in.regexes.find(obj.datum());
    return it == in.regexes.end() ? nullptr : static_cast<RegexState*>(it->second.get())->re.get();
}

Status budgetFail(Interp& in, Frame& f) { return in.raise(f, "Regex fail: matching budget exhausted"); }

int64_t clampI(double v) { return static_cast<int64_t>(std::clamp(v, -2147483648.0, 2147483647.0)); }
}  // namespace

// A Start argument: omitted is 1 (the caller supplies it), null is 0, anything else that is not a number is 1.
int64_t regexStartArg(const Value& v) { return v.isNumber() ? clampI(v.num()) : v.isNull() ? 0 : 1; }
int64_t regexEndArg(const Value& v) { return v.isNumber() ? clampI(v.num()) : 0; }

namespace {

struct Win {
    int64_t from, last;
    bool ok;
};
// findtext's window: 1-based Start, exclusive End, negatives from the end. `last` is the last byte at which a match may
// begin.
Win windowOf(std::string_view s, int64_t start, int64_t end, const std::vector<int32_t>* cm = nullptr) {
    int64_t n = cm ? static_cast<int64_t>(cm->size()) - 1 : static_cast<int64_t>(s.size());
    int64_t from = start - 1;
    if (from < 0) from = start + n;
    if (from < 0) from = 0;
    if (start - 1 > n) return {0, 0, false};
    int64_t last = end - 1;
    if (last > n)
        last = n;
    else if (last < 0) {
        last = end + n;
        if (last < 0) return {0, 0, false};
    }
    if (from > last) return {0, 0, false};
    if (cm) return {(*cm)[static_cast<size_t>(from)], (*cm)[static_cast<size_t>(last)], true};
    return {from, last, true};
}

// Byte offsets at which each character of s starts, plus the length: the character-indexed forms count in these.
std::vector<int32_t> charStarts(std::string_view s) {
    std::vector<int32_t> v;
    for (size_t i = 0; i < s.size();) {
        v.push_back(static_cast<int32_t>(i));
        unsigned char c = static_cast<unsigned char>(s[i]);
        i += c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
    }
    v.push_back(static_cast<int32_t>(s.size()));
    return v;
}
// The 1-based index of the character at byte offset b (the next one when b is inside a character).
int64_t charIndexOf(const std::vector<int32_t>& cm, int64_t b) {
    return std::lower_bound(cm.begin(), cm.end(), static_cast<int32_t>(b)) - cm.begin() + 1;
}

void storeMatch(Interp& in, const Value& ro, std::string_view s, const dmre::Match& m, int ngroup) {
    setv(in, ro, "index", Value::number(static_cast<float>(m.start + 1)));
    setv(in, ro, "match", in.str(s.substr(static_cast<size_t>(m.start), static_cast<size_t>(m.end - m.start))));
    if (ngroup == 0) return;
    Value g = getv(in, ro, "group");
    if (!g.isList() || g.list()->size() != static_cast<uint32_t>(ngroup)) {
        g = makeList(in);
        for (int i = 0; i < ngroup; ++i) g.list()->append(Value());
        setv(in, ro, "group", g);
    }
    for (int i = 1; i <= ngroup; ++i) {
        const dmre::Span& sp = m.g[i];
        g.list()->set(
            static_cast<uint32_t>(i - 1),
            sp.empty() ? Value() : in.str(s.substr(static_cast<size_t>(sp.s), static_cast<size_t>(sp.e - sp.s))));
    }
}

}  // namespace

Status regexConstruct(Interp& in, Frame& f, const Value& obj, const Value& pat, const Value& flags,
                      const std::vector<Value>* newArgs) {
    const auto fail = [&](const std::string& msg) {  // New(...) fails in its own frame
        return newArgs ? in.raiseNative(f, obj, "New", *newArgs, {Value(), Value()}, msg.c_str())
                       : in.raise(f, "%s", msg.c_str());
    };
    // New(text, flags) is regex(src, text, flags): a numeric flags argument selects an operation, and only 0 builds.
    if (flags.isNumber() && std::trunc(flags.num()) >= 1) return fail("Unknown regex operation");
    if (isRegexValue(in, pat) && reOf(in, pat))
        return regexConstruct(in, f, obj, getv(in, pat, "name"), getv(in, pat, "flags"), newArgs);
    if (!pat.isString()) return fail("Invalid regex");
    std::string p(pat.str()->view());
    std::string fl = flags.isString() ? std::string(flags.str()->view()) : std::string();
    setv(in, obj, "name", pat);
    // An empty or non-text flags argument is stored as null.
    if (!fl.empty()) setv(in, obj, "flags", flags);
    std::string key = fl;
    key += '\0';
    key += p;
    if (auto hit = in.regexCache.find(key); hit != in.regexCache.end()) {
        in.regexes[obj.datum()] = hit->second;
        return Status::Ok;
    }
    std::string err;
    auto re = dmre::Regex::compile(p, fl, err);
    if (!re) return fail("Regex fail: " + err);
    auto st = std::make_shared<RegexState>();
    st->re = std::move(re);
    in.regexCache.emplace(std::move(key), st);
    in.regexes[obj.datum()] = std::move(st);
    return Status::Ok;
}

// regex(...) as a proc. A numeric last argument selects an operation: 0 builds, 1 is REGEX_QUOTE, 2 is
// REGEX_QUOTE_REPLACEMENT.
Status regexProc(Interp& in, Frame& f, const std::vector<Value>& a, Value& out) {
    out = Value();
    if (a.empty()) return Status::Ok;
    int64_t op = 0;
    if (a.back().isNumber()) {
        if (a.size() == 1) return in.raise(f, "Wrong number of arguments in regex operation");
        op = std::max<int64_t>(0, static_cast<int64_t>(std::trunc(a.back().num())));
    }
    if (op == 1 || op == 2) {
        if (!a[0].isString()) return in.raise(f, "Unknown regex operation");
        std::string_view t = a[0].str()->view();
        std::string o;
        for (char c : t) {
            if (op == 2) {
                if (c == '$') o += '$';
            } else if (c == '\t') {
                o += "\\t";
                continue;
            } else if (c == '\n') {
                o += "\\n";
                continue;
            } else if (c == '\r') {
                o += "\\r";
                continue;
            } else if (std::string_view("\\^$*+?.()|{}[]").find(c) != std::string_view::npos) {
                o += '\\';
            }
            o += c;
        }
        out = in.str(o);
        return Status::Ok;
    }
    if (op > 2) return in.raise(f, "Unknown regex operation");
    int t = in.prog.typeByPath("/regex");
    if (t < 0) return in.defect(f, "type /regex is not in the program");
    // regex(R, text, flags) gives R another pattern; with nothing after it R is copied.
    const bool reuse = a.size() > 1 && isRegexValue(in, a[0]);
    const size_t at = reuse ? 1 : 0;
    Value obj = reuse ? a[0] : in.instantiate(t);
    const Value fl = a.size() > at + 1 && a[at + 1].isString() ? a[at + 1] : Value();
    if (reuse) setv(in, obj, "flags", Value());
    Status s = regexConstruct(in, f, obj, a[at], fl);
    if (s != Status::Ok) return s;
    out = std::move(obj);
    return Status::Ok;
}

// Find: the shared matcher step. chars: Start/End and the results count characters, not bytes.
Status regexFindText(Interp& in, Frame& f, const Value& hay, const Value& ro, int64_t start, int64_t end, bool chars,
                     Value& out) {
    dmre::Regex* re = reOf(in, ro);
    out = Value::number(0);
    if (!re) return Status::Ok;  // never given a pattern: no result, nothing written
    // A non-text haystack is searched as the empty string.
    std::string_view s = hay.isString() ? hay.str()->view() : std::string_view();
    bool g = re->global();
    if (g) {
        // The walk resumes only when the haystack is the one the last search ran over.
        Value prev = getv(in, ro, "text");
        if (hay.isString() ? prev.isString() && (prev.str() == hay.str() || prev.str()->view() == s)
                           : !prev.isString()) {
            Value nx = getv(in, ro, "next");
            start = nx.isNumber() ? static_cast<int64_t>(nx.num()) : 1;
        }
    }
    std::vector<int32_t> cm;
    if (chars) cm = charStarts(s);
    auto fail = [&] {
        if (g) {
            setv(in, ro, "text", hay.isString() ? hay : Value());
            setv(in, ro, "next", Value());
        }
        return Status::Ok;
    };
    Win w = windowOf(s, start, end, chars ? &cm : nullptr);
    if (!w.ok) return fail();
    dmre::Match m;
    dmre::Budget b = dmre::Budget::forText(s.size());
    dmre::Found r = re->find(s, static_cast<int>(w.from), static_cast<int>(w.last), b, m);
    if (r == dmre::Found::OutOfBudget) return budgetFail(in, f);
    if (r == dmre::Found::No) return fail();
    storeMatch(in, ro, s, m, re->ngroup());
    int64_t idx = m.start + 1, next = m.start + 1 + std::max(m.end - m.start, 1);
    if (chars) {
        idx = charIndexOf(cm, m.start);
        next = charIndexOf(cm, m.start + std::max(m.end - m.start, 1));
        setv(in, ro, "index", Value::number(static_cast<float>(idx)));
    }
    if (g) {
        setv(in, ro, "text", hay.isString() ? hay : Value());
        setv(in, ro, "next", Value::number(static_cast<float>(next)));
    }
    out = Value::number(static_cast<float>(idx));
    return Status::Ok;
}

namespace {

// The replacement for one match: a proc is called as proc(match, groups...), text is expanded.
Status expand(Interp& in, const std::string& s, const dmre::Match& m, int ngroup, const Value& rep, ProcInfo* proc,
              const Value& usr, std::string& out) {
    auto whole = [&] {
        return std::string_view(s).substr(static_cast<size_t>(m.start), static_cast<size_t>(m.end - m.start));
    };
    if (proc) {
        std::vector<Value> a{in.str(whole())};
        for (int i = 1; i <= ngroup; ++i) {
            const dmre::Span& sp = m.g[i];
            a.push_back(sp.empty() ? Value()
                                   : in.str(std::string_view(s).substr(static_cast<size_t>(sp.s),
                                                                       static_cast<size_t>(sp.e - sp.s))));
        }
        while (a.size() > 1 && a.back().isNull()) a.pop_back();
        Value r = in.callFromNative(proc, Value(), std::move(a), usr);
        if (!r.isNull()) out += in.toText(r);
        return Status::Ok;
    }
    if (rep.isNull()) return Status::Ok;
    std::string t = in.toText(rep);
    for (size_t i = 0; i < t.size(); ++i) {
        if (t[i] != '$' || i + 1 >= t.size()) {
            out += t[i];
            continue;
        }
        char c = t[++i];
        if (c == '$')
            out += '$';
        else if (c == '&')
            out += whole();
        else if (c == '`')
            out.append(s, 0, static_cast<size_t>(m.start));
        else if (c == '\'')
            out.append(s, static_cast<size_t>(m.end), std::string::npos);
        else if (c >= '0' && c <= '9') {
            int n = c - '0';
            if (n == 0)
                out += whole();
            else if (n <= ngroup && !m.g[n].empty())
                out.append(s, static_cast<size_t>(m.g[n].s), static_cast<size_t>(m.g[n].e - m.g[n].s));
        } else
            out += c;
    }
    return Status::Ok;
}

}  // namespace

// A replacement that is a proc path value (/proc/foo) is called; text that spells a path is just text.
ProcInfo* procNamed(Interp& in, const Value& rep) {
    return rep.tag() == Tag(0x26) ? in.prog.procAt(rep.immediateId()) : nullptr;
}

Status regexReplaceText(Interp& in, Frame& f, const Value& hay, const Value& ro, const Value& rep, int64_t start,
                        int64_t end, bool chars, Value& out) {
    dmre::Regex* re = reOf(in, ro);
    if (!re) {
        out = Value();
        return Status::Ok;
    }
    bool text = hay.isString();
    std::string s = text ? std::string(hay.str()->view()) : std::string();
    std::vector<int32_t> cm;
    if (chars) cm = charStarts(s);
    Win w = windowOf(s, start, end, chars ? &cm : nullptr);
    if (!w.ok) {
        out = text ? hay : Value();
        return Status::Ok;
    }
    ProcInfo* proc = procNamed(in, rep);
    dmre::Budget b = dmre::Budget::forText(s.size());
    std::string o = s.substr(0, static_cast<size_t>(w.from));
    int64_t pos = w.from, hitStart = -1, hitLen = 0;
    bool any = false;
    while (pos <= w.last) {
        dmre::Match m;
        dmre::Found r = re->find(s, static_cast<int>(pos), static_cast<int>(w.last), b, m);
        if (r == dmre::Found::OutOfBudget) return budgetFail(in, f);
        if (r == dmre::Found::No) break;
        any = true;
        o.append(s, static_cast<size_t>(pos), static_cast<size_t>(m.start - pos));
        size_t before = o.size();
        expand(in, s, m, re->ngroup(), rep, proc, f.usr, o);
        if (hitStart < 0) {
            hitStart = m.start;
            hitLen = static_cast<int64_t>(o.size() - before);
        }
        if (m.end == m.start) {
            if (m.end < static_cast<int>(s.size())) o += s[static_cast<size_t>(m.end)];
            pos = m.end + 1;
        } else {
            pos = m.end;
            if (pos >= static_cast<int64_t>(s.size()))
                break;  // a match that ends the text is not followed by an empty one
        }
        if (!re->global()) break;
    }
    if (pos < static_cast<int64_t>(s.size())) o.append(s, static_cast<size_t>(pos), std::string::npos);
    if (!text && !any) {
        out = Value();
        return Status::Ok;
    }
    out = in.str(o);
    // Without `g` a hit leaves index, next and text; with `g` nothing is written (match and group never are).
    if (!re->global()) {
        if (hitStart >= 0) {
            setv(in, ro, "index", Value::number(static_cast<float>(hitStart + 1)));
            setv(in, ro, "next", Value::number(static_cast<float>(hitStart + 1 + hitLen)));
        }
        setv(in, ro, "text", out);
    }
    return Status::Ok;
}

// splittext(Text, /regex, Start, End, Include). The pieces run from the end of the previous match, and a match
// adds its groups (after its text, when Include) after the piece it closes. An empty match at the start of a piece
// splits nothing.
Status regexSplitText(Interp& in, Frame& f, const std::string& s, const Value& ro, int64_t start, int64_t end,
                      bool include, Value& out) {
    dmre::Regex* re = reOf(in, ro);
    Value r = makeList(in);
    List* l = r.list();
    out = r;
    Win w = windowOf(s, start, end);
    // An empty window splits into nothing: Start 0 with an End, or an End at or before the Start.
    int64_t n = static_cast<int64_t>(s.size()), st = start < 0 ? start + n + 1 : start,
            en = end < 0 ? end + n + 1 : end;
    if (!w.ok || (end != 0 && (start == 0 || st > n || en <= st))) return Status::Ok;
    if (!re) {
        l->append(in.str(s));
        return Status::Ok;
    }
    dmre::Budget b = dmre::Budget::forText(s.size());
    auto sub = [&](int64_t a, int64_t z) {
        return in.str(std::string_view(s).substr(static_cast<size_t>(a), static_cast<size_t>(z - a)));
    };
    int64_t prev = 0, pos = w.from;
    while (pos <= w.last) {
        dmre::Match m;
        dmre::Found fr = re->find(s, static_cast<int>(pos), static_cast<int>(w.last), b, m);
        if (fr == dmre::Found::OutOfBudget) return budgetFail(in, f);
        if (fr == dmre::Found::No) break;
        if (m.end == m.start && m.start == prev) {
            pos = m.start + 1;
            continue;
        }
        l->append(sub(prev, m.start));
        if (include) l->append(sub(m.start, m.end));
        // A group reads from its own start to the end of the whole match (an empty group shows the match's tail).
        for (int i = 1; i <= re->ngroup(); ++i) {
            const dmre::Span& sp = m.g[i];
            l->append(sp.s < 0 ? Value() : sub(sp.s, m.end));
        }
        prev = pos = m.end;
    }
    l->append(sub(prev, static_cast<int64_t>(s.size())));
    return Status::Ok;
}

Status regexMethod(Interp& in, Frame& f, const Value& recv, std::string name, std::vector<Value>& args, Value& out,
                   bool& handled) {
    handled = true;
    bool chars = name == "Find_char" || name == "Replace_char";
    auto arg = [&](size_t i) { return i < args.size() ? args[i] : Value(); };
    if (name == "Find" || name == "Find_char") {
        int64_t s = args.size() > 1 && !args[1].isNull() ? regexStartArg(args[1]) : 1,
                e = args.size() > 2 ? regexEndArg(args[2]) : 0;
        return regexFindText(in, f, arg(0), recv, s, e, chars, out);
    }
    if (name == "Replace" || name == "Replace_char") {
        int64_t s = args.size() > 2 && !args[2].isNull() ? regexStartArg(args[2]) : 1,
                e = args.size() > 3 ? regexEndArg(args[3]) : 0;
        return regexReplaceText(in, f, arg(0), recv, arg(1), s, e, chars, out);
    }
    handled = false;
    return Status::Ok;
}

}  // namespace within::vm
