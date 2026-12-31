// The test of a range loop, with operands that are no numbers above the bounds. No source compiles to that: gen.sh turns each
// `+=` on an argument into a push of it, so that every pass leaves the operands the caller chose for the next test.
/obj/o
var/list/vals
var/list/names
var/one = 1
/proc/show(v)
	return isnull(v) ? "null" : isnum(v) ? "[v]" : istext(v) ? "'[v]'" : v == world ? "world" : "[v]"
/proc/up(lo, hi)
	var/n = 0
	var/t = ""
	for(var/i = 1 to 3)
		t += " [show(i)]"
		if(++n > 3) return "[t] ..."
		hi += lo
	return "[t] end"
/proc/st(lo, hi, s)
	var/n = 0
	var/t = ""
	for(var/i = 1 to 3 step one)
		t += " [show(i)]"
		if(++n > 3) return "[t] ..."
		lo += 0
		s += hi
	return "[t] end"
// Pushes once and goes on with what the loop itself makes of the operands.
/proc/up_on(lo, hi)
	var/n = 0
	var/t = ""
	for(var/i = 1 to 3)
		t += " [show(i)]"
		if(++n > 5) return "[t] ..."
		if(n == 1) hi += lo
	return "[t] end"
/proc/st_on(lo, hi, s)
	var/n = 0
	var/t = ""
	for(var/i = 1 to 3 step one)
		t += " [show(i)]"
		if(++n > 5) return "[t] ..."
		if(n == 1)
			lo += 0
			s += hi
	return "[t] end"
// Without the change this is the program as written, whose sums of lists would grow without end.
/proc/altered(x)
	x += 1
	return !x
/world/New()
	if(!altered(0))
		world.log << "not altered"
		del(src)
		return
	vals = list(-5, -2, 0, 2, null, "", "7", /obj/o, world, new /obj/o, new /obj/o, list())
	names = list("-5", "-2", "0", "2", "null", "empty", "'7'", "path", "world", "obj 0", "obj 1", "list")
	var/a
	var/b
	var/c
	for(a in 1 to 9)
		for(b in 1 to vals.len)
			world.log << "[names[a]] to [names[b]]:[up(vals[a], vals[b])]"
	// Objects and lists only where the loop ends.
	for(a in 10 to 12)
		for(b in 1 to 2)
			world.log << "[names[a]] to [names[b]]:[up(vals[a], vals[b])]"
	for(b in 3 to 9)
		if(b != 4 && b != 7) world.log << "obj 1 to [names[b]]:[up(vals[11], vals[b])]"
	world.log << "obj 1 to obj 0:[up(vals[11], vals[10])]"
	for(a in 1 to 5)
		for(b in 2 to vals.len)
			for(c in 1 to vals.len)
				world.log << "[names[a]] to [names[b]] step [names[c]]:[st(vals[a], vals[b], vals[c])]"
	for(a in 1 to 4)
		for(b in 1 to 11)
			world.log << "on: [names[a]] to [names[b]]:[up_on(vals[a], vals[b])]"
			for(c in 1 to 11)
				world.log << "on: [names[a]] to [names[b]] step [names[c]]:[st_on(vals[a], vals[b], vals[c])]"
	del(src)
