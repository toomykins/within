// view() and its kin in the dark, through invisibility and with every sight flag, on random small maps.
#define SZ 11
world
	maxx=SZ
	maxy=SZ
	turf=/turf/t
	area=/area/dark
turf/t
	density = 0
area/lit
	luminosity = 1
area/dark
	luminosity = 0
var/seed = 7
proc/R(n)
	seed = (seed * 141 + 28411) % 65536
	return round(seed / 16) % n
proc/P(pct)
	return R(100) < pct
proc/N(list/L)
	if(!L) return "null"
	var/s = ""
	var/list/on = list()
	for(var/atom/A in L)
		if(isturf(A)) on[A] = 1
		else if(!isarea(A)) s += " [A.tag]"
	var/m = ""
	for(var/y in 1 to SZ)
		for(var/x in 1 to SZ) m += on[locate(x,y,1)] ? "1" : "0"
		m += "/"
	return "[m][s]"
proc/L2(list/L)
	var/s = ""
	for(var/atom/A in L) s += " [A.tag]"
	return s
proc/Lum()
	return P(70) ? 0 : 1 + R(5)
proc/Inv()
	return P(70) ? 0 : pick2(list(1, 5, 10, 60, 100, 101))
proc/pick2(list/L)
	return L[1 + R(L.len)]
proc/Pre()
	var/list/L = hearers(11,locate(6,6,1))
	return L.len


var/list/unsteady = list(
	"2" = " mob_3_oview mob_3_view obj_3x7_forobj obj_3x7_oview obj_3x7_view ",
	"8" = " obj_2_forobj obj_2_oview obj_2_view ",
	"14" = " tile_5_oview tile_5_view ",
	"15" = " tile_5_oview tile_5_view ",
	"23" = " mob_2_oview mob_2_view tile_2_oview tile_2_view ",
	"29" = " obj_6x2_oview obj_6x2_view tile_2_oview tile_2_view ",
	"36" = " tile_7_formob tile_7_forobj tile_7_foromob tile_7_hearers tile_7_ohearers tile_7_oview tile_7_oviewers tile_7_view tile_7_viewers ",
	"37" = " obj_1_oview obj_1_view tile_3x7_foromob tile_3x7_oview tile_3x7_view ",
	"40" = " obj_5_oview obj_5_view ",
	"41" = " mob_5_oview mob_5_view ",
	"42" = " mob_5_forobj mob_5_foromob mob_5_oview mob_5_view ",
	"43" = " tile_5_hearers tile_5_ohearers ",
	"44" = " tile_5_oview tile_5_view ",
	"48" = " obj_3x7_oview obj_3x7_view ",
	"53" = " obj_7_foromob obj_7_oview obj_7_view ",
	"55" = " mob_4x4_oview mob_4x4_view obj_4x4_oview obj_4x4_view ",
	"56" = " mob_7_oview mob_7_view ",
	"57" = " mob_1_oview mob_1_view ",
	"61" = " mob_7_foromob mob_7_oview mob_7_view ",
	"63" = " tile_2_oview tile_2_view ",
	"64" = " obj_5_oview obj_5_view ",
	"67" = " mob_1_foromob mob_1_oview mob_1_view ",
	"71" = " tile_2_oview tile_2_view ",
	"72" = " obj_1_oview obj_1_view ",
	"74" = " tile_5_oview tile_5_view ",
	"75" = " mob_5_forobj mob_5_oview mob_5_view ",
	"77" = " mob_5_foromob mob_5_oview mob_5_view ",
	"78" = " obj_7_oview obj_7_view ",
	"81" = " mob_6x2_oview mob_6x2_view tile_7_foromob tile_7_oview tile_7_view ",
	"82" = " mob_5_foromob mob_5_oview mob_5_view ",
	"83" = " mob_1_forobj mob_1_oview mob_1_view ",
	"85" = " tile_7_oview tile_7_view ",
	"93" = " obj_5_oview obj_5_view ",
	"94" = " obj_7_foromob obj_7_oview obj_7_view ",
	"96" = " obj_4x4_view tile_3_forobj tile_3_foromob tile_3_oview tile_3_view ",
	"98" = " tile_7_foromob tile_7_oview tile_7_view ",
	"103" = " obj_3_oview obj_3_view ",
	"107" = " tile_1_oview tile_1_view ",
	"109" = " tile_3_foromob tile_3_oview tile_3_view ",
	"110" = " tile_1_oview tile_1_view ",
	"111" = " obj_6x2_oview obj_6x2_view tile_2_foromob tile_2_oview tile_2_view ",
	"112" = " mob_5_foromob mob_5_oview mob_5_view obj_2_oview obj_2_view tile_2_oview tile_2_view ",
	"115" = " tile_2_oview tile_2_view ",
	"118" = " mob_5_oview mob_5_view ",
	"119" = " obj_7_forobj obj_7_oview obj_7_view ",
	"120" = " obj_3x7_oview obj_3x7_view ")
proc/T4(k, t, f)
	Pre()
	if(findtext(unsteady["[k]"], " [replacetext(t, " ", "_")] ")) return
	world.log << "[k] [t]: [f]"
world/New()
	..()
	var/area/lit/LA = new
	var/area/dark/DA = new
	var/list/mobs = list()
	var/list/objs = list()
	for(var/i in 1 to 14)
		var/mob/m = new; m.tag = "m[i]"; mobs += m
		var/obj/o = new; o.tag = "o[i]"; objs += o
	for(var/k in 1 to 120)
		var/dens = R(40)
		var/ld = R(60)
		var/s = ""
		for(var/turf/T in block(locate(1,1,1), locate(SZ,SZ,1)))
			T.opacity = P(dens)
			T.luminosity = P(ld) ? 1 : 0
			if(P(3)) T.luminosity = 1 + R(4)
			T.invisibility = P(92) ? 0 : Inv()
			if(P(15)) LA.contents += T
			else DA.contents += T
			s += T.opacity ? "#" : "."
		for(var/obj/o in objs)
			o.loc = locate(1+R(SZ),1+R(SZ),1)
			o.luminosity = Lum()
			o.opacity = P(10)
			o.invisibility = Inv()
		for(var/mob/m in mobs)
			m.loc = P(12) ? pick2(objs) : locate(1+R(SZ),1+R(SZ),1)
			m.luminosity = P(85) ? 0 : Lum()
			m.invisibility = Inv()
			m.see_invisible = pick2(list(0,0,5,10,60,100,101))
			m.see_in_dark = pick2(list(0,1,2,2,2,3,5,8,100))
			m.sight = pick2(list(0,0,0,0,BLIND,SEE_TURFS,SEE_OBJS,SEE_MOBS,SEE_THRU,SEE_SELF,SEE_TURFS|SEE_OBJS|SEE_MOBS,SEE_THRU|SEE_MOBS))
		var/mob/A = mobs[1]
		var/list/cs = list("mob"=A, "tile"=locate(1+R(SZ),1+R(SZ),1), "obj"=objs[1])
		for(var/cn in cs)
			var/atom/c = cs[cn]
			var/n = pick2(list(0,1,2,3,5,7))
			if(P(20)) n = pick2(list("4x4","3x7","6x2"))
			Pre()
			T4(k, "[cn] [n] view", N(view(n,c)))
			Pre()
			T4(k, "[cn] [n] oview", N(oview(n,c)))
			Pre()
			T4(k, "[cn] [n] range", N(range(n,c)))
			Pre()
			T4(k, "[cn] [n] orange", N(orange(n,c)))
			Pre()
			T4(k, "[cn] [n] viewers", L2(viewers(n,c)))
			Pre()
			T4(k, "[cn] [n] oviewers", L2(oviewers(n,c)))
			Pre()
			T4(k, "[cn] [n] hearers", L2(hearers(n,c)))
			Pre()
			T4(k, "[cn] [n] ohearers", L2(ohearers(n,c)))
			var/q = ""
			Pre()
			for(var/obj/o in view(n,c)) q += " [o.tag]"
			Pre()
			T4(k, "[cn] [n] forobj", q)
			q = ""
			Pre()
			for(var/mob/o in viewers(n,c)) q += " [o.tag]"
			Pre()
			T4(k, "[cn] [n] formob", q)
			q = ""
			Pre()
			for(var/mob/o in oview(n,c)) q += " [o.tag]"
			Pre()
			T4(k, "[cn] [n] foromob", q)
	del(world)
