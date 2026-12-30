var/g = 2
var/gn
var/gs = "x"
/datum/d
	var/a = 1
	var/b = "s"
	var/list/l
	var/static/st = 5
	var/global/gl = 7
/datum/d/e
	var/c = 3
	a = 9
var/datum/d/cur
/proc/rep(datum/d/D)
	cur = D
	rep2()
/proc/rep2()
	var/datum/d/D = cur
	world.log << "a=[D.a] b=[D.b] c=[D.vars["c"]] st=[D.st] gl=[D.gl]"
/world/New()
	var/datum/d/e/D = new()
	rep(D)
	D.vars["a"] = g + 40
	D.vars["b"] = "z[g]"
	D.vars["c"] += g
	rep(D)
	D.vars["l"] = list(1, g)
	world.log << "l=[D.l.len]"
	var/list/v = D.vars
	v["a"] = g
	rep(D)
	var/key = "a"
	D.vars[key]++
	rep(D)
	D.vars[key] += 10
	rep(D)
	D.st = g + 100
	D.gl = g + 200
	var/datum/d/F = new()
	rep(F)
	world.log << "F.vars st=[F.vars["st"]] gl=[F.vars["gl"]]"
	F.vars["gl"] = 77
	rep(D)
	world.log << "vars len [D.vars.len] [F.vars.len]"
	var/ok = ("a" in D.vars)
	world.log << "ok [ok]"
	world.log << "type=[D.vars["type"]]"
	var/n = 0
	for(var/k in D.vars)
		n++
	world.log << "keys [n]"
	var/obj/O = new()
	O.vars["name"] = "bob[g]"
	O.vars["density"] = g - 1
	O.vars["dir"] = g + 2
	world.log << "O [O.name] [O.density] [O.dir]"
	O.vars["dir"] = g - 2
	world.log << "O dir [O.dir]"
	p2()
	p3()
	p4()
	del(src)
/proc/p2()
	var/datum/d/D = new()
	D.vars["type"] = "x"
/proc/p3()
	var/datum/d/D = new()
	D.vars["nope"] = 5
/proc/p4()
	var/datum/d/D = new()
	world.log << D.vars["nope"]
