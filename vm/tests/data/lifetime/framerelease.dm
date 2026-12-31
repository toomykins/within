// The order in which the last references of a proc go: its arguments, its locals, what its operands left behind, the
// receiver and the return value.
/proc/say(t)
	world.log << t

/datum/n
	var/name
	var/datum/n/kid
/datum/n/New(n, k)
	name = n
	kid = k
/datum/n/Del()
	say("  Del [name] [refcount(src)]")
	..()
/datum/n/proc/none()
	return "none"
/datum/n/proc/one(a)
	return "one"
/datum/n/proc/self()
	return src
/datum/n/proc/five(a, b, c, d, e)
	return c
/datum/n/proc/more(a)
	return length(args)
/datum/n/proc/over(a, b)
	return "over"
/datum/n/sub/over(a, b)
	. = ..()
	say("  after the parent's")
/datum/n/sub/two/over(a, b)
	. = ..(b, a)
	say("  after the other")
/datum/n/proc/detached(a, b)
	set waitfor = 0
	return a
// tells on its way out how many hold the others
/datum/watch
	var/list/eyes
	var/name
/datum/watch/New(n, list/e)
	name = n
	eyes = e
/datum/watch/Del()
	var/t = ""
	for(var/datum/n/x in eyes)
		t += " [x.name]:[refcount(x)]"
	say("  Del [name] sees[t]")
	..()

/proc/zero()
	return 0
/proc/first(a)
	return a
/proc/five(a, b, c, d, e)
	return "five"
/proc/locals5(tag)
	var/a = new /datum/n("[tag] a")
	var/b = new /datum/n("[tag] b")
	var/c = new /datum/n("[tag] c", new /datum/n("[tag] c's kid"))
	var/d = new /datum/n("[tag] d")
	var/e = new /datum/n("[tag] e")
	return "locals5"
/proc/both(a, b)
	var/x = new /datum/n("local x")
	var/y = b
	a = new /datum/n("instead of a")
	say("  a replaced")
	return y
/proc/same(a, b, c)
	return "same"
/proc/field(datum/n/a)
	a.kid = new /datum/n("new kid")
	return a.kid.name
/proc/chain(datum/n/a)
	return a.kid.kid.name
/proc/dot(a)
	. = a
	a = null
/proc/register(a, b)
	var/l = new /datum/n("local")
	var/datum/n/c = new /datum/n("in the register")
	var/t = c.name
	c = null
	return t
/datum/n/proc/register(a)
	var/l = new /datum/n("local")
	var/datum/n/c = new /datum/n("in the register")
	. = c.name
	c = null
/proc/swap_kids(datum/n/a, datum/n/b)
	var/datum/n/t = a.kid
	a.kid = b.kid
	b.kid = t
	return "[a.kid.name] [b.kid.name]"

/proc/many(a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16, a17, a18, a19, a20, a21, a22, a23, a24, a25, a26, a27, a28, a29, a30, a31, a32, a33, a34, a35, a36, a37, a38, a39, a40)
	return "many"
/proc/manylocals(p)
	var/v1 = new /datum/n("v1")
	var/v2 = new /datum/n("v2")
	var/v3 = new /datum/n("v3")
	var/v4 = new /datum/n("v4")
	var/v5 = new /datum/n("v5")
	var/v6 = new /datum/n("v6")
	var/v7 = new /datum/n("v7")
	var/v8 = new /datum/n("v8")
	var/v9 = new /datum/n("v9")
	var/v10 = new /datum/n("v10")
	var/v11 = new /datum/n("v11")
	var/v12 = new /datum/n("v12")
	var/v13 = new /datum/n("v13")
	var/v14 = new /datum/n("v14")
	var/v15 = new /datum/n("v15")
	var/v16 = new /datum/n("v16")
	var/v17 = new /datum/n("v17")
	var/v18 = new /datum/n("v18")
	var/v19 = new /datum/n("v19")
	var/v20 = new /datum/n("v20")
	var/v21 = new /datum/n("v21")
	var/v22 = new /datum/n("v22")
	var/v23 = new /datum/n("v23")
	var/v24 = new /datum/n("v24")
	var/v25 = new /datum/n("v25")
	var/v26 = new /datum/n("v26")
	var/v27 = new /datum/n("v27")
	var/v28 = new /datum/n("v28")
	var/v29 = new /datum/n("v29")
	var/v30 = new /datum/n("v30")
	var/v31 = new /datum/n("v31")
	var/v32 = new /datum/n("v32")
	var/v33 = new /datum/n("v33")
	var/v34 = new /datum/n("v34")
	var/v35 = new /datum/n("v35")
	var/v36 = new /datum/n("v36")
	var/v37 = new /datum/n("v37")
	var/v38 = new /datum/n("v38")
	var/v39 = new /datum/n("v39")
	var/v40 = new /datum/n("v40")
	return "manylocals"
/proc/mixed(a1, a2, a3, a4, a5, a6, a7, a8, a9, a10, a11, a12, a13, a14, a15, a16, a17, a18, a19, a20)
	var/v1 = 1
	var/v2 = 2
	var/v3 = new /datum/n("v3")
	var/v4 = 4
	var/v5 = 5
	var/v6 = new /datum/n("v6")
	var/v7 = 7
	var/v8 = 8
	var/v9 = new /datum/n("v9")
	var/v10 = 10
	var/v11 = 11
	var/v12 = new /datum/n("v12")
	var/v13 = 13
	var/v14 = 14
	var/v15 = new /datum/n("v15")
	var/v16 = 16
	var/v17 = 17
	var/v18 = new /datum/n("v18")
	var/v19 = 19
	var/v20 = 20
	return "mixed"

/proc/part(t)
	say("[t]")

/world/New()
	..()
	part("no arguments")
	say(" = [zero()]")
	part("more arguments than there are parameters")
	say(" = [zero(new /datum/n("x1"), new /datum/n("x2"), new /datum/n("x3"))]")
	part("one, returned")
	var/datum/n/r = first(new /datum/n("one"))
	say(" = [r.name] [refcount(r)]")
	r = null
	part("one, dropped")
	first(new /datum/n("dropped"))
	part("five")
	say(" = [five(new /datum/n("a"), new /datum/n("b"), new /datum/n("c"), new /datum/n("d"), new /datum/n("e"))]")
	part("five with others between")
	say(" = [five(1, new /datum/n("b"), "c", new /datum/n("d"), null)]")
	part("one object as three")
	say(" = [same(new /datum/n("p"), new /datum/n("q"), new /datum/n("p2"))]")
	var/datum/n/held = new /datum/n("held")
	part("held elsewhere")
	say(" = [same(held, held, held)]")
	say(" [refcount(held)]")
	part("locals")
	say(" = [locals5("L")]")
	part("both")
	say(" = [length(both(new /datum/n("a"), new /datum/n("b")))]")
	part("forty")
	say(" = [many(new /datum/n("m1"), new /datum/n("m2"), new /datum/n("m3"), new /datum/n("m4"), new /datum/n("m5"), new /datum/n("m6"), new /datum/n("m7"), new /datum/n("m8"), new /datum/n("m9"), new /datum/n("m10"), new /datum/n("m11"), new /datum/n("m12"), new /datum/n("m13"), new /datum/n("m14"), new /datum/n("m15"), new /datum/n("m16"), new /datum/n("m17"), new /datum/n("m18"), new /datum/n("m19"), new /datum/n("m20"), new /datum/n("m21"), new /datum/n("m22"), new /datum/n("m23"), new /datum/n("m24"), new /datum/n("m25"), new /datum/n("m26"), new /datum/n("m27"), new /datum/n("m28"), new /datum/n("m29"), new /datum/n("m30"), new /datum/n("m31"), new /datum/n("m32"), new /datum/n("m33"), new /datum/n("m34"), new /datum/n("m35"), new /datum/n("m36"), new /datum/n("m37"), new /datum/n("m38"), new /datum/n("m39"), new /datum/n("m40"))]")
	part("forty locals")
	say(" = [manylocals(new /datum/n("the argument"))]")
	part("mixed")
	say(" = [mixed(new /datum/n("a1"), 2, 3, 4, new /datum/n("a5"), 6, 7, 8, new /datum/n("a9"), 10, 11, 12, new /datum/n("a13"), 14, 15, 16, new /datum/n("a17"), 18, 19, 20)]")
	part("receiver")
	say(" = [(new /datum/n("recv")).none()]")
	part("receiver and one")
	say(" = [(new /datum/n("recv")).one(new /datum/n("arg"))]")
	part("receiver and five")
	say(" = [(new /datum/n("recv")).more(new /datum/n("a1"), new /datum/n("a2"), new /datum/n("a3"), new /datum/n("a4"), new /datum/n("a5"))]")
	part("receiver and nine")
	say(" = [(new /datum/n("recv")).more(new /datum/n("a1"), new /datum/n("a2"), new /datum/n("a3"), new /datum/n("a4"), new /datum/n("a5"), new /datum/n("a6"), new /datum/n("a7"), new /datum/n("a8"), new /datum/n("a9"))]")
	part("receiver returned")
	r = (new /datum/n("recv")).self()
	say(" = [r.name] [refcount(r)]")
	r = null
	part("argument returned by a member")
	r = (new /datum/n("recv")).five(new /datum/n("a"), new /datum/n("b"), new /datum/n("c"), new /datum/n("d"), new /datum/n("e"))
	say(" = [r.name] [refcount(r)]")
	r = null
	part("overridden")
	say(" = [(new /datum/n/sub("recv")).over(new /datum/n("a"), new /datum/n("b"))]")
	part("overridden twice")
	say(" = [(new /datum/n/sub/two("recv")).over(new /datum/n("a"), new /datum/n("b"))]")
	part("detached")
	r = (new /datum/n("recv")).detached(new /datum/n("a"), new /datum/n("b"))
	say(" = [r.name] [refcount(r)]")
	r = null
	part("a field set")
	say(" = [field(new /datum/n("a", new /datum/n("old kid")))]")
	part("a chain read")
	say(" = [chain(new /datum/n("a", new /datum/n("b", new /datum/n("c"))))]")
	part("the receiver register")
	say(" = [register(new /datum/n("a"), new /datum/n("b"))]")
	say(" = [(new /datum/n("recv")).register(new /datum/n("a"))]")
	part("swapped")
	say(" = [swap_kids(new /datum/n("a", new /datum/n("a kid")), new /datum/n("b", new /datum/n("b kid")))]")
	part("dot")
	dot(new /datum/n("dotted"))
	part("what the dying one sees")
	var/datum/n/w1 = new /datum/n("w1")
	var/datum/n/w2 = new /datum/n("w2")
	var/list/eyes = list(w1, w2)
	same(w1, new /datum/watch("middle", eyes), w2)
	same(new /datum/watch("front", eyes), w1, w2)
	same(w1, w2, new /datum/watch("back", eyes))
	eyes = null
	w1 = null
	w2 = null
	part("a null receiver")
	var/datum/n/nobody
	try
		nobody.over(new /datum/n("a"), new /datum/n("b"), new /datum/n("c"))
	catch(var/exception/e2)
		say(" caught [e2.name]")
	part("a missing proc")
	var/datum/n/odd = new /datum/watch("odd")
	try
		odd.over(new /datum/n("a"), new /datum/n("b"), new /datum/n("c"))
	catch(var/exception/e3)
		say(" caught [e3.name]")
	odd = null
	part("a list's own procs")
	var/list/l = list(1)
	l.Add(new /datum/n("a"), new /datum/n("b"))
	say(" = [length(l)] [l.Find(new /datum/n("f"), new /datum/n("g"))] [l.Remove(new /datum/n("h"), new /datum/n("i"))]")
	l.Cut()
	part("a null receiver with one")
	try
		nobody.one(new /datum/n("a"))
	catch(var/exception/e4)
		say(" caught [e4.name]")
	part("a replaced receiver register")
	r = new /datum/n("first", new /datum/n("first kid"))
	var/t1 = r.kid.name
	r = new /datum/n("second")
	say(" [t1]")
	t1 = r.name
	say(" [t1]")
	r = null
	part("end")
	del(world)
