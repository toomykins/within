


/var/gi = "floor"
/var/gj = "player"
/var/gl = 5
/var/gm = 9
/obj/o
	icon = 'a1.dmi'
	icon_state = "floor"

/proc/show(label, v)
	world.log << "[label]: [isnull(v) ? "null" : "[v]"]"

/proc/ovr(label, datum/D)
	var/list/L = D:overlays
	var/s = "[label]: len=[L.len]"
	for(var/i in 1 to L.len)
		var/e = L[i]
		if(isnull(e))
			s += " [i]=null"
		else
			s += " [i]=[e:icon_state]/[e:layer]"
	world.log << s

/proc/mk(state, layer)
	var/mutable_appearance/M = new
	M.icon = 'a1.dmi'
	M.icon_state = state
	M.layer = layer
	return M

/world/New()
	var/obj/o/R = new
	var/mutable_appearance/RM = mk(gi, gl)
	R.overlays += RM
	R.overlays += RM
	ovr("twice", R)
	R.overlays -= RM
	ovr("after one -=", R)
	var/mutable_appearance/RM2 = new
	RM2.appearance = RM
	R.overlays -= RM2.appearance
	ovr("after -= appearance of a copy", R)
	R.overlays += RM2
	var/mutable_appearance/RM3 = new
	RM3.appearance = RM2
	RM3.layer = gm
	R.overlays -= RM3
	ovr("after -= one that differs", R)
	R.overlays -= RM2.appearance
	ovr("after -= own", R)

	var/obj/o/T = new
	var/mutable_appearance/TM = mk(gi, gl)
	T.overlays += TM
	var/mutable_appearance/TC = new
	TC.appearance = TM
	show("Remove copy", T.overlays.Remove(TC.appearance))
	ovr("after Remove", T)
	T.overlays += TM
	T.overlays += TM
	show("RemoveAll live copy", T.overlays.RemoveAll(TC))
	ovr("after RemoveAll", T)
	T.overlays += TM
	T.overlays += "player"
	show("Remove text", T.overlays.Remove(gj))
	ovr("after Remove text", T)
	var/obj/o/T2 = new
	T2.overlays += TM
	T2.overlays -= TC
	ovr("-= live copy", T2)
	var/obj/o/T3 = new
	T3.overlays += TM
	T3.overlays -= T2
	ovr("-= an atom", T3)
	T3.overlays -= TM.appearance
	ovr("-= own appearance", T3)
	T3.underlays += TM
	T3.underlays -= TC.appearance
	show("underlays", T3.underlays.len)

	// of two that read the same, the last one goes
	var/obj/o/U = new
	var/mutable_appearance/UA = mk(gi, gl)
	var/mutable_appearance/UB = new
	UB.appearance = UA
	var/mutable_appearance/UX = mk(gj, gm)
	U.overlays += UA
	U.overlays += UX
	U.overlays += UB
	U.overlays -= UA
	ovr("U after -=", U)
	var/obj/o/U2 = new
	U2.overlays += UB
	U2.overlays += UX
	U2.overlays += UA
	U2.overlays -= UA
	ovr("U2 after -=", U2)

	// nested: an overlay that carries overlays of its own reads the same only when those do
	var/mutable_appearance/NA = mk(gi, gl)
	NA.overlays += mk(gj, gm)
	var/mutable_appearance/NB = new
	NB.appearance = NA
	var/obj/o/V = new
	V.overlays += NA
	V.overlays -= NB.appearance
	ovr("nested equal", V)
	var/mutable_appearance/NC = new
	NC.appearance = NA
	NC.overlays += mk(gi, gl)
	V.overlays += NA
	V.overlays -= NC
	ovr("nested differs", V)
	var/mutable_appearance/NT = new
	NT.appearance = NA
	NT.transform = matrix(2, 0, 0, 0, 2, 0)
	V.overlays -= NT
	ovr("transform differs", V)
	del(world)
