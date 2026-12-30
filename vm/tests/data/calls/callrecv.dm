/datum/d
/datum/d/proc/foo()
	return 1
/datum/other/proc/nosuch2()
	return 2

/proc/c(x, label)
	var/r = x:foo()
	world.log << "[label] -> [r]"

/proc/c2(x, label)
	var/r = x:nosuch2()
	world.log << "[label] -> [r]"

/world/New()
	var/s = "abc"
	var/n = 5
	var/t = /datum/d
	var/e = ""
	var/datum/d/o = new
	c(s, "string")
	c(n, "number")
	c(t, "typepath")
	c(e, "empty-string")
	c(o, "datum")
	c(null, "null")
	c(list(1), "list")
	c2(o, "undefined-on-datum")
	del(src)
