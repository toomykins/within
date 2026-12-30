/proc/out(t, v)
    world.log << "[t]: [isnull(v) ? "null" : istext(v) ? v : islist(v) ? json_encode(v) : "[v]"]"
/obj/o
    var/k = 1
/datum/d
/proc/J(v)
    if(istype(v, /alist)) return "A" + json_encode(v)
    return json_encode(v)
/proc/spl(list/base, a, b, n, x, y, z)
    var/list/L = base.Copy()
    var/r
    try
        switch(n)
            if(-2) r = L.Splice()
            if(-1) r = L.Splice(a)
            if(0) r = L.Splice(a, b)
            if(1) r = L.Splice(a, b, x)
            if(2) r = L.Splice(a, b, x, y)
            if(3) r = L.Splice(a, b, x, y, z)
    catch(var/exception/e)
        return "! [e.name] / [J(L)]"
    return "[J(r)] / [J(L)]"
/proc/cut(over, list/L, b, i)
    var/r
    try
        if(over) r = values_cut_over(L, b, i)
        else r = values_cut_under(L, b, i)
    catch(var/exception/e)
        return "! [e.name] / [J(L)]"
    return "[J(r)] / [J(L)]"
/world/New()
    var/list/B = list("a", "b", "c", "d", "e")
    for(var/a in list(null, 0, 1, 2, 3, 5, 6, 7, 9, -1, -2, -5, -6, -9, 2.7, "x"))
        for(var/b in list(null, 0, 1, 3, 6, 7, -1, -2, -9, 3.9))
            world.log << "S [J(a)] [J(b)]: [spl(B, a, b, 0)] | [spl(B, a, b, 2, 1, 2)]"
    try
        out("s-2", spl(B, 1, 1, -2))
    catch(var/exception/ex1)
        out("s-2", "! " + ex1.name)
    try
        out("s-1", spl(B, 2, 1, -1))
    catch(var/exception/ex2)
        out("s-1", "! " + ex2.name)
    try
        out("s-1", spl(B, -2, 1, -1))
    catch(var/exception/ex3)
        out("s-1", "! " + ex3.name)
    try
        out("list arg", spl(B, 2, 3, 3, list(7, list(8), "z"), null, "q"))
    catch(var/exception/ex4)
        out("list arg", "! " + ex4.name)
    try
        out("assoc", spl(list("a" = 1, "b" = 2, "c" = 3), 2, 3, 1, list("x" = 9)))
    catch(var/exception/ex5)
        out("assoc", "! " + ex5.name)
    try
        out("assoc dup", spl(list("a" = 1, "b" = 2, "c" = 3), 2, 3, 1, "a"))
    catch(var/exception/ex6)
        out("assoc dup", "! " + ex6.name)
    try
        out("alist", spl(alist("a" = 1, "b" = 2, "c" = 3), 2, 3, 1, "x"))
    catch(var/exception/ex7)
        out("alist", "! " + ex7.name)
    try
        out("alist1", spl(alist("a" = 1, "b" = 2, "c" = 3), 1, 0, 0))
    catch(var/exception/ex8)
        out("alist1", "! " + ex8.name)
    try
        out("empty", spl(list(), 1, 0, 1, "x"))
    catch(var/exception/ex9)
        out("empty", "! " + ex9.name)
    var/list/self = list(1, 2, 3)
    var/obj/o/O = new
    var/obj/o/P = new
    var/obj/o/Q = new
    O.contents += P
    try
        O.contents.Splice(1, 2, Q)
    catch(var/exception/ex10)
        out("cont", "! " + ex10.name)
    try
        out("cont", "[O.contents.len] [P.loc == O] [Q.loc == O]")
    catch(var/exception/ex11)
        out("cont", "! " + ex11.name)
    try
        O.overlays.Splice(1, 2, Q)
    catch(var/exception/ex12)
        out("ov", "! " + ex12.name)
    try
        out("ov", O.overlays.len)
    catch(var/exception/ex13)
        out("ov", "! " + ex13.name)
    try
        O.verbs.Splice(1, 2, Q)
    catch(var/exception/ex14)
        out("verbs", "! " + ex14.name)
    try
        O.vars.Splice(1, 2, Q)
    catch(var/exception/ex15)
        out("vars", "! " + ex15.name)
    try
        args.Splice(1, 2, Q)
    catch(var/exception/ex16)
        out("args", "! " + ex16.name)
    try
        out("ins", list(1,2).Insert(2))
    catch(var/exception/ex17)
        out("ins", "! " + ex17.name)
    try
        out("ins0", list(1,2).Insert())
    catch(var/exception/ex18)
        out("ins0", "! " + ex18.name)
    try
        out("ins0", list(1,2).Swap(1))
    catch(var/exception/ex19)
        out("ins0", "! " + ex19.name)
    try
        out("ins0", list(1,2).Find())
    catch(var/exception/ex20)
        out("ins0", "! " + ex20.name)
    try
        out("cut", list(1,2).Cut(-1))
    catch(var/exception/ex21)
        out("cut", "! " + ex21.name)
    try
        out("copy", list(1,2,3).Copy(-1))
    catch(var/exception/ex22)
        out("copy", "! " + ex22.name)
    try
        out("copy", list(1,2,3).Copy(1,-1))
    catch(var/exception/ex23)
        out("copy", "! " + ex23.name)
    var/datum/d/D = new
    for(var/lim in list(null, 0, 1, 2, -1, "1", 1#INF))
        for(var/i in list(null, 0, 1, "", "x"))
            for(var/ov in 0 to 1)
                world.log << "C [J(lim)] [J(i)] [ov]: [cut(ov, list("a" = 1, "b" = 2, "c", "d" = 0, "e" = -1, "f" = "2", "g" = null, 5, 0), lim, i)] | [cut(ov, alist("a" = 1, "b" = 2, 7 = 0, "e" = -1, "f" = "2", "g" = null), lim, i)]"
    for(var/ov in 0 to 1)
    try
        out("obj", cut(1, list("x" = D, "b" = 9), 1))
    catch(var/exception/ex24)
        out("obj", "! " + ex24.name)
    var/list/nested = list(list(1, 2), D, alist("a" = 1), "s", 5, null)
    try
        out("find list", nested.Find(list(1, 2)))
    catch(var/exception/ex25)
        out("find list", "! " + ex25.name)
    try
        out("find list2", nested.Find(list(1, 3)))
    catch(var/exception/ex26)
        out("find list2", "! " + ex26.name)
    try
        out("find alist", nested.Find(alist("a" = 1)))
    catch(var/exception/ex27)
        out("find alist", "! " + ex27.name)
    try
        out("in", list(1, 2) in nested)
    catch(var/exception/ex28)
        out("in", "! " + ex28.name)
    try
        out("in", alist("a" = 1) in nested)
    catch(var/exception/ex29)
        out("in", "! " + ex29.name)
    nested -= list(1, 2)
    try
        out("rem", nested)
    catch(var/exception/ex30)
        out("rem", "! " + ex30.name)
    try
        nested.Remove(list(list(1, 2)))
    catch(var/exception/ex31)
        out("rem", "! " + ex31.name)
    try
        out("rem", nested)
    catch(var/exception/ex32)
        out("rem", "! " + ex32.name)
    try
        out("remall", nested.RemoveAll(alist("a" = 1)))
    catch(var/exception/ex33)
        out("remall", "! " + ex33.name)
    try
        out("rem", nested)
    catch(var/exception/ex34)
        out("rem", "! " + ex34.name)
    var/list/sw = list("a" = null, "b" = null)
    sw -= sw
    try
        out("self", sw)
    catch(var/exception/ex35)
        out("self", "! " + ex35.name)
    sw["q"] = null
    try
        out("self", sw)
    catch(var/exception/ex36)
        out("self", "! " + ex36.name)
    sw = list("a" = 1)
    sw -= "a"
    try
        out("assoc then empty", sw)
    catch(var/exception/ex37)
        out("assoc then empty", "! " + ex37.name)
    sw += 5
    try
        out("assoc then plain", sw)
    catch(var/exception/ex38)
        out("assoc then plain", "! " + ex38.name)
    sw = list("a" = 1)
    sw.Cut()
    try
        out("cut", sw)
    catch(var/exception/ex39)
        out("cut", "! " + ex39.name)
    sw = list("a" = null)
    try
        out("null", sw)
    catch(var/exception/ex40)
        out("null", "! " + ex40.name)
    sw = list("a" = 1)
    sw["a"] = null
    try
        out("null", sw)
    catch(var/exception/ex41)
        out("null", "! " + ex41.name)
    sw = list("a" = 1, "b")
    sw -= "a"
    try
        out("rest", sw)
    catch(var/exception/ex42)
        out("rest", "! " + ex42.name)
    var/alist/al = alist("a" = 1)
    al[D] = 2
    var/list/li = list("a" = 1)
    li[D] = 2
    li["z"] = D
    var/alist/av = alist("v" = D, "w" = D)
    var/list/plain = list(D, D, 1)
    del(D)
    try
        out("alist del", al)
    catch(var/exception/ex43)
        out("alist del", "! " + ex43.name)
    try
        out("alist val", av)
    catch(var/exception/ex44)
        out("alist val", "! " + ex44.name)
    try
        out("plain", plain)
    catch(var/exception/ex45)
        out("plain", "! " + ex45.name)
    for(var/m in 1 to 6)
        for(var/kind in 1 to 2)
            var/list/S = kind == 1 ? list("a" = 1, "b" = 2, "c" = 3) : alist("a" = 1, "b" = 2, "c" = 3)
            var/out = ""
            for(var/k, v in S)
                out += "[k]=[v];"
                if(out == "a=1;")
                    switch(m)
                        if(1) S["b"] = 99
                        if(2) S -= "b"
                        if(3) S["d"] = 4
                        if(4) if(kind == 1) S.len = 1
                        if(5) S = list()
                        if(6) S = null
            try
                out("iter [m] [kind]", out)
            catch(var/exception/ex46)
                out("iter [m] [kind]", "! " + ex46.name)
    var/out = ""
    for(var/k, v in list(1, 2, "x" = 5, null))
        out += "[k]=[v];"
    try
        out("iter", out)
    catch(var/exception/ex47)
        out("iter", "! " + ex47.name)
    out = ""
    for(var/k, v in O.vars)
        if(k == "k")
            O.k = 7
            out += "[k]=[v];"
    try
        out("iter vars", out)
    catch(var/exception/ex48)
        out("iter vars", "! " + ex48.name)
    try
        O.contents[1] = 5
    catch(var/exception/ex49)
        out("ro", "! " + ex49.name)
    try
        O.contents["x"] = 5
    catch(var/exception/ex50)
        out("ro", "! " + ex50.name)
    try
        O.verbs[1] = 5
    catch(var/exception/ex51)
        out("ro", "! " + ex51.name)
    try
        O.overlays[1] = 5
    catch(var/exception/ex52)
        out("ro", "! " + ex52.name)
    try
        O.contents[9] = 5
    catch(var/exception/ex53)
        out("ro", "! " + ex53.name)
    try
        world.contents[1] = 5
    catch(var/exception/ex54)
        out("ro", "! " + ex54.name)
    var/obj/o/b1 = new
    var/obj/o/b2 = new
    var/obj/o/i1 = new
    try
        out("w", (i1 in world.contents))
    catch(var/exception/ex55)
        out("w", "! " + ex55.name)
    b1.contents += i1
    try
        out("c", "[i1.loc == b1] [i1.locs.len] [b1.contents.len]")
    catch(var/exception/ex56)
        out("c", "! " + ex56.name)
    b2.contents += i1
    try
        out("c", "[i1.loc == b2] [i1 in b1.contents] [i1 in b2.contents]")
    catch(var/exception/ex57)
        out("c", "! " + ex57.name)
    b2.contents -= i1
    try
        out("c", "[i1.loc]")
    catch(var/exception/ex58)
        out("c", "! " + ex58.name)
    b2.contents = list(i1)
    try
        out("c", "[i1.loc == b2]")
    catch(var/exception/ex59)
        out("c", "! " + ex59.name)
    b2.contents = null
    try
        out("c", "[i1.loc == b2]")
    catch(var/exception/ex60)
        out("c", "! " + ex60.name)
    try
        b2.contents += "x"
    catch(var/exception/ex61)
        out("c", "! " + ex61.name)
    try
        b2.contents += b2
    catch(var/exception/ex62)
        out("c", "! " + ex62.name)
    try
        b2.contents.Add(i1, b1)
    catch(var/exception/ex63)
        out("c", "! " + ex63.name)
    try
        out("c", "[i1.loc == b2] [b1.loc == b2]")
    catch(var/exception/ex64)
        out("c", "! " + ex64.name)
    try
        b1.contents |= i1
    catch(var/exception/ex65)
        out("c", "! " + ex65.name)
    try
        out("c", "[i1.loc == b2] [b1.loc == b2]")
    catch(var/exception/ex66)
        out("c", "! " + ex66.name)
    try
        b2.contents.Cut()
    catch(var/exception/ex67)
        out("c", "! " + ex67.name)
    try
        out("c", "[i1.loc == b2] [b1.loc == b2]")
    catch(var/exception/ex68)
        out("c", "! " + ex68.name)
    try
        b2.contents.len = 0
    catch(var/exception/ex69)
        out("c", "! " + ex69.name)
    try
        b2.contents.Insert(1, i1)
    catch(var/exception/ex70)
        out("c", "! " + ex70.name)
    try
        out("c", "[i1.loc == b2] [b1.loc == b2]")
    catch(var/exception/ex71)
        out("c", "! " + ex71.name)
    del(src)
