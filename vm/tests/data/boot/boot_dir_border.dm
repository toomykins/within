// dir through a held object: what a new object has, what a write leaves, and a switch() on it. 0 is not a direction.
var/two = 2

/obj/vane
	proc/axis()
		switch(dir)
			if(NORTH, SOUTH)
				return "north-south"
			if(EAST, WEST)
				return "east-west"
			if(NORTHEAST, SOUTHWEST)
				return "rising"
		return "falling"
	proc/blow(wind)
		dir = wind
		shown()
	proc/shown()
		world.log << "vane [dir], [axis()]"
	big
		shown()
			..()
			world.log << "  big vane [dir], [axis()]"

/obj/roof
	var/obj/vane/top

/world/New()
	var/obj/roof/house = new
	house.top = new /obj/vane/big
	house.top.shown()
	for(var/wind in list(two * 2, two / 2, two * 5, two * 4 - 2, two - 2))
		house.top.blow(wind)
	house.dir = two + 6
	house.top.blow(house.dir)
	house.top.dir = two - 2
	world.log << "roof [house.dir], vane [house.top.dir]"
	del(src)
