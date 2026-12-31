// One call or one var-ref in the code, met by one thing after another: types that override, add and lose vars and procs,
// things deleted between two calls, null, lists and text, and arguments by name, missing, too many and changed.
/proc/say(t)
	world.log << t
/proc/id(x)
	return x
var/datum/a/held
var/list/plain = list(1, 2, 3)

/datum/a
	var/name = "a"
	var/num = 1
	var/list/items
	var/datum/a/next
	var/silent
/datum/a/New(n)
	if(n) name = n
/datum/a/Del()
	if(!silent) say("  Del [name]")
	..()
/datum/a/proc/who(x, y = 2)
	return "a:[name]([x],[y],[args.len])"
/datum/a/proc/same()
	return src
/datum/a/proc/fact(n)
	return n <= 1 ? 1 : n * fact(n - 1)
/datum/a/b
	var/extra = "e"
	num = 2
/datum/a/b/who(x, y)
	return "b:" + ..()
/datum/a/b/c
	var/more = "m"
	num = null
/datum/a/b/c/who(x, y, z)
	x = "[x]!"
	return "c:" + ..(y, x)
/datum/a/b/c/d
	name = "d"
/datum/a/b/c/d/who()
	args.len = 1
	args[1] = "set"
	return "d:" + ..()
/datum/a/e/who(x, y)
	y += 1
	args += "tail"
	return "e:" + ..(arglist(args))
/datum/z
	var/other = 0
	var/extra = "z"
	var/len = "own len"
	var/name = "z"
	var/x = "own x"
	var/loc = "own loc"
	var/type_name
/datum/z/proc/who(a)
	return "z([a])"
/datum/many
	var/v0 = 0
	var/v1 = 1
	var/v2 = 2
	var/v3 = 3
	var/v4 = 4
	var/v5 = 5
	var/v6 = 6
	var/v7 = 7
	var/v8 = 8
	var/v9 = 9
	var/v10 = 10
	var/v11 = 11
	var/v12 = 12
	var/v13 = 13
	var/v14 = 14
	var/v15 = 15
	var/v16 = 16
	var/v17 = 17
	var/v18 = 18
	var/v19 = 19
	var/v20 = 20
	var/v21 = 21
	var/v22 = 22
	var/v23 = 23
	var/v24 = 24
	var/v25 = 25
	var/v26 = 26
	var/v27 = 27
	var/v28 = 28
	var/v29 = 29
	var/v30 = 30
	var/v31 = 31
	var/v32 = 32
	var/v33 = 33
	var/v34 = 34
	var/v35 = 35
	var/v36 = 36
	var/v37 = 37
	var/v38 = 38
	var/v39 = 39
/obj/thing
	name = "thing"
	var/worth = 3
/obj/thing/special
	name = "special"
	worth = 4
	var/bonus = 5
/turf/one
	var/mark = 1
/turf/two
	var/pad = 0
	var/mark = 2
/mob/player
	var/score = 0

/proc/call_who(o)
	var/datum/a/A = o
	return A.who("p")
/proc/call_named(o)
	var/datum/a/A = o
	return A.who(y = "why", x = "ex")
/proc/call_none(o)
	var/datum/a/A = o
	return A.who()
/proc/call_many(o)
	var/datum/a/A = o
	return A.who(1, 2, 3, 4)
/proc/call_held()
	return held.who("g")
/proc/call_next(datum/a/A)
	return A.next.who("n")
/proc/read_extra(datum/a/b/B)
	return B.extra
/proc/read_name(datum/a/A)
	return A.name
/proc/read_len(list/L)
	return L.len
/proc/read_items_len(datum/a/A)
	return A.items.len
/proc/read_x(atom/A)
	return "[A.x],[A.y],[A.z]"
/proc/read_loc(atom/movable/A)
	return A.loc
/proc/read_type(datum/A)
	return A.type
/proc/read_mark(turf/one/T)
	return T.mark
/proc/write_num(datum/a/A, v)
	A.num = v
	return A.num
/proc/bump_num(datum/a/A)
	A.num++
	A.num += 2
	return A.num
/proc/held_name()
	return "[held.name] [held.num]"
/proc/plain_len()
	return plain.len

/proc/each(p, list/things)
	var/out = ""
	for(var/i in 1 to things.len)
		try
			var/r = call(p)(things[i])
			out += " [isnull(r) ? "null" : r]"
		catch(var/exception/e)
			out += " <[e.name]>"
	say("[p]:[out]")

/proc/named(a, b, c)
	return "([a],[b],[c],[args.len])"
/proc/changed(a, b)
	a = b
	b = null
	args[1] = "[args[1]]+"
	var/list/L = args
	return "[a] [isnull(b)] [L.len] [L[1]]"
/proc/swapped(a, b)
	if(!args.len) return "none"
	. = "[a]/[b]"
	if(a) . += " " + swapped(b, null)

var/depth = 0
/proc/down()
	depth++
	down()
/proc/down_through(datum/a/A)
	depth++
	A.next.name = "x"
	down_through(A)
/proc/limit()
	depth = 0
	try
		down()
	catch(var/exception/e)
		say("limit [depth] [copytext(e.name, 1, 36)]")
	depth = 0
	var/datum/a/A = new("rec")
	A.next = A
	try
		down_through(A)
	catch(var/exception/e2)
		say("limit [depth] [copytext(e2.name, 1, 36)]")
	A.next = null
	say(A.fact(10))

/proc/gone()
	var/datum/a/A = new("first")
	var/datum/a/B = new /datum/a/b("second")
	for(var/i in 1 to 4)
		var/datum/a/now = i % 2 ? A : B
		say("[i] [now ? now.who(i) : "gone"]")
		if(i == 1) del(B)
		if(i == 2) B = new /datum/a/b/c("third")
		if(i == 3) A = null
	held = new /datum/a/e("held")
	say(call_held())
	held = B
	say(call_held())
	del(held)
	say(isnull(B))
	held = null

/proc/temporaries()
	var/n = 0
	n += (new /datum/a("t1")).num
	say("after t1 [n]")
	var/datum/a/L = (new /datum/a/b("t2")).same()
	say("[L.name] kept")
	L = null
	say("t2 let go")
	say((new /datum/a/b("t3")).who("in"))
	var/datum/a/A = new("t4")
	A.next = new("t5")
	A.next.next = new("t6")
	A.next = A.next.next
	say("t5 gone")
	A = null

/proc/places()
	var/obj/thing/T = new(locate(2, 1, 1))
	var/obj/thing/S = new /obj/thing/special(T)
	var/datum/z/Z = new
	var/turf/W = locate(2, 1, 1)
	each(/proc/read_x, list(T, S, W, Z, W.loc, null, "text"))
	each(/proc/read_loc, list(T, S, W, Z, W.loc, null, plain))
	each(/proc/read_type, list(T, S, W, Z, W.loc, null, plain, held))
	T.loc = null
	each(/proc/read_x, list(T, S))
	each(/proc/read_loc, list(T, S))
	each(/proc/read_mark, list(W, new /turf/two(W), W, locate(1, 1, 1), new /turf/one(W), W))
	del(S)
	each(/proc/read_x, list(S, T))

/proc/defaults()
	var/datum/many/M = new
	var/datum/many/N = new
	var/sum = 0
	M.v3 = 100
	M.v19 = null
	M.v35 = "text"
	sum = M.v3 + M.v4 + M.v20 + N.v3 + N.v19 + N.v35
	say("[sum] [isnull(M.v19)] [M.v35] [M.v36] [M.v20]")
	for(var/n in M.vars)
		if(copytext(n, 1, 2) == "v" && n != "vars") M.vars[n] = 0
	say("[M.v0 + M.v3 + M.v17 + M.v39] [N.v0 + N.v3 + N.v17 + N.v39]")
	for(var/i in 0 to 39)
		if(N.vars["v[i]"] != i) say("wrong [i]")

/mob/player/verb/go()
	usr = src
	usr.name = "user"
	var/mob/player/P = usr
	P.score = 4
	say("[usr.name] [usr:score]")
	usr:score += 3
	usr:score++
	say("[P.score] [usr.type] [usr.loc]")
	usr = null
	try
		say(usr.name)
	catch(var/exception/e)
		say(e.name)

/proc/uncaught(datum/a/A)
	say("into")
	A.next.name = "x"
	say("never")
/proc/outer(datum/a/A)
	. = "kept"
	. = "[.] [A.next.who()]"

/world
	maxx = 2
	maxy = 1
	maxz = 1
	turf = /turf/one
/world/New()
	..()
	limit()
	var/datum/a/lone = new("lone")
	uncaught(lone)
	say(outer(lone))
	new /mob/player(locate(1, 1, 1)):go()
	lone = null
	gone()
	var/list/all = list(new /datum/a("1"), new /datum/a/b("2"), new /datum/a/b/c("3"), new /datum/a/b/c/d, new /datum/a/e("5"), new /datum/z, \
		null, plain, "text", 7, /datum/a, new /datum/a/b("8"))
	for(var/datum/a/A in all)
		A.silent = 1
		A.items = list(1, A.name)
	var/datum/a/first = all[1]
	first.next = all[3]
	for(var/round in 1 to 2)
		for(var/p in list(/proc/call_who, /proc/call_named, /proc/call_none, /proc/call_many, /proc/call_next, /proc/read_extra, /proc/read_name, \
			/proc/read_len, /proc/read_items_len, /proc/write_num, /proc/bump_num))
			each(p, all)
	say("[named(c = 3)] [named(b = 1, a = 2)] [named(1, 2, 3, 4)] [named(1, c = 5)] [named()] [named(arglist(list(c = "x", a = "y")))]")
	say("[changed(1, 2)] | [changed(1)] | [changed("a", "b")]")
	say("[swapped()] | [swapped(1)] | [swapped(1, 2)]")
	each(/proc/call_held, list(1))
	each(/proc/held_name, list(1))
	held = all[2]
	each(/proc/call_held, list(1, 2))
	say("[held_name()] [plain_len()]")
	plain += 4
	say("[plain_len()] [world.timeofday > 0] [world.time] [isnum(world.tick_usage)]")
	held = null
	temporaries()
	places()
	defaults()
	for(var/datum/a/A in all)
		A.silent = 0
	first = null
	for(var/what in list("letting go"))
		say(what)
	all = null
	say("done")
	del(world)
