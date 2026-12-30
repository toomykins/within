/proc/out(t, v)
    world.log << "[t]: [isnull(v) ? "null" : istext(v) ? v : islist(v) ? json_encode(v) : "[v]"]"
/datum/a
    var/n = 1
    var/v = 2
    var/list/l = list(1,2)
    proc/get()
        return "[src.n]/[v]"
/world/New()
    var/datum/a/A = new
    var/datum/a/p = &A
    try
        out("p.n", p.n)
    catch(var/exception/ex1)
        out("p.n", "! " + ex1.name)
    try
        p.n = 5
    catch(var/exception/ex2)
        out("p.n=", "! " + ex2.name)
    try
        out("A.n", A.n)
    catch(var/exception/ex3)
        out("A.n", "! " + ex3.name)
    try
        p.v += 5
    catch(var/exception/ex4)
        out("p.v+=", "! " + ex4.name)
    try
        out("A.v", "[A.v] [p.v]")
    catch(var/exception/ex5)
        out("A.v", "! " + ex5.name)
    try
        p.v++
    catch(var/exception/ex6)
        out("p.v++", "! " + ex6.name)
    try
        out("A.v", "[A.v] [p.v]")
    catch(var/exception/ex7)
        out("A.v", "! " + ex7.name)
    try
        out("p.l[2]", p.l[2])
    catch(var/exception/ex8)
        out("p.l[2]", "! " + ex8.name)
    try
        out("p.get", p.get())
    catch(var/exception/ex9)
        out("p.get", "! " + ex9.name)
    try
        out("p?.n", p?.n)
    catch(var/exception/ex10)
        out("p?.n", "! " + ex10.name)
    try
        out("p.type", p.type)
    catch(var/exception/ex11)
        out("p.type", "! " + ex11.name)
    var/k = "v"
    try
        out("vars", p.vars[k])
    catch(var/exception/ex12)
        out("vars", "! " + ex12.name)
    var/nu
    var/datum/a/pn = &nu
    try
        out("pn.n", pn.n)
    catch(var/exception/ex13)
        out("pn.n", "! " + ex13.name)
    try
        out("pn?.n", pn?.n)
    catch(var/exception/ex14)
        out("pn?.n", "! " + ex14.name)
    try
        pn.n = 3
    catch(var/exception/ex15)
        out("pn.n=", "! " + ex15.name)
    try
        out("pn.get", pn.get())
    catch(var/exception/ex16)
        out("pn.get", "! " + ex16.name)
    try
        out("pn?.get", pn?.get())
    catch(var/exception/ex17)
        out("pn?.get", "! " + ex17.name)
    try
        out("pn[1]", pn[1])
    catch(var/exception/ex18)
        out("pn[1]", "! " + ex18.name)
    try
        pn[1] = 4
    catch(var/exception/ex19)
        out("pn[1]=", "! " + ex19.name)
    try
        out("call", call(p, "get")())
    catch(var/exception/ex20)
        out("call", "! " + ex20.name)
    try
        out("call", call(p, /datum/a/proc/get)())
    catch(var/exception/ex21)
        out("call", "! " + ex21.name)
    try
        out("istype", "[istype(p)] [istype(p, /datum/a)] [ispointer(p)]")
    catch(var/exception/ex22)
        out("istype", "! " + ex22.name)
    for(var/x in p)
        try
            out("in", x)
        catch(var/exception/ex23)
            out("in", "! " + ex23.name)
    var/list/L = list(5, 6)
    var/pl = &L
    for(var/x in pl)
        try
            out("in", x)
        catch(var/exception/ex24)
            out("in", "! " + ex24.name)
    try
        out("in", (5 in pl))
    catch(var/exception/ex25)
        out("in", "! " + ex25.name)
    try
        pl += 4
    catch(var/exception/ex26)
        out("pl+=", "! " + ex26.name)
    try
        out("L", json_encode(L))
    catch(var/exception/ex27)
        out("L", "! " + ex27.name)
    try
        out("pl.Copy", json_encode(pl:Copy()))
    catch(var/exception/ex28)
        out("pl.Copy", "! " + ex28.name)
    try
        out("pl.len", pl:len)
    catch(var/exception/ex29)
        out("pl.len", "! " + ex29.name)
    try
        pl:len = 1
    catch(var/exception/ex30)
        out("pl:len", "! " + ex30.name)
    try
        out("L", json_encode(L))
    catch(var/exception/ex31)
        out("L", "! " + ex31.name)
    del(src)
