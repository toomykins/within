var/g = 3
var/gs = "abc"
/world/New()
	..()
	var/m = new /matrix(g, 0, 0, 0, g, 0)
	world.log << "m: [m:a] [m:e] [istype(m, /matrix)]"
	var/icon/I = new /icon()
	world.log << "I: [isicon(I)] [I.Width()]"
	var/regex/R = new /regex("a(b)c", "i")
	world.log << "R: [R.Find("xxABCxx")] [R.index] [R.match]"
	var/image/Im = image(null, null, "st")
	world.log << "Im: [Im.icon_state] [istype(Im, /image)]"
	world.log << "ref [ispath(/mob, /atom)] [copytext_char(gs, 2)] [md5(gs)]"
	var/list/sp = splittext("a,b,c", ",")
	world.log << "sp [sp.len] [rgb(g, 20, 30)] [text2path("/mob")]"
	world.log << "tp [typesof(/mob).len] [hascall(src, "New")]"
	var/turf/T = locate(1,1,1)
	world.log << "tf [T]"
	del(src)
