/proc/out(t, v)
    world.log << "[t]: [isnull(v) ? "null" : istext(v) ? v : islist(v) ? json_encode(v) : "[v]"]"
/datum/a
    proc/none()
        return "ok"
    proc/two(x, y)
        return "[x],[y],[args.len]"
/proc/gtwo(x, y = 3)
    return "[x],[y],[args.len]"
/datum/op
    proc/operator<<(x)
        world.log << "called W[x]"
/datum/op2
    proc/operator>>(x)
        world.log << "called R[x]"
/datum/plain
/datum/opi
    var/v = 10
    proc/operator-(x)
        return args.len ? "bin[v - x]" : "un[-v]"
/datum/opi2
    var/v = 10
    proc/operator-()
        return "un[-v]"
/datum/z
    var/z
/obj/v1
    verb/ping()
        set name = "Ping Me"
    verb/pong()
    verb/same()
        set name = "Ping Me"
    proc/notverb()
/obj/v2
    verb/other()
/mob/m
    transform = matrix(1, 0, 4, 0, 1, 5)
    verb/mv()
/world/New()
    var/datum/a/D = new
    try
        out("named none", D.none(extra = 1))
    catch(var/exception/ex1)
        out("named none", "! " + ex1.name)
    try
        out("named two", D.two(x = 1))
    catch(var/exception/ex2)
        out("named two", "! " + ex2.name)
    try
        out("named two", D.two(y = 1))
    catch(var/exception/ex3)
        out("named two", "! " + ex3.name)
    try
        out("named two", D.two(y = 1, x = 2))
    catch(var/exception/ex4)
        out("named two", "! " + ex4.name)
    try
        out("named two", D.two(5, y = 1))
    catch(var/exception/ex5)
        out("named two", "! " + ex5.name)
    try
        out("named two", D.two(5, x = 1))
    catch(var/exception/ex6)
        out("named two", "! " + ex6.name)
    try
        out("named two", D.two(z = 1))
    catch(var/exception/ex7)
        out("named two", "! " + ex7.name)
    try
        out("named two", D.two(1, 2, z = 1))
    catch(var/exception/ex8)
        out("named two", "! " + ex8.name)
    try
        out("named g", gtwo(q = 1))
    catch(var/exception/ex9)
        out("named g", "! " + ex9.name)
    try
        out("named g", gtwo(y = 1))
    catch(var/exception/ex10)
        out("named g", "! " + ex10.name)
    try
        out("arglist", gtwo(arglist(list(1, "y" = 5))))
    catch(var/exception/ex11)
        out("arglist", "! " + ex11.name)
    try
        out("arglist", gtwo(arglist(list("q" = 5))))
    catch(var/exception/ex12)
        out("arglist", "! " + ex12.name)
    try
        out("arglist", D.two(arglist(list("q" = 5))))
    catch(var/exception/ex13)
        out("arglist", "! " + ex13.name)
    try
        out("arglist", D.none(arglist(list("q" = 5))))
    catch(var/exception/ex14)
        out("arglist", "! " + ex14.name)
    try
        out("arglist", D.none(arglist(list(5))))
    catch(var/exception/ex15)
        out("arglist", "! " + ex15.name)
    try
        out("arglist", D.none(5, 6))
    catch(var/exception/ex16)
        out("arglist", "! " + ex16.name)
    try
        out("call", call(/proc/gtwo)(arglist(list(y = "v"))))
    catch(var/exception/ex17)
        out("call", "! " + ex17.name)
    try
        out("call", call(/proc/gtwo)(y = "v"))
    catch(var/exception/ex18)
        out("call", "! " + ex18.name)
    try
        out("call", call(/proc/gtwo)(q = "v"))
    catch(var/exception/ex19)
        out("call", "! " + ex19.name)
    try
        out("call", call(D, "two")(y = "v"))
    catch(var/exception/ex20)
        out("call", "! " + ex20.name)
    try
        out("call", call(D, "two")(arglist(list(y = "v"))))
    catch(var/exception/ex21)
        out("call", "! " + ex21.name)
    try
        out("call", call(D, /datum/a/proc/two)(arglist(list(y = "v"))))
    catch(var/exception/ex22)
        out("call", "! " + ex22.name)
    try
        out("call", call(D, /datum/a/proc/two)(y = "v"))
    catch(var/exception/ex23)
        out("call", "! " + ex23.name)
    try
        out("call", call(D, "none")(y = "v"))
    catch(var/exception/ex24)
        out("call", "! " + ex24.name)
    try
        out("call", call("gtwo")(y = "v"))
    catch(var/exception/ex25)
        out("call", "! " + ex25.name)
    var/lib = "nolib/none"
    try
        out("lib", call(lib, "x")("hi"))
    catch(var/exception/ex26)
        out("lib", "! " + ex26.name)
    var/list/holder = list("nolib/none")
    try
        out("lib", call(holder[1], "x")("hi"))
    catch(var/exception/ex27)
        out("lib", "! " + ex27.name)
    var/datum/op/W = new
    var/datum/op2/R = new
    var/datum/plain/P = new
    var/got
    world.log << "- W << "
    try
        W << "ok"
    catch(var/exception/ex28)
        out("W << ", "! " + ex28.name)
    world.log << "- P << "
    try
        P << "ok"
    catch(var/exception/ex29)
        out("P << ", "! " + ex29.name)
    world.log << "- R << "
    try
        R << "ok"
    catch(var/exception/ex30)
        out("R << ", "! " + ex30.name)
    try
        out("got", got)
    catch(var/exception/ex31)
        out("got", "! " + ex31.name)
    world.log << "- P >> "
    try
        P >> got
    catch(var/exception/ex32)
        out("P >> ", "! " + ex32.name)
    try
        out("got", got)
    catch(var/exception/ex33)
        out("got", "! " + ex33.name)
    var/num = 5
    var/txt = "t"
    var/nul = null
    var/list/li = list(world.log)
    var/list/li0 = list()
    var/list/li5 = list(5, "x", null, P)
    var/obj/v1/O = new
    var/mob/m/M = new
    world.log << "- num <<"
    try
        num << "ok"
    catch(var/exception/ex34)
        out("num <<", "! " + ex34.name)
    world.log << "- txt <<"
    try
        txt << "ok"
    catch(var/exception/ex35)
        out("txt <<", "! " + ex35.name)
    world.log << "- nul <<"
    try
        nul << "ok"
    catch(var/exception/ex36)
        out("nul <<", "! " + ex36.name)
    world.log << "- li <<"
    try
        li << "ok"
    catch(var/exception/ex37)
        out("li <<", "! " + ex37.name)
    world.log << "- li0 <<"
    try
        li0 << "ok"
    catch(var/exception/ex38)
        out("li0 <<", "! " + ex38.name)
    world.log << "- li5 <<"
    try
        li5 << "ok"
    catch(var/exception/ex39)
        out("li5 <<", "! " + ex39.name)
    world.log << "- obj <<"
    try
        O << "ok"
    catch(var/exception/ex40)
        out("obj <<", "! " + ex40.name)
    world.log << "- mob <<"
    try
        M << "ok"
    catch(var/exception/ex41)
        out("mob <<", "! " + ex41.name)
    world.log << "- log << P"
    try
        world.log << P
    catch(var/exception/ex42)
        out("log << P", "! " + ex42.name)
    world.log << "- log << li5"
    try
        world.log << li5
    catch(var/exception/ex43)
        out("log << li5", "! " + ex43.name)
    world.log << "- log << li"
    try
        world.log << li
    catch(var/exception/ex44)
        out("log << li", "! " + ex44.name)
    world.log << "- li << P"
    try
        li << P
    catch(var/exception/ex45)
        out("li << P", "! " + ex45.name)
    world.log << "- li << world"
    try
        li << world
    catch(var/exception/ex46)
        out("li << world", "! " + ex46.name)
    world.log << "- mob << world"
    try
        M << world
    catch(var/exception/ex47)
        out("mob << world", "! " + ex47.name)
    world.log << "- mob << P"
    try
        M << P
    catch(var/exception/ex48)
        out("mob << P", "! " + ex48.name)
    world.log << "- mob << li"
    try
        M << li
    catch(var/exception/ex49)
        out("mob << li", "! " + ex49.name)
    world.log << "- mob << li5"
    try
        M << li5
    catch(var/exception/ex50)
        out("mob << li5", "! " + ex50.name)
    world.log << "- mob << 5"
    try
        M << 5
    catch(var/exception/ex51)
        out("mob << 5", "! " + ex51.name)
    world.log << "- mob << null"
    try
        M << null
    catch(var/exception/ex52)
        out("mob << null", "! " + ex52.name)
    world.log << "- mob << /obj"
    try
        M << /obj
    catch(var/exception/ex53)
        out("mob << /obj", "! " + ex53.name)
    world.log << "- world << world"
    try
        world << world
    catch(var/exception/ex54)
        out("world << world", "! " + ex54.name)
    world.log << "- log << world"
    try
        world.log << world
    catch(var/exception/ex55)
        out("log << world", "! " + ex55.name)
    world.log << "- M << output"
    world.log << "- li << output world"
    world.log << "- M << output world"
    world.log << "- li5 << output"
    world.log << "- P << browse"
    try
        P << browse("ok")
    catch(var/exception/ex56)
        out("P << browse", "! " + ex56.name)
    world.log << "- num << browse"
    try
        num << browse("ok")
    catch(var/exception/ex57)
        out("num << browse", "! " + ex57.name)
    world.log << "- num << output"
    world.log << "- nul << browse"
    try
        nul << browse("ok")
    catch(var/exception/ex58)
        out("nul << browse", "! " + ex58.name)
    world.log << "- li5 << browse"
    try
        li5 << browse("ok")
    catch(var/exception/ex59)
        out("li5 << browse", "! " + ex59.name)
    world.log << "- M << link"
    try
        M << link("ok")
    catch(var/exception/ex60)
        out("M << link", "! " + ex60.name)
    world.log << "- P << link"
    try
        P << link("ok")
    catch(var/exception/ex61)
        out("P << link", "! " + ex61.name)
    world.log << "- P << sound"
    try
        P << sound(null)
    catch(var/exception/ex62)
        out("P << sound", "! " + ex62.name)
    var/datum/opi/I = new
    try
        out("-x", -I)
    catch(var/exception/ex63)
        out("-x", "! " + ex63.name)
    try
        out("x-3", I - 3)
    catch(var/exception/ex64)
        out("x-3", "! " + ex64.name)
    var/datum/opi2/I2 = new
    try
        out("-x", -I2)
    catch(var/exception/ex65)
        out("-x", "! " + ex65.name)
    try
        out("x-3", I2 - 3)
    catch(var/exception/ex66)
        out("x-3", "! " + ex66.name)
    try
        out("-P", -P)
    catch(var/exception/ex67)
        out("-P", "! " + ex67.name)
    try
        out("-li", -li)
    catch(var/exception/ex68)
        out("-li", "! " + ex68.name)
    var/list/made = newlist(/datum/z{z = /obj}, /datum/z, /obj/v1)
    try
        out("newlist", "[made.len] [made[1]:z] [isnull(made[2]:z)]")
    catch(var/exception/ex69)
        out("newlist", "! " + ex69.name)
    try
        out("verb in", (/obj/v1/verb/ping in O.verbs))
    catch(var/exception/ex70)
        out("verb in", "! " + ex70.name)
    try
        out("verb in", (/obj/v1/verb/pong in O.verbs))
    catch(var/exception/ex71)
        out("verb in", "! " + ex71.name)
    try
        out("verb in", (/obj/v1/verb/same in O.verbs))
    catch(var/exception/ex72)
        out("verb in", "! " + ex72.name)
    try
        out("verb in", (/obj/v1/proc/notverb in O.verbs))
    catch(var/exception/ex73)
        out("verb in", "! " + ex73.name)
    try
        out("verb in", (/obj/v2/verb/other in O.verbs))
    catch(var/exception/ex74)
        out("verb in", "! " + ex74.name)
    try
        out("verb in", ("ping" in O.verbs))
    catch(var/exception/ex75)
        out("verb in", "! " + ex75.name)
    try
        out("verb find", O.verbs.Find(/obj/v1/verb/pong))
    catch(var/exception/ex76)
        out("verb find", "! " + ex76.name)
    try
        out("verbs", O.verbs.len)
    catch(var/exception/ex77)
        out("verbs", "! " + ex77.name)
    O.verbs += /obj/v2/verb/other
    try
        out("verb in", (/obj/v2/verb/other in O.verbs))
    catch(var/exception/ex78)
        out("verb in", "! " + ex78.name)
    try
        out("verbs", O.verbs.len)
    catch(var/exception/ex79)
        out("verbs", "! " + ex79.name)
    O.verbs += /obj/v2/verb/other
    try
        out("verbs", O.verbs.len)
    catch(var/exception/ex80)
        out("verbs", "! " + ex80.name)
    O.verbs -= /obj/v1/verb/ping
    try
        out("verbs", "[O.verbs.len] [/obj/v1/verb/ping in O.verbs] [/obj/v1/verb/same in O.verbs]")
    catch(var/exception/ex81)
        out("verbs", "! " + ex81.name)
    for(var/v in O.verbs)
        try
            out("verb", "[v] [v:name] [istext(v)] [ispath(v)]")
        catch(var/exception/ex82)
            out("verb", "! " + ex82.name)
    try
        O.verbs += 5
    catch(var/exception/ex83)
        out("verbs += 5", "! " + ex83.name)
    try
        O.verbs += "x"
    catch(var/exception/ex84)
        out("verbs += t", "! " + ex84.name)
    try
        O.verbs += /obj/v1/proc/notverb
    catch(var/exception/ex85)
        out("verbs += p", "! " + ex85.name)
    try
        out("verbs", O.verbs.len)
    catch(var/exception/ex86)
        out("verbs", "! " + ex86.name)
    try
        O.verbs += list(/obj/v1/verb/ping, /mob/m/verb/mv)
    catch(var/exception/ex87)
        out("verbs += list", "! " + ex87.name)
    try
        out("verbs", O.verbs.len)
    catch(var/exception/ex88)
        out("verbs", "! " + ex88.name)
    try
        O.verbs += typesof(/obj/v2/verb)
    catch(var/exception/ex89)
        out("verbs += type", "! " + ex89.name)
    try
        out("verbs", O.verbs.len)
    catch(var/exception/ex90)
        out("verbs", "! " + ex90.name)
    O.verbs.Cut()
    try
        out("verbs", O.verbs.len)
    catch(var/exception/ex91)
        out("verbs", "! " + ex91.name)
    O.verbs.Add(/obj/v1/verb/pong)
    try
        out("verbs", O.verbs.len)
    catch(var/exception/ex92)
        out("verbs", "! " + ex92.name)
    O.verbs.Remove(/obj/v1/verb/pong)
    try
        out("verbs", O.verbs.len)
    catch(var/exception/ex93)
        out("verbs", "! " + ex93.name)
    try
        O.verbs = list(/obj/v1/verb/pong)
    catch(var/exception/ex94)
        out("verbs =", "! " + ex94.name)
    try
        out("verbs", "[O.verbs.len] [(O.verbs.len ? O.verbs[1] : "")]")
    catch(var/exception/ex95)
        out("verbs", "! " + ex95.name)
    var/obj/v1/O2 = new
    try
        out("verbs2", O2.verbs.len)
    catch(var/exception/ex96)
        out("verbs2", "! " + ex96.name)
    var/mob/m/M2 = new
    try
        out("group", "[M.group.len] [length(M.group)]")
    catch(var/exception/ex97)
        out("group", "! " + ex97.name)
    M.group += M2
    try
        out("group", "[M.group.len] [M2 in M.group] [M in M2.group] [M in M.group]")
    catch(var/exception/ex98)
        out("group", "! " + ex98.name)
    try
        out("group2", "[M2.group.len]")
    catch(var/exception/ex99)
        out("group2", "! " + ex99.name)
    M.group -= M
    try
        out("group", "[M.group.len]")
    catch(var/exception/ex100)
        out("group", "! " + ex100.name)
    M.group += M
    try
        out("group", "[M.group.len]")
    catch(var/exception/ex101)
        out("group", "! " + ex101.name)
    M.group += O
    try
        out("group", "[M.group.len]")
    catch(var/exception/ex102)
        out("group", "! " + ex102.name)
    M.group += 5
    try
        out("group", "[M.group.len]")
    catch(var/exception/ex103)
        out("group", "! " + ex103.name)
    M.group += M2
    try
        out("group", "[M.group.len]")
    catch(var/exception/ex104)
        out("group", "! " + ex104.name)
    del(M2)
    try
        out("group", "[M.group.len]")
    catch(var/exception/ex105)
        out("group", "! " + ex105.name)
    var/matrix/im = initial(M.transform)
    try
        out("init xf", "[im] [im?.c]")
    catch(var/exception/ex106)
        out("init xf", "! " + ex106.name)
    try
        out("init xf", istype(im, /matrix))
    catch(var/exception/ex107)
        out("init xf", "! " + ex107.name)
    var/matrix/io = initial(O.transform)
    try
        out("init xf", "[io]")
    catch(var/exception/ex108)
        out("init xf", "! " + ex108.name)
    try
        out("init xf", isnull(io))
    catch(var/exception/ex109)
        out("init xf", "! " + ex109.name)
    M.transform = matrix(2, 0, 0, 0, 2, 0)
    try
        out("init xf", initial(M.transform):a)
    catch(var/exception/ex110)
        out("init xf", "! " + ex110.name)
    try
        out("ispath", ispath(/obj/v1, O))
    catch(var/exception/ex111)
        out("ispath", "! " + ex111.name)
    try
        out("ispath", ispath(/obj/v1, O2))
    catch(var/exception/ex112)
        out("ispath", "! " + ex112.name)
    try
        out("ispath", ispath(/obj/v1, M))
    catch(var/exception/ex113)
        out("ispath", "! " + ex113.name)
    try
        out("ispath", ispath(/obj/v1, "/obj"))
    catch(var/exception/ex114)
        out("ispath", "! " + ex114.name)
    try
        out("ispath", ispath(/obj/v1, null))
    catch(var/exception/ex115)
        out("ispath", "! " + ex115.name)
    try
        out("ispath", ispath(/obj/v1, 5))
    catch(var/exception/ex116)
        out("ispath", "! " + ex116.name)
    var/list/mixed = list("alpha", 7, O, "beta", null, M, P, /obj, "k" = 5, locate(1,1,1), li)
    var/s = ""
    for(var/x as text in mixed) s += "[x];"
    try
        out("as text", s)
    catch(var/exception/ex117)
        out("as text", "! " + ex117.name)
    s = ""
    for(var/x as num in mixed) s += "[x];"
    try
        out("as num", s)
    catch(var/exception/ex118)
        out("as num", "! " + ex118.name)
    s = ""
    for(var/x as text|num in mixed) s += "[x];"
    try
        out("as text|num", s)
    catch(var/exception/ex119)
        out("as text|num", "! " + ex119.name)
    s = ""
    for(var/x as color in mixed) s += "[x];"
    try
        out("as color", s)
    catch(var/exception/ex120)
        out("as color", "! " + ex120.name)
    s = ""
    for(var/x as command_text in mixed) s += "[x];"
    try
        out("as cmd", s)
    catch(var/exception/ex121)
        out("as cmd", "! " + ex121.name)
    s = ""
    for(var/x as message in mixed) s += "[x];"
    try
        out("as message", s)
    catch(var/exception/ex122)
        out("as message", "! " + ex122.name)
    s = ""
    for(var/x as null|obj in mixed) s += "[x];"
    try
        out("as null|obj", s)
    catch(var/exception/ex123)
        out("as null|obj", "! " + ex123.name)
    s = ""
    for(var/x as mob|obj in mixed) s += "[x];"
    try
        out("as mob|obj", s)
    catch(var/exception/ex124)
        out("as mob|obj", "! " + ex124.name)
    s = ""
    for(var/x as file in mixed) s += "[x];"
    try
        out("as file", s)
    catch(var/exception/ex125)
        out("as file", "! " + ex125.name)
    s = ""
    for(var/x as anything in mixed) s += "[x];"
    try
        out("as anything", s)
    catch(var/exception/ex126)
        out("as anything", "! " + ex126.name)
    s = ""
    for(var/x as text, y in mixed) s += "[x]=[y];"
    try
        out("as text, y", s)
    catch(var/exception/ex127)
        out("as text, y", "! " + ex127.name)
    var/al = "64"
    try
        out("rgb", rgb(255, 0, 128, al))
    catch(var/exception/ex128)
        out("rgb", "! " + ex128.name)
    al = 64
    try
        out("rgb", rgb(255, 0, 128, al))
    catch(var/exception/ex129)
        out("rgb", "! " + ex129.name)
    al = null
    try
        out("rgb", rgb(255, 0, 128, al))
    catch(var/exception/ex130)
        out("rgb", "! " + ex130.name)
    al = "x"
    try
        out("rgb", rgb(al, 0, al, al))
    catch(var/exception/ex131)
        out("rgb", "! " + ex131.name)
    al = O
    try
        out("rgb", rgb(255, al, 128, al))
    catch(var/exception/ex132)
        out("rgb", "! " + ex132.name)
    try
        out("rgb", rgb(255, 5, 128, alpha = al))
    catch(var/exception/ex133)
        out("rgb", "! " + ex133.name)
    var/bad = "/obj/nosuch"
    try
        out("new", new bad())
    catch(var/exception/ex134)
        out("new", "! " + ex134.name)
    bad = 5
    try
        out("new", new bad())
    catch(var/exception/ex135)
        out("new", "! " + ex135.name)
    bad = P
    try
        out("new", new bad())
    catch(var/exception/ex136)
        out("new", "! " + ex136.name)
    bad = null
    try
        out("new", new bad())
    catch(var/exception/ex137)
        out("new", "! " + ex137.name)
    bad = list(1)
    try
        out("new", new bad())
    catch(var/exception/ex138)
        out("new", "! " + ex138.name)
    var/list/cls = list("a" = /datum/z, /datum/z)
    try
        out("new list", new cls["a"])
    catch(var/exception/ex139)
        out("new list", "! " + ex139.name)
    try
        out("new list", new cls[2])
    catch(var/exception/ex140)
        out("new list", "! " + ex140.name)
    try
        out("new list", (new cls["a"])?.type)
    catch(var/exception/ex141)
        out("new list", "! " + ex141.name)
    del(src)
