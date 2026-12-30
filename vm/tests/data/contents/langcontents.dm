/proc/out(t, v)
    world.log << "[t]: [isnull(v) ? "null" : istext(v) ? v : islist(v) ? json_encode(v) : "[v]"]"
/world/maxx = 5
/world/maxy = 2
/world/maxz = 1
/world/turf = /turf/t
/world/area = /area/a
var/tr = ""
/proc/N(datum/x)
    if(isnull(x)) return "null"
    return istype(x, /atom) ? x:nn : "[x]"
/atom/var/nn = "?"
/atom/Enter(atom/movable/A, old)
    tr += " [nn].Enter([N(A)])"
    return ..()
/atom/Exit(atom/movable/A, new_)
    tr += " [nn].Exit([N(A)])"
    return ..()
/atom/Entered(atom/movable/A, old)
    tr += " [nn].Entered([N(A)],[N(old)])"
/atom/Exited(atom/movable/A, new_)
    tr += " [nn].Exited([N(A)],[N(new_)])"
/atom/movable/Move()
    tr += " Move"
    return ..()
/atom/movable/Cross(A)
    tr += " [nn].Cross"
    return 1
/turf/t
/area/a
    nn = "A"
/area/b
    nn = "B"
/obj/o
/obj/item
/obj/item/Del()
    tr += " Del [nn]"
    ..()
/obj/ref
    Enter()
        tr += " refuse"
        return 0
/proc/say(l)
    world.log << "[l]:[tr]"
    tr = ""
/proc/C(atom/A)
    . = ""
    for(var/atom/x in A.contents) . += "[x.nn],"
/world/New()
    var/n = 0
    for(var/turf/T in world)
        T.nn = "T[T.x][T.y]"
    var/obj/o/A = new
    A.nn = "boxA"
    var/obj/o/B = new
    B.nn = "boxB"
    var/obj/ref/R = new
    R.nn = "ref"
    var/list/I = list()
    for(n = 1 to 6)
        var/obj/item/i = new
        i.nn = "i[n]"
        I += i
    var/obj/item/i1 = I[1]
    var/obj/item/i2 = I[2]
    var/obj/item/i3 = I[3]
    var/turf/T1 = locate(1,1,1)
    var/turf/T2 = locate(2,1,1)
    var/area/b/AB = new
    say("start")
    try
        A.contents += i1
    catch(var/exception/ex1)
        out("st", "! " + ex1.name)
    say("+= i1 [N(i1.loc)]")
    try
        A.contents += i1
    catch(var/exception/ex2)
        out("st", "! " + ex2.name)
    say("+= i1 again [C(A)]")
    try
        A.contents += list(i2, i3, null, i2)
    catch(var/exception/ex3)
        out("st", "! " + ex3.name)
    say("+= list [C(A)]")
    try
        B.contents += i1
    catch(var/exception/ex4)
        out("st", "! " + ex4.name)
    say("B+= i1 [C(A)] [C(B)]")
    try
        B.contents.Add(i2, i3)
    catch(var/exception/ex5)
        out("st", "! " + ex5.name)
    say("B Add [C(A)] [C(B)]")
    try
        B.contents -= i1
    catch(var/exception/ex6)
        out("st", "! " + ex6.name)
    say("B-= i1 [N(i1.loc)] [C(B)]")
    try
        B.contents -= A
    catch(var/exception/ex7)
        out("st", "! " + ex7.name)
    say("B-= other [N(A.loc)] [C(B)]")
    try
        out("Remove", B.contents.Remove(i2, A))
    catch(var/exception/ex8)
        out("Remove", "! " + ex8.name)
    say("Remove [N(i2.loc)] [C(B)]")
    try
        out("Remove none", B.contents.Remove(A))
    catch(var/exception/ex9)
        out("Remove none", "! " + ex9.name)
    try
        B.contents = list(i1, i2)
    catch(var/exception/ex10)
        out("st", "! " + ex10.name)
    say("B= [C(B)] i3 [N(i3.loc)]")
    try
        B.contents = i3
    catch(var/exception/ex11)
        out("st", "! " + ex11.name)
    say("B= i3 [C(B)]")
    try
        B.contents = null
    catch(var/exception/ex12)
        out("st", "! " + ex12.name)
    say("B= null [C(B)] [N(i3.loc)]")
    try
        B.contents = list(i1, 5, i2)
    catch(var/exception/ex13)
        out("st", "! " + ex13.name)
    say("B= bad [C(B)]")
    try
        B.contents = list(i1, i2, i3)
    catch(var/exception/ex14)
        out("st", "! " + ex14.name)
    var/list/L = B.contents
    try
        A.contents += i1
    catch(var/exception/ex15)
        out("st", "! " + ex15.name)
    say("held [L.len] [C(B)]")
    try
        L += i1
    catch(var/exception/ex16)
        out("st", "! " + ex16.name)
    say("L += i1 [L.len] [C(B)] [C(A)]")
    try
        L -= i1
    catch(var/exception/ex17)
        out("st", "! " + ex17.name)
    say("L -= i1 [L.len] [C(B)] [N(i1.loc)]")
    try
        out("same", B.contents == L)
    catch(var/exception/ex18)
        out("same", "! " + ex18.name)
    try
        L = B.contents + i1
    catch(var/exception/ex19)
        out("st", "! " + ex19.name)
    say("plus [L.len] [C(B)]")
    try
        B.contents |= i1
    catch(var/exception/ex20)
        out("st", "! " + ex20.name)
    say("|= [C(B)]")
    try
        B.contents |= list(i1, A)
    catch(var/exception/ex21)
        out("st", "! " + ex21.name)
    say("|= [C(B)]")
    try
        B.contents &= list(i1, i2)
    catch(var/exception/ex22)
        out("st", "! " + ex22.name)
    say("&= [C(B)]")
    try
        B.contents ^= list(i1, i3)
    catch(var/exception/ex23)
        out("st", "! " + ex23.name)
    say("^= [C(B)]")
    try
        B.contents.Cut()
    catch(var/exception/ex24)
        out("Cut", "! " + ex24.name)
    say("Cut [C(B)]")
    try
        B.contents = list(i1, i2, i3)
    catch(var/exception/ex25)
        out("st", "! " + ex25.name)
    say("reset")
    try
        B.contents.Cut(2, 3)
    catch(var/exception/ex26)
        out("Cut2", "! " + ex26.name)
    say("Cut2 [C(B)] [N(i2.loc)]")
    try
        B.contents.Insert(1, i2)
    catch(var/exception/ex27)
        out("Insert", "! " + ex27.name)
    say("Insert [C(B)]")
    try
        B.contents.len = 1
    catch(var/exception/ex28)
        out("len", "! " + ex28.name)
    say("len [C(B)]")
    try
        B.contents.len = 9
    catch(var/exception/ex29)
        out("len", "! " + ex29.name)
    say("len [C(B)]")
    try
        B.contents.len--
    catch(var/exception/ex30)
        out("len", "! " + ex30.name)
    say("len [C(B)]")
    try
        B.contents.RemoveAll(i1)
    catch(var/exception/ex31)
        out("RemoveAll", "! " + ex31.name)
    say("RemoveAll [C(B)]")
    try
        B.contents += B
    catch(var/exception/ex32)
        out("self", "! " + ex32.name)
    say("self [C(B)]")
    try
        A.contents += B
    catch(var/exception/ex33)
        out("st", "! " + ex33.name)
    try
        B.contents += A
    catch(var/exception/ex34)
        out("cycle", "! " + ex34.name)
    say("cycle [C(B)] [C(A)]")
    try
        B.contents += 5
    catch(var/exception/ex35)
        out("num", "! " + ex35.name)
    try
        B.contents += "x"
    catch(var/exception/ex36)
        out("text", "! " + ex36.name)
    try
        B.contents += null
    catch(var/exception/ex37)
        out("nul", "! " + ex37.name)
    try
        B.contents += T1
    catch(var/exception/ex38)
        out("turf", "! " + ex38.name)
    try
        B.contents += AB
    catch(var/exception/ex39)
        out("area", "! " + ex39.name)
    try
        B.contents += list(5, i1)
    catch(var/exception/ex40)
        out("list", "! " + ex40.name)
    say("bad [C(B)]")
    try
        R.contents += i1
    catch(var/exception/ex41)
        out("st", "! " + ex41.name)
    say("refusing [C(R)]")
    try
        T1.contents += i1
    catch(var/exception/ex42)
        out("st", "! " + ex42.name)
    say("T1 += [C(T1)]")
    try
        T1.contents.Add(i2)
    catch(var/exception/ex43)
        out("st", "! " + ex43.name)
    say("T1 Add [C(T1)]")
    try
        T2.contents += i1
    catch(var/exception/ex44)
        out("st", "! " + ex44.name)
    say("T2 += [C(T1)] [C(T2)]")
    try
        T2.contents -= i1
    catch(var/exception/ex45)
        out("st", "! " + ex45.name)
    say("T2 -= [C(T2)] [N(i1.loc)]")
    try
        T2.contents = list(i1, i2)
    catch(var/exception/ex46)
        out("st", "! " + ex46.name)
    say("T2 = [C(T1)] [C(T2)]")
    try
        T2.contents = list()
    catch(var/exception/ex47)
        out("st", "! " + ex47.name)
    say("T2 = empty [C(T1)] [C(T2)] [N(i1.loc)]")
    try
        T2.contents.Cut()
    catch(var/exception/ex48)
        out("T2 Cut", "! " + ex48.name)
    try
        AB.contents += T1
    catch(var/exception/ex49)
        out("st", "! " + ex49.name)
    say("AB += T1 [C(AB)]")
    try
        AB.contents.Add(T2, i2)
    catch(var/exception/ex50)
        out("st", "! " + ex50.name)
    say("AB += T2 i2 [C(AB)] [N(i2.loc)]")
    try
        AB.contents -= i2
    catch(var/exception/ex51)
        out("st", "! " + ex51.name)
    say("AB -= i2 [C(AB)] [N(i2.loc)]")
    try
        AB.contents -= T2
    catch(var/exception/ex52)
        out("AB -=", "! " + ex52.name)
    say("AB -= T2 [C(AB)] [N(T2.loc)]")
    try
        AB.contents += 5
    catch(var/exception/ex53)
        out("AB bad", "! " + ex53.name)
    try
        AB.contents.Add("x")
    catch(var/exception/ex54)
        out("AB bad", "! " + ex54.name)
    try
        AB.contents += AB
    catch(var/exception/ex55)
        out("AB bad", "! " + ex55.name)
    try
        AB.contents -= i2
    catch(var/exception/ex56)
        out("AB -= inner", "! " + ex56.name)
    AB.contents += T2
    try
        AB.contents.Cut()
    catch(var/exception/ex57)
        out("AB cut", "! " + ex57.name)
    say("AB cut [C(AB)] [N(T1.loc)] [N(T2.loc)] [N(i2.loc)]")
    AB.contents += T1
    try
        AB.contents.Remove(T1)
    catch(var/exception/ex58)
        out("AB rem", "! " + ex58.name)
    say("AB rem [C(AB)] [N(T1.loc)]")
    try
        AB.contents.Cut()
    catch(var/exception/ex59)
        out("AB Cut", "! " + ex59.name)
    say("AB cut [C(AB)] [N(T1.loc)]")
    try
        AB.contents = list(T1)
    catch(var/exception/ex60)
        out("AB =", "! " + ex60.name)
    say("AB = [C(AB)] [N(T1.loc)]")
    try
        world.contents.Cut()
    catch(var/exception/ex61)
        out("world", "! " + ex61.name)
    say("world")
    try
        A.contents = list(i1)
    catch(var/exception/ex62)
        out("st", "! " + ex62.name)
    i1 = null
    I = null
    try
        A.contents = list()
    catch(var/exception/ex63)
        out("st", "! " + ex63.name)
    say("dropped [C(A)]")
    var/mob/M = new
    M.nn = "mob"
    try
        M.contents += i2
    catch(var/exception/ex64)
        out("st", "! " + ex64.name)
    say("mob [C(M)]")
    try
        out("ret", B.contents.Insert(1, i2))
    catch(var/exception/ex65)
        out("ret", "! " + ex65.name)
    try
        out("ret", B.contents.Insert(1))
    catch(var/exception/ex66)
        out("ret", "! " + ex66.name)
    try
        out("ret", B.contents.RemoveAll(i2))
    catch(var/exception/ex67)
        out("ret", "! " + ex67.name)
    try
        out("ret", B.contents.Add(i2))
    catch(var/exception/ex68)
        out("ret", "! " + ex68.name)
    try
        out("ret", B.contents.Cut(3))
    catch(var/exception/ex69)
        out("ret", "! " + ex69.name)
    try
        out("ret", B.contents.Cut(5))
    catch(var/exception/ex70)
        out("ret", "! " + ex70.name)
    M.contents += i2
    try
        out("locs", i2.locs.len)
    catch(var/exception/ex71)
        out("locs", "! " + ex71.name)
    say("locs [N(i2.loc)]")
    try
        out("find", M.contents.Find(i2))
    catch(var/exception/ex72)
        out("find", "! " + ex72.name)
    try
        out("copy", length(M.contents.Copy()))
    catch(var/exception/ex73)
        out("copy", "! " + ex73.name)
    try
        out("splice", M.contents.Splice(1, 0))
    catch(var/exception/ex74)
        out("splice", "! " + ex74.name)
    say("splice [C(M)]")
    try
        out("swap", M.contents.Swap(1, 1))
    catch(var/exception/ex75)
        out("swap", "! " + ex75.name)
    try
        out("assoc", M.contents["a"])
    catch(var/exception/ex76)
        out("assoc", "! " + ex76.name)
    try
        out("assoc", M.contents[i2])
    catch(var/exception/ex77)
        out("assoc", "! " + ex77.name)
    del(src)
