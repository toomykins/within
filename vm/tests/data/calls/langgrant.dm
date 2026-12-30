// `verbs` as DM code sees it: its order, and verbs made with `new`.
var/tests = 0
/proc/out(what, text)
	tests++
	world.log << "[what]: [text]"

/obj/v1/verb/one()
	return "one"
/obj/v1/verb/two()
	return "two"
/obj/v1/proc/three()
	set name = "Third"
	set desc = "third desc"
	set category = "Cat"
	return "three [src] usr=[isnull(usr)] arg=[args.len ? args[1] : "-"]"
/obj/v1/proc/four()
	return "four"
/obj/v1/sub/verb/five()
	return "five"
/obj/v1/sub/two()
	return "sub two"
/mob/verb/mv()
	return "mv"
/datum/d/proc/dp()
	return "dp"
/proc/free_proc()
	return "free"

/proc/show(what, atom/A)
	var/list/L = list()
	for(var/v in A.verbs)
		L += "[v]"
	out(what, "[A.verbs.len] " + L.Join(" "))

/proc/names(what, atom/A)
	var/list/L = list()
	for(var/v in A.verbs)
		L += "[v:name]|[v:desc]|[v:category]"
	out(what, L.Join(" "))

/proc/make(P, list/A)
	switch(A.len)
		if(0)
			return new P
		if(1)
			return new P(A[1])
		if(2)
			return new P(A[1], A[2])
		if(3)
			return new P(A[1], A[2], A[3])
	return new P(A[1], A[2], A[3], A[4], A[5])

/proc/attempt(what, P, list/A)
	try
		var/x = make(P, A)
		out(what, "ok null=[isnull(x)] text=[x] path=[ispath(x)] eq=[x == P]")
		return x
	catch(var/exception/e)
		out(what, "EX [e.name]")

/world/New()
	var/obj/v1/A = new
	show("fresh", A)
	var/obj/v1/sub/S = new
	show("fresh sub", S)
	var/p3 = /obj/v1/proc/three
	var/p4 = /obj/v1/proc/four
	A.verbs += p4
	show("four", A)
	A.verbs += p3
	show("three", A)
	A.verbs += p4
	show("four again", A)
	A.verbs -= /obj/v1/verb/one
	show("less one", A)
	A.verbs += /obj/v1/verb/one
	show("one back", A)
	A.verbs |= list(/mob/verb/mv, /obj/v1/verb/one, /obj/v1/sub/verb/five)
	show("or", A)
	A.verbs.Cut()
	A.verbs += list(/obj/v1/verb/one, /obj/v1/verb/two, p3)
	show("list", A)
	A.verbs.Cut()
	A.verbs.Add(p3, p4, /obj/v1/verb/one)
	show("Add", A)
	A.verbs.Cut(1, 2)
	show("Cut 1 2", A)
	A.verbs ^= list(p4, p3)
	show("xor", A)
	A.verbs &= list(p3)
	show("and", A)
	S.verbs -= /obj/v1/verb/two
	show("sub less two", S)

	var/obj/v1/B = new
	var/N = "Nice"
	var/D = "words"
	attempt("new", p3, list(B, N, D))
	show("after new", B)
	names("names", B)
	attempt("new same", p3, list(B, N, D))
	show("after same", B)
	attempt("new other desc", p3, list(B, N, "other"))
	names("after other desc", B)
	attempt("new name only", p3, list(B, "Only"))
	names("after name only", B)
	attempt("new desc only", p3, list(B, null, "just desc"))
	names("after desc only", B)
	attempt("new plain", p3, list(B))
	names("after plain", B)
	attempt("new own name", p3, list(B, "Third", "third desc"))
	names("after own name", B)
	attempt("new number", p3, list(B, 5))
	names("after number", B)
	attempt("new empty", p3, list(B, "", ""))
	names("after empty", B)
	out("find", "[B.verbs.Find(p3)] [p3 in B.verbs]")
	B.verbs -= p3
	names("less path", B)
	var/first = B.verbs[1]
	out("first", "[first] eq=[first == p3] is=[ispath(first)] is2=[ispath(first, /obj/v1/proc)] [first == text2path("[first]")]")
	try
		out("call first", call(B, first)("x"))
	catch(var/exception/e1)
		out("call first", "EX [e1.name]")
	try
		out("call name", call(B, N)("x"))
	catch(var/exception/e2)
		out("call name", "EX [e2.name]")
	out("hascall", "[hascall(B, N)] [hascall(B, "three")]")
	var/obj/v1/C = new
	C.verbs += B.verbs
	names("copied", C)
	C.verbs -= first
	names("copy less first", C)
	attempt("new in C", p3, list(C, N, D))
	names("C", C)

	var/obj/v1/F = new
	F.verbs.Cut()
	attempt("F", p3, list(F, N, D))
	F.verbs += p3
	names("F both", F)
	out("F at", "[F.verbs[1] == F.verbs[2]] [F.verbs[1] == p3] [F.verbs[2] == p3] [F.verbs.Find(F.verbs[2])] [F.verbs.Find(p3)]")
	F.verbs -= p3
	names("F less path", F)
	F.verbs -= p3
	names("F less path again", F)
	F.verbs |= p3
	names("F or path", F)
	attempt("F two", p4, list(F, N))
	names("F two", F)
	F.verbs -= F.verbs[1]
	names("F less first", F)
	try
		out("F call", call(F, "Nice")("x"))
	catch(var/exception/e8)
		out("F call", "EX [e8.name]")
	attempt("no args", p3, list())
	attempt("null target", p3, list(null, N))
	attempt("text target", p3, list("text", N))
	attempt("number target", p3, list(3, N))
	attempt("datum target", p3, list(new /datum/d, N))
	attempt("list target", p3, list(list(), N))
	attempt("type target", p3, list(/obj/v1, N))
	attempt("world target", p3, list(world, N))
	attempt("verb path", /obj/v1/verb/one, list(C, "Uno"))
	attempt("mob verb", /mob/verb/mv, list(C))
	attempt("datum proc", /datum/d/proc/dp, list(C, "Dee"))
	attempt("free", /proc/free_proc, list(C, "Free"))
	try
		new p3(name = N, loc = C)
		names("named", C)
	catch(var/exception/e6)
		out("named", "EX [e6.name]")
	try
		new p3(arglist(list(C, "Listed", "l")))
		names("arglist", C)
	catch(var/exception/e7)
		out("arglist", "EX [e7.name]")
	names("C end", C)
	attempt("more", p3, list(C, "More", "m", "Category", 5))
	names("C more", C)
	try
		var/obj/v1/E = new
		var/x = new /obj/v1/proc/four(E, N)
		out("literal", "[x] [E.verbs.len]")
	catch(var/exception/e4)
		out("literal", "EX [e4.name]")
	try
		A.verbs = list(p4)
		show("assign", A)
	catch(var/exception/e5)
		out("assign", "EX [e5.name]")
	out("tests", tests)
	del(src)
