// Regression probe for /icon's METADATA methods -- Width/Height/IconStates, which are named MEMBERCALLs with no DM body
// anywhere: an engine that looks only at the world's own procs reports `Width does not exist.`
//
// scene.dmi is a 64x32 PNG sheet of 32x32 cells with states "floor" and "player", so Width() (32) is DISCRIMINATING
// against the sheet width (64). json_encode is what makes the ASSOCIATIVE shape of IconStates()/icon_states()
// observable at all: element order and L[n] indexing are identical either way.
//
// The resource is held in a LOCAL, not a global, so that this world does not depend on how a global's resource default
// is seeded.


/world/New()
	var/fname = 'scene.dmi'
	var/icon/I = icon(fname)
	world.log << "W=[I.Width()] H=[I.Height()]"
	world.log << "MEMBER=[json_encode(I.IconStates())]"
	world.log << "GLOBAL=[json_encode(icon_states(I))]"
	world.log << "CONTROL_PLAIN=[json_encode(list("floor","player"))]"
	var/icon/E = new /icon()
	world.log << "EW=[E.Width()] EH=[E.Height()] ES=[json_encode(E.IconStates())]"
	world.log << "DONE"
	del(src)
