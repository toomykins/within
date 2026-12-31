// The receiver and index registers of a proc once the object in them is deleted.
/proc/L(t)
	world.log << "  [world.time] [t]"
/proc/S(v)
	return isnull(v) ? "null" : "[v]"
#define W(t) world.log << "  [world.time] [t]"
#define N(v) (isnull(v) ? "null" : "[v]")
/datum/t
	var/n
	New(n)
		src.n = n
	Del()
		W("release [n]")
		..()
/proc/P(t, r)
	L("[t] returned [S(r)]")
/obj/c
	var/v = 5
	var/list/l = list(1, 2, 3)
	var/obj/c/n
	proc/wait()
		sleep(2)
		return 1
	proc/kill()
		del(src)
		return 1
	proc/other()
		W("other runs, src null? [isnull(src)]")
		return 2
/proc/later(datum/o)
	set waitfor = 0
	sleep(1)
	del(o)
/proc/gw(datum/o)
	later(o)
	sleep(2)
	return 1
/proc/gk(datum/o)
	del(o)
	return 1
var/X
/proc/mk()
	var/obj/c/A = new(null)
	A.n = new(null)
	return A
/proc/idx1()
	var/obj/c/A = mk()
	var/list/L = list()
	L[A] = 1
	L[A] += gw(A)
	W("idx1 [L.len] [N(L[1])]")
	for(var/k in L) W("k [N(k)] [N(L[k])]")
/proc/idx2()
	var/obj/c/A = mk()
	var/list/L = list()
	L[A] = 1
	L[A] += gk(A)
	W("idx2 [L.len] [N(L[1])]")
	for(var/k in L) W("k [N(k)] [N(L[k])]")
/proc/idx3()
	var/obj/c/A = mk()
	var/list/L = list("a" = A)
	L["a"] = L["a"] == gk(A)
	W("idx3 [N(L["a"])]")
/proc/idx4()
	var/obj/c/A = mk()
	A.l[2] += gk(A)
	W("idx4")
/proc/idx5()
	var/obj/c/A = mk()
	var/list/L = A.l
	A.l[2] += gw(A)
	W("idx5 [L[2]]")
/proc/com1()
	var/obj/c/A = mk()
	A.v += gk(A)
	W("com1")
/proc/com2()
	var/obj/c/A = mk()
	A.v += A.wait() + gw(A)
	W("com2")
/proc/com3()
	var/obj/c/A = mk()
	A.n.v += gw(A.n)
	W("com3")
/proc/com4()
	var/obj/c/A = mk()
	A?.v += gk(A)
	W("com4")
/proc/com5()
	var/obj/c/A = mk()
	A.v ||= gk(A)
	W("com5")
	A = mk()
	A.v &&= gk(A)
	W("com5 b")
/proc/com6()
	var/obj/c/A = mk()
	X = A.v + gk(A) + A.v
	W("com6 [X]")
/proc/com7()
	var/obj/c/A = mk()
	X = A.v
	gk(A)
	A.v++
	W("com7")
/proc/com8()
	var/obj/c/A = mk()
	X = A.v
	gw(A)
	A?.v++
	W("com8 q")
	X = A?.other()
	W("com8 [N(X)]")
/proc/com9()
	var/obj/c/A = mk()
	X = A.l.len
	gw(A)
	X = A.l.len
	W("com9 [N(X)]")
/proc/com10()
	var/obj/c/A = mk()
	X = A.n.v
	gw(A)
	X = A.n.v
	W("com10 [N(X)]")
/proc/com11()
	var/obj/c/A = mk()
	X = A.n.v
	var/obj/c/B = A.n
	gw(B)
	X = A.n
	W("com11 [N(X)]")
	X = A.n.v
	W("com11 [N(X)]")
/proc/com12()
	var/obj/c/A = mk()
	X = A.v
	gk(A)
	X = initial(A.v)
	W("com12 [N(X)]")
/proc/com13()
	var/obj/c/A = mk()
	X = A.v
	gk(A)
	X = issaved(A.v)
	W("com13 [N(X)]")
/proc/com14()
	var/obj/c/A = mk()
	X = A.v
	gk(A)
	X = A.vars
	W("com14 [N(X)]")
/proc/com15()
	var/obj/c/A = mk()
	X = A.vars["v"]
	gk(A)
	X = A.vars["v"]
	W("com15 [N(X)]")
/proc/com16()
	var/obj/c/A = mk()
	A.vars["v"] += gk(A)
	W("com16")
/proc/com17()
	var/obj/c/A = mk()
	X = A.kill() + A.other()
	W("com17")
/proc/com18()
	var/obj/c/A = mk()
	try
		A.wait()
		gk(A)
		A.other()
		W("com18 on")
	catch(var/e)
		W("com18 [e]")
	A = mk()
	A.other()
	W("com18 end")
/obj/k
	var/v = 7
	proc/runa(obj/c/A)
		X = A.v
		gk(A)
		X = v
		W("run [X]")
		X = A.v
		W("run no")
	proc/run2(obj/c/A)
		X = A.v
		gk(A)
		other(3)
		v += 2
		W("run2 [v]")
	proc/run3()
		X = v
		gk(src)
		X = v
		W("run3 [X]")
		v = 3
		W("run3 end")
	proc/other(a)
		W("k other [a]")
/proc/com19()
	var/obj/k/K = new
	K.run2(mk())
	K.runa(mk())
/proc/com20()
	var/obj/k/K = new
	K.run3()
	W("com20 [N(K)]")
/proc/sp1()
	var/obj/c/A = mk()
	X = A.v
	spawn(2)
		X = A.v
		W("sp1 [X]")
	gk(A)
	sleep(3)
	W("sp1 end")
/world/New()
	..()
	for(var/p in list("idx1","idx2","idx3","idx4","idx5","sp1"))
		W(p)
		call("/proc/[p]")()
		sleep(5)
	for(var/i in 1 to 20)
		W("== [i]")
		call("/proc/com[i]")()
		sleep(5)
	world.log << "end"
