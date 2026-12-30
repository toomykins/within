
/datum/app
var/g = 1

/proc/show(label, v)
	world.log << "[label]: [isnull(v) ? "null" : "found [v:type]"]"

/world/New()
	..()
	var/datum/app/b = new
	var/rb = "\ref[b]"
	b = null
	var/p = &g
	var/q = &g
	show("freed, then pointers", locate(rb))
	world.log << "pointers read [*p] [*q]"
	shutdown()
