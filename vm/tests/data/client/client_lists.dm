

world
	maxx = 2
	maxy = 2
	maxz = 1
	mob = /mob/p
/mob/p
/obj/scr
	New(loc, n)
		name = n
/world/New()
	..()

/proc/show(v)
	if(isnull(v)) return "null"
	if(istype(v, /image)) return "image [v:tag]"
	if(ismob(v)) return "a mob"
	if(isturf(v)) return "a turf"
	if(islist(v)) return "a list"
	return "[v]"
/proc/text_of(list/l)
	. = "[l.len]:"
	for(var/i in 1 to l.len)
		. += " [show(l[i])]"

/client/proc/screens(what, v)
	try
		screen = v
		world.log << "screen = [what]: [text_of(screen)]"
	catch(var/exception/e)
		world.log << "screen = [what]: ERROR [e.name], [text_of(screen)]"
/client/proc/pictures(what, v)
	try
		images = v
		world.log << "images = [what]: [text_of(images)]"
	catch(var/exception/e)
		world.log << "images = [what]: ERROR [e.name], [text_of(images)]"

/client/New()
	. = ..()
	var/obj/scr/A = new(null, "A")
	var/obj/scr/B = new(null, "B")
	var/obj/scr/C = new(null, "C")
	var/image/I = image(null)
	I.tag = "I"
	var/image/J = image(null)
	J.tag = "J"
	var/turf/T = locate(1, 1, 1)
	screens("A, B", list(A, B))
	screens("A, A", list(A, A))
	screens("A, B, A, C, B, C", list(A, B, A, C, B, C))
	screens("C, A, A, B, C", list(C, A, A, B, C))
	screens("nothing", list())
	screens("null", null)
	screens("A", A)
	screens("null, A, null, A", list(null, A, null, A))
	screens("1, A, 1, 2, A", list(1, A, 1, 2, A))
	screens("text, A, text", list("text", A, "text"))
	screens("mob, A, mob", list(mob, A, mob))
	screens("turf, A, turf", list(T, A, T))
	screens("a list twice", list(list(A), list(B)))
	screens("image twice", list(I, I, A))
	screens("types", list(/obj, A, /obj))
	screens("a pair", list(A = 5, B, A = 6))
	screens("A, B, 1, C", list(A, B, 1, C))
	screens("A, B, null", list(A, B, null))
	screens("text", "text")
	screens("5", 5)
	screens("a turf", T)
	screens("an image", I)
	screens("an area", list(A, T.loc))
	screens("a datum", list(A, new /datum))
	screens("A, B, A", list(A, B, A))
	var/list/s = screen
	screens("itself", screen)
	screens("a sum", screen + screen)
	screen += list(A, C, C)
	world.log << "+=: [text_of(screen)] [s == screen] [text_of(s)]"
	screen |= list(B, C, C)
	world.log << "|=: [text_of(screen)]"
	screen.Add(A, B, list(C, C))
	world.log << "Add: [text_of(screen)]"
	screen.Insert(1, B)
	world.log << "Insert: [text_of(screen)]"
	screen -= A
	world.log << "-=: [text_of(screen)]"
	screen = null
	world.log << "after null: [text_of(screen)] [text_of(s)]"
	pictures("I, J", list(I, J))
	pictures("I, I", list(I, I))
	pictures("J, I, J, I, I", list(J, I, J, I, I))
	pictures("I, null, I, null", list(I, null, I, null))
	pictures("A, I, A", list(A, I, A))
	pictures("1, I, 1", list(1, I, 1))
	pictures("I", I)
	pictures("I, J, 1, A", list(I, J, 1, A))
	pictures("mutable", list(I, new /mutable_appearance(I)))
	pictures("many", make_many(40))
	images = list()
	deletes("in New()")
	spawn(1)
		deletes("later")
		world.log << "end"

/client/proc/deletes(when)
	world.log << "deleted things, [when]"
	var/obj/scr/A = new(null, "A")
	var/obj/scr/B = new(null, "B")
	var/obj/scr/C = new(null, "C")
	var/image/I = image(null)
	I.tag = "I"
	var/image/J = image(null)
	J.tag = "J"
	screen = list(A, B)
	images = list(I, J)
	var/list/s = screen
	var/list/copy = screen.Copy()
	var/list/pics = images.Copy()
	del A
	del I
	world.log << "after del: [text_of(screen)] [text_of(s)] copy [text_of(copy)], [text_of(images)] copy [text_of(pics)]"
	screens("a sum", screen + C)
	pictures("a copy", images.Copy())
	screens("the old copy", copy)
	pictures("the old copy", pics)
	screen = list(B, C)
	screen += B
	var/mob/p/M = new
	var/obj/scr/D = new(M, "D")
	screen += D
	screen += M
	world.log << "with a mob: [text_of(screen)]"
	del M
	world.log << "without it: [text_of(screen)]"
	for(var/obj/O in screen)
		del O
	world.log << "after a loop: [text_of(screen)]"
/proc/make_many(n)
	. = list()
	for(var/k in 1 to n)
		var/image/P = image(null)
		P.tag = "[k]"
		. += P
		. += .[1 + (k * 7) % length(.)]
