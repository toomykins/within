// view() and its kin from inside things and from things that hold others, in list and in loop form.
world
	maxx=9
	maxy=9
	area=/area/a
area/a
	luminosity = 1
/obj/o
/obj/box
/mob/n
/mob/big
proc/N(list/L)
	if(!L) return "null"
	var/s = ""
	var/t = 0
	for(var/i in 1 to L.len)
		var/atom/A = L[i]
		if(isturf(A)) { t++; if(t == 1) s += " T" }
		else if(isarea(A)) s += " area"
		else s += " [A.tag]"
	return "[t]:[s]"
proc/All(t, atom/c)
	world.log << "[t] view: [N(view(1,c))]"
	world.log << "[t] oview: [N(oview(1,c))]"
	world.log << "[t] range: [N(range(1,c))]"
	world.log << "[t] orange: [N(orange(1,c))]"
	world.log << "[t] viewers: [N(viewers(1,c))]"
	world.log << "[t] oviewers: [N(oviewers(1,c))]"
	world.log << "[t] hearers: [N(hearers(1,c))]"
	world.log << "[t] ohearers: [N(ohearers(1,c))]"
	var/list/L
	L = list(); for(var/x in view(1,c)) L += x
	world.log << "[t] for x view: [N(L)]"
	L = list(); for(var/atom/x in view(1,c)) L += x
	world.log << "[t] for atom view: [N(L)]"
	L = list(); for(var/atom/movable/x in view(1,c)) L += x
	world.log << "[t] for movable view: [N(L)]"
	L = list(); for(var/obj/x in view(1,c)) L += x
	world.log << "[t] for obj view: [N(L)]"
	L = list(); for(var/obj/box/x in view(1,c)) L += x
	world.log << "[t] for box view: [N(L)]"
	L = list(); for(var/mob/x in view(1,c)) L += x
	world.log << "[t] for mob view: [N(L)]"
	L = list(); for(var/obj/x in oview(1,c)) L += x
	world.log << "[t] for obj oview: [N(L)]"
	L = list(); for(var/obj/x in range(1,c)) L += x
	world.log << "[t] for obj range: [N(L)]"
	L = list(); for(var/obj/x in orange(1,c)) L += x
	world.log << "[t] for obj orange: [N(L)]"
	L = list(); for(var/mob/x in range(1,c)) L += x
	world.log << "[t] for mob range: [N(L)]"
	L = list(); for(var/turf/x in view(1,c)) L += x
	world.log << "[t] for turf view: [N(L)]"
	L = list(); for(var/area/x in view(1,c)) L += x
	world.log << "[t] for area view: [N(L)]"
	L = list(); for(var/mob/x in viewers(1,c)) L += x
	world.log << "[t] for mob viewers: [N(L)]"
	L = list(); for(var/mob/x in hearers(1,c)) L += x
	world.log << "[t] for mob hearers: [N(L)]"
	L = list(); for(var/mob/x in ohearers(1,c)) L += x
	world.log << "[t] for mob ohearers: [N(L)]"
proc/Mk(p, l, t)
	var/atom/movable/a = new p(l)
	a.tag = t
	return a
world/New()
	..()
	var/turf/C = locate(5,5,1)
	Mk(/obj/o, C, "o1")
	Mk(/mob/n, C, "m1")
	var/obj/box/B = Mk(/obj/box, C, "box")
	Mk(/obj/o, C, "o2")
	Mk(/mob/n, C, "m2")
	Mk(/obj/o, B, "bo1")
	var/mob/A = Mk(/mob/n, B, "A")
	Mk(/obj/o, B, "bo2")
	Mk(/mob/n, B, "bm")
	Mk(/obj/o, A, "ao1")
	Mk(/mob/n, A, "am")
	Mk(/obj/o, A, "ao2")
	var/mob/N1 = Mk(/mob/n, locate(6,5,1), "near")
	All("A in box", A)
	All("box", B)
	All("bo1 in box", locate("bo1"))
	All("ao1 in A in box", locate("ao1"))
	All("m2", locate("m2"))
	All("o2", locate("o2"))
	All("m1", locate("m1"))
	for(var/s in list(BLIND, SEE_SELF, SEE_MOBS, SEE_OBJS, SEE_TURFS, SEE_SELF|BLIND))
		A.sight = s
		All("A in box s[s]", A)
		All("box, A s[s]", B)
	A.sight = 0
	for(var/s in list(SEE_MOBS, SEE_OBJS))
		N1.sight = s
		All("A in box near s[s]", A)
		All("bo1 in box near s[s]", locate("bo1"))
	N1.sight = 0
	A.invisibility = 50
	All("A in box inv", A)
	All("box A inv", B)
	A.invisibility = 0
	B.invisibility = 50
	All("A in box, box inv", A)
	All("box inv", B)
	B.invisibility = 0
	for(var/v in list(50,101))
		var/obj/a1 = locate("ao1")
		a1.invisibility = v
		A.loc = C
		All("A on tile, ao1 inv[v]", A)
		A.sight = SEE_SELF
		All("A on tile self, ao1 inv[v]", A)
		A.sight = 0
		a1.invisibility = 0
	A.loc = C
	for(var/s in list(SEE_SELF|BLIND, BLIND, SEE_MOBS|BLIND, SEE_SELF))
		A.sight = s
		A.invisibility = 20
		All("A on tile s[s]", A)
		All("tile A s[s]", C)
	A.sight = 0
	A.invisibility = 0
	var/mob/two = locate("m2")
	All("order m2", two)
	All("order box", B)
	All("order o2", locate("o2"))
	two.loc = locate(5,4,1)
	two.loc = C
	All("order m2 moved", two)
	var/obj/oo = locate("o1")
	oo.loc = locate(5,4,1)
	oo.loc = C
	All("order o1 moved", oo)
	A.loc = null
	All("null A", A)
	A.sight = BLIND
	All("null A blind", A)
	A.sight = SEE_SELF
	All("null A self", A)
	A.sight = 0
	A.invisibility = 50
	All("null A inv", A)
	A.invisibility = 0
	var/mob/big/G = Mk(/mob/big, C, "big")
	A.loc = G
	All("A in big", A)
	G.loc = null
	All("A in null big", A)
	del(world)
