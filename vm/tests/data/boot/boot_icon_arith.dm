var/g = "#ff00ff"
var/gn = 2
var/gz = 0
var/gs = "hello"
var/gnull = null
/proc/t1()
	var/icon/I = new /icon()
	I += gn
	world.log << "not reached 1"
/proc/t2()
	var/icon/I = new /icon()
	I -= gs
	world.log << "not reached 2"
/proc/t3()
	var/icon/I = new /icon()
	I /= gz
	world.log << "not reached 3"
/proc/t4()
	var/icon/I = new /icon()
	I |= gnull
	world.log << "not reached 4"
/proc/t5()
	var/icon/I = new /icon()
	var/x = I / gs
	world.log << "not reached 5"
/proc/t6()
	var/icon/I = new /icon()
	I %= gn
	world.log << "not reached 6"
/world/New()
	var/icon/I = new /icon()
	var/icon/J = I
	I += g
	world.log << "add str: [istype(I, /icon)] same=[I == J]"
	I *= g
	world.log << "mul str: [istype(I, /icon)] same=[I == J]"
	I *= gn
	world.log << "mul num: [istype(I, /icon)] same=[I == J]"
	I /= gn
	world.log << "div num: [istype(I, /icon)] same=[I == J]"
	var/icon/K = new /icon()
	I += K
	world.log << "add icon: [istype(I, /icon)] same=[I == J]"
	I -= g
	I &= g
	I |= g
	world.log << "sub and or: [istype(I, /icon)] same=[I == J]"
	var/icon/R = I + g
	world.log << "plus: [istype(R, /icon)] same=[R == J]"
	var/icon/S = I * g
	world.log << "times: [istype(S, /icon)] same=[S == J]"
	t1()
	t2()
	t3()
	t4()
	t5()
	t6()
	del(src)
