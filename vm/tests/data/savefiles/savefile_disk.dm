// /savefile kept on disk: a first run writes numbers, text, lists, directories and an object; a second run opens the
// same file and reads them back. The run is told apart by whether the "num" key is already there.
var/global/gpath = "within_savefile_probe.sav"
var/global/gkey = "num"

/datum/note
	var/who = "anon"
	var/n = 1
	var/list/tags = null
	New()
		world.log << "note New [who] [n]"
		..()

/proc/show(list/L)
	if(isnull(L)) return "null"
	var/s = "len=[L.len]:"
	for(var/x in L)
		s += " [x]"
	return s

/proc/showa(list/L)
	var/s = "len=[L.len]:"
	for(var/x in L)
		s += " [x]=[L[x]]"
	return s

/world/New()
	var/savefile/F = new(gpath)
	var/v = null
	F[gkey] >> v
	world.log << "name [F.name] cd [F.cd] first [isnull(v) ? "yes" : "no"]"
	world.log << "dir [show(F.dir)]"
	if(isnull(v))
		F["num"] << 5
		F["neg"] << -2.5
		F["str"] << "hi there"
		F["nul"] << null
		F["lst"] << list(1, "two", 3)
		F["alst"] << list("k" = 1, "j" = "v")
		F["deep/er/leaf"] << 42
		var/datum/note/N = new
		N.who = "me"
		N.n = 7
		F["obj"] << N
		F.cd = "/sub"
		F["inner"] << 7
		F.cd = "/"
		world.log << "wrote"
	else
		var/a
		var/b
		var/c
		var/d
		var/e
		var/g
		var/h
		F["neg"] >> a
		F["str"] >> b
		F["nul"] >> c
		F["lst"] >> d
		F["alst"] >> e
		F["deep/er/leaf"] >> g
		F["nosuch"] >> h
		world.log << "read [v] [a] [b] [isnull(c)] [show(d)] [showa(e)] [g] [isnull(h)]"
		var/datum/note/N
		F["obj"] >> N
		world.log << "obj [N ? "[N.type] [N.who] [N.n] [isnull(N.tags)]" : "null"]"
		F.cd = "/sub"
		var/i
		F["inner"] >> i
		world.log << "sub [F.cd] [i] [show(F.dir)]"
	F.cd = "/"
	world.log << "dir [show(F.dir)]"
	world.log << "export [json_encode(F.ExportText("/"))]"
	world.log << "export-num [json_encode(F.ExportText("/num"))]"
	world.log << "export-deep [json_encode(F.ExportText("/deep"))]"
	world.log << "export-none [json_encode(F.ExportText("/none"))]"
	del(F)
	del(src)
