using System;
using System.Runtime.InteropServices;
using Robust.Server;

namespace OpenDreamBridgeHost;

internal static partial class Program {
    [LibraryImport("libc")] private static partial int mallopt(int param, int value);
    [LibraryImport("libc")] private static partial int prctl(int option, nuint a, nuint b, nuint c, nuint d);
    private const int ArenaMax = -8, SetDumpable = 4;

    // Nobody may read the secret of the link to the game out of this process, not even another program of the same user.
    // And glibc gives each thread a pool of its own, and each player's login would leave its peak behind in another one.
    // Both have to come before the engine starts its threads.
    private static void Prepare() {
        if (!OperatingSystem.IsLinux())
            return;
        try {
            mallopt(ArenaMax, 4);
        } catch (EntryPointNotFoundException) { } // another libc
        if (prctl(SetDumpable, 0, 0, 0, 0) != 0)
            throw new InvalidOperationException("prctl: the memory of this process cannot be closed to others");
    }

    private static void Main(string[] args) {
        Prepare();
        ContentStart.StartLibrary(args, new ServerOptions {
            ContentModulePrefix = "OpenDream", ContentBuildDirectory = "Bridge.Server"
        });
    }
}
