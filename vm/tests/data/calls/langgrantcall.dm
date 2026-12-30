// Verbs an instance was given, found by name: call(), hascall() and what callee says of a renamed one.
var/tests = 0
/proc/out(what, text)
	tests++
	world.log << "[what]: [text]"

/obj/v1/verb/one()
	set name = "First"
	return "one [callee.name] [callee.desc]"
/obj/v1/verb/two()
	return "two [callee.name]"
/obj/v1/proc/three()
	set name = "Third"
	set desc = "third desc"
	return "three [callee.name]|[callee.desc]|[callee.category]"
/obj/v2/verb/two()
	return "v2 two src=[src.type] [callee.name]"
/obj/v2/verb/six()
	set name = "Sixth"
	return "six src=[src.type]"
/obj/v2/proc/seven(a, b = 4)
	return "seven src=[src.type] [a] [b]"
/obj/v2/sub/six()
	return "sub six"
/obj/v2/sub/seven()
	return "sub seven > [..()]"

/proc/try_call(what, O, N)
	try
		out(what, call(O, N)())
	catch(var/exception/e)
		out(what, "EX [e.name]")

/proc/try_has(what, O, N)
	try
		out(what, hascall(O, N))
	catch(var/exception/e)
		out(what, "EX [e.name]")

/world/New()
	var/N1 = "First"
	var/N2 = "two"
	var/N3 = "Fresh"
	var/D = "desc of it"
	var/none
	var/p1 = /obj/v1/verb/one
	var/p3 = /obj/v1/proc/three
	var/obj/v1/A = new
	A.verbs.Cut()
	for(var/n in list("one", "First", "two", "three", "Third"))
		try_call("cut [n]", A, n)
		try_has("cut has [n]", A, n)
	var/obj/v1/B = new
	for(var/n in list("three", "Third"))
		try_call("ungranted [n]", B, n)
		try_has("ungranted has [n]", B, n)
	new p3(B, N1, D)
	new p3(B, N2)
	new p3(B, N3, D)
	for(var/n in list("one", "First", "two", "three", "Third", "Fresh", "fresh"))
		try_call("B [n]", B, n)
		try_has("B has [n]", B, n)
	for(var/v in B.verbs)
		try_call("B by [v:name]", B, v)
	var/obj/v2/sub/S = new
	S.verbs += p3
	S.verbs += /obj/v2/proc/seven
	S.verbs += p1
	for(var/n in list("one", "First", "three", "Third", "seven", "six", "Sixth", "two"))
		try_call("S [n]", S, n)
		try_has("S has [n]", S, n)
	for(var/v in S.verbs)
		try_call("S by [v:name]", S, v)
	var/obj/plain = new
	plain.verbs += /obj/v2/sub/six
	plain.verbs += /obj/v2/verb/two
	plain.verbs += /obj/v2/proc/seven
	for(var/n in list("six", "Sixth", "two", "seven"))
		try_call("plain [n]", plain, n)
		try_has("plain has [n]", plain, n)
	var/obj/v2/R = new
	var/p6 = /obj/v2/verb/six
	new p6(R, N3)
	for(var/v in R.verbs)
		try_call("R by [v] [v:name]", R, v)
	var/obj/v2/sub/Q = new
	new p6(Q, N3)
	for(var/v in Q.verbs)
		try_call("Q by [v] [v:name]", Q, v)
	try_call("Q name", Q, N3)
	var/obj/v1/L = new
	L.verbs.Cut()
	try
		new p3(N3, loc = L)
		out("loc named after", "[L.verbs.len]")
	catch(var/exception/e1)
		out("loc named after", "EX [e1.name] [L.verbs.len]")
	try
		new p3(foo = L, name = N3)
		out("other name", "[L.verbs.len]")
	catch(var/exception/e2)
		out("other name", "EX [e2.name] [L.verbs.len]")
	try
		new p3(name = N3, foo = L)
		out("name first", "[L.verbs.len]")
	catch(var/exception/e3)
		out("name first", "EX [e3.name] [L.verbs.len]")
	L.verbs.Cut()
	try
		new p3(L, name = N3)
		out("positional and named", "[L.verbs.len] [L.verbs[1]:name]")
	catch(var/exception/e4)
		out("positional and named", "EX [e4.name] [L.verbs.len]")
	var/made = new p3(none, N3, D)
	out("made", "[made] [made:name] [made:desc] [made:category] [isnull(made)] [istext(made)] [ispath(made)]")
	var/again = new p3(A, N3, D)
	out("again", "[again == made] [A.verbs.Find(made)] [json_encode(list(made))]")
	A.verbs -= made
	out("removed", "[A.verbs.len]")
	A.verbs += made
	out("added", "[A.verbs.len] [A.verbs[1]:name]")
	try
		var/twice = new made(A, N1)
		out("made of made", "[twice] [twice:name] [twice:desc] [A.verbs.len] [twice == p3]")
		var/back = new made(A)
		out("made of made plain", "[back] [back:name] [back:desc] [back == made]")
	catch(var/exception/e5)
		out("made of made", "EX [e5.name]")
	var/list/K = list()
	K[made] = 1
	K[p3] = 2
	out("keys", "[K.len] [K[made]] [K[p3]]")
	var/image/I = image(null)
	try
		new p3(I, N3)
		out("image", "ok")
	catch(var/exception/e6)
		out("image", "EX [e6.name]")
	try
		new p3(locate(1, 1, 1), N3)
		out("turf", "ok")
	catch(var/exception/e7)
		out("turf", "EX [e7.name]")
	var/turf/T = locate(1, 1, 1)
	try
		new p3(T.loc, N3)
		out("area", "[T.loc.verbs.len] [T.verbs.len]")
	catch(var/exception/e8)
		out("area", "EX [e8.name]")
	out("tests", tests)
	del(src)

/world
	maxx = 2
	maxy = 2
