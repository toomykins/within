// Which paths a security level lets fexists() see: relative and absolute, "." and "..", a symlinked directory and
// symlinked file that lead outside, a sibling directory sharing the world directory's name as a prefix, and paths that
// do not exist yet.

var/list/P

/world/New()
	P = list("rel.txt", "./rel.txt", "sub/in.txt", "sub/../rel.txt", "sub/..", ".", "../ws/rel.txt", "../wsx/e.txt",
		"../outside.txt", "/dev/null", "link/x.txt", "fsym.txt", "..", "newdir/n.txt", "../wsx/new.txt",
		"link/newfile.txt", "", "sub/")
	for(var/i in 1 to P.len)
		spawn(i) probe(i)
	spawn(P.len + 5) del(world)

/proc/probe(i)
	var/p = P[i]
	var/r = fexists(p)
	world.log << "fexists '[p]' -> [r]"
