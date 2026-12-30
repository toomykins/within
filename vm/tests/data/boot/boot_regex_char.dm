var/gs = "xxabcxxabc"
/world/New()
	var/regex/R = regex("abc")
	var/p = R.Find_char(gs)
	world.log << "find_char [p] [R.index] [R.match]"
	p = R.Find_char(gs, p + 1)
	world.log << "find_char2 [p]"
	var/r2 = R.Replace_char(gs, "Z")
	world.log << "replace_char [r2]"
	world.log << "find [R.Find(gs)] replace [R.Replace(gs, "Y")]"
	del(src)
