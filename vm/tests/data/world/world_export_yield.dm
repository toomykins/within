// world.Export gives the other ready tasks a turn before it returns, for the address shapes that reach the network.
// Each call has a spawn(0) queued ahead of it; the printed count says whether the spawn ran before Export returned.
var/global/gu = null
var/global/gf = null
var/global/gn = 0

/proc/bump()
	gn++

/proc/try_export(label, a, b, c, d)
	gn = 0
	spawn(0) bump()
	world.Export(a, b, c, d)
	world.log << "[label] -> spawn ran first: [gn]"
	sleep(0)

/world/New()
	gu = "http://127.0.0.1:1/nope"
	try_export("http", gu)
	gu = "https://127.0.0.1:1/x"
	try_export("https", gu)
	gu = "http://"
	try_export("http bare", gu)
	gu = "http://localhost:1/"
	try_export("localhost", gu)
	gu = "127.0.0.1:1"
	try_export("host:port", gu)
	gu = "byond://127.0.0.1:1"
	try_export("byond", gu)
	gu = ""
	try_export("empty", gu)
	gu = "not a url"
	try_export("not a url", gu)
	gu = "ftp://127.0.0.1:1/x"
	try_export("ftp", gu)
	gu = null
	try_export("null", gu)
	gu = 12
	try_export("number", gu)
	gu = list("a")
	try_export("list", gu)
	gu = "http://127.0.0.1:1/nope"
	gf = "within_export_probe.txt"
	try_export("file", gu, gf)
	try_export("persist", gu, null, 1)
	try_export("clients", gu, null, 0, 1)
	del(src)
