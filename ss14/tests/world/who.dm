// The world identity.py checks: who its players are, what it keeps for them, and what it says of itself.
/world
	name = "<b>Who's</b>\nStation"
	status = "SECRET status"
	hub_password = "SECRET password"
	mob = /mob/player
	maxx = 5
	maxy = 5

/var/global/mobs = 0

/world/IsBanned(key, address, computer_id, type)
	world.log << "ASKED [key]|[address]|[computer_id]|[type]."
	if(fexists("ban-[ckey(key)]") || fexists("ban-[address]"))
		return list("message" = "stay away")

/world/Topic(T)
	if(T == "status")
		var/list/players = list()
		for(var/client/C)
			players += C.key
		var/list/said = list("version" = "SECRET version", "players" = players.len, "map_name" = "Small <i>Place</i>", "round_id" = "42")
		for(var/i in 1 to players.len)
			said["player[i]"] = "SECRET [players[i]]"
		return list2params(said)

/mob/player
	var/number

/mob/player/New()
	..()
	number = ++mobs

/mob/player/Login()
	..()
	var/savefile/F = new("saves/[ckey].sav")
	var/visits
	F["visits"] >> visits
	F["visits"] << ++visits
	if(findtext(ckey, "@"))
		joined()
	world.log << "IN [key]|[ckey]|[client.address]|[client.computer_id]|[client.connection]|mob [number]|visit [visits]."

// As SS13 games look up how old an account is
/mob/player/proc/joined()
	set waitfor = 0
	var/list/page = world.Export("http://www.byond.com/members/[key]?format=text")
	var/text = page && page["CONTENT"] ? file2text(page["CONTENT"]) : ""
	var/at = findtext(text, "joined") + 10
	world.log << "JOINED [key] [copytext(text, at, at + 10)]."

/mob/player/Logout()
	world.log << "OUT [key]."
	..()

/mob/player/verb/afresh()
	world.Reboot()
