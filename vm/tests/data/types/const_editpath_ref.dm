/obj/thing
	var/v = 1
/datum/holder
	var/a = /obj/thing{v = 5}
	var/b = /obj/thing{v = 6}
/world/New()
	..()
	var/datum/holder/h = new
	world.log << "\ref[h.a] \ref[h.b] \ref[/obj/thing] \ref[/list] \ref[/proc/zz]"
	var/x = locate("\ref[h.b]")
	world.log << "[x == h.b] [isnull(x)]"
	shutdown()
/proc/zz()
