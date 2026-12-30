// Lines of sight over random walls and opaque objs, for views of every shape.
world
	maxx=13
	maxy=13
	mob=/mob/n
	turf=/turf/t
	area=/area/a
turf/t
	density = 0
area/a
	luminosity = 1
var/seed = 7
proc/R(n)
	seed = (seed * 141 + 28411) % 65536
	return round(seed / 16) % n
mob/n
	var/k = 0
var/list/M = list()
var/list/doors = list()
var/list/L0 = list(1,2,3,4,6,7,8,10,"4x4","3x7","6x2","9x4","7x5","12x12","2x9")
proc/Map(list/L)
	var/s = ""
	for(var/y in 1 to 13)
		for(var/x in 1 to 13)
			var/turf/T = locate(x,y,1)
			s += (T in L) ? "1" : "0"
		s += "/"
	return s
proc/MapM(list/L)
	var/list/at = list()
	for(var/mob/m in L) at[m.loc] = 1
	var/s = ""
	for(var/y in 1 to 13)
		for(var/x in 1 to 13)
			s += at[locate(x,y,1)] ? "1" : "0"
		s += "/"
	return s
world/New()
	..()
	for(var/turf/T in block(locate(1,1,1), locate(13,13,1)))
		var/mob/n/m = new(T)
		M += m
		doors[T] = new /obj(T)
	var/mob/n/A = new
	for(var/i in 1 to 400)
		var/dens = 5 + R(45)
		var/dd = R(25)
		var/n = L0[1 + R(L0.len)]
		var/o = ""
		for(var/y in 1 to 13)
			for(var/x in 1 to 13)
				var/turf/T = locate(x,y,1)
				var/w = R(100)
				var/obj/D = doors[T]
				T.opacity = w < dens
				D.opacity = w >= 100 - dd
				o += T.opacity ? "1" : D.opacity ? "2" : "0"
			o += "/"
		A.loc = locate(1+R(13), 1+R(13), 1)
		world.log << "[i] [A.x],[A.y] op: [o]"
		world.log << "[i]: [n] [Map(view(n,A))]"
	del(world)
