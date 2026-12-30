

/var/gs1 = "#FFAA00"
/var/gs2 = "#fFaA0b"
/var/gs3 = "red"
/var/gs4 = "#abc"
/var/gs5 = "#FFAA0080"
/var/gp1 = -32771
/var/gp2 = 40000
/var/gp3 = 32768
/var/gp4 = -32768
/var/gp5 = -32767
/var/gp6 = 3.7
/var/gs6 = "notacolor"
/var/gs7 = ""
/var/gs8 = "#12"
/var/gs9 = "#12345"
/var/gs10 = "RED"
/var/gs11 = "#FFAA00FF"
/var/gs12 = "#ffaa00cc"
/var/gs13 = "Navy Blue"
/var/gs14 = "#GGGGGG"
/var/gx1 = 40000
/var/gx2 = -40000
/var/gx3 = 12.6
/var/ga1 = 300
/var/ga2 = -5
/var/ga3 = 100.6
/var/gl1 = 3.5
/var/gl2 = 1000000
/obj/o
	icon = 'a1.dmi'
	icon_state = "floor"

/obj/pl
	icon = 'a1.dmi'
	plane = -32771
	color = "#FFAA00"
/obj/pl/sub
	plane = 40000
	color = "RED"

/proc/show(label, v)
	world.log << "[label]: [isnull(v) ? "null" : "[v]"]"

/world/New()
	var/obj/o/A = new
	A.color = gs1
	show("color1", A.color)
	A.color = gs2
	show("color2", A.color)
	A.color = gs3
	show("color3", A.color)
	A.color = gs4
	show("color4", A.color)
	A.color = gs5
	show("color5", A.color)
	A.color = gs6
	show("color notacolor", A.color)
	A.color = gs7
	show("color empty", A.color)
	A.color = gs8
	show("color #12", A.color)
	A.color = gs9
	show("color #12345", A.color)
	A.color = gs10
	show("color RED", A.color)
	A.color = gs11
	show("color #FFAA00FF", A.color)
	A.color = gs12
	show("color #ffaa00cc", A.color)
	A.color = gs13
	show("color Navy Blue", A.color)
	A.color = gs14
	show("color #GGGGGG", A.color)
	A.color = null
	show("color null", A.color)
	A.pixel_z = gx1
	show("pixel_z 40000", A.pixel_z)
	A.pixel_w = gx2
	show("pixel_w -40000", A.pixel_w)
	A.pixel_x = gx3
	show("pixel_x 12.6", A.pixel_x)
	A.plane = gp1
	show("plane -32771", A.plane)
	A.plane = gp2
	show("plane 40000", A.plane)
	A.plane = gp3
	show("plane 32768", A.plane)
	A.plane = gp4
	show("plane -32768", A.plane)
	A.plane = gp5
	show("plane -32767", A.plane)
	A.plane = gp6
	show("plane 3.7", A.plane)
	A.plane = 0
	A.plane += gp1
	show("plane += -32771", A.plane)
	A.pixel_x = gx1
	show("pixel_x 40000", A.pixel_x)
	A.pixel_x = gx2
	show("pixel_x -40000", A.pixel_x)
	A.pixel_y = gx3
	show("pixel_y 12.6", A.pixel_y)
	A.alpha = ga1
	show("alpha 300", A.alpha)
	A.alpha = ga2
	show("alpha -5", A.alpha)
	A.alpha = ga3
	show("alpha 100.6", A.alpha)
	A.layer = gl1
	show("layer 3.5", A.layer)
	A.layer = gl2
	show("layer 1e6", A.layer)
	var/image/I = image('a1.dmi', "floor")
	I.plane = gp1
	show("image plane -32771", I.plane)
	I.color = gs1
	show("image color", I.color)
	var/mutable_appearance/M = new
	M.plane = gp1
	show("ma plane -32771", M.plane)
	M.color = gs1
	show("ma color", M.color)
	var/obj/pl/P = new
	show("default plane", P.plane)
	show("default color", P.color)
	var/obj/pl/sub/Q = new
	show("sub plane", Q.plane)
	show("sub color", Q.color)
	del(world)
