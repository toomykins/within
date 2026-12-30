var/pick = /datum/other
/datum/ruin
	var/cost = 5
/datum/other
	var/name2 = "o"
/proc/cost_of(datum/ruin/A)
	return initial(A.cost)
/world/New()
	var/r = cost_of(/datum/ruin)
	world.log << "ruin [r]"
	var/o = cost_of(pick)
	world.log << "other [isnull(o) ? "null" : o]"
	var/datum/other/inst = new
	var/o2 = cost_of(inst)
	world.log << "instance [isnull(o2) ? "null" : o2]"
	del(src)
