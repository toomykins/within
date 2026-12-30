var/g = 1
/obj/t
	verb/drop_v()
		set name = "Drop it"
		set category = "Test"
		world.log << "verb drop_v [g]"
		src.drop_it()
		return
	proc/drop_it(x = 1)
		set name = "Drop it"
		set category = "Test"
		world.log << "proc drop_it [x]"
		return 7
	proc/pick_p(x = 1)
		set name = "Pick it"
		world.log << "proc pick_p [x]"
	verb/pick_v()
		set name = "Pick it"
		world.log << "verb pick_v"
		src.pick_p(g + 1)
/obj/t
	verb/only_v()
		set name = "Only V"
		world.log << "only_v"
	proc/callv()
		src.only_v()
		only_v()
/world/New()
	var/obj/t/T = new()
	T.drop_v()
	T.pick_v()
	world.log << "r [T.drop_it(g)]"
	T.callv()
	del(src)
