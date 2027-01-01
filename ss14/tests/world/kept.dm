// The world embedded.py runs under `within_d -ss14`. It does what it is told through world.Topic().
/world
	name = "<b>Kept</b> Station"
	mob = /mob/player
	loop_checks = 0

/var/global/held = list()

#include "kept.dmm"

/obj/sign
	name = "sign"
	icon_state = "blank"

// What a thing of the map was made into must reach a player who comes after it
/obj/sign/New()
	..()
	if(y == 3)
		icon_state = "written"
		dir = 4
		pixel_x = 7
		pixel_y = -5

/world/New()
	..()
	var/seconds = text2num("[params["slow"]]")
	if(seconds)
		var/until = world.timeofday + seconds * 10
		var/turns = 0
		while(world.timeofday < until)
			turns++
	world.log << "UP [params["slow"]]"

/world/Topic(T)
	if(T == "status")
		var/players = 0
		for(var/client/C)
			players++
		return "players=[players]&map_name=Small+Place&gamestate=3&round_duration=90"
	var/list/told = params2list(T)
	var/what = told["what"]
	switch(told["do"])
		if("rename")
			world.name = what
		if("reboot")
			world.Reboot()
		if("shutdown")
			spawn(1)
				shutdown()
		if("shell")
			return "[shell(what)]"
		if("read")
			return file2text(what) || "nothing"
		if("grow")
			spawn(1)
				grow()
	return "done"

/proc/grow()
	while(1)
		for(var/i in 1 to 20)
			var/list/L = new(100000)
			held += list(L)
		sleep(1)

/mob/player/Login()
	..()
	world.log << "IN [key]|[client.address]|[client.connection]."

/mob/player/Logout()
	world.log << "OUT [key]."
	..()

/mob/player/verb/say(T as text)
	world << "SAID [key]: [T]"
	world.log << "SAID [key]: [T]"
