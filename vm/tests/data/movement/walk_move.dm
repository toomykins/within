// step, step_to/away/towards, get_step_to/away/towards and walk_* through the atom's own Move(), Bump, density and the
// pathfinder.
/turf/tplain { }
/turf/twall { density = 1 }
/mob/mplain { }
/mob/mdense { density = 1 }
/mob/mlog
	var/bumps = 0
	Move(atom/NewLoc, Dir)
		world.log << "MOVE [name] dir=[Dir] to=[NewLoc ? "[NewLoc:x],[NewLoc:y]" : "null"]"
		var/r = ..()
		world.log << "MOVE ret=[r]"
		return r
	Bump(atom/A)
		bumps++
		world.log << "BUMP [name] [A.type]"
/area/ar1 { }

var/global/gn = 1
var/global/gs = 2
var/global/ge = 4
var/global/gw = 8
var/global/gne = 5
var/global/g0 = 0
var/global/g1 = 1
var/global/g2 = 2
var/global/g3 = 3
var/global/g5 = 5
var/global/g6 = 6

/proc/tp(turf/T)
	if(!T) return "null"
	return "[T.x],[T.y],[T.z]"

/proc/pos(atom/movable/A)
	if(!A.loc) return "null"
	var/turf/T = A.loc
	return "[T.x],[T.y],[T.z]"

/proc/wallcol(x, y0, y1, gap)
	var/y
	for(y=y0, y<=y1, y++)
		if(y == gap) continue
		var/turf/T = locate(x,y,1)
		if(T) T.density = 1

/world/New()
	// S: step() result and the Move() override seen from inside and outside.
	var/mob/mlog/L = new /mob/mlog(locate(2,2,1))
	L.name = "L"
	var/r = step(L, gn)
	world.log << "S1 step ret=[r] at [pos(L)]"
	r = step(L, gne)
	world.log << "S2 step ne ret=[r] at [pos(L)]"
	var/turf/W1 = locate(4,4,1)
	W1.density = 1
	r = step(L, ge)
	world.log << "S3 into wall ret=[r] at [pos(L)] bumps=[L.bumps]"
	W1.density = 0
	var/mob/mlog/E = new /mob/mlog(locate(1,1,1))
	E.name = "E"
	r = step(E, gw)
	world.log << "S4 off map ret=[r] at [pos(E)]"
	r = step(E, 0)
	world.log << "S5 step dir0 ret=[r] at [pos(E)]"

	// T: step_towards / step_to / step_away.
	var/mob/mplain/A = new /mob/mplain(locate(10,10,1))
	var/mob/mplain/B = new /mob/mplain(locate(14,10,1))
	r = step_towards(A, B)
	world.log << "T1 step_towards ret=[r] A=[pos(A)]"
	r = step_to(A, B, g0)
	world.log << "T2 step_to min0 ret=[r] A=[pos(A)]"
	r = step_to(A, B, g3)
	world.log << "T3 step_to min3 ret=[r] A=[pos(A)]"
	r = step_away(A, B, g0)
	world.log << "T4 step_away max0 ret=[r] A=[pos(A)]"
	r = step_away(A, B, g2)
	world.log << "T5 step_away max2 (dist 4>2) ret=[r] A=[pos(A)]"
	r = step_away(A, B, g6)
	world.log << "T6 step_away max6 ret=[r] A=[pos(A)]"
	r = step_towards(A, A)
	world.log << "T7 step_towards self ret=[r] A=[pos(A)]"

	// G: get_step_* answers.
	wallcol(19, 1, 20, 8)
	var/mob/mplain/C = new /mob/mplain(locate(17,8,1))
	var/turf/far = locate(19,8,1)
	world.log << "G1 get_step_to C->(19,8) = [tp(get_step_to(C, far, g0))]"
	var/turf/far2 = locate(19,5,1)
	world.log << "G2 get_step_to C->(19,5) = [tp(get_step_to(C, far2, g0))]"
	world.log << "G3 get_step_towards C->(19,5) = [tp(get_step_towards(C, far2))]"
	world.log << "G4 get_step_to min3 = [tp(get_step_to(C, far2, g3))]"
	world.log << "G5 get_step_to self-tile = [tp(get_step_to(C, C, g0))]"
	world.log << "G6 get_step_towards same = [tp(get_step_towards(C, C))]"
	world.log << "G7 get_step_to turf ref = [tp(get_step_to(far, C, g0))]"
	world.log << "G8 get_step_away C from far max0 = [tp(get_step_away(C, far, g0))]"
	world.log << "G9 get_step_away C from far max1 = [tp(get_step_away(C, far, g1))]"
	world.log << "G10 get_step_away C from far max5 = [tp(get_step_away(C, far, g5))]"
	world.log << "G11 get_step null = [tp(get_step_to(null, far, g0))]"

	// P: pathfinding around a wall with a gap, stepping with step_to.
	var/mob/mplain/P = new /mob/mplain(locate(6,4,1))
	wallcol(10, 1, 20, 12)
	var/turf/pt = locate(13,4,1)
	var/i
	var/trail = ""
	for(i=1, i<=12, i++)
		step_to(P, pt, g0)
		trail += "[pos(P)] "
	world.log << "P1 step_to trail: [trail]"
	var/mob/mdense/D = new /mob/mdense(locate(2,15,1))
	var/mob/mdense/D2 = new /mob/mdense(locate(4,15,1))
	trail = ""
	for(i=1, i<=3, i++)
		var/rr = step_to(D, D2, g0)
		trail += "[rr]:[pos(D)] "
	world.log << "P2 dense chase trail: [trail]"

	// K: walk_away, walk_to with Min, walk_to resuming, walk_rand envelope, blocked retries.
	var/mob/mplain/F = new /mob/mplain(locate(5,18,1))
	var/mob/mplain/H = new /mob/mplain(locate(7,18,1))
	walk_away(F, H, g3, g1)
	sleep(5)
	world.log << "K1 walk_away max3 F=[pos(F)]"
	walk(F, 0)
	var/mob/mplain/Q = new /mob/mplain(locate(2,2,1))
	var/mob/mplain/Qt = new /mob/mplain(locate(8,2,1))
	walk_to(Q, Qt, g2, g1)
	sleep(10)
	world.log << "K2 walk_to min2 Q=[pos(Q)]"
	Qt.loc = locate(8,5,1)
	sleep(4)
	world.log << "K3 walk_to resumed Q=[pos(Q)]"
	walk(Q, 0)
	var/mob/mplain/R = new /mob/mplain(locate(6,10,1))
	walk_rand(R, g1)
	sleep(6)
	var/turf/Rt = R.loc
	world.log << "K4 walk_rand within 6: [abs(Rt.x - 6) <= 6 && abs(Rt.y - 10) <= 6]"
	walk(R, 0)
	var/mob/mlog/Z = new /mob/mlog(locate(8,16,1))
	Z.name = "Z"
	var/turf/wl = locate(10,16,1)
	walk(Z, ge, g1)
	sleep(5)
	world.log << "K5 walk blocked Z=[pos(Z)] bumps=[Z.bumps]"
	wl.density = 0
	sleep(2)
	world.log << "K6 walk unblocked Z=[pos(Z)]"
	walk(Z, 0)
	var/mob/mplain/X = new /mob/mplain(locate(3,3,1))
	walk(X, ge, g1)
	sleep(2)
	del(X)
	sleep(3)
	world.log << "K7 deleted walker survived"
	var/mob/mplain/Y = new /mob/mplain(locate(3,6,1))
	var/mob/mplain/Yt = new /mob/mplain(locate(8,6,1))
	walk_towards(Y, Yt, g1)
	sleep(2)
	del(Yt)
	sleep(4)
	world.log << "K8 target deleted Y=[pos(Y)]"
	walk_to(Y, locate(3,9,1), g0, g1)
	walk(Y, gn, g1)
	sleep(2)
	world.log << "K9 replace across kinds Y=[pos(Y)]"
	walk(Y, 0)
	del(src)
