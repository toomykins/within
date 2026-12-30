// Vars that start as lists: plain, associative, nested, sized, empty and inherited, on the first types of the file and
// on the last.
/first
	parent_type = /datum
	var/list/fruit = list("fig" = 3, "lime" = "green", "plum")
	var/list/none = list()
/first/sub
	fruit = list("date" = list("dry" = 1, "fresh" = list(2, 3)))
	var/list/more = list(4, 5)
/first/sub/plain
	none = null
/proc/text_of(v)
	if(islist(v))
		. = "("
		for(var/k in v)
			. += text_of(k)
			if(!isnum(k) && !islist(k) && !isnull(k) && !isnull(v[k])) . += "=[text_of(v[k])]"
			. += ";"
		return . + ")"
	return isnull(v) ? "null" : "[v]"
var/list/tools = list("saw" = /obj/tool/saw, /obj/tool, "nested" = list("x" = 1))
var/list/slots[3]
var/list/grid[2][3]
var/count = 4 + 1
/obj/tool
	var/list/uses = list("cut" = 1, "hit" = 2)
	var/list/pockets[4]
	var/weight = 2
/obj/tool/saw
	uses = list("saw" = 9)
	weight = 3
/obj/tool/saw/rusty
	pockets = list("rust")
/mob/worker
	var/list/tools = list(/obj/tool = 1, /obj/tool/saw = 2)
	var/static/list/shared = list("one", "two" = 2)
/client
	var/list/seen = list("client")
/shelf
	parent_type = /datum
	var/list/jars = list("pear" = "old pear jam", "plum" = "plum jam", "fig" = "fig jam")
	var/list/prices = list("pear" = 5, "plum" = 3)
	var/last = 1
/world/New()
	..()
	for(var/t in list(/first, /first/sub, /first/sub/plain, /obj/tool, /obj/tool/saw, /obj/tool/saw/rusty, /mob/worker, /shelf, /shelf/last, /shelf/last/one))
		var/datum/d = new t
		var/s = "[t]"
		for(var/v in list("fruit", "none", "more", "uses", "pockets", "weight", "tools", "shared", "jars", "prices", "last", "end"))
			if(v in d.vars) s += " [v]=[text_of(d.vars[v])]"
		world.log << s
	world.log << "globals [text_of(tools)] [text_of(slots)] [text_of(grid)] [count]"
	var/shelf/a = new, shelf/b = new
	a.jars["pear"] = "gone"
	a.prices += "new"
	world.log << "own copies [text_of(b.jars)] [text_of(b.prices)]"
/shelf/last
	prices = list("only" = 1.5)
	var/list/end = list(list(list("deep")), "k" = list("v" = list()))
/shelf/last/one
	last = 2
	end = list("end" = /shelf/last/one)
