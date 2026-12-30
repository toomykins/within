/obj/o
	icon_state = "base"
/var/gs = "s1"
/var/gt = "t1"
/proc/show(label, v)
	world.log << "[label]: [isnull(v) ? "null" : "[v]"]"
/proc/same(label, list/a, list/b)
	world.log << "[label]: eq=[a == b] ref=[ref(a) == ref(b) ? "same" : "diff"] la=[length(a)] lb=[length(b)]"

/world/New()
	var/obj/o/A = new
	var/obj/o/B = new
	var/obj/o/C = new
	A.overlays += gs
	B.overlays += gs
	same("indep same content", A.overlays, B.overlays)
	same("A vs A (re-read)", A.overlays, A.overlays)
	var/list/la = A.overlays
	A.overlays += gt
	show("held view after A+= : len", length(la))
	same("held vs A.overlays", la, A.overlays)
	show("B len after A+=", length(B.overlays))
	var/obj/o/D = new
	D.overlays = A.overlays
	same("D.overlays = A.overlays", D.overlays, A.overlays)
	D.overlays += gs
	show("A len after D+=", length(A.overlays))
	show("D len", length(D.overlays))
	var/list/lb = B.overlays
	B.overlays += gt
	show("lb len after B+=", length(lb))
	A.underlays += gs
	B.underlays += gs
	same("underlays indep same content", A.underlays, B.underlays)
	// sharing by assignment: many atoms take one source's list, then one writes
	var/obj/o/S = new
	S.overlays += gs
	S.overlays += gt
	var/obj/o/X1 = new
	var/obj/o/X2 = new
	var/obj/o/X3 = new
	X1.overlays = S.overlays
	X2.overlays = S.overlays
	X3.overlays = S.overlays
	same("X1 vs X2", X1.overlays, X2.overlays)
	same("X1 vs S", X1.overlays, S.overlays)
	X2.overlays += "extra"
	show("X1/X2/X3/S len", "[length(X1.overlays)] [length(X2.overlays)] [length(X3.overlays)] [length(S.overlays)]")
	X3.overlays.Cut()
	show("after X3 cut", "[length(X1.overlays)] [length(X3.overlays)] [length(S.overlays)]")
	S.overlays.Cut(1, 2)
	show("after S cut", "[length(X1.overlays)] [length(S.overlays)]")
	var/list/hv = X1.overlays
	X1.overlays = X2.overlays
	show("hv after assign", "[length(hv)] [hv == X1.overlays]")
	var/obj/o/E = new
	var/obj/o/F = new
	F.overlays = E.overlays
	show("empty src", length(F.overlays))
	F.overlays = null
	show("null assign", length(F.overlays))
	F.overlays = X2.overlays
	F.overlays = null
	show("shared then null", length(F.overlays))
	var/obj/o/G = new
	G.overlays = X2.overlays
	G.overlays = list("a", "b")
	show("shared then list", "[length(G.overlays)] [length(X2.overlays)]")
	var/obj/o/H = new
	H.underlays = X2.overlays
	show("underlays from overlays", "[length(H.underlays)] [length(H.overlays)]")
	for(var/e in X2.overlays)
		world.log << "X2 overlay [isnull(e)]"
