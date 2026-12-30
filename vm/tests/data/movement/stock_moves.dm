#define TRY(e) if(1) { try { L("[#e] = [S(e)]") } catch(var/exception/xx) { L("[#e] ! [xx.name]") } }
#define DO(e) if(1) { try { e; L("[#e] ok") } catch(var/exception/xx) { L("[#e] ! [xx.name]") } }
/proc/L(t)
	world.log << t
/proc/S(v)
	if(isnull(v)) return "null"
	if(istext(v)) return "'[v]'"
	if(istype(v,/matrix))
		var/matrix/M = v
		return "M([M.a],[M.b],[M.c],[M.d],[M.e],[M.f])"
	if(islist(v))
		var/list/l = v
		. = "list("
		for(var/i = 1 to l.len) . += (i>1?",":"") + S(l[i])
		return . + ")"
	return "[v]"
var/zero = 0
/world
	maxx = 8
	maxy = 8
#ifdef PIXEL
	movement_mode = PIXEL_MOVEMENT_MODE
#endif
#ifdef TILE
	movement_mode = TILE_MOVEMENT_MODE
#endif
var/R = 7
var/ev = ""
/proc/rnd(a,b)
	R = (R * 137 + 59) % 7919
	return a + R % (b - a + 1)
/proc/pk(list/l)
	return l[rnd(1,l.len)]
/proc/N(atom/a)
	return isnull(a) ? "null" : isturf(a) ? "t[a.x][a.y]" : a.name
/area
	Enter(m)
		ev += " a[name].E"
		return 1
	Exit(m)
		ev += " a[name].X"
		return 1
	Entered(m)
		ev += " a[name].+"
	Exited(m)
		ev += " a[name].-"
/area/b
	name = "B"
/area/n
	name = "N"
	Enter(m)
		ev += " aN.no"
		return 0
/turf
	var/no = 0
	Enter(m)
		. = no ? 0 : ..()
		ev += " [N(src)].E[.]"
	Exit(m)
		. = ..()
		ev += " [N(src)].X[.]"
	Entered(m)
		ev += " [N(src)].+"
	Exited(m)
		ev += " [N(src)].-"
/obj/o
	var/no = 0
	var/un = 0
	Cross(m)
		. = no ? 0 : ..()
		ev += " [name].C[.]"
	Uncross(m)
		. = !un
		ev += " [name].U[.]"
	Crossed(m)
		ev += " [name].C+"
	Uncrossed(m)
		ev += " [name].U+"
/mob/o
	Cross(m)
		. = ..()
		ev += " [name].C[.]"
	Crossed(m)
		ev += " [name].C+"
	Uncrossed(m)
		ev += " [name].U+"
/mob/m
	Bump(a)
		ev += " BUMP:[N(a)]"
		..()
/proc/st(atom/movable/a)
	return "[isnull(a.loc) ? "null" : "[a.x],[a.y]"] s[a.step_x],[a.step_y] d[a.dir]"
/proc/box(atom/movable/a, wide)
	a.bound_x = pk(wide ? list(0,0,0,-8,8,16) : list(0,0,0,0,8,4))
	a.bound_y = pk(wide ? list(0,0,0,-8,8,16) : list(0,0,0,0,8,4))
	a.bound_width = pk(wide ? list(32,32,64,48,16,96,20) : list(32,32,32,16,20,8))
	a.bound_height = pk(wide ? list(32,32,64,48,16,96,20) : list(32,32,32,16,20,8))
	a.step_x = pk(list(0,0,0,8,-8,16,5))
	a.step_y = pk(list(0,0,0,8,-8,16,5))
	a.density = rnd(0,2) > 0
/world/New()
	new /area/b(locate(1,1,1))
	var/area/B = locate(/area/b)
	var/area/Z = new /area/n
	for(var/round in 1 to 14)
		for(var/turf/t in world)
			t.density = rnd(1,9) == 1
			t.no = rnd(1,25) == 1
			(rnd(1,3) == 1 ? B : rnd(1,20) == 1 ? Z : locate(/area)):contents += t
		for(var/atom/movable/x in world) del(x)
		var/mob/m/M = new(locate(rnd(2,7),rnd(2,7),1))
		M.name = "M"
		box(M, round % 3 == 0)
		M.step_size = pk(list(32,32,8,4,64,12))
		var/list/os = list()
		for(var/i in 1 to 9)
			var/atom/movable/o
			var/T = locate(rnd(1,8),rnd(1,8),1)
			if(rnd(1,3) == 1) o = new /mob/o(T)
			else
				o = new /obj/o(T)
				o:no = rnd(1,8) == 1
				o:un = rnd(1,12) == 1
			o.name = "[ismob(o) ? "m" : "o"][i]"
			if(rnd(1,2) == 1) box(o, rnd(1,3) == 1)
			else o.density = rnd(0,1)
			os += o
		var/s = "[round] M [st(M)] b[M.bound_x],[M.bound_y] [M.bound_width]x[M.bound_height] ss[M.step_size] dn[M.density]"
		for(var/atom/movable/o in os) s += "; [o.name] [st(o)] b[o.bound_x],[o.bound_y] [o.bound_width]x[o.bound_height] dn[o.density]"
		s += "; N:"
		for(var/turf/t in Z) s += " [t.x][t.y]"
		s += "; B:"
		for(var/turf/t in B) s += " [t.x][t.y]"
		L(s)
		for(var/k in 1 to 14)
			ev = ""
			var/r
			var/what = rnd(1,10)
			if(what <= 5)
				var/d = pk(list(1,2,4,8,5,6,9,10))
				r = step(M, d)
				what = "step [d]"
			else if(what <= 7)
				var/turf/t = locate(M.x + rnd(-1,1), M.y + rnd(-1,1), 1)
				var/sx = pk(list(0,8,-8,3,20)), sy = pk(list(0,8,-8,3,20))
				r = M.Move(t, 0, sx, sy)
				what = "Move [N(t)] [sx] [sy]"
			else if(what == 8)
				var/turf/t = locate(rnd(1,8),rnd(1,8),1)
				r = M.Move(t)
				what = "Move [N(t)]"
			else if(what == 9)
				M.step_size = pk(list(32,32,8,40,4,64,12))
				r = step(M, pk(list(1,2,4,8)), 0)
				what = "ss [M.step_size]"
			else
				M.loc = locate(rnd(1,8),rnd(1,8),1)
				M.step_x = pk(list(0,0,4)); M.step_y = 0
				what = "loc"
			L("  [what] = [r] [st(M)] |[ev]")
	del(src)
