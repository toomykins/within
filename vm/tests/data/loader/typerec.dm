// The compiled per-type defaults of the fused type record: maptext, its box, suffix, gender, appearance_flags. A
// subtype's record carries its parents' values.
/world
	mob = /mob/m0
	turf = /turf/tf
	area = /area/ar
	maxx = 2
	maxy = 2
	view = 3

/obj/base
/obj/mt
	maptext = "MT"
	maptext_width = 70
	maptext_height = 80
	maptext_x = 5
	maptext_y = -6
/obj/mt2
	maptext = "Other"
	maptext_width = 300
	maptext_height = 301
	maptext_x = -300
	maptext_y = 123
/obj/sf
	suffix = "SFX"
/obj/sf2
	suffix = "Zq"
/obj/gm
	gender = MALE
/obj/gf
	gender = FEMALE
/obj/gp
	gender = PLURAL
/obj/gn
	gender = NEUTER
/obj/af1
	appearance_flags = 1
/obj/af2
	appearance_flags = 2
/obj/af4
	appearance_flags = 4
/obj/af8
	appearance_flags = 8
/obj/af16
	appearance_flags = 16
/obj/af32
	appearance_flags = 32
/obj/af64
	appearance_flags = 64
/obj/af128
	appearance_flags = 128
/obj/af256
	appearance_flags = 256
/obj/af512
	appearance_flags = 512
/obj/af1024
	appearance_flags = 1024
/obj/af2048
	appearance_flags = 2048
/obj/af0
	appearance_flags = 0
/obj/afx
	appearance_flags = 21
/obj/mt/c1
/obj/mt/c2
	maptext_width = 99
/obj/mt/c3
	maptext = ""
/obj/sf/c1
/obj/gf/c1
/obj/gf/c2
	gender = NEUTER
/obj/af8/c1
/obj/af8/c2
	appearance_flags = 1
/obj/af8/c3
	appearance_flags = 0
/turf/tf
	appearance_flags = 2
	gender = MALE
	maptext = "T"
/area/ar
	maptext = "A"
	appearance_flags = 4
/mob/mf
	gender = FEMALE
	appearance_flags = 64
	suffix = "S"
/mob/m0

/proc/rd(o)
	world.log << "R [o:type] mt=[o:maptext] w=[o:maptext_width] h=[o:maptext_height] x=[o:maptext_x] y=[o:maptext_y] suf=[o:suffix] g=[o:gender] af=[o:appearance_flags]"
/world/New()
	..()
	for(var/t in typesof(/obj) + typesof(/mob))
		var/atom/o = new t
		rd(o)
	var/turf/T = locate(1, 1, 1)
	rd(T)
	rd(T.loc)
