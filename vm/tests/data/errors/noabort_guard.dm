// A fault inside the engine while a proc runs must end that proc with a runtime error and leave the server running.
// vm_test replaces the handler of the opcode behind abs() with one that throws, dereferences null, divides by zero,
// aborts or overruns the stack, so the same proc is run against each.
var/V = -3

/proc/say(x)
	world.log << x

/proc/victim(n)
	say("victim in [n]")
	var/r = abs(V)
	say("victim not reached [r]")
	return 1

/proc/outer(n)
	say("outer in [n]")
	var/r = victim(n)
	say("outer resumed with [isnull(r) ? "null" : r]")

/world/New()
	say("start")
	outer(1)
	outer(2)
	say("end")
	del(world)
