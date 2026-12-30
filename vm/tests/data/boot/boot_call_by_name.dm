// call() and hascall() with a proc's name as text: from nameof() in a var's default, with an underscore inside and at
// the end, and as a whole path. A path to a member called that way has no src.
var/three = 3

/obj/lever
	var/first = nameof(.proc/pull_down)
	var/second = nameof(/obj/lever/proc/let_go_)
	proc/pull_down(force = 0)
		return "[type] pulled, [force]"
	proc/let_go_(force = 0)
		return "[type] let go, [force]"
/obj/lever/rusty
	pull_down(force = 0)
		return "rusty: [..()]"

/proc/ring_bell(times)
	world.log << "bell [times]"
/proc/ring_twice_(times)
	world.log << "bells [times * 2]"

/world/New()
	for(var/kind in list(/obj/lever, /obj/lever/rusty))
		var/obj/lever/handle = new kind
		for(var/action in list(handle.first, handle.second))
			world.log << "[istext(action)] [action]: [call(handle, action)(three)], bare: [call(handle, action)()]"
		world.log << "has: [hascall(handle, handle.first)] [hascall(handle, "let_go")] [hascall(handle, "push_up")]"
	var/path = "/proc/ring_bell"
	call(path)(three)
	call("/proc/ring_twice_")(three)
	call("/obj/lever/proc/pull_down")(three)
	del(src)
