// What the interpreter calls out to when DM does something the outside world must see. The game layer
// implements it; the interpreter holds one pointer and never learns what is behind it. Every call runs on
// the thread that owns the heap, so an implementation may read the interpreter and must not block.
//
// Every client-directed call takes the receiver as DM wrote it (a client, a mob, `world`, a list) and
// resolves the players itself. The defaults do nothing, which is a world with no client attached.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/value.h"

namespace within::vm {

// An alert() the world wants answered.
struct AlertQuery {
    Value client;  // the first argument as written: a client, a mob or null
    std::string message, title;
    std::string buttons[3];  // always three, empty for the ones not given
};

// An input() the world wants answered.
struct InputQuery {
    Value client;
    std::string message, title, def;
    uint32_t typeMask = 0;
    uint8_t filter = 0, filterKind = 0;
    bool hasChoices = false;           // an `in <list>` clause
    std::vector<std::string> choices;  // its display strings
    std::vector<Value> choiceValues;   // the same entries as values
};

// The state of an outstanding question to a client.
struct QueryPoll {
    // Gone: the player left before answering. Only MeasureText sees it: its proc never resumes.
    enum State : uint8_t { Pending, Answered, Refused, Gone } state = Pending;
    std::string text;  // winget and alert: the answer
    Value value;       // input: the answer as the client typed it
};

class Host {
public:
    virtual ~Host() = default;
    // `recv << text` for a receiver that is not the world log: a mob, a client, a list or the world itself.
    virtual void output(const Value& recv, const std::string& text) = 0;
    // `recv << S` where S is a /sound. The default drops it: a sound must never print as text.
    virtual void outputSound(const Value& recv, const Value& sound) { (void)recv, (void)sound; }
    // animate(): about to set the target's vars, so the state the tween starts from can still be read.
    virtual void animateBegin(const Value& target) { (void)target; }
    // animate(target) with nothing to change: what runs on it stops.
    virtual void animateStop(const Value& target) { (void)target; }
    // animate(): the call's arglist (position 1 the target when it names one, string keys the steps), the target
    // it acts on and whether the call named it. The target's vars have already been set to their final values.
    virtual void animate(const Value& arglist, const Value& target, bool named) {
        (void)arglist, (void)target, (void)named;
    }
    // flick(state, atom).
    virtual void flick(const Value& atom, const Value& state) { (void)atom, (void)state; }

    // ---- one-way messages to a client ----
    // recv << link(url)
    virtual void link(const Value&, const std::string& /*url*/) {}
    // recv << browse(body, params). The body is a string, a file() or a compiled resource; null or empty
    // closes the window.
    virtual void browse(const Value&, const Value& /*body*/, const std::string& /*params*/) {}
    // recv << browse_rsc(file, name). `file` is a compiled resource literal or a file() value; name is empty
    // when the call gave none.
    virtual void browseRsc(const Value&, const Value& /*file*/, const std::string& /*name*/) {}
    // recv << output(value, control): a page call or a skin control update.
    virtual void outputControl(const Value&, const std::string& /*value*/, const std::string& /*control*/) {}
    // recv << output(file, control): a file pushed into a browser control.
    virtual void outputFile(const Value&, const Value& /*file*/, const std::string& /*control*/) {}
    virtual void winset(const Value&, const std::string& /*control*/, const std::string& /*params*/) {}
    virtual void winclone(const Value&, const std::string& /*templ*/, const std::string& /*clone*/) {}
    virtual void winshow(const Value&, const std::string& /*window*/, bool /*show*/) {}
    // recv << ftp(file, name) (run false) and recv << run(file) (run true): the file offered to the client to
    // save or to open. `file` is a compiled resource literal or a file() value; `named` says ftp was given a
    // name (an empty one included) in place of the file's own.
    virtual void sendFile(const Value&, const Value& /*file*/, bool /*named*/, const std::string& /*name*/,
                          bool /*run*/) {}
    // winexists(player, id) as the world's own skin and the windows it made answer it, for when the client
    // cannot be asked: the control's skin type, or "" when there is none.
    virtual std::string winexists(const Value&, const std::string& /*id*/) { return ""; }

    // ---- questions a client answers later ----
    // A ticket of 0 means nothing was sent (no client behind the target): the builtin answers locally.
    virtual uint32_t askWinget(const Value&, const std::string& /*control*/, const std::string& /*params*/) {
        return 0;
    }
    // winexists(player, id): the client answers with the control's type, "" when it has none.
    virtual uint32_t askWinexists(const Value&, const std::string& /*id*/) { return 0; }
    virtual uint32_t askAlert(const AlertQuery&) { return 0; }
    virtual uint32_t askInput(const InputQuery&) { return 0; }
    // client.MeasureText(text, style, width): the client answers "[w]x[h]", or refuses.
    virtual uint32_t askMeasureText(const Value& /*client*/, const std::string& /*text*/, const std::string& /*style*/,
                                    uint16_t /*width*/) {
        return 0;
    }
    virtual QueryPoll pollQuery(uint32_t /*ticket*/) { return {QueryPoll::Refused, {}, {}}; }
    virtual void dropQuery(uint32_t /*ticket*/) {}  // nobody waits for the answer any more
    // This client ends, before its Del() runs: what was sent to it still goes out, and then its connection ends.
    virtual void clientEnded(const Value& /*client*/) {}
    // The wire ordinal of a file() read off disk, which takes a place in the resource table when loaded; 0xffffffff
    // when there is none.
    virtual uint32_t fileOrdinal(const Value& /*file*/) { return 0xffffffffu; }
};

}  // namespace within::vm
