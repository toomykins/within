// The keeper of the bridge for players of the Space Station 14 launcher: a process beside the server that starts the
// bridge's program, gives it the secret of the trusted link (net/link.h), passes on what it prints, starts it again when it
// ends, and ends it when the server is gone, whatever the server died of.
//
// The bridge's program has a socket to the keeper as descriptor 3. It says `?` once nobody else can look into it any more,
// and is then sent lines: "secret TEXT", "game ADDRESS PORT", "name TEXT" at each change of world.name, and "stop". The end
// of the socket means stop too.
//
// With Settings::wait the bridge outlives a server that nobody told to stop. The keeper then listens on the socket `keeper`
// in the folder for the data, and the next server with that folder takes it over, bridge and all, instead of starting its own.
#pragma once
#include <sys/types.h>
#include <cstdint>
#include <string>
#include <string_view>

namespace within::ss14 {

struct Settings {
    std::string bridge;    // the folder build.sh made; empty: ss14 beside this program
    std::string data;      // what the bridge keeps for this game; empty: a folder of the user's, by the world's path
    uint16_t port = 1212;  // where players join
    std::string secret;    // made by prepare()
    int wait = 0;          // seconds the bridge waits for another server when this one dies
    int lock = -1;         // on the folder for the data, from prepare() on; the keeper has it as long as it lives
    int old = -1;          // or else a connection to the keeper of the server before
    bool dates = true;     // in front of the lines
    bool quiet = false;    // without those about a normal start
    int steady = 300;      // seconds after which a bridge has run well, and the next pause is a short one again
};

// Settles the folders, makes that for the data and locks it, and draws the secret. Says what is wrong, if anything is. It
// waits some seconds for the bridge of a server that was here before to end.
std::string prepare(Settings& s, const std::string& dmb);

class Keeper {
public:
    ~Keeper() { stop(); }
    // Before this process has other threads, and from the one that lives as long as it does.
    std::string start(Settings& s);
    // The game takes connections there. `host` is the address it is bound to.
    void serve(const std::string& host, uint16_t port);
    void worldName(const std::string& name);
    // True once, when the keeper has ended by itself.
    bool lost();
    // The server was told to end, so no other is to come. For a signal handler.
    void told();
    // The server ends. Waits some seconds at most until the bridge has ended too, unless that waits for another server.
    void stop();

private:
    std::string leave(Settings& s);
    bool takeOver(Settings& s);
    void tell(std::string_view message);
    bool gone() const;
    int fd_ = -1;
    pid_t pid_ = -1;  // -1 too when an earlier server started it
    bool waits_ = false;
    volatile bool told_ = false;
    std::string name_;
};

}  // namespace within::ss14
