// Every built-in that reaches the disk, once each, on a path inside the world directory. At -ultrasafe each is a
// runtime error (the database and icon ones inside the built-in's own proc, so the caller goes on); at -safe and
// -trusted each works. length() of a file() is a stat and is allowed everywhere. Fewer than 20 errors.
var/list/N = list("file2text", "flist", "text2file", "fcopy src", "fcopy dst", "fdel", "md5", "fcopy_rsc", "file <<",
	"savefile", "ExportText", "ImportText", "database new", "database Open", "icon", "world.log", "length")

/world/New()
	for(var/i in 1 to N.len)
		spawn(i) op(i)
	spawn(40) del(world)

/proc/op(i)
	var/r
	switch(i)
		if(1)
			r = length(file2text("rel.txt"))
		if(2)
			r = length(flist("sub/"))
		if(3)
			r = text2file("x", "t2f.txt")
		if(4)
			r = fcopy("rel.txt", "cp1.txt")
		if(5)
			r = fcopy("seed.txt", "cp2.txt")
		if(6)
			r = fdel("del.txt")
		if(7)
			r = length(md5(file("rel.txt")))
		if(8)
			r = "[fcopy_rsc("rel.txt")]"
		if(9)
			var/F = file("fw.txt")
			F << "hello"
			r = 1
		if(10)
			var/savefile/S = new("s1.sav")
			r = 1
		if(11)
			var/savefile/S = new()
			S["a"] << 5
			S.ExportText("/", file("et.txt"))
			r = 1
		if(12)
			var/savefile/S = new()
			S.ImportText("/", file("rel.txt"))
			r = 1
		if(13)
			var/database/D = new("d1.db")
			r = 1
		if(14)
			var/database/D = new()
			D.Open("d2.db")
			r = 1
		if(15)
			var/icon/I = icon("ic.dmi")
			r = "[I]"
		if(16)
			world.log = file("wl.log")
			world.log = null
			r = 1
		if(17)
			r = length(file("rel.txt"))
	world.log << "[N[i]] -> [r]"
