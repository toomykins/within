// The order `verbs` keeps, by every way a list is changed.
var/tests = 0
/obj/v1/sub/verb/early()
	return "early"
/obj/v1/sub/late()
	return "sub late"
/obj/v1/verb/late()
	return "late"
/obj/v1/verb/one()
	set name = "First"
	return "one"
/obj/v1/proc/three()
	set name = "Third"
	set desc = "third desc"
	return "three [callee.name]"
/obj/v1/verb/twice()
	return "twice a"
/obj/v1/twice()
	return "twice b > [..()]"
/proc/show(what, A, list/V)
	var/list/L = list()
	for(var/v in V)
		L += "[v]|[v:name]"
	tests++
	world.log << "[what]: [V.len] [L.Join(" ")]"
/world/New()
	var/N = "one"
	var/N2 = "Third"
	var/D2 = "third desc"
	var/p3 = /obj/v1/proc/three
	var/p1 = /obj/v1/verb/one
	var/obj/v1/sub/S = new
	show("sub", S, S.verbs)
	var/obj/v1/A = new
	show("A", A, A.verbs)
	new p3(A, N)
	A.verbs -= p1
	A.verbs += p1
	show("A2", A, A.verbs)
	world.log << "pass: [call(A, N)()]"
	var/made = new p3(null, N)
	var/back = new made(null, N2, D2)
	world.log << "back: [back == p3] [made == p3]"
	S.verbs.Cut()
	S.verbs += /obj/v1/verb/late
	world.log << "late: [call(S, "late")()]"
	S.verbs += /obj/v1/verb/one
	S.verbs += /obj/v1/sub/verb/early
	try
		S.verbs.Swap(1, 2)
	catch(var/exception/e1)
		world.log << "EX [e1.name]"
	show("swap", S, S.verbs)
	try
		S.verbs.Insert(2, p3)
	catch(var/exception/e2)
		world.log << "EX [e2.name]"
	show("insert", S, S.verbs)
	try
		S.verbs.Splice(1, 3, p3, /obj/v1/verb/twice)
	catch(var/exception/e3)
		world.log << "EX [e3.name]"
	show("splice", S, S.verbs)
	try
		S.verbs.len = 1
	catch(var/exception/e4)
		world.log << "EX [e4.name]"
	show("len", S, S.verbs)
	var/list/C = S.verbs.Copy()
	try
		C += p1
	catch(var/exception/e5)
		world.log << "EX [e5.name]"
	show("copy", S, C)
	try
		S.verbs -= C
	catch(var/exception/e6)
		world.log << "EX [e6.name]"
	show("minus copy", S, S.verbs)
	var/obj/v1/Q = new
	try
		Q.verbs -= list(p1, /obj/v1/verb/late)
	catch(var/exception/e7)
		world.log << "EX [e7.name]"
	show("less list", Q, Q.verbs)
	try
		Q.verbs = Q.verbs + p1
	catch(var/exception/e8)
		world.log << "EX [e8.name]"
	show("plus", Q, Q.verbs)
	try
		S.verbs += 5
	catch(var/exception/x1)
		world.log << "EX [x1.name]"
	try
		S.verbs += list(p3, 5, p1)
	catch(var/exception/x2)
		world.log << "EX [x2.name]"
	show("half list", S, S.verbs)
	try
		S.verbs.Add(null)
	catch(var/exception/x3)
		world.log << "EX [x3.name]"
	show("add null", S, S.verbs)
	world.log << "tests: [tests]"
	del(src)
