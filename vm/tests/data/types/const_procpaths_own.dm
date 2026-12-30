/proc/dup()
	return "one"
/datum/x/proc/m()
	return "m1"
/proc/other()
	return "other"
/icon/Turn()
	return "myturn"
/icon/proc/extra()
	return "extra"
/datum/holder
	var/a = /proc/dup
	var/b = /datum/x/proc/m
	var/c = /icon/proc/extra
	var/e = /proc/other
	var/f = /icon/Turn
	var/g = /datum/x/m
	var/h = /datum/y/m
var/ga = /proc/dup
/datum/x/m()
	return "m2 [..()]"
/datum/y
	parent_type = /datum/x
/datum/y/m()
	return "ym [..()]"
/world/New()
	..()
	var/datum/holder/h = new
	for(var/n in list("a","b","c","e","f","g","h")) world.log << "[n] '[h.vars[n]]' [isnull(h.vars[n])]"
	world.log << "[call(h.a)()] [call(ga)()] [call(/proc/dup)()] [call(h.e)()]"
	world.log << "[call(new /datum/x, h.b)()]"
	world.log << "[call(new /datum/y, h.b)()]"
	world.log << "[call(new /datum/x, /datum/x/proc/m)()]"
	world.log << "[call(new /datum/y, h.g)()]"
	world.log << "[call(new /datum/x, h.h)()]"
	world.log << "[h.a == /proc/dup] [h.b == h.g] [text2path("/proc/dup") == h.a]"
	shutdown()
