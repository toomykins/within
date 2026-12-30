// Driven by ui_host_test.cpp: a player leaves and comes back.


/world
	maxx = 3
	maxy = 3
	maxz = 1

/mob/New()
	world.log << "MOBNEW [ref(src)]"
	..()

/mob/Login()
	world.log << "LOGIN [ref(src)] key=[key]"
	..()

/mob/Logout()
	world.log << "LOGOUT [ref(src)] key=[key] client=[client ? 1 : 0]"
	..()
