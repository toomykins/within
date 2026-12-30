// Driven by ui_host_test.cpp, which plays a client through vm::Host: every call below reaches the host, and the
// questions park the proc until the host answers.
var/gtext = "text"

mob/proc/tell()
	src << "hi"
	src << browse("<p>", "window=w")
	src << browse(null, "window=w")
	src << browse_rsc(file("f.txt"), "f")
	src << output("v", "c.d")
	src << link("http://x")
	winset(src, "c", "a=b")
	winclone(src, "window", "p")
	winshow(src, "p", 0)
	winshow(src, "p")
	world.log << "exists [winexists(src, "p")]"

mob/proc/ask()
	world.log << "before"
	var/r = winget(src, "map", "size;pos")
	world.log << "winget [r]"
	var/a = alert(src, "Sure?", "T", "Yes", "No")
	world.log << "alert [a]"
	var/n = input(src, "N?", "T", 3) as num
	world.log << "num [n]"
	var/t = input(src, "Pick") in list("x", "y")
	world.log << "pick [t]"
	world.log << "done"

mob/proc/shifted()
	var/a = alert("shifted", "T", "A")
	var/t = input("shifted", "T", "dd") as text
	world.log << "shifted [a] [t]"

mob/proc/nobody()
	var/a = alert(null, "m", "T", "First")
	var/t = input(null, "m", "T", "dd") as text
	world.log << "nobody [a] [t]"

mob/proc/twice()
	var/r = winget(src, "map", "size")
	world.log << "twice [r]"

world/New()
	..()
	world.log << "up"
