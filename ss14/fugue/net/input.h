// Client input state and the command line -> frame path (verb matching, arguments, `say "text"`).
//
// Verb matching (InputModel::matchVerb): a verb is typed under its name with each space written `-`,
// case-insensitively. The verb's src gives the src-kind, and exactly one frame is sent with it. Mouse subscription
// flags are the MouseSubs bits.
#pragma once
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "net/bytes.h"
#include "proto/msg.h"
#include "proto/enc_c2s_0002_input.h"

namespace fugue::net {

struct VerbArgSpec {
    uint32_t typeMask = 0;
    uint8_t filter = 0, filterKind = 0;
};
struct VerbEntry {
    uint32_t id = 0;
    bool wideId = false;
    std::string name, desc, category;
    uint8_t head = 0, src = 0, flags = 0;
    std::vector<VerbArgSpec> args;
};

constexpr uint32_t kMouseFlagClick = 0x00000004, kMouseFlagDblClick = 0x00000008, kMouseFlagUp = 0x00200000,
                   kMouseFlagDown = 0x00400000, kMouseFlagDrop = 0x00800000, kMouseFlagDrag = 0x01000000,
                   kMouseFlagHover = 0x02000000, kMouseFlagNoPopupMenus = 0x10000000, kMouseFlagExtra = 0x80000000;
// kMouseFlagHover: client/MouseEntered, MouseExited or MouseMove.
// The second flags word (present iff kMouseFlagExtra): client/MouseMove 0x01, client/MouseWheel 0x02.
constexpr uint32_t kMouseExtraMove = 0x00000001, kMouseExtraWheel = 0x00000002;

struct FrameOut {
    uint16_t type = C2S::Command;
    Bytes body;
};
// A verb's src as the wire carries it: [kind][ref u32] (0x08 client / ref 0, 0x02 mob, 0x01 obj, 0x03 turf cell).
struct VerbSrc {
    uint8_t kind = proto::enc::kVerbSrcMob;
    uint32_t ref = 0;
};
struct SrcCandidate {
    VerbSrc src;
    std::string name;
    bool named = false;
    std::optional<uint32_t> verb = std::nullopt;
    int dist = 0, cell = -1, carried = -1;
};
// A verb whose command line ran out before its arguments did. The frame is built by completeArg, never by re-parsing a
// line.
struct MissingArg {
    VerbEntry verb;
    size_t index = 0;  // the zero-based argument the dialog fills
    std::string line;  // the command line so far (the dialog's title), for display only - never re-parsed
    std::vector<proto::enc::VerbArg> args;  // the arguments before `index`, already parsed (args.size() == index)
    VerbSrc src;  // the verb's src, resolved when the line was parsed: the VerbExpansion and the final Command carry it
    bool promptNull = false;  // a nullable argument gets a dialog too, not a null (see verbCommand)
    // An atom argument's listbox choices (no VerbExpansion is sent).
    std::optional<std::vector<SrcCandidate>> atoms;
};
// A verb that several differently-named atoms carry. The caller asks, then re-runs `line` with only the picked
// candidate.
struct SrcChoice {
    std::string title;  // `Use word`
    std::string line;   // the command line, re-run once a src is picked
    std::vector<SrcCandidate> candidates;
    bool promptNull = false;
};
struct ListResolve {
    MissingArg
        at;  // the verb, at.index = the list argument, at.args the arguments before it, at.src, at.line (display)
    std::string text;  // the ListResolve's text: the typed token as typed, or listPickText of a listbox choice
    std::string rest;  // the typed line after this argument, still to parse ("" from a dialog)
};
struct CommandResult {
    std::string error;
    bool quiet = false;
    std::vector<FrameOut> frames;
    std::optional<MissingArg> missing;
    std::optional<SrcChoice> srcChoice;
    std::optional<ListResolve> resolve;
};

struct ArgPrompt {
    enum Kind { Text, Message, Num, List, File } kind = Text;
    std::string title;       // `Say "text"`: the line so far + the argument's token
    std::string message;     // the verb's own `set desc` (empty: no text above the field)
    bool allowNull = false;  // the mask carries null (0x80): the dialog has a None button (completeNull)
    uint32_t types = 0;      // File: the argument's mask, which says what kinds of file it takes
    uint8_t ordinal = 0;     // List: the VerbExpansion ordinal (the argument's own Filter byte)
    std::vector<std::string> choices;
};
ArgPrompt argPrompt(const MissingArg& m);
const SrcCandidate* atomTyped(const std::vector<SrcCandidate>& cands, const std::string& raw);
std::string atomArgumentText(const std::string& name, uint32_t dmRef);
std::string verbCommandName(const std::string& name);
std::string escapeChoiceText(const std::string& choice);
// A listbox pick's text in the C2S::ListResolve: escapeChoiceText, each space written `-`.
std::string listPickText(const std::string& choice);
std::string unescapeVerbText(const std::string& v);
std::string escapeVerbText(const std::string& v);
// The C2S::VerbExpansion request for a List prompt's choices: [filter u16][typeMask u32][src kind][src
// ref u32] [prior-arg count][prior args][typed text ""\0]. `text` is the argument's text so far: "" for the
// VerbExpansion a dialog sends, the choice for a ListResolve, which has the same layout.
Bytes encodeVerbExpansionRequest(const MissingArg& m, const std::string& text = "");
// The S2C::ResolveReply answer (ListResolve): [kind u8][value u32][u32]. False: too short.
bool parseListResolveReply(ByteSpan b, uint8_t& kind, uint32_t& value);

class InputModel {
public:
    // Feed every s2c frame (plain body). Cheap; ignores types it does not need.
    void setWideVerbIds(bool wide) { wideVerbIds_ = wide; }
    void onFrame(uint16_t type, ByteSpan body);

    bool haveMouseSubs() const { return haveSubs_; }
    uint32_t mouseFlags() const { return flags_; }
    proto::enc::MouseHooks hooks() const;
    bool clientWheel() const { return extra_ & kMouseExtraWheel; }
    bool showPopupMenus() const { return !(flags_ & kMouseFlagNoPopupMenus); }
    bool clientHover() const { return flags_ & kMouseFlagHover; }
    bool clientMove() const { return extra_ & kMouseExtraMove; }

    const std::map<uint32_t, VerbEntry>& verbs() const { return verbs_; }
    const VerbEntry* verbByName(const std::string& name) const;  // case-insensitive exact
    // The verb a command line names, and the rest of the line in `rest`. *firstWord: named by the first word.
    const VerbEntry* matchVerb(const std::string& line, std::string& rest, bool* firstWord = nullptr) const;
    bool spaceCompletion(const std::string& line, std::string& out) const;

    // The verb's candidate srcs (model::verbSrcCandidates), asked for every verb id of the typed name. None: nothing is
    // sent and nothing shown. Otherwise one id and src is picked (input.cpp, srcBetter) and goes out under the id it
    // carries, or the player is asked which (`srcChoice`) when only atoms the line would have to name carry it.
    using SrcResolver = std::function<std::vector<SrcCandidate>(uint32_t verbId)>;
    using ArgResolver = std::function<std::optional<std::vector<SrcCandidate>>(const VerbArgSpec& arg)>;

    // `say "hi"` / `say hi` / `Pick thing` / `ExamineArg ref:12` ... A missing argument sets `missing`. A nullable
    // argument the line ran out before goes out null (as from the command bar), unless something earlier was filled in
    // by dialog or a named src, or promptNull (a stat-panel or right-click verb) is set: then it gets a dialog with
    // None.
    CommandResult verbCommand(const std::string& line, bool haveSelf, const SrcResolver& src,
                              const ArgResolver& atoms = {}, bool promptNull = false) const;
    // OK on a missing-argument dialog: `value` becomes argument m.index verbatim (a string for text / message / a list
    // choice, a number for `as num`). It is never appended to the line and re-parsed. Returns the frames, or `missing`
    // for the next argument's dialog. The verb keeps the src resolved when its line was parsed (m.src). A List prompt's
    // OK returns `resolve`. Its text is `value`, which must be the ExpansionReply string as sent, so the caller maps
    // the listbox's unescaped display text back to it.
    static CommandResult completeArg(const MissingArg& m, const std::string& value, bool haveSelf,
                                     const ArgResolver& atoms = {});
    // None on a nullable argument's dialog: the argument goes out null (tag 0, kind 0, ref 0xffff), with no
    // ListResolve.
    static CommandResult completeNull(const MissingArg& m, bool haveSelf, const ArgResolver& atoms = {});
    // The file picked in a File prompt, once the server has it (net/upload.h): its ResourceList place, or kNoFile when
    // refused.
    static CommandResult completeFile(const MissingArg& m, uint32_t ordinal, const std::string& name,
                                      const ArgResolver& atoms = {});
    // The server's S2C::ResolveReply answer to r: the argument becomes [kind][value] and the rest of the line is parsed
    // on (another list argument, a missing one, or the frames). A null answer (kind 0, value 0xffff) is the local
    // refusal. There is no fallback: nothing else is sent meanwhile, so a server that never answers never runs the
    // verb.
    static CommandResult completeResolve(const ListResolve& r, uint8_t kind, uint32_t value, bool haveSelf,
                                         const ArgResolver& atoms = {});
    static CommandResult atomArgument(const VerbEntry& e, const VerbSrc& src, uint8_t kind, uint32_t ref,
                                      const std::string& text, bool haveSelf, const std::string& atomName = "",
                                      const ArgResolver& atoms = {});
    // A right-click row of the atom's own verb on that src.
    static CommandResult atomVerb(const VerbEntry& e, const VerbSrc& src, const std::string& atomName, bool haveSelf,
                                  const ArgResolver& atoms = {});
    // ResolveReply answers in arrival order (one TCP stream: the oldest outstanding ListResolve owns the first).
    // onFrame queues them.
    bool takeListReply(uint8_t& kind, uint32_t& value);
    void clearListReplies() { listReplies_.clear(); }

private:
    std::map<uint32_t, VerbEntry> verbs_;
    bool wideVerbIds_ = false;
    std::deque<std::pair<uint8_t, uint32_t>> listReplies_;
    bool haveSubs_ = false;
    uint32_t flags_ = 0, extra_ = 0;
};

FrameOut stockMoveFrame(int dir);

int parseDir(const std::string& s);

}  // namespace fugue::net
