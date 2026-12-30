// Contrast world for the walk*() MOVEMENT LOOP (opcodes 0x08b-0x08f) and the shared pathfinder behind walk_to /
// get_step_to.
//
// What each block pins:
//
// P2  no move at call time; the first move lands after exactly Lag ticks, then every Lag. P3  Lag <= 0 behaves like Lag
// = 1. P4  a second walk*() REPLACES the first and restarts its phase (stacking would give x=14). P7  walk(M,0)
// cancels. PT  walk_to routes around a wall with one gap: (3,6) (5,8) (7,6) (9,5). PW  walk_towards is the NAIVE step
// and stalls at the wall face forever.



/turf/tplain { }
/mob/mplain  { }
/area/ar1    { }

var/global/gdir_e = 4
var/global/gdir_n = 1
var/global/glag0 = 0
var/global/glag1 = 1
var/global/glag2 = 2
var/global/glag5 = 5
var/global/gmin0 = 0

/proc/pos(atom/movable/A)
	if(!A.loc) return "null"
	var/turf/T = A.loc
	return "[T.x],[T.y],[T.z]"

/world/New()
	// P2: lag 2 — moves at t=2,4,6,8,10 and NOT at the call.
	var/mob/M2 = new /mob/mplain(locate(1,1,1))
	walk(M2, gdir_e, glag2)
	world.log << "P2 call M2=[pos(M2)]"
	var/i
	for(i=1, i<=6, i++)
		sleep(1)
		world.log << "P2 t[i] M2=[pos(M2)]"
	walk(M2, 0)

	// P3: lag 0 behaves like lag 1.
	var/mob/M0 = new /mob/mplain(locate(1,3,1))
	walk(M0, gdir_e, glag0)
	sleep(4)
	world.log << "P3 after4 M0=[pos(M0)]"
	walk(M0, 0)

	// P4: replacement restarts the phase and does not stack.
	var/mob/R = new /mob/mplain(locate(1,12,1))
	walk(R, gdir_e, glag1)
	sleep(3)
	world.log << "P4 after3east R=[pos(R)]"
	walk(R, gdir_n, glag5)
	sleep(10)
	world.log << "P4 after10north R=[pos(R)]"
	walk(R, 0)

	// P7: cancel.
	var/mob/C = new /mob/mplain(locate(1,10,1))
	walk(C, gdir_e, glag1)
	sleep(3)
	walk(C, 0)
	sleep(6)
	world.log << "P7 cancelled C=[pos(C)]"

	// PT/PW: a wall down x=5 with a single gap at (5,8).
	var/yy
	for(yy=1, yy<=20, yy++)
		if(yy==8) continue
		var/turf/t = locate(5,yy,1)
		if(t) t.density = 1

	var/mob/P = new /mob/mplain(locate(1,5,1))
	walk_to(P, locate(10,5,1), gmin0, glag1)
	for(i=1, i<=5, i++)
		sleep(2)
		world.log << "PT step[i] P=[pos(P)]"
	walk(P, 0)

	var/mob/W = new /mob/mplain(locate(1,17,1))
	walk_towards(W, locate(10,17,1), glag1)
	for(i=1, i<=4, i++)
		sleep(2)
		world.log << "PW step[i] W=[pos(W)]"
	walk(W, 0)
	del(src)
