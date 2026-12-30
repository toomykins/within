var/alist/G = alist()

/proc/show(label, v)
	world.log << "[label]: [isnull(v) ? "null" : islist(v) ? "list[length(v)]" : "[v]"]"

/proc/dump(label, alist/L)
	var/s = ""
	for(var/k in L)
		s += "[k]=[isnull(L[k]) ? "null" : islist(L[k]) ? "list[length(L[k])]" : "[L[k]]"],"
	world.log << "[label]: len=[length(L)] [s]"

/world/New()
	var/z = 3
	var/z1 = 1
	var/zs = "s"
	show("islist", islist(G))
	show("empty-get", G[z])
	G[z] = list()
	show("after-set", G[z])
	dump("g", G)
	G[z] |= "obj1"
	G[z] |= "obj2"
	G[z] |= "obj1"
	show("inner-len", length(G[z]))
	G[z1] = "one"
	G[zs] = "str"
	dump("g2", G)
	show("get-1", G[z1])
	show("get-3-len", length(G[3]))
	show("get-s", G[zs])
	show("get-missing-num", G[7])
	show("get-missing-str", G["missing"])
	G -= z
	dump("after-remove-3", G)
	G -= z1
	dump("after-remove-1", G)
	var/alist/B = alist("a" = 1, 2 = "two", 3.5 = "x")
	dump("literal", B)
	show("lit-get-2", B[2])
	B[2] += "!"
	show("lit-after-append", B[2])
	var/n = 9
	B[n] = 5
	B[n] += 2
	show("compound", B[n])
	show("in", (2 in B))
	show("in-missing", (77 in B))
	var/alist/C = B.Copy()
	dump("copy", C)
	show("find", B.Find(n))
	B.Cut()
	show("after-cut", length(B))
	var/list/P = list()
	P[z] = 1
	show("plain-set-oob", length(P))
	del(src)
