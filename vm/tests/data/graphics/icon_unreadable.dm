// An icon of a file that is there and holds no picture, and of one that is not there.
/proc/show(what, icon/I)
	world.log << "[what] [isicon(I)] w=[I.Width()] h=[I.Height()] states=[length(icon_states(I))] px=[isnull(I.GetPixel(1, 1))]"
/proc/try_file(path)
	try
		var/icon/I = icon(file(path))
		show(path, I)
		I.Scale(8, 8)
		show("[path] scaled", I)
		I.Blend("#ff0000", ICON_ADD)
		show("[path] blended", I)
		show("[path] new", new/icon(file(path)))
	catch(var/exception/E)
		world.log << "[path] error [E.name]"
/world/New()
	..()
	text2file("no picture", "unreadable.txt")
	text2file("no picture either", "unreadable.png")
	try_file("unreadable.txt")
	try_file("unreadable.png")
	try_file("not_there.png")
	fdel("unreadable.txt")
	fdel("unreadable.png")
	shutdown()
