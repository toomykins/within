// The world abitest checks: it reports what reached it in chat.
world
	name = "bridge abi"
	maxx = 15
	maxy = 11
	view = 3
	turf = /turf/floor
	mob = /mob/player

turf
	icon = 'test.dmi'
	icon_state = "floor"
turf/floor
	name = "floor"
	Click(location, control, params)
		world << "TURF [x],[y] shift [params2list(params)["shift"]]"
turf/wall
	name = "wall"
	density = 1
	opacity = 1

obj
	icon = 'test.dmi'
	icon_state = "player"
obj/crate
	name = "crate"
	layer = 3.5
	pixel_x = 5
	pixel_y = -3
	color = "#ff8000"
	alpha = 128
	dir = 4
	Click()
		world << "CLICK [src.type] icon [params2list(args[3])["icon-x"]]"
	MouseDown()
		world << "DOWN [src.type]"
	MouseUp()
		world << "UP [src.type]"
	MouseDrag(atom/over, turf/start, turf/end)
		world << "DRAG [src.type] from [start.x],[start.y] onto [over ? "[over.type] at [end.x],[end.y]" : "nothing"]"
	MouseDrop(atom/over, turf/start, turf/end, control, onto, params)
		world << "DROP [src.type] from [start.x],[start.y] onto [over ? "[over.type] at [end.x],[end.y]" : "nothing"] [params2list(params)["button"]]"
	verb/kick()
		set src in view()
		world << "KICKED [src.type]"
	verb/lick()
		set src in view(1)
		world << "LICKED [src.type]"
obj/low
	name = "low"
	plane = -98 + FLOAT_PLANE
obj/made
	name = "made"
	New()
		var/icon/I = new('test.dmi', "player")
		I.Blend(rgb(255, 0, 0), ICON_MULTIPLY)
		icon = I
obj/far
	name = "far"
obj/lurker
	name = "lurker"
area/dark
	luminosity = 0
obj/dancer
	name = "dancer"
obj/board
	name = "board"
	pixel_x = 4
obj/badge
	name = "badge"
	pixel_x = 3
	plane = 2
obj/mask
	name = "mask"
obj/button
	name = "button"
	icon_state = "hat"
	pixel_y = 5
	Click()
		world << "PRESSED"
obj/hud
	name = "hud"
	screen_loc = "2,1"
	layer = 20

datum/tongue
	var/name = "Sol Common"
	var/id = 12
datum/plain

mob/player
	name = "player"
	icon = 'test.dmi'
	icon_state = "player"
	Login()
		loc = locate(8, 6, 1)
		var/obj/hud/H = new
		H.vis_contents += new /obj/button
		client.screen += H
		var/image/I = image('test.dmi', locate(/obj/board) in world, "hat")
		I.name = "note"
		I.pixel_y = 8
		client.images += I
		I = image('test.dmi', locate(/obj/mask) in world, "floor")
		I.name = "disguise"
		I.override = 1
		client.images += I
		I = image('test.dmi', locate(6, 8, 1), "hat")
		I.name = "mark"
		client.images += I
		src << "hello <b>bridge</b>"
		src << browse_rsc('test.dmi', "pic.png")
		var/icon/built = new('test.dmi', "player")
		built.Blend(rgb(100, 255, 255), ICON_MULTIPLY)
		src << browse_rsc(fcopy_rsc(built), "built.png")
		src << ftp('test.dmi', "kept.dmi")
		page_file("sign.txt", "one")
		page_file("notice.txt", "one")
		src << browse("<html><body><img src='sign.txt'><img src='notice.txt'></body></html>", "window=signs")
		page_file("sign.txt", "two")
		page_file("notice.txt", "two")
		src << browse("<html><body><h2>Page</h2><img src='pic.png'><p><a href='byond://?src=\ref[src];go=1'>link</a></p></body></html>", "window=page;size=320x240")
	proc/page_file(name, text)
		fdel("page_file.txt")
		text2file(text, "page_file.txt")
		src << browse_rsc(fcopy_rsc("page_file.txt"), name)
	Topic(href, href_list)
		world << "TOPIC [href_list["go"]]"
	Stat()
		statpanel("Status")
		stat("Health", "100%")
		stat("Crate", locate(/obj/crate) in world)
		statpanel("Other")
		stat("Second", "tab")
	Move()
		. = ..()
		world << "MOVE [x],[y]"
	verb/poke(obj/O as obj in view())
		world << "POKE [O.type]"
	verb/label(obj/O as obj in view(), t as text)
		set category = "Zoo"
		world << "LABEL [O.type] [t]"
	verb/choose(k as anything in shelf, n as num)
		world << "CHOSE [k] [n + 1]"
		if(istype(k, /datum/tongue)) world << "TONGUE [k:id]"
	var/list/shelf = list("two words", "it's", "third", "third", 7, null, "", "'quoted", new /datum/tongue, new /datum/plain, /obj/crate, list(1))
	verb/query()
		world << "EXISTS [winexists(src, "chat")] [winexists(src, "absent")] end"
		world << "GET [winget(src, "chat", "size")]"
		src << output("a&b", "chat:output")
	verb/ask()
		world << "ALERT [alert(src, "Which one?", "Question", "Red", "Blue")]"
		world << "TEXT [input(src, "Your name?", "Name", "nobody") as text]"
		world << "NUM [1 + input(src, "How many?", "Count", 5) as num]"
		var/list/L = list()
		for(var/obj/O in world)
			if(O.x) L += O
		var/obj/pick = input(src, "Which object?", "Pick") as null|anything in L
		world << "PICK [pick ? pick.type : "nothing"]"
		var/none = input(src, "Cancel me", "Cancel") as null|text
		world << "NONE [isnull(none)]"
	verb/attach(t as text, f as file, n as null|num)
		world << "ATTACH [t] [f] [length(f)] [isnull(n)]"
	verb/attach_icon(i as icon)
		world << "ICON [i] [isicon(i)]"
	verb/ask_file()
		var/f = input(src, "Which file?", "File") as file
		world << "FILE [f] [f ? file2text(f) : "none"]"
	verb/ask_no_file()
		world << "NOFILE [isnull(input(src, "Which icon?", "Icon") as null|icon)]"
	verb/noise()
		src << sound('beep.wav', 1, 0, 5, 50)
		src << sound('beep.wav', 1, 0, 6, 100)
		var/sound/S = sound('beep.wav', 1, 0, 7, 100)
		S.frequency = 16000
		S.x = -4
		S.falloff = 2
		src << S
		src << sound(null, 0, 0, 6)
		S = sound('beep.wav', 1, 0, 5, 20)
		S.status = SOUND_UPDATE
		src << S
	verb/dance()
		var/obj/dancer/D = locate() in world
		flick("floor", D)
		D.pixel_x = 10
		animate(D, pixel_x = 110, time = 100, loop = -1, easing = SINE_EASING|EASE_IN)
		animate(pixel_x = 10, time = 5)
	verb/popup()
		world << "POPUP [winexists(src, "page")] end"
		src << browse(null, "window=page")
		world << "CLOSED [winexists(src, "page")] end"
		page_file("notice.txt", "three")
		src << browse("<html><body><img src='notice.txt'></body></html>", "window=notices")
	verb/wave()
		for(var/image/I in client.images)
			if(I.name == "note")
				animate(I, pixel_y = 24, time = 100)
			else
				client.images -= I
		var/turf/T = locate(6, 9, 1)
		T.vis_contents.Cut()
	verb/lights()
		var/area/dark/A = locate() in world
		A.luminosity = 1
	verb/say_it(t as text)
		world << "SAID [t]"
	verb/shout(t as text)
		world << "SHOUT [t]"
		var/obj/crate/C = locate() in world
		del(C)

client/AllowUpload(filename, filelength)
	return filename != "deny.txt"

world/New()
	..()
	var/obj/crate/C = new(locate(10, 6, 1))
	C.overlays += "hat"
	new /obj/far(locate(14, 6, 1))
	var/area/dark/A = new
	A.contents += locate(11, 3, 1)
	new /obj/lurker(locate(11, 3, 1))
	new /obj/dancer(locate(9, 8, 1))
	new /obj/low(locate(6, 5, 1))
	var/obj/low/F = new(locate(6, 4, 1))
	F.name = "filtered"
	F.filters += filter(type="outline", size=2, color="#ff000080")
	F.filters += filter(type="alpha", x=3, render_source="*mask", flags=MASK_INVERSE)
	F.filters += filter(type="ripple", x=1, y=-2, size=3, repeat=4, radius=5, falloff=0.5)
	F.filters += filter(type="color", color=list(0,1,0, 1,0,0, 0,0,1))
	F.filters += filter(type="alpha", icon='test.dmi')
	new /obj/mask(locate(10, 9, 1))
	var/obj/board/B = new(locate(10, 8, 1))
	var/obj/badge/G = new
	G.vis_contents += new /obj/button
	B.vis_contents += G
	var/turf/T = locate(6, 9, 1)
	T.vis_contents += G
	new /obj/made(locate(6, 6, 1))
	new /turf/wall(locate(7, 7, 1))

/mob/verb/afresh()
	world.Reboot()

/mob/verb/whoami()
	src << "ME [key] [ckey] [client.address] [client.computer_id] [client.connection] [client.byond_version]"

/mob/verb/begone()
	del(client)
