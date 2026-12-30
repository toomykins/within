/proc/out(t, v)
    world.log << "[t]: [isnull(v) ? "null" : istext(v) ? v : islist(v) ? json_encode(v) : "[v]"]"
/world/New()
    var/alist/A = alist("a" = 1, "b" = 2)
    var/alist/B = alist("b" = 9, "c" = 3)
    try
        out("+", json_encode(A + B))
    catch(var/exception/ex1)
        out("+", "! " + ex1.name)
    try
        out("|", json_encode(A | B))
    catch(var/exception/ex2)
        out("|", "! " + ex2.name)
    try
        out("&", json_encode(A & B))
    catch(var/exception/ex3)
        out("&", "! " + ex3.name)
    try
        out("-", json_encode(A - B))
    catch(var/exception/ex4)
        out("-", "! " + ex4.name)
    try
        out("^", json_encode(A ^ B))
    catch(var/exception/ex5)
        out("^", "! " + ex5.name)
    try
        out("+l", json_encode(A + list("b" = 9, "d" = 4)))
    catch(var/exception/ex6)
        out("+l", "! " + ex6.name)
    try
        out("+l2", json_encode(A + list("b", "d")))
    catch(var/exception/ex7)
        out("+l2", "! " + ex7.name)
    try
        out("|l", json_encode(A | list("b" = 9, "d" = 4)))
    catch(var/exception/ex8)
        out("|l", "! " + ex8.name)
    try
        out("+k", json_encode(A + "z"))
    catch(var/exception/ex9)
        out("+k", "! " + ex9.name)
    try
        out("+kb", json_encode(A + "b"))
    catch(var/exception/ex10)
        out("+kb", "! " + ex10.name)
    var/alist/C = alist("a" = 1, "b" = 2)
    C += B
    try
        out("+=", json_encode(C))
    catch(var/exception/ex11)
        out("+=", "! " + ex11.name)
    C = alist("a" = 1, "b" = 2)
    C |= B
    try
        out("|=", json_encode(C))
    catch(var/exception/ex12)
        out("|=", "! " + ex12.name)
    C = alist("a" = 1, "b" = 2)
    C += "b"
    try
        out("+=k", json_encode(C))
    catch(var/exception/ex13)
        out("+=k", "! " + ex13.name)
    C.Add(B)
    try
        out("Add", json_encode(C))
    catch(var/exception/ex14)
        out("Add", "! " + ex14.name)
    C = alist("a" = 1, "b" = 2)
    C &= B
    try
        out("&=", json_encode(C))
    catch(var/exception/ex15)
        out("&=", "! " + ex15.name)
    C = alist("a" = 1, "b" = 2)
    C ^= B
    try
        out("^=", json_encode(C))
    catch(var/exception/ex16)
        out("^=", "! " + ex16.name)
    C = alist("a" = 1, "b" = 2)
    C -= B
    try
        out("-=", json_encode(C))
    catch(var/exception/ex17)
        out("-=", "! " + ex17.name)
    var/list/L = list("b" = 1)
    try
        out("l+a", json_encode(L + B))
    catch(var/exception/ex18)
        out("l+a", "! " + ex18.name)
    L += B
    try
        out("l+=a", json_encode(L))
    catch(var/exception/ex19)
        out("l+=a", "! " + ex19.name)
    L = list("b" = 1)
    L |= B
    try
        out("l|=a", json_encode(L))
    catch(var/exception/ex20)
        out("l|=a", "! " + ex20.name)
    try
        out("l+l", json_encode(list("b" = 1) + list("b" = 2)))
    catch(var/exception/ex21)
        out("l+l", "! " + ex21.name)
    var/list/M = list(10, 20, 30)
    var/pm = &M
    try
        out("p[2]", pm[2])
    catch(var/exception/ex22)
        out("p[2]", "! " + ex22.name)
    try
        pm[2] = 5
    catch(var/exception/ex23)
        out("p[2]=", "! " + ex23.name)
    try
        out("M", json_encode(M))
    catch(var/exception/ex24)
        out("M", "! " + ex24.name)
    try
        pm[2] += 5
    catch(var/exception/ex25)
        out("p[2]+=", "! " + ex25.name)
    try
        out("M", json_encode(M))
    catch(var/exception/ex26)
        out("M", "! " + ex26.name)
    var/pa = &A
    try
        out("pa", pa["b"])
    catch(var/exception/ex27)
        out("pa", "! " + ex27.name)
    try
        pa["b"] = 7
    catch(var/exception/ex28)
        out("pa=", "! " + ex28.name)
    try
        out("A", json_encode(A))
    catch(var/exception/ex29)
        out("A", "! " + ex29.name)
    try
        out("len", length(pm))
    catch(var/exception/ex30)
        out("len", "! " + ex30.name)
    var/five = 5
    var/p5 = &five
    try
        out("p5[1]", p5[1])
    catch(var/exception/ex31)
        out("p5[1]", "! " + ex31.name)
    try
        out("pm:len", pm:len)
    catch(var/exception/ex32)
        out("pm:len", "! " + ex32.name)
    del(src)
