using OpenDreamShared.Dream;
using static OpenDreamShared.Input.SharedMouseInputSystem;

namespace OpenDreamClient;

internal sealed partial class ProbeSystem {
    [Dependency] private FileUploadManager _uploads = default!;

    private void Click(ClientObjectReference on, ClickParams p) => RaiseNetworkEvent(new AtomClickedEvent(on, p, new MouseOver(on, null, p), false));
    private uint _drags;
    private void Drag(ClientObjectReference what, ClientObjectReference? onto, ClickParams p) {
        var over = new MouseOver(onto, "mapwindow.map", p);
        EntityManager.EntityNetManager!.SendSystemNetworkMessage(new AtomPressedEvent(what, "mapwindow.map", p), ++_drags);
        EntityManager.EntityNetManager.SendSystemNetworkMessage(new AtomDraggedEvent(what, "mapwindow.map", over, false), ++_drags);
        EntityManager.EntityNetManager.SendSystemNetworkMessage(new AtomDraggedEvent(what, "mapwindow.map", over, true), ++_drags);
    }

    private static double Eased(double t) => 1 - Math.Cos(t * Math.PI / 2);

    private void GiveFiles(int step) {
        if (step == 3) {
            Give("attach", "two", _uploads.Add("notes.txt", new byte[15]), null);
            Give("attach", "big", _uploads.Add("big.bin", new byte[1_300_000]), 5f);
            Give("attach", "no", _uploads.Add("deny.txt", new byte[7]), null);
        } else if (step == 4) {
            _interface.RunCommand("ask-file");
            _interface.RunCommand("choose");
        }
    }

    private void Give(string verb, params object?[] args) {
        if (_verbs.FindVerbWithCommandName(verb) is { } v)
            _verbs.ExecuteVerb(v.Src, v.Id, args);
    }
}
