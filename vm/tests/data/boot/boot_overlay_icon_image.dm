var/gstate = "x"

/obj/thing
	icon = 'a1.dmi'

/proc/describe(o)
	world.log << "type=[o:type] icon=[isnull(o:icon) ? "null" : "set"] state=[o:icon_state] layer=[o:layer]"

/world/New()
	..()
	var/obj/thing/T = new
	T.overlays += icon('a1.dmi', gstate)
	T.underlays += icon('a1.dmi', gstate)
	for(var/o in T.overlays)
		describe(o)
	for(var/o in T.underlays)
		describe(o)
	T.overlays = list(icon('a1.dmi', gstate))
	for(var/o in T.overlays)
		describe(o)
	var/icon/I = icon('a1.dmi', gstate)
	world.log << "direct: [I:icon_state]"
	world.log << "done"
