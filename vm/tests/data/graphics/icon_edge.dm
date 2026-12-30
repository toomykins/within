// Arguments the icon procs are given that are not what they expect: what each does to the icon and what it reports.
var/global/gn5 = 5
var/global/gbad = "garbage"
var/global/gnull = null
var/global/gcol = "#3080c0"
var/global/gmiss = "nosuch.dmi"
var/global/gdir = 2

/proc/ff()
	var/f = 'two.dmi'
	return f

/proc/sg(icon/I)
	var/s = ""
	for(var/i = 1 to 3)
		for(var/j = 1 to 3)
			s += "[I.GetPixel(i * 10, j * 10)];"
	return "[I.Width()]x[I.Height()] [s]"

/world/New()
	var/icon/A = icon(ff(), "a")
	A.Blend(gn5)
	world.log << "BLEND-NUM [sg(A)]"
	var/icon/B = icon(ff(), "a")
	B.Blend(gbad)
	world.log << "BLEND-TEXT [sg(B)]"
	var/icon/C = icon(ff(), "a")
	C.Blend(list(1, 2))
	world.log << "BLEND-LIST [sg(C)]"
	var/icon/D = icon(ff(), "a")
	D.Blend(gmiss)
	world.log << "BLEND-MISSING [sg(D)]"
	var/icon/E = icon(ff(), "a")
	E.DrawBox(gbad, 1, 1, 5, 5)
	world.log << "DRAWBOX-BADCOLOR [sg(E)]"
	var/icon/F = icon(ff(), "a")
	F.SwapColor(gbad, gcol)
	world.log << "SWAP-BAD [sg(F)]"
	var/icon/G = icon(ff(), "a")
	G.Shift(gnull, 3)
	world.log << "SHIFT-NULLDIR [sg(G)]"
	var/icon/H = icon(gmiss)
	world.log << "MISSING-FILE [H.Width()]x[H.Height()] [json_encode(H.IconStates())] px=[H.GetPixel(1, 1)]"
	var/icon/I = icon(gnull)
	world.log << "NULL-FILE [I.Width()]x[I.Height()] [json_encode(I.IconStates())]"
	var/icon/J = icon(gn5)
	world.log << "NUM-FILE [J.Width()]x[J.Height()] [json_encode(J.IconStates())]"
	var/icon/K = icon(ff(), "a")
	world.log << "GETPIXEL-OOR [K.GetPixel(0, 0)] [K.GetPixel(33, 33)] [K.GetPixel(-1, 5)] [K.GetPixel(gnull, gnull)] [K.GetPixel(2.7, 3.2)]"
	world.log << "GETPIXEL-STATE [K.GetPixel(10, 10, "a")] [K.GetPixel(10, 10, "b")] [K.GetPixel(10, 10, gmiss)]"
	var/icon/L = icon(ff(), "a")
	L.Crop(1.5, 2.5, 20.5, 25.5)
	world.log << "CROP-FLOAT [sg(L)]"
	var/icon/M = icon(ff(), "a")
	M.Scale(20.7, 10.2)
	world.log << "SCALE-FLOAT [sg(M)]"
	var/icon/N = icon(ff(), "a")
	N.Turn(gbad)
	world.log << "TURN-TEXT [sg(N)]"
	var/icon/O = icon(ff(), "a")
	O.Flip(gbad)
	world.log << "FLIP-TEXT [sg(O)]"
	arith1()
	arith2()
	arith3()
	arith4()
	var/icon/T = icon(ff(), "a")
	T.Insert(gbad)
	world.log << "INSERT-BADTEXT [sg(T)] [json_encode(T.IconStates())]"
	var/icon/U = icon(ff(), "a")
	U.Insert(gn5)
	world.log << "INSERT-NUM [sg(U)]"
	world.log << "ISICON [isicon(ff())] [isicon(icon(ff()))] [isicon(gbad)] [isicon(gnull)] [isicon(gn5)]"
	world.log << "TEXT [ff()] [icon(ff(), "a")]"
	del(src)

/proc/arith1()
	var/icon/P = icon(ff(), "a") + gbad
	world.log << "PLUS-BAD [isnull(P)]"

/proc/arith2()
	var/icon/Q = icon(ff(), "a") * gbad
	world.log << "MUL-BAD [isnull(Q)]"

/proc/arith3()
	var/icon/R = icon(ff(), "a") * -1
	world.log << "MUL-NEG [sg(R)]"

/proc/arith4()
	var/icon/S = icon(ff(), "a") / 0
	world.log << "DIV-ZERO [isnull(S)]"
