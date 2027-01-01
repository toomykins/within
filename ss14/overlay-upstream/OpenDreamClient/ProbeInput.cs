using OpenDreamShared.Dream;
using static OpenDreamShared.Input.SharedMouseInputSystem;

namespace OpenDreamClient;

internal sealed partial class ProbeSystem {
    private void Click(ClientObjectReference on, ClickParams p) => RaiseNetworkEvent(new AtomClickedEvent(on, p));
    private void Drag(ClientObjectReference what, ClientObjectReference? onto, ClickParams p) => RaiseNetworkEvent(new AtomDraggedEvent(what, onto, p));

    private static double Eased(double t) => t; // it cannot ease in

    private void GiveFiles(int step) {
        if (step == 3)
            _interface.RunCommand("ask-file");
        else if (step == 4)
            _interface.RunCommand("attach-icon");
    }
}
