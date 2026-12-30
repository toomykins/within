// The desc a type compiles in rides its type record next to the name: inherited, overridden, set to "", unset
// (null) and on every atom kind; read directly, through vars and through initial().
world
	maxx = 2
	maxy = 2
	maxz = 1
	turf = /turf/t

obj/crate
	name = "crate"
	desc = "A sturdy crate."
obj/crate/sub
obj/crate/sub2
	desc = "Other."
obj/crate/sub3
	desc = ""
obj/plain
obj/onlydesc
	desc = "Only desc."
obj/named
	name = "named thing"
obj/withicon
	icon = 'a1.dmi'
	desc = "Iconed."
turf/t
	desc = "A floor."
mob/m
	desc = "A mob."
area/a
	desc = "An area."

/world/New()
	..()
	for (var/T in list(/obj/crate, /obj/crate/sub, /obj/crate/sub2, /obj/crate/sub3, /obj/plain, /obj/onlydesc, /obj/named, /obj/withicon, /mob/m, /area/a))
		var/atom/A = new T
		world.log << "[T]: desc=\[[A.desc]\] null=[isnull(A.desc)] name=[A.name] vars=\[[A.vars["desc"]]\] init=\[[initial(A.desc)]\]"
	var/turf/t/tt = locate(1,1,1)
	world.log << "turf desc=\[[tt.desc]\]"
	world.log << "DONE"
