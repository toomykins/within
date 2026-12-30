// /icon with more than one state, direction and frame: which cells each constructor form keeps and which cells each
// editing proc reaches. multi.dmi: "multi" 4 dirs x 2 frames, "single", "eight" 8 dirs; 8x8 cells.
var/global/gf = 'multi.dmi'
var/global/gcol = "#3080c0"
var/global/gcola = "#3080c080"
var/global/gm = "multi"
var/global/gs = "single"
var/global/ge = "eight"
var/global/gn = "new"
var/global/g0 = 0
var/global/g1 = 1
var/global/g2 = 2
var/global/gN = 1
var/global/gS = 2
var/global/gE = 4
var/global/gW = 8
var/global/gSE = 6
var/global/gNE = 5

/proc/ff()
	var/f = 'multi.dmi'
	return f

/proc/px(icon/I, tag, st, d, fr)
	var/s = ""
	for(var/p in list(1, 4, 8))
		s += "[I.GetPixel(p, p, st, d, fr)];"
	world.log << "[tag] [I.Width()]x[I.Height()] [s]"

/proc/allcells(icon/I, tag)
	var/s = ""
	for(var/st in list("multi", "single", "eight"))
		for(var/d in list(2, 1, 4, 8))
			for(var/fr in list(1, 2))
				s += "[I.GetPixel(3, 5, st, d, fr)];"
	s += "[I.GetPixel(3, 5, "eight", 6, 1)];"
	world.log << "[tag] [I.Width()]x[I.Height()] [s]"

/proc/unnamed(icon/I, tag)
	var/s = ""
	for(var/d in list(2, 1, 4, 8))
		for(var/fr in list(1, 2))
			s += "[I.GetPixel(3, 5, null, d, fr)];"
	world.log << "[tag] [I.Width()]x[I.Height()] [s]"

/proc/states(icon/I, tag)
	world.log << "[tag] states=[json_encode(I.IconStates())]"

/world/New()
	var/icon/A = icon(ff())
	states(A, "ALL")
	allcells(A, "ALLCELLS")
	var/icon/B = icon(ff(), gm)
	states(B, "Q-MULTI")
	allcells(B, "Q-MULTI-CELLS")
	px(B, "Q-MULTI-NOSTATE", null, null, null)
	px(B, "Q-MULTI-NORTH", null, gN, null)
	var/icon/C = icon(ff(), gm, gN)
	states(C, "Q-MULTI-N")
	px(C, "Q-MULTI-N-DEFAULT", null, null, null)
	px(C, "Q-MULTI-N-S", null, gS, null)
	px(C, "Q-MULTI-N-F2", null, null, g2)
	var/icon/C2 = icon(ff(), gm, g0, g2)
	states(C2, "Q-FRAME2")
	px(C2, "Q-FRAME2-DEFAULT", null, null, null)
	px(C2, "Q-FRAME2-N", null, gN, null)
	px(C2, "Q-FRAME2-F2", null, null, g2)
	var/icon/C3 = icon(ff(), null, gE)
	states(C3, "Q-DIRONLY")
	allcells(C3, "Q-DIRONLY-CELLS")
	var/icon/C4 = icon(ff(), ge, gNE)
	allcells(C4, "Q-EIGHT-NE")

	// editing procs reach every cell
	var/icon/D = icon(ff())
	D.Blend(gcol, ICON_ADD)
	allcells(D, "BLENDCOL")
	var/icon/E = icon(ff())
	E.DrawBox(gcol, 2, 3, 4, 6)
	allcells(E, "DRAWBOX")
	var/icon/F = icon(ff())
	F.Turn(90)
	allcells(F, "TURN90")
	var/icon/G = icon(ff())
	G.Flip(gN)
	allcells(G, "FLIPN")
	var/icon/H = icon(ff())
	H.Shift(gE, 2, 1)
	allcells(H, "SHIFTE")
	var/icon/I = icon(ff())
	I.Scale(16, 16)
	allcells(I, "SCALE16")
	var/icon/J = icon(ff())
	J.Crop(2, 2, 6, 6)
	allcells(J, "CROP")
	var/icon/K = icon(ff())
	K.SwapColor(K.GetPixel(3, 5, "multi", 2, 1), gcol)
	allcells(K, "SWAP")
	var/icon/L = icon(ff())
	L.SetIntensity(0.5)
	allcells(L, "INTENSITY")
	var/icon/M = icon(ff())
	M.MapColors(0, 1, 0, 1, 0, 0, 0, 0, 1)
	allcells(M, "MAPCOLORS")

	// Blend with an icon operand that has several cells
	var/icon/N = icon(ff())
	var/icon/N2 = icon(ff())
	N.Blend(N2, ICON_ADD)
	allcells(N, "BLENDSELF")
	var/icon/O = icon(ff(), gm)
	O.Blend(icon(ff(), gm, g0, g2), ICON_OVERLAY)
	unnamed(O, "BLENDFRAME")
	var/icon/O1 = icon(ff(), gm)
	O1.Blend(icon(ff(), gm, gN), ICON_ADD)
	unnamed(O1, "BLENDONEDIR")
	var/icon/O2 = icon(ff())
	O2.Blend(icon(ff(), gs), ICON_OVERLAY, 3, 2)
	allcells(O2, "BLENDOFF")

	// Insert
	var/icon/P = icon(ff())
	P.Insert(icon(ff(), gs), gm)
	allcells(P, "INS-STATE")
	states(P, "INS-STATE-S")
	var/icon/P2 = icon(ff())
	P2.Insert(icon(ff(), gs), gn)
	allcells(P2, "INS-NEW")
	states(P2, "INS-NEW-S")
	px(P2, "INS-NEW-PX", gn, gS, g1)
	var/icon/P3 = icon(ff())
	P3.Insert(icon(ff(), gs), gm, gE)
	allcells(P3, "INS-DIR")
	var/icon/P4 = icon(ff())
	P4.Insert(icon(ff(), gs), gm, gN, g2)
	allcells(P4, "INS-DIRFRAME")
	var/icon/P5 = icon(ff())
	P5.Insert(icon(ff(), gs), gs, gE)
	allcells(P5, "INS-SINGLE-DIR")
	states(P5, "INS-SINGLE-DIR-S")
	var/icon/P6 = icon(ff())
	P6.Insert(icon(ff(), ge))
	allcells(P6, "INS-NOSTATE")
	states(P6, "INS-NOSTATE-S")

	// arithmetic on a multi-cell icon
	var/icon/R = icon(ff()) + gcol
	allcells(R, "PLUSCOL")
	var/icon/R2 = icon(ff()) * 0.5
	allcells(R2, "MULHALF")
	del(src)
