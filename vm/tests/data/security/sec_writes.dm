// The same path rule for the calls that write: text2file and the destination of fcopy, for a path inside, a path
// that does not exist yet, a sibling directory, a ".." that climbs out, and a symlinked directory.
var/list/P

/world/New()
	P = list("w1.txt", "newdir/w2.txt", "../wsx/w3.txt", "sub/../../w4.txt", "link/w5.txt", "sub/")
	for(var/i in 1 to P.len)
		spawn(i) put(i)
		spawn(i + 10) copy(i)
		spawn(i + 20) remove(i)
	spawn(40) del(world)

/proc/put(i)
	var/p = P[i]
	var/r = text2file("x", p)
	world.log << "text2file '[p]' -> [r]"

/proc/copy(i)
	var/p = P[i]
	var/r = fcopy("seed.txt", p)
	world.log << "fcopy to '[p]' -> [r]"

/proc/remove(i)
	var/p = P[i]
	var/r = fdel(p)
	world.log << "fdel '[p]' -> [r]"
