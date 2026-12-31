// del() clears every reference: also those to a thing whose Del() keeps it while its container is deleted, and those to
// the src of waiting procs and of loops.
/datum/h
	var/x
	var/y
	var/z
/obj/box
	var/datum/inner/i
	var/list/l
/datum/outer
	var/datum/inner/i
	var/list/l
var/datum/h/h1 = new
var/datum/h/h2 = new
var/list/glob = list()
var/held
/datum/inner
	var/n = "inner"
/datum/inner/Del()
	h1.x = src
	..()
/obj/kept/Del()
	h1.x = src
	..()
/proc/clear()
	h1.x = h2.y = held = null
	glob = list()
/proc/st(v)
	return isnull(v) ? "null" : "SET"
/proc/show(what)
	world.log << "[what]: [st(h1.x)] [st(h2.y)] [st(held)] [glob.len] [glob.len ? st(glob[1]) : "-"] [st(glob["k"])]"
	clear()

/proc/keep_all(d)
	h1.x = d
	h2.y = d
	glob += d
	glob["k"] = d
	held = d

/datum/sleeper
	var/ran = 0
/datum/sleeper/proc/nap()
	sleep(5)
	world.log << "ran on"
/datum/sleeper/proc/nap2()
	usr = src
	nap()
	world.log << "ran on 2"
/datum/sleeper/proc/looks()
	for(var/datum/sleeper/s in list(src, src, src))
		sleep(5)
		world.log << "ran on 3"

/proc/one(d)
	del(d)
/proc/loops()
	var/list/l = list()
	for(var/i in 1 to 6)
		l += new /datum/outer
	var/list/names = l.Copy()
	keep_all(l[2])
	for(var/datum/outer/o in l)
		one(o)
	var/left = 0
	for(var/x in names)
		if(x) left++
	show("loop, left [left]")
	l = list()
	for(var/i in 1 to 4)
		l += new /datum/outer
	keep_all(l[3])
	var/n = 0
	for(var/o in l)
		for(var/p in l)
			if(p) del(p)
		n++
		world.log << "round [n]: [st(o)]"
	show("nested loops")
	var/list/pairs = list()
	var/datum/outer/a = new
	var/datum/outer/b = new
	pairs[a] = b
	pairs[b] = a
	keep_all(b)
	for(var/k, v in pairs)
		world.log << "pair [st(k)] [st(v)]"
		if(v) del(v)
		world.log << "pair [st(k)] [st(v)] [st(a)] [st(b)] [pairs.len]"
	show("pairs")

/world/New()
	..()
	for(var/kind in list(/datum/outer, /obj/box))
		var/datum/h/keep = new
		var/datum/outer/O = new kind
		O.l = list(new /datum/inner)
		keep.x = O
		del(O)
		show("[kind] with a list")
	var/obj/box/B = new
	new /obj/kept(B)
	h1.z = B
	del(B)
	show("contents")
	B = new
	new /obj/kept(B)
	var/obj/box/C = new(B)
	new /obj/kept(C)
	h1.z = B
	del(B)
	show("contents of contents")
	var/datum/sleeper/s = new
	spawn() s.nap()
	sleep(1)
	keep_all(s)
	del(s)
	show("a sleeping proc's src")
	s = new
	for(var/i in 1 to 4)
		spawn() s.nap2()
	sleep(1)
	keep_all(s)
	del(s)
	show("eight sleeping frames")
	s = new
	spawn() s.looks()
	sleep(1)
	keep_all(s)
	del(s)
	show("a sleeping loop")
	loops()
	sleep(10)
	world.log << "end"
	shutdown()
