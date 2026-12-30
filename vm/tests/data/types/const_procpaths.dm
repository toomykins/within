/obj/thing
	var/v = 1
	var/w = "x"
/proc/pr1()
	return "pr1"
/sound/proc/mine()
	return "mine"
/icon/proc/also()
	return "also"
/proc/pr2()
	return "pr2"
/obj/thing/proc/pr3()
	return "pr3 [v]"
/datum/holder
	var/a = /list
	var/c = /savefile
	var/d = /client
	var/f = /icon
	var/g = /alist
	var/h = /sound
	var/i = /matrix
	var/j = /datum
	var/k = /atom
	var/l = /area
	var/m = /turf
	var/n = /image
	var/o = /proc/pr1
	var/p = /icon/proc/also
	var/q = /obj/thing/proc/pr3
	var/r = /proc/pr2
	var/s = /regex
	var/u = /database
	var/w = /mutable_appearance
	var/x = /exception
	var/y = /pixloc
	var/z = /vector
/datum/holder/sub
	c = /client
	d = /savefile
	f = /list
	g = /pixloc
	h = /proc/pr2
	i = /obj/thing/proc/pr3
	j = /icon/proc/also
var/ga = /list
var/gc = /proc/pr2
var/gd = /icon/proc/also
/world/New()
	..()
	for(var/T in list(/datum/holder, /datum/holder/sub))
		var/datum/holder/h = new T
		for(var/n in list("a","c","d","f","g","h","i","j","k","l","m","n","o","p","q","r","s","u","w","x","y","z"))
			var/v = h.vars[n]
			world.log << "[n] [isnull(v)] '[v]' [ispath(v)] [v == ga] [v == gc] init '[initial(h.vars[n])]'"
	for(var/v in list(ga, gc, gd)) world.log << "g [isnull(v)] '[v]' [ispath(v)]"
	var/datum/holder/h = new
	world.log << "[call(h.o)()] [call(h.r)()] [call(new /obj/thing, h.q)()] [call(gc)()]"
	var/L = h.a
	var/list/x = new L
	world.log << "list [islist(x)] [length(x)]"
	x = new L(3)
	world.log << "list [islist(x)] [length(x)]"
	shutdown()
