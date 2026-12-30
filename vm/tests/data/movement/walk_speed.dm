// Contrast world for the with-Speed step/walk overloads (opcodes 0x120-0x127) and the walk_* base forms 0x08d-0x08f.
//
// step(A,Dir)            OP_086   step(A,Dir,Speed)            OP_11e step_to(A,T,Min)       OP_087
// step_to(A,T,Min,Speed)       OP_11f step_towards(A,T)      OP_089   step_towards(A,T,Speed)      OP_121
// step_away(A,T,Max)     OP_088   step_away(A,T,Max,Speed)     OP_120 step_rand(A)           OP_08a
// step_rand(A,Speed)           OP_122 walk(A,Dir,Lag)        OP_08b   walk(A,Dir,Lag,Speed)        OP_123
// walk_to(A,T,Min,Lag)   OP_08c   walk_to(A,T,Min,Lag,Speed)   OP_124 walk_away(A,T,Max,Lag) OP_08d
// walk_away(A,T,Max,Lag,Speed) OP_125 walk_towards(A,T,Lag)  OP_08e   walk_towards(A,T,Lag,Speed)  OP_126
// walk_rand(A,Lag)       OP_08f   walk_rand(A,Lag,Speed)       OP_127






/turf/tplain { }
/mob/mplain  { }
/area/ar1    { }

var/global/gmin = 0
var/global/glag = 1
var/global/gspd = 2
var/global/gdir = 4

/proc/pos(atom/movable/A)
	if(!A.loc) return "null"
	var/turf/T = A.loc
	return "[T.x],[T.y],[T.z]"

/world/New()
	var/mob/M = new /mob/mplain(locate(1,1,1))
	var/mob/T = new /mob/mplain(locate(6,1,1))
	world.log << "start M=[pos(M)] T=[pos(T)]"
	step_towards(M, T, gspd)
	world.log << "step_towards4 M=[pos(M)]"
	step_away(M, T, gmin, gspd)
	world.log << "step_away4 M=[pos(M)]"
	step(M, gdir, gspd)          // 0x11e — step/3, the with-Speed step
	world.log << "step3 M=[pos(M)]"
	step_to(M, T, gmin, gspd)    // 0x11f — step_to/4, the with-Speed step_to
	world.log << "step_to4 M=[pos(M)]"
	step_rand(M, gspd)           // random direction: position deliberately NOT printed
	world.log << "step_rand2 done M.z=[M.z]"
	// The walk_* family installs a repeating background loop; each call must leave the stack balanced,
	// which the following position print would expose if an arg count were wrong.
	var/mob/W = new /mob/mplain(locate(1,1,1))
	walk(W, gdir, glag, gspd)
	walk_towards(W, T, glag, gspd)
	walk_away(W, T, gmin, glag, gspd)
	walk_rand(W, glag, gspd)
	walk_away(W, T, gmin, glag)
	walk_towards(W, T, glag)
	walk_rand(W, glag)
	walk_to(W, T, gmin, glag, gspd)
	world.log << "walks issued W=[pos(W)]"
	del(src)
