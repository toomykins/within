// Blend and Insert between icons whose states have different numbers of directions and frames. multi.dmi: "multi"
// 4 dirs x 2 frames, "single", "eight" 8 dirs; 8x8 cells.
var/global/gm = "multi"
var/global/gs = "single"
var/global/ge = "eight"
var/global/gblend = 0

/proc/ff()
	var/f = 'multi.dmi'
	return f

/proc/sig(icon/I, tag, st)
	var/s = ""
	for(var/d in list(SOUTH, NORTH, EAST, WEST, SOUTHEAST, SOUTHWEST, NORTHEAST, NORTHWEST))
		for(var/fr in 1 to 3)
			var/a = I.GetPixel(2, 2, st, d, fr)
			var/b = I.GetPixel(6, 6, st, d, fr)
			s += "[a ? copytext(a, 2) : "-"]/[b ? copytext(b, 2) : "-"] "
	world.log << "[tag] [I.Width()]x[I.Height()] [json_encode(I.IconStates())] [s]"

/world/New()
	var/f = ff()
	var/icon/O4 = icon(f, gm)
	var/icon/O1 = icon(f, gs)
	var/icon/O8 = icon(f, ge)
	sig(O4, "O4", "")
	sig(O1, "O1", "")
	sig(O8, "O8", "")
	var/icon/A = icon(f, gs)
	A.Blend(icon(f, gm), gblend)
	sig(A, "1+4", "")
	var/icon/B = icon(f, gm)
	B.Blend(icon(f, gs), gblend)
	sig(B, "4+1", "")
	var/icon/C = icon(f, gm)
	C.Blend(icon(f, ge), gblend)
	sig(C, "4+8", "")
	var/icon/D = icon(f, ge)
	D.Blend(icon(f, gm), gblend)
	sig(D, "8+4", "")
	var/icon/E = icon(f, gs)
	E.Blend(icon(f, ge), gblend)
	sig(E, "1+8", "")
	var/icon/G = icon(f, gs)
	G.Insert(icon(f, gm), "new")
	sig(G, "ins 1<-4", "new")
	var/icon/H = icon(f, gm)
	H.Insert(icon(f, gs), "new")
	sig(H, "ins 4<-1", "new")
	var/icon/I = icon(f, gm)
	I.Insert(icon(f, ge), "")
	sig(I, "ins 4<-8 same", "")
	var/icon/J = icon(f, gs)
	J.Insert(icon(f, gm), "")
	sig(J, "ins 1<-4 same", "")
	var/icon/K = icon(f, gs)
	K.Insert(icon(f, gm), "", NORTH)
	sig(K, "ins 1<-4 N", "")
	var/icon/L = icon(f, gm)
	L.Insert(icon(f, gm), "", EAST)
	sig(L, "ins 4<-4 E", "")
	del(src)
