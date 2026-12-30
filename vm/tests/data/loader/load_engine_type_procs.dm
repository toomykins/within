// Procs a world gives the types built into the engine: new ones, and its own version of one they have.
/sound/New(file, repeat, wait)
	..()
	world.log << "sound made [repeat]"
/icon/Width()
	return 5
/matrix/proc/Twice()
	return a * 2
/exception/New(what)
	world.log << "caught [what]"
	..()
/world/New()
	..()
	var/sound/s = new(null, 1)
	world.log << "[s.repeat]"
	var/icon/i = new('a1.dmi')
	world.log << "[i.Width()] [i.Height()]"
	var/matrix/m = matrix(3, 0, 0, 0, 1, 0)
	world.log << m.Twice()
	var/exception/e = new("fire")
	world.log << e.name
