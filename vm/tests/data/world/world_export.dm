

var/global/gu = null
var/global/gf = null

/proc/shape(r)
	if(isnull(r)) return "null"
	if(islist(r))
		var/list/L = r
		var/s = "list len=[L.len]"
		for(var/k in L)
			var/v = L[k]
			s += " [k]=[isnull(v) ? "null" : "[v]"]"
		return s
	return "[r] [istext(r) ? "text" : "other"]"

/world/New()
	var/list/urls = list("http://127.0.0.1:1/nope", "127.0.0.1:1", "", "not a url", "ftp://127.0.0.1:1/x", "http://", "http://127.0.0.1:1/nope?a=b&c=d", "http://localhost:1/", "https://127.0.0.1:1/x")
	for(var/u in urls)
		gu = u
		try
			world.log << "[u] -> [shape(world.Export(gu))]"
		catch(var/e)
			world.log << "[u] ERR [e:name]"
	gu = null
	world.log << "null -> [shape(world.Export(gu))]"
	gu = 12
	world.log << "12 -> [shape(world.Export(gu))]"
	gu = list("a")
	world.log << "list -> [shape(world.Export(gu))]"
	gu = "http://127.0.0.1:1/nope"
	gf = "within_export_probe.txt"
	world.log << "file -> [shape(world.Export(gu, gf))]"
	world.log << "persist -> [shape(world.Export(gu, null, 1))]"
	world.log << "clients -> [shape(world.Export(gu, null, 0, 1))]"
	world.log << "fexists [fexists(gf)]"
	var/list/r = world.Export(gu)
	world.log << "in [("CONTENT" in r)] [("STATUS" in r)] [r["STATUS"]] [isnull(r["CONTENT"])]"
	del(src)
