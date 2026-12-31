// Loops over view(), oview(), range() and orange() with a typed loop variable visit what the same loop over the list
// made beforehand visits, in the same order.
world
	maxx = 9
	maxy = 9
	maxz = 1
	view = 3
/area
	luminosity = 1
	name = "lit"
/area/two
	name = "two"
/area/dark
	luminosity = 0
	name = "dark"
/turf
	name = "T"
/turf/wall
	name = "W"
	opacity = 1
	density = 1
/obj
	name = "o"
/obj/a
	name = "a"
/obj/a/sub
	name = "s"
/obj/b
	name = "b"
/mob
	name = "m"
	see_in_dark = 1
/mob/x
	name = "x"
/mob/x/y
	name = "y"

/proc/nm(v)
	if(isnull(v)) return "null"
	if(isturf(v))
		var/turf/t = v
		return "[t.name][t.x]/[t.y]"
	if(isarea(v)) return "area:[v:name]"
	var/atom/a = v
	return a.name

var/list/got
/proc/out(what)
	var/s = ""
	for(var/v in got) s += " [nm(v)]"
	world.log << "[what] [got.len]:[s]"
	got = list()

// each loop, then the same loop over the list
#define LOOPS(FN, C, D) \
	for(var/X in FN(D, C)) got += X; \
	out(#FN + " any"); \
	for(var/atom/X in FN(D, C)) got += X; \
	out(#FN + " atom"); \
	for(var/atom/movable/X in FN(D, C)) got += X; \
	out(#FN + " movable"); \
	for(var/obj/X in FN(D, C)) got += X; \
	out(#FN + " obj"); \
	for(var/obj/a/X in FN(D, C)) got += X; \
	out(#FN + " obj/a"); \
	for(var/mob/X in FN(D, C)) got += X; \
	out(#FN + " mob"); \
	for(var/mob/x/X in FN(D, C)) got += X; \
	out(#FN + " mob/x"); \
	for(var/turf/X in FN(D, C)) got += X; \
	out(#FN + " turf"); \
	for(var/turf/wall/X in FN(D, C)) got += X; \
	out(#FN + " wall"); \
	for(var/area/X in FN(D, C)) got += X; \
	out(#FN + " area"); \
	for(var/obj/X as anything in FN(D, C)) got += X; \
	out(#FN + " obj as anything"); \
	for(var/mob/X as mob|obj in FN(D, C)) got += X; \
	out(#FN + " as mob|obj"); \
	for(var/X as turf in FN(D, C)) got += X; \
	out(#FN + " as turf"); \
	for(var/X as area|obj in FN(D, C)) got += X; \
	out(#FN + " as area|obj"); \
	for(var/X as num|text in FN(D, C)) got += X; \
	out(#FN + " as num|text"); \
	l = FN(D, C); \
	for(var/X in l) got += X; \
	out(#FN + " list any"); \
	for(var/obj/X in l) got += X; \
	out(#FN + " list obj"); \
	for(var/mob/X in l) got += X; \
	out(#FN + " list mob"); \
	for(var/turf/X in l) got += X; \
	out(#FN + " list turf"); \
	for(var/area/X in l) got += X; \
	out(#FN + " list area")

/proc/all(what, atom/C, D)
	var/list/l
	world.log << "== [what], [D]"
	LOOPS(view, C, D)
	LOOPS(oview, C, D)
	LOOPS(range, C, D)
	LOOPS(orange, C, D)
	for(var/mob/X in viewers(D, C)) got += X
	out("viewers")
	for(var/mob/x/X in oviewers(D, C)) got += X
	out("oviewers x")
	for(var/obj/X in viewers(D, C)) got += X
	out("viewers obj")
	for(var/mob/X in hearers(D, C)) got += X
	out("hearers")
	for(var/X in ohearers(D, C)) got += X
	out("ohearers any")

/proc/sizes(what, atom/C, D)
	var/n = 0
	for(var/k in 1 to 8)
		try
			n = 0
			switch(k)
				if(1)
					for(var/obj/X in view(D, C)) n++
				if(2)
					for(var/X in view(D, C)) n++
				if(3) n = length(view(D, C))
				if(4)
					for(var/turf/X in orange(D, C)) n++
				if(5) n = length(orange(D, C))
				if(6)
					for(var/mob/X in viewers(D, C)) n++
				if(7) n = length(viewers(D, C))
				if(8)
					for(var/obj/X in range(C, D)) n++
			got += "[n]"
		catch(var/exception/e)
			got += e.name
	world.log << "[what]: [got.Join(", ")]"
	got = list()
	if(istext(D) && D != "0x0") return
	for(var/X in view(D, C)) got += X
	for(var/X in range(D, C)) got += X
	out("[what], view and range")

/world/New()
	..()
	got = list()
	var/turf/T
	new /area/two(null)
	var/area/two/two = locate()
	var/area/dark/dark = locate()
	if(!dark) dark = new
	for(var/i in 1 to 9)
		two.contents += locate(i, 6, 1)
	for(var/i in 7 to 9)
		for(var/j in 1 to 5)
			dark.contents += locate(i, j, 1)
	for(var/i in 3 to 6)
		T = locate(i, 7, 1)
		new /turf/wall(T)
	var/mob/x/me = new(locate(5, 5, 1))
	me.name = "me"
	var/obj/a/bag = new(me)
	bag.name = "bag"
	var/obj/b/inbag = new(bag)
	inbag.name = "inbag"
	var/mob/x/y/pet = new(me)
	pet.name = "pet"
	new /obj/b(locate(5, 5, 1))
	new /mob/x/y(locate(4, 5, 1))
	new /obj/a(locate(4, 5, 1))
	new /obj/a/sub(locate(4, 5, 1))
	new /mob(locate(4, 5, 1))
	new /obj/b(locate(4, 5, 1))
	new /obj/b(locate(5, 6, 1))
	new /mob/x(locate(6, 4, 1))
	new /obj/a(locate(5, 8, 1))
	new /mob(locate(5, 8, 1))
	new /obj/a/sub(locate(8, 5, 1))
	new /mob/x(locate(8, 4, 1))
	var/obj/a/hidden = new(locate(4, 4, 1))
	hidden.name = "hid"
	hidden.invisibility = 10
	var/mob/ghost = new(locate(4, 4, 1))
	ghost.name = "ghost"
	ghost.invisibility = 20
	T = locate(6, 5, 1)
	T.invisibility = 5

	all("mob", me, 2)
	all("mob", me, 0)
	all("mob", me, "5x3")
	all("mob", me, "4x2")
	for(var/d in list(-1, "0x0", "3x0", "ab", "3", 1.7, null))
		sizes("size [isnull(d) ? "null" : d]", me, d)
	for(var/d in list(-1, "0x0", 0, 4))
		sizes("a turf, size [d]", locate(5, 5, 1), d)
		sizes("an obj, size [d]", locate(/obj/a/sub) in locate(4, 5, 1), d)
		sizes("a bag, size [d]", bag, d)
		sizes("an area, size [d]", two, d)
	two.invisibility = 101
	sizes("an unseen area", two, 1)
	two.invisibility = 0
	me.see_infrared = 1
	all("infrared in the light", me, 2)
	me.see_infrared = 0
	all("obj", bag, 1)
	all("obj on a tile", locate(/obj/a/sub) in locate(4, 5, 1), 1)
	all("turf", locate(5, 5, 1), 1)
	all("area", two, 1)
	all("nowhere", new /mob/x(null), 1)
	me.see_invisible = 15
	all("sees 15", me, 1)
	me.see_invisible = 0
	for(var/f in list(BLIND, SEE_MOBS, SEE_OBJS, SEE_TURFS, SEE_MOBS|SEE_OBJS|SEE_TURFS, SEE_SELF, SEE_THRU, SEE_OBJS|SEE_TURFS))
		me.sight = f
		all("sight [f]", me, 3)
	me.sight = 0

	// in the dark, and what glows there
	me.loc = locate(8, 3, 1)
	all("in the dark", me, 2)
	me.see_in_dark = 0
	me.see_infrared = 1
	var/obj/a/lamp = new(locate(8, 5, 1))
	lamp.name = "lamp"
	lamp.infra_luminosity = 4
	var/mob/x/warm = new(locate(9, 3, 1))
	warm.name = "warm"
	warm.infra_luminosity = 3
	all("infrared", me, 2)
	for(var/f in list(SEE_MOBS, SEE_OBJS, SEE_TURFS, SEE_OBJS|SEE_TURFS, SEE_MOBS|SEE_TURFS))
		me.sight = f
		all("infrared, sight [f]", me, 2)
	me.sight = 0
	me.see_infrared = 0

	// inside something
	var/obj/a/locker = new(locate(5, 4, 1))
	locker.name = "locker"
	var/obj/b/coat = new(locker)
	coat.name = "coat"
	var/mob/x/mate = new(locker)
	mate.name = "mate"
	me.loc = locker
	all("in a locker", me, 2)
	me.sight = SEE_SELF
	all("in a locker, SEE_SELF", me, 2)
	sizes("in a locker, size -1", me, -1)
	me.sight = BLIND
	all("in a locker, blind", me, 2)
	me.sight = 0
	me.loc = locate(5, 5, 1)

	// what reaches over several turfs
	var/obj/a/big = new(locate(4, 5, 1))
	big.name = "big"
	big.bound_width = 64
	big.bound_height = 64
	var/mob/x/giant = new(locate(6, 5, 1))
	giant.name = "giant"
	giant.bound_width = 96
	giant.step_x = 5
	all("overhang", me, 1)
	all("overhang", locate(5, 5, 1), 1)
	all("overhang", big, 1)
	big.loc = locate(1, 1, 1)
	giant.bound_width = 32
	giant.step_x = 0
	all("no overhang", me, 1)

	// the body changes what is still to come
	for(var/obj/X in range(1, me))
		got += X
		for(var/obj/Y in range(1, me))
			if(Y != X && Y != bag) del(Y)
	out("deleted objs")
	new /obj/a(locate(4, 5, 1))
	new /obj/b(locate(5, 4, 1))
	for(var/X in range(1, me))
		got += X
		for(var/obj/Y in range(1, me))
			if(Y != bag) del(Y)
	out("deleted, any")
	for(var/mob/X in view(1, me))
		got += X
		for(var/mob/Y in view(1, me)) Y.loc = locate(1, 9, 1)
	out("moved mobs")
	for(var/turf/X in range(1, locate(8, 8, 1)))
		got += X
		new /turf/wall(X)
	out("turfs made new")
	for(var/turf/wall/X in range(1, locate(8, 8, 1))) got += X
	out("walls")
	var/mob/M = new /mob/x(locate(5, 5, 1))
	M.sight = SEE_SELF | SEE_MOBS
	for(var/n in list(-1, 0, 1))
		got = viewers(n, M)
		out("viewers [n]")
	var/obj/box = new(locate(2, 2, 1))
	M.loc = box
	for(var/n in list(-1, 1))
		for(var/X as turf|obj in range(n, M)) got += X
		out("turf|obj [n] from inside")
		for(var/X as mob|turf in range(n, M)) got += X
		out("mob|turf [n] from inside")
		for(var/X as obj|mob in range(n, M)) got += X
		out("obj|mob [n] from inside")
	world.log << "end"
	shutdown()
