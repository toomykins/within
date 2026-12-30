// Shared overlay entries meet the places that watch lists: del() sweeping the elements out of every holder, a private
// copy taken by the first read, vis_contents / vis_locs of an atom that wears a shared list, and the last user going
// while an element is still alive.

/obj/o
	icon_state = "base"
/obj/h
/proc/mk(s)
	var/image/I = new
	I.icon_state = s
	return I
/proc/ov(label, obj/o/A)
	var/t = ""
	for(var/e in A.overlays)
		t += isnull(e) ? "null " : "[e:icon_state] "
	world.log << "[label]: [length(A.overlays)] [t]"
/proc/vl(label, obj/o/A)
	var/t = ""
	for(var/obj/h/H in A.vis_locs)
		t += "[H.name] "
	world.log << "[label]: [length(A.vis_locs)] [t]"
/var/image/keep
/var/image/doomed

/world/New()
	keep = mk("keep")
	doomed = mk("doomed")
	var/obj/o/P = new
	P.overlays += keep
	P.overlays += doomed
	var/obj/o/A = new
	var/obj/o/B = new
	var/obj/o/C = new
	var/obj/o/D = new
	A.overlays = P.overlays
	B.overlays = P.overlays
	C.overlays = P.overlays
	D.underlays = P.overlays
	var/obj/h/H1 = new
	var/obj/h/H2 = new
	H1.name = "h1"
	H2.name = "h2"
	H1.vis_contents += B
	H2.vis_contents += B
	H2.vis_contents += C
	vl("B vis_locs", B)
	vl("C vis_locs", C)
	// a read that may write takes a private copy; the others still agree with each other
	A.overlays += mk("a1")
	ov("A after +=", A)
	ov("B", B)
	ov("C", C)
	// the sweep reaches every holder, shared or private
	del(doomed)
	ov("A after del", A)
	ov("B after del", B)
	ov("C after del", C)
	ov("P after del", P)
	for(var/e in D.underlays)
		world.log << "D under [isnull(e) ? "null" : e:icon_state]"
	// a holder written after the sweep
	C.overlays.Cut()
	ov("C after Cut", C)
	ov("B again", B)
	B.overlays = A.overlays
	ov("B = A", B)
	A.overlays += mk("a2")
	ov("A", A)
	ov("B", B)
	// teardown of atoms that hold a shared entry, one of them a vis_contents member
	del(B)
	vl("C vis_locs after del B", C)
	del(P)
	ov("A after del P", A)
	world.log << "D under [length(D.underlays)]"
	del(A)
	del(D)
	del(keep)
	del(C)
	del(H1)
	del(H2)
	world.log << "done"
