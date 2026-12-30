/datum/d
	var/n

/proc/dump(label, alist/L)
	var/s = ""
	for(var/k in L)
		s += "[k],"
	world.log << "[label]: [s]"

/world/New()
	var/alist/A = alist()
	var/k1 = "b"
	var/k2 = "a"
	var/k3 = "c"
	var/k4 = "B"
	A[k1] = 1
	A[k2] = 1
	A[k3] = 1
	A[k4] = 1
	dump("strings", A)
	var/alist/N = alist()
	var/n1 = 5
	var/n2 = -2
	var/n3 = 3.5
	var/n4 = 0
	N[n1] = 1
	N[n2] = 1
	N[n3] = 1
	N[n4] = 1
	dump("numbers", N)
	var/alist/M = alist()
	var/datum/d/o1 = new
	var/datum/d/o2 = new
	var/t = /datum/d
	M[o2] = 1
	M["s"] = 1
	M[7] = 1
	M[o1] = 1
	M[t] = 1
	M[2] = 1
	M["a"] = 1
	var/s = ""
	for(var/k in M)
		s += "[islist(k) ? "list" : istext(k) ? "text:[k]" : isnum(k) ? "num:[k]" : ispath(k) ? "path" : "obj"],"
	world.log << "mixed: [s]"
	world.log << "find: [N.Find(n1)] [N.Find(n2)] [N.Find(99)] [A.Find("a")] [A.Find("zz")]"
	del(src)
