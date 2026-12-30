// `F << x` on a file() and `world.log = file(...)`: what is appended and when, the directories a write creates, what
// a list or a datum writes, a file with no name, log lines and runtime errors in a redirected world.log, and the
// refusals at each level. Each step runs in its own proc so a violation ends only that step.
var/N = 5
var/G = "fo/a.txt"

/obj/thing
	name = "widget"

/world/New()
	spawn(1) basic()
	spawn(2) kinds()
	spawn(3) nodir()
	spawn(4) nameless()
	spawn(5) relog()
	spawn(7) back()
	spawn(40) del(world)

/proc/show(p)
	world.log << "[p]: [json_encode(file2text(p))]"

/proc/basic()
	var/F = file(G)
	F << "hello"
	show(G)
	F << "second"
	text2file("t2f", G)
	F << "after t2f"
	var/F2 = file(G)
	F2 << "via F2"
	show(G)

/proc/kinds()
	var/F = file("fo/k.txt")
	var/list/L = list(1, "a")
	var/obj/thing/T = new
	F << "text"
	F << N
	F << 1.5
	F << null
	F << L
	F << T
	F << "a[N]b"
	show("fo/k.txt")

/proc/nodir()
	world.log << "before [fexists("fo/deep/er/n.txt")]"
	var/F = file("fo/deep/er/n.txt")
	F << "x"
	show("fo/deep/er/n.txt")
	var/D = file("sub/")
	D << "to a directory"
	world.log << "dir done"

/proc/nameless()
	var/F = file("")
	F << "no name"
	F << N
	F << list(1)
	world.log << list(1, 2)
	world.log << new /obj/thing
	world.log << null
	world.log << 4.5

/proc/relog()
	text2file("seed", "fo/w.log")
	world.log = file("fo/w.log")
	world.log << "to w.log"
	world.log << N
	world.log << list(1)
	world.log << null
	err()
	world.log = file("fo/w.log")
	world.log << "again"
	world.log = file("fo/lg/w2.log")
	world.log << "w2"

/proc/err()
	var/z = 1 / (N - 5)

/proc/back()
	world.log = null
	world.log << "back on the log"
	show("fo/w.log")
	show("fo/lg/w2.log")
