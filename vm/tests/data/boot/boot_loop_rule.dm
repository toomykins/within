// Loop-check counting rule. Each f_* proc is one activation run by run(); the notice (or its absence) between
// BEGIN and END is the result. The observer reports gn at the moment it first runs (= at the trip, if one yields).
var/gn = 0
var/L = 1200000
var/N600 = 600000
var/tag = ""
var/obs_done = 0
var/list/biglist
var/list/mixed
var/datum/dd
var/list/dlist
var/list/dlist2
var/Z0 = 0

/proc/observer()
	if(obs_done) return
	obs_done = 1
	world.log << "  observer [tag] gn=[gn]"

/proc/nop()
	return

/proc/nop2()
	Z0++

/proc/runbg(n)
	gn = 0
	world.log << "BEGIN [n]"
	call("/proc/[n]")()
	world.log << "END [n] gn=[gn]"
	sleep(0)

/proc/runit(n)
	gn = 0
	tag = n
	obs_done = 0
	world.log << "BEGIN [n]"
	spawn(0) observer()
	call("/proc/[n]")()
	world.log << "END [n] gn=[gn]"
	sleep(0)
	sleep(0)

/proc/f_while()
	while(gn < L)
		gn++

/proc/f_forto()
	for(var/i = 1 to L)
		gn++

/proc/f_forsemi()
	for(var/i = 1; i <= L; i++)
		gn++

/proc/f_dowhile()
	do
		gn++
	while(gn < L)

/proc/f_forever_break()
	for(;;)
		if(gn >= L) break
		gn++

/proc/f_continue()
	while(gn < L)
		gn++
		continue

/proc/f_forlist()
	for(var/i in biglist)
		gn++

/proc/f_forlist_typed()
	for(var/datum/x in mixed)
		gn++

/proc/f_forworld()
	var/guard = 0
	while(gn < L && guard++ < 3000)
		for(var/obj/o in world)
			gn++

/proc/f_forlist_all_typed()
	for(var/datum/x in dlist)
		gn++

/proc/f_forlist_none_typed()
	while(gn < 700000)
		gn++
		for(var/mob/x in dlist2)
			Z0++

/proc/f_call_in_loop()
	while(gn < L)
		gn++
		nop()

/proc/callee_loop()
	var/i = 0
	while(i < N600)
		i++

/proc/f_callee_loop()
	for(var/k = 1 to 5)
		callee_loop()

/proc/f_two_600k()
	var/i = 0
	while(i < N600)
		i++
	i = 0
	while(i < N600)
		i++
	world.log << "  two loops done"

/proc/f_sleep0()
	while(gn < L)
		gn++
		if(gn % 1000 == 0) sleep(0)

/proc/f_sleep1()
	while(gn < L)
		gn++
		if(gn % 100000 == 0) sleep(1)

/proc/do_sleep()
	sleep(0)

/proc/f_callee_sleep()
	while(gn < L)
		gn++
		if(gn % 1000 == 0) do_sleep()

/proc/f_tickusage()
	var/x = 0
	while(gn < L)
		gn++
		x += world.tick_usage

/proc/f_ticksleep()
	while(gn < L)
		gn++
		if(gn % 1000 == 0 && world.tick_usage >= 0) sleep(0)

/proc/f_spawn_in_loop()
	while(gn < L)
		gn++
		spawn(0) nop()

/proc/f_bg1()
	set background = 1
	while(gn < L)
		gn++

/proc/f_bg0()
	set background = 0
	while(gn < L)
		gn++

/datum/bgtest
/datum/bgtest/proc/run_bg()
	set background = 1
	while(gn < L)
		gn++
/datum/bgtest/child/run_bg()
	while(gn < L)
		gn++
/datum/bgtest/proc/plain()
	while(gn < L)
		gn++
/datum/bgtest/child/plain()
	set background = 1
	while(gn < L)
		gn++

/proc/f_bg_parent()
	var/datum/bgtest/b = new
	b.run_bg()

/proc/f_bg_child_inherits()
	var/datum/bgtest/child/b = new
	b.run_bg()

/proc/f_bg_child_sets()
	var/datum/bgtest/child/b = new
	b.plain()

/proc/f_bg_parent_plain()
	var/datum/bgtest/b = new
	b.plain()

/proc/f_lc0()
	world.loop_checks = 0
	world.log << "  loop_checks now [world.loop_checks]"
	while(gn < L)
		gn++
	world.loop_checks = 1
	world.log << "  loop_checks now [world.loop_checks]"

/proc/f_lc_back_on()
	gn = 0
	while(gn < L)
		gn++

/proc/f_latch()
	while(gn < 1100000)
		gn++
	sleep(0)
	while(gn < 2300000)
		gn++

/proc/f_after_yield_budget()
	var/i = 0
	while(i < N600)
		i++
	sleep(0)
	i = 0
	while(i < N600)
		i++

/proc/f_yield_then_trip()
	var/i = 0
	while(i < N600)
		i++
	sleep(0)
	while(gn < L)
		gn++
		if(gn > 1100000) break

/proc/f_ifelse_body()
	while(gn < L)
		gn++
		if(gn % 3 == 0) Z0++
		else if(gn % 3 == 1) Z0--
		else Z0 += 2

/proc/f_text_in_loop()
	var/s = ""
	while(gn < L)
		gn++
		s = "[gn]"

/proc/fill()
	biglist = list()
	mixed = list()
	dd = new
	for(var/i = 1 to 1100000)
		biglist += i
		if(i % 1000 == 0) sleep(0)
	for(var/i = 1 to 400000)
		mixed += dd
		mixed += i
		if(i % 1000 == 0) sleep(0)
	dlist = list()
	for(var/i = 1 to 600000)
		dlist += dd
		if(i % 1000 == 0) sleep(0)
	dlist2 = list(1, 2, 3)
	for(var/i = 1 to 1000)
		new /obj(locate(1,1,1))
	world.log << "filled [biglist.len] [mixed.len]"

/world/New()
	..()
	world.maxx = 5
	world.maxy = 5
	world.maxz = 1
	world.log << "start loop_checks=[world.loop_checks]"
	fill()
	runit("f_while")
	runit("f_forto")
	runit("f_forsemi")
	runit("f_dowhile")
	runit("f_forever_break")
	runit("f_continue")
	runit("f_forlist")
	runit("f_forlist_typed")
	runit("f_forlist_all_typed")
	runit("f_forlist_none_typed")
	runit("f_forworld")
	runit("f_call_in_loop")
	runit("f_callee_loop")
	runit("f_two_600k")
	runit("f_sleep0")
	runit("f_sleep1")
	runit("f_callee_sleep")
	runit("f_tickusage")
	runit("f_ticksleep")
	runit("f_spawn_in_loop")
	runbg("f_bg1")
	runit("f_bg0")
	runbg("f_bg_parent")
	runbg("f_bg_child_inherits")
	runbg("f_bg_child_sets")
	runit("f_bg_parent_plain")
	runit("f_latch")
	runit("f_after_yield_budget")
	runit("f_yield_then_trip")
	runit("f_ifelse_body")
	runit("f_text_in_loop")
	runit("f_lc0")
	runit("f_lc_back_on")
	world.log << "ALL DONE"
	del(world)
