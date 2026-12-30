// winshow() and winclone() (0x10f, 0x10e) need a client: anything else is "bad client".
var/global/gn = "w"
var/global/gm = 1
var/global/gc = null
/mob/m1
/datum/dd
/world/New()
	var/mob/m1/M = new
	var/datum/dd/D = new
	var/list/cases = list("null","mob","num","str","list","datum","world")
	var/list/vals = list(null, M, 12, "x", list(1), D, world)
	for(var/i in 1 to 7)
		try
			winshow(vals[i], gn, gm)
			world.log << "winshow [cases[i]] ok"
		catch(var/e)
			world.log << "winshow [cases[i]] ERR [e:name]"
		try
			winshow(vals[i], gn)
			world.log << "winshow2 [cases[i]] ok"
		catch(var/e2)
			world.log << "winshow2 [cases[i]] ERR [e2:name]"
		try
			winclone(vals[i], gn, "nn")
			world.log << "winclone [cases[i]] ok"
		catch(var/e3)
			world.log << "winclone [cases[i]] ERR [e3:name]"
	try
		winshow(M, 12, 1)
		world.log << "win num name ok"
	catch(var/e5)
		world.log << "win num name ERR [e5:name]"
	try
		winclone(M, gn, 12)
		world.log << "winclone num ok"
	catch(var/e6)
		world.log << "winclone num ERR [e6:name]"
	try
		winclone(M, null, "n")
		world.log << "winclone null ok"
	catch(var/e7)
		world.log << "winclone null ERR [e7:name]"
	try
		winshow(M, null, 1)
		world.log << "winshow null ok"
	catch(var/e8)
		world.log << "winshow null ERR [e8:name]"
	del(src)
