/datum/a
/datum/a/b
/datum/c
/mob/m
/mob/m/sub

/proc/at(v, t, label)
	var/r = astype(v, t)
	world.log << "[label]: [isnull(r) ? "null" : "[r]"] istype=[istype(v, t)]"

/proc/ats(datum/v, label)
	var/r = astype(v, /datum/a)
	world.log << "[label]: [isnull(r) ? "null" : "[r]"]"
	var/mob/z = astype(v, /mob)
	world.log << "[label] mob: [isnull(z) ? "null" : "[z]"]"

/proc/atl(list/v)
	var/r = astype(v, /list)
	world.log << "list: [islist(r)]"

/world/New()
	var/datum/a/x = new /datum/a/b
	var/datum/c/y = new
	var/ttype = /datum/a
	var/tnull = null
	var/tstr = "abc"
	var/sub = /datum/a/b
	at(x, ttype, "child-of")
	at(y, ttype, "unrelated")
	at(null, ttype, "null-val")
	at(x, tnull, "null-type")
	at(x, tstr, "string-type")
	at("hello", ttype, "string-val")
	at(5, ttype, "num-val")
	at(sub, ttype, "typepath-val")
	at(x, sub, "exact-child")
	at(y, sub, "other-child")
	var/mob/m/mm = new /mob/m/sub
	at(mm, /mob, "mob")
	ats(x, "x")
	ats(mm, "mm")
	atl(list(1))
	at(list(1), /list, "list-list")
	at(x, x, "object-type")
	del(src)
