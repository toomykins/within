/world/New()
	var/savefile/S = new()
	var/list/d = S.dir
	world.log << "dir [isnull(d)] [d.len] [d.Find("base")]"
	d.Add("base")
	world.log << "after [S.dir.len] [S.dir.Find("base")]"
	del(src)
