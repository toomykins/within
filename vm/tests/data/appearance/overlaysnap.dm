// What an overlays or underlays list holds is a snapshot taken when the entry is added: changing the image,
// mutable_appearance or atom afterwards does not change the entry. Worlds rely on it (one global
// image added to many objects, its colour set before each add). Every value comes from a global so nothing folds.
/var/gi = "floor"
/var/gj = "player"
/var/gk = "other"
/var/gl = 5
/var/gm = 9
/var/gc1 = "#ff0000"
/var/gc2 = "#0000ff"
/var/image/gimg
/obj/o
	icon = 'a1.dmi'
	icon_state = "floor"

/proc/show(label, v)
	world.log << "[label]: [isnull(v) ? "null" : "[v]"]"

/proc/ovr(label, datum/D)
	var/list/L = D:overlays
	var/s = "[label]: len=[L.len]"
	for(var/i in 1 to L.len)
		var/e = L[i]
		if(isnull(e))
			s += " [i]=null"
		else if(istext(e))
			s += " [i]=T:[e]"
		else
			s += " [i]=[e:icon_state]/[e:layer]/[e:color]"
	world.log << s

/proc/unr(label, datum/D)
	var/list/L = D:underlays
	var/s = "[label]: len=[L.len]"
	for(var/i in 1 to L.len)
		var/e = L[i]
		if(isnull(e))
			s += " [i]=null"
		else
			s += " [i]=[e:icon_state]/[e:layer]/[e:color]"
	world.log << s

/world/New()
	// 1. an image added, then changed
	var/image/I = image('a1.dmi', gi)
	I.layer = gl
	I.color = gc1
	var/obj/o/S = new
	S.overlays += I
	I.icon_state = gj
	I.layer = gm
	I.color = gc2
	ovr("1 S after I changed", S)
	S.overlays += I
	ovr("1 S after I added again", S)
	show("1 I still", "[I.icon_state]/[I.layer]/[I.color]")

	// 2. one global image, recoloured before each add
	gimg = image('a1.dmi', gi)
	var/obj/o/P1 = new
	var/obj/o/P2 = new
	var/obj/o/P3 = new
	gimg.color = gc1
	P1.overlays += gimg
	gimg.color = gc2
	P2.overlays += gimg
	gimg.color = gc1
	P3.overlays += gimg
	ovr("2 P1", P1)
	ovr("2 P2", P2)
	ovr("2 P3", P3)

	// 3. underlays
	var/obj/o/U = new
	U.underlays += I
	I.icon_state = gk
	unr("3 U after I changed", U)

	// 4. a mutable_appearance, an overlays = list(...) assignment, Add and the entry read back
	var/mutable_appearance/MA = new
	MA.icon = 'a1.dmi'
	MA.icon_state = gi
	MA.layer = gl
	var/obj/o/A = new
	A.overlays = list(MA)
	MA.layer = gm
	ovr("4 A after MA changed", A)
	var/obj/o/B = new
	B.overlays.Add(MA)
	MA.layer = gl
	ovr("4 B after MA changed", B)
	var/e1 = B.overlays[1]
	MA.layer = gm
	show("4 entry read back", "[e1:layer]")
	var/obj/o/B2 = new
	B2.overlays = list(I, MA)
	I.icon_state = gi
	MA.layer = gl
	ovr("4 B2 after both changed", B2)

	// 5. an atom added, then changed
	var/obj/o/X = new
	X.icon_state = gj
	var/obj/o/Y = new
	Y.overlays += X
	X.icon_state = gk
	ovr("5 Y after X changed", Y)
	del(X)
	ovr("5 Y after X deleted", Y)

	// 6. nested: an image carrying an overlay, changed after both adds
	var/image/Outer = image('a1.dmi', gi)
	var/image/Inner = image('a1.dmi', gj)
	Inner.layer = gl
	Outer.overlays += Inner
	var/obj/o/N = new
	N.overlays += Outer
	Inner.layer = gm
	Outer.icon_state = gk
	ovr("6 N after Outer and Inner changed", N)
	var/e2 = N.overlays[1]
	var/list/NL = e2:overlays
	show("6 nested len", NL.len)
	if(NL.len)
		var/ee = NL[1]
		show("6 nested layer", ee:layer)

	// 7. a mutable_appearance's own overlays keep live entries
	var/mutable_appearance/Own = new
	Own.icon = 'a1.dmi'
	Own.icon_state = gi
	var/mutable_appearance/Child = new
	Child.icon = 'a1.dmi'
	Child.icon_state = gj
	Child.layer = gl
	Own.overlays += Child
	Child.layer = gm
	ovr("7 Own after Child changed", Own)

	// 8. removal still finds what reads the same, and a text overlay is untouched
	var/obj/o/R = new
	var/image/RI = image('a1.dmi', gi)
	RI.layer = gl
	R.overlays += RI
	R.overlays -= RI
	ovr("8 R after -= RI", R)
	RI.layer = gm
	R.overlays += RI
	RI.layer = gl
	R.overlays -= RI
	ovr("8 R after -= recoloured RI", R)

	// 9. the .appearance of an atom that wears an added image
	var/obj/o/Q = new
	var/image/QI = image('a1.dmi', gi)
	QI.layer = gl
	Q.overlays += QI
	QI.layer = gm
	var/obj/o/Q2 = new
	Q2.appearance = Q.appearance
	ovr("9 Q2", Q2)
	del(world)
