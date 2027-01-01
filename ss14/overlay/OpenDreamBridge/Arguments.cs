using System;
using System.Globalization;
using System.Linq;
using OpenDreamShared.Dream;
using static OpenDreamShared.Dream.VerbSystem;

namespace OpenDreamBridge;

/// <summary>
/// The arguments of verbs. The client asks for text, numbers and files itself. What is picked from a list, such as "obj in
/// view()", the library asks for with a question of its own, once the verb is run without it.
/// </summary>
public sealed partial class Player {
    private static bool FromList(uint mask) => (mask & 0xc0c) == 0 && !WantsFile(mask);

    // Only an argument with a type of atom takes the thing that was right-clicked. A plain list, such as "anything in
    // languages", never puts its verb in that menu.
    private static bool TakesAtom(uint mask) => (mask & 0x123) != 0;

    /// <summary>The arguments the client is told of.</summary>
    private static VerbArg[] Asked(ByondVerb v) {
#if VGSTATION
        return v.ArgTypes.Select(t => new VerbArg { Name = v.Desc, Types = ArgType(t), List = !FromList(t) ? VerbArgList.None : TakesAtom(t) ? VerbArgList.View : VerbArgList.Values }).ToArray();
#else
        // Its right-click menu needs a first atom. It would ask for nothing else from a list, nor run the verb.
        return v.ArgTypes.TakeWhile((t, i) => !WantsFile(t) && (!FromList(t) || i == 0 && TakesAtom(t))).Select(t => new VerbArg { Name = v.Desc, Types = ArgType(t) }).ToArray();
#endif
    }

    private void RunVerb(int id, ByondVerb verb, object?[] args, Func<Argument[], CommandState> run) {
        var given = args.Select(a => a switch {
            float f => new Argument(f.ToString("R", CultureInfo.InvariantCulture)),
            // Upstream's client leaves the quotes on an argument typed in the command bar
            string { Length: >= 2 } s when s[0] == '"' && s[^1] == '"' => new(s[1..^1]),
            string s => new(s),
#if VGSTATION
            VerbArgChoice c => new(c.Name),
#endif
            _ => default
        }).ToArray();
        Fetch(args, given, 0, () => {
            if (run(given) is var r && r == CommandState.Sent)
                return;
            _log.Info($"{_session.Name}: verb {verb.Name} was not sent: {r}");
#if VGSTATION
            if (args.OfType<VerbArgChoice>().FirstOrDefault() is { } wrong)
                _verbSystem.Invalid(id, wrong.Name, _session);
#endif
        });
    }

    private void Fetch(object?[] args, Argument[] given, int from, Action done) {
#if VGSTATION
        var next = Array.FindIndex(args, from, a => a is FileUpload);
        if (next >= 0) {
            var file = (FileUpload)args[next]!;
            Fetch(file, data => {
                if (data == null)
                    return;
                given[next] = new Argument(FileUpload.GetSafeName(file.Name), data);
                Fetch(args, given, next + 1, done);
            });
            return;
        }
#endif
        done();
    }
}
