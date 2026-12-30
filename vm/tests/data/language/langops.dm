/proc/out(t, v)
    world.log << "[t]: [isnull(v) ? "null" : istext(v) ? v : islist(v) ? json_encode(v) : "[v]"]"
var/tr = ""
/datum/none
    var/v = 1
/datum/b2b
    proc/operator+(x)
        tr += "+"
        return x
/datum/b2d
    proc/operator-(x)
        tr += "-"
        return x
/datum/b2a
    proc/operator*(x)
        tr += "*"
        return x
/datum/b2f
    proc/operator/(x)
        tr += "/"
        return x
/datum/b25
    proc/operator%(x)
        tr += "%"
        return x
/datum/b2525
    proc/operator%%(x)
        tr += "%%"
        return x
/datum/b2a2a
    proc/operator**(x)
        tr += "**"
        return x
/datum/b26
    proc/operator&(x)
        tr += "&"
        return x
/datum/b7c
    proc/operator|(x)
        tr += "|"
        return x
/datum/b5e
    proc/operator^(x)
        tr += "^"
        return x
/datum/b3c3c
    proc/operator<<(x)
        tr += "<<"
        return x
/datum/b3e3e
    proc/operator>>(x)
        tr += ">>"
        return x
/datum/b7e3d
    proc/operator~=(x)
        tr += "~="
        return x
/datum/b7e21
    proc/operator~!(x)
        tr += "~!"
        return x
/datum/b3c3d3e
    proc/operator<=>(x)
        tr += "<=>"
        return x
/datum/b3c
    proc/operator<(x)
        tr += "<"
        return x
/datum/b3e
    proc/operator>(x)
        tr += ">"
        return x
/datum/b3c3d
    proc/operator<=(x)
        tr += "<="
        return x
/datum/b3e3d
    proc/operator>=(x)
        tr += ">="
        return x
/datum/uneg
    proc/operator-(x)
        tr += "neg[isnull(x) ? "null" : x][args.len]"
        return 8
/datum/unot
    proc/operator~()
        tr += "not[args.len]"
        return 9
/datum/inc
    proc/operator++(x)
        tr += "++[args.len][isnull(x) ? "null" : x]"
        return 5
    proc/operator--(x)
        tr += "--[args.len]"
        return 6
/datum/sub
    proc/operator-(x)
        tr += "-[x]"
        return 5
    proc/operator+(x)
        tr += "+[x]"
        return 6
/datum/cmp
    proc/operator<=>(x)
        tr += "<=>"
        return x
/datum/lt
    proc/operator<(x)
        tr += "<"
        return x
    proc/operator>(x)
        tr += ">"
        return x
/datum/eqv
    var/r = 1
    proc/operator~=(x)
        tr += "E"
        return r
/datum/neqv
    var/r = 1
    proc/operator~!(x)
        tr += "N"
        return r
/datum/both
    var/r = 1
    proc/operator~!(x)
        tr += "N"
        return r
    proc/operator~=(x)
        tr += "E"
        return r
/datum/text
    proc/operator""()
        tr += "T"
        return "text"
/datum/asg
    proc/operator+=(x)
        tr += "+="
        return x
    proc/operator-=(x)
        tr += "-="
        return x
    proc/operator*=(x)
        tr += "*="
        return x
    proc/operator/=(x)
        tr += "/="
        return x
    proc/operator%=(x)
        tr += "%="
        return x
    proc/operator%%=(x)
        tr += "%%="
        return x
    proc/operator&=(x)
        tr += "&="
        return x
    proc/operator|=(x)
        tr += "|="
        return x
    proc/operator^=(x)
        tr += "^="
        return x
    proc/operator<<=(x)
        tr += "<<="
        return x
    proc/operator>>=(x)
        tr += ">>="
        return x
/datum/asgn
    proc/operator+=(x)
        tr += "+="
    proc/operator-=(x)
        tr += "-="
    proc/operator*=(x)
        tr += "*="
    proc/operator/=(x)
        tr += "/="
    proc/operator%=(x)
        tr += "%="
    proc/operator%%=(x)
        tr += "%%="
    proc/operator&=(x)
        tr += "&="
    proc/operator|=(x)
        tr += "|="
    proc/operator^=(x)
        tr += "^="
    proc/operator<<=(x)
        tr += "<<="
    proc/operator>>=(x)
        tr += ">>="
/proc/show(v)
    return isnull(v) ? "null" : isnum(v) ? "[v]" : istext(v) ? "'[v]'" : islist(v) ? json_encode(v) : istype(v, /datum) ? "{[v:type]}" : "?[v]"
/proc/res(t, v)
    world.log << "[t]: [show(v)] ([tr])"
    tr = ""
/proc/fail(t, exception/e)
    world.log << "[t]: ! [e.name] ([tr])"
    tr = ""
/proc/bins(t, datum/a, y)
    if(t == "+" || t == "all")
        try
            var/q1 = a + y
            res("[a.type] + [show(y)]", q1)
        catch(var/exception/x1)
            fail("[a.type] + [show(y)]", x1)
    if(t == "-" || t == "all")
        try
            var/q2 = a - y
            res("[a.type] - [show(y)]", q2)
        catch(var/exception/x2)
            fail("[a.type] - [show(y)]", x2)
    if(t == "*" || t == "all")
        try
            var/q3 = a * y
            res("[a.type] * [show(y)]", q3)
        catch(var/exception/x3)
            fail("[a.type] * [show(y)]", x3)
    if(t == "/" || t == "all")
        try
            var/q4 = a / y
            res("[a.type] / [show(y)]", q4)
        catch(var/exception/x4)
            fail("[a.type] / [show(y)]", x4)
    if(t == "%" || t == "all")
        try
            var/q5 = a % y
            res("[a.type] % [show(y)]", q5)
        catch(var/exception/x5)
            fail("[a.type] % [show(y)]", x5)
    if(t == "%%" || t == "all")
        try
            var/q6 = a %% y
            res("[a.type] %% [show(y)]", q6)
        catch(var/exception/x6)
            fail("[a.type] %% [show(y)]", x6)
    if(t == "**" || t == "all")
        try
            var/q7 = a ** y
            res("[a.type] ** [show(y)]", q7)
        catch(var/exception/x7)
            fail("[a.type] ** [show(y)]", x7)
    if(t == "&" || t == "all")
        try
            var/q8 = a & y
            res("[a.type] & [show(y)]", q8)
        catch(var/exception/x8)
            fail("[a.type] & [show(y)]", x8)
    if(t == "|" || t == "all")
        try
            var/q9 = a | y
            res("[a.type] | [show(y)]", q9)
        catch(var/exception/x9)
            fail("[a.type] | [show(y)]", x9)
    if(t == "^" || t == "all")
        try
            var/q10 = a ^ y
            res("[a.type] ^ [show(y)]", q10)
        catch(var/exception/x10)
            fail("[a.type] ^ [show(y)]", x10)
    if(t == "<<" || t == "all")
        try
            var/q11 = a << y
            res("[a.type] << [show(y)]", q11)
        catch(var/exception/x11)
            fail("[a.type] << [show(y)]", x11)
    if(t == ">>" || t == "all")
        try
            var/q12 = a >> y
            res("[a.type] >> [show(y)]", q12)
        catch(var/exception/x12)
            fail("[a.type] >> [show(y)]", x12)
    if(t == "~=" || t == "all")
        try
            var/q13 = a ~= y
            res("[a.type] ~= [show(y)]", q13)
        catch(var/exception/x13)
            fail("[a.type] ~= [show(y)]", x13)
    if(t == "~!" || t == "all")
        try
            var/q14 = a ~! y
            res("[a.type] ~! [show(y)]", q14)
        catch(var/exception/x14)
            fail("[a.type] ~! [show(y)]", x14)
    if(t == "<=>" || t == "all")
        try
            var/q15 = a <=> y
            res("[a.type] <=> [show(y)]", q15)
        catch(var/exception/x15)
            fail("[a.type] <=> [show(y)]", x15)
    if(t == "<" || t == "all")
        try
            var/q16 = a < y
            res("[a.type] < [show(y)]", q16)
        catch(var/exception/x16)
            fail("[a.type] < [show(y)]", x16)
    if(t == ">" || t == "all")
        try
            var/q17 = a > y
            res("[a.type] > [show(y)]", q17)
        catch(var/exception/x17)
            fail("[a.type] > [show(y)]", x17)
    if(t == "<=" || t == "all")
        try
            var/q18 = a <= y
            res("[a.type] <= [show(y)]", q18)
        catch(var/exception/x18)
            fail("[a.type] <= [show(y)]", x18)
    if(t == ">=" || t == "all")
        try
            var/q19 = a >= y
            res("[a.type] >= [show(y)]", q19)
        catch(var/exception/x19)
            fail("[a.type] >= [show(y)]", x19)
/proc/asgs(datum/orig, y)
    var/datum/a
    a = orig
    try
        a += y
        res("[orig.type] += [show(y)]", a)
    catch(var/exception/x20)
        fail("[orig.type] += [show(y)]", x20)
    a = orig
    try
        a -= y
        res("[orig.type] -= [show(y)]", a)
    catch(var/exception/x21)
        fail("[orig.type] -= [show(y)]", x21)
    a = orig
    try
        a *= y
        res("[orig.type] *= [show(y)]", a)
    catch(var/exception/x22)
        fail("[orig.type] *= [show(y)]", x22)
    a = orig
    try
        a /= y
        res("[orig.type] /= [show(y)]", a)
    catch(var/exception/x23)
        fail("[orig.type] /= [show(y)]", x23)
    a = orig
    try
        a %= y
        res("[orig.type] %= [show(y)]", a)
    catch(var/exception/x24)
        fail("[orig.type] %= [show(y)]", x24)
    a = orig
    try
        a %%= y
        res("[orig.type] %%= [show(y)]", a)
    catch(var/exception/x25)
        fail("[orig.type] %%= [show(y)]", x25)
    a = orig
    try
        a &= y
        res("[orig.type] &= [show(y)]", a)
    catch(var/exception/x26)
        fail("[orig.type] &= [show(y)]", x26)
    a = orig
    try
        a |= y
        res("[orig.type] |= [show(y)]", a)
    catch(var/exception/x27)
        fail("[orig.type] |= [show(y)]", x27)
    a = orig
    try
        a ^= y
        res("[orig.type] ^= [show(y)]", a)
    catch(var/exception/x28)
        fail("[orig.type] ^= [show(y)]", x28)
    a = orig
    a = orig
/proc/steps(datum/orig)
    var/datum/a
    a = orig
    try
        a++
        res("[orig.type] a++;", a)
    catch(var/exception/x32)
        fail("[orig.type] a++;", x32)
    a = orig
    try
        var/r33 = a++
        res("[orig.type] =a++", r33)
        res("[orig.type]   after", a)
    catch(var/exception/x33)
        fail("[orig.type] =a++", x33)
    a = orig
    try
        ++a
        res("[orig.type] ++a;", a)
    catch(var/exception/x34)
        fail("[orig.type] ++a;", x34)
    a = orig
    try
        var/r35 = ++a
        res("[orig.type] =++a", r35)
        res("[orig.type]   after", a)
    catch(var/exception/x35)
        fail("[orig.type] =++a", x35)
    a = orig
    try
        a--
        res("[orig.type] a--;", a)
    catch(var/exception/x36)
        fail("[orig.type] a--;", x36)
    a = orig
    try
        var/r37 = a--
        res("[orig.type] =a--", r37)
        res("[orig.type]   after", a)
    catch(var/exception/x37)
        fail("[orig.type] =a--", x37)
    a = orig
    try
        --a
        res("[orig.type] --a;", a)
    catch(var/exception/x38)
        fail("[orig.type] --a;", x38)
    a = orig
    try
        var/r39 = --a
        res("[orig.type] =--a", r39)
        res("[orig.type]   after", a)
    catch(var/exception/x39)
        fail("[orig.type] =--a", x39)
/proc/uns(datum/a)
    try
        var/q20 = -a
        res("un -a", q20)
    catch(var/exception/x40)
        fail("un -a", x40)
    try
        var/q21 = ~a
        res("un ~a", q21)
    catch(var/exception/x41)
        fail("un ~a", x41)
    try
        var/q22 = !a
        res("un !a", q22)
    catch(var/exception/x42)
        fail("un !a", x42)
    try
        var/q23 = "[a]"
        res("un '.a.'", q23)
    catch(var/exception/x43)
        fail("un '.a.'", x43)
    try
        var/q24 = a == a
        res("un a == a", q24)
    catch(var/exception/x44)
        fail("un a == a", x44)
    try
        var/q25 = a != a
        res("un a != a", q25)
    catch(var/exception/x45)
        fail("un a != a", x45)
    try
        var/q26 = a == 5
        res("un a == 5", q26)
    catch(var/exception/x46)
        fail("un a == 5", x46)
    try
        var/q27 = 5 == a
        res("un 5 == a", q27)
    catch(var/exception/x47)
        fail("un 5 == a", x47)
    try
        var/q28 = 5 + a
        res("un 5 + a", q28)
    catch(var/exception/x48)
        fail("un 5 + a", x48)
    try
        var/q29 = 5 - a
        res("un 5 - a", q29)
    catch(var/exception/x49)
        fail("un 5 - a", x49)
    try
        var/q30 = 5 * a
        res("un 5 * a", q30)
    catch(var/exception/x50)
        fail("un 5 * a", x50)
    try
        var/q31 = 5 < a
        res("un 5 < a", q31)
    catch(var/exception/x51)
        fail("un 5 < a", x51)
    try
        var/q32 = 5 > a
        res("un 5 > a", q32)
    catch(var/exception/x52)
        fail("un 5 > a", x52)
    try
        var/q33 = 5 <=> a
        res("un 5 <=> a", q33)
    catch(var/exception/x53)
        fail("un 5 <=> a", x53)
    try
        var/q34 = 5 ~= a
        res("un 5 ~= a", q34)
    catch(var/exception/x54)
        fail("un 5 ~= a", x54)
    try
        var/q35 = 5 ~! a
        res("un 5 ~! a", q35)
    catch(var/exception/x55)
        fail("un 5 ~! a", x55)
    try
        var/q36 = "x" + a
        res("un 'x' + a", q36)
    catch(var/exception/x56)
        fail("un 'x' + a", x56)
    try
        var/q37 = null + a
        res("un null + a", q37)
    catch(var/exception/x57)
        fail("un null + a", x57)
    try
        var/q38 = null ~= a
        res("un null ~= a", q38)
    catch(var/exception/x58)
        fail("un null ~= a", x58)
    try
        var/q39 = list(1) + a
        res("un list(1) + a", q39)
    catch(var/exception/x59)
        fail("un list(1) + a", x59)
    try
        var/q40 = a ? 1 : 2
        res("un a ? 1 : 2", q40)
    catch(var/exception/x60)
        fail("un a ? 1 : 2", x60)
    try
        var/q41 = max(a, 1)
        res("un max(a, 1)", q41)
    catch(var/exception/x61)
        fail("un max(a, 1)", x61)
    try
        var/q42 = min(2, a)
        res("un min(2, a)", q42)
    catch(var/exception/x62)
        fail("un min(2, a)", x62)
/world/New()
    var/datum/none/none = new
    var/list/L = list(1)
    bins("+", new /datum/b2b, 7)
    bins("+", new /datum/b2b, null)
    bins("+", new /datum/b2b, 0)
    bins("+", none, 7)
    bins("-", new /datum/b2d, 7)
    bins("-", new /datum/b2d, null)
    bins("-", new /datum/b2d, 0)
    bins("-", none, 7)
    bins("*", new /datum/b2a, 7)
    bins("*", new /datum/b2a, null)
    bins("*", new /datum/b2a, 0)
    bins("*", none, 7)
    bins("/", new /datum/b2f, 7)
    bins("/", new /datum/b2f, null)
    bins("/", new /datum/b2f, 0)
    bins("/", none, 7)
    bins("%", new /datum/b25, 7)
    bins("%", new /datum/b25, null)
    bins("%", new /datum/b25, 0)
    bins("%", none, 7)
    bins("%%", new /datum/b2525, 7)
    bins("%%", new /datum/b2525, null)
    bins("%%", new /datum/b2525, 0)
    bins("%%", none, 7)
    bins("**", new /datum/b2a2a, 7)
    bins("**", new /datum/b2a2a, null)
    bins("**", new /datum/b2a2a, 0)
    bins("**", none, 7)
    bins("&", new /datum/b26, 7)
    bins("&", new /datum/b26, null)
    bins("&", new /datum/b26, 0)
    bins("&", none, 7)
    bins("|", new /datum/b7c, 7)
    bins("|", new /datum/b7c, null)
    bins("|", new /datum/b7c, 0)
    bins("|", none, 7)
    bins("^", new /datum/b5e, 7)
    bins("^", new /datum/b5e, null)
    bins("^", new /datum/b5e, 0)
    bins("^", none, 7)
    bins("<<", new /datum/b3c3c, 7)
    bins("<<", new /datum/b3c3c, null)
    bins("<<", new /datum/b3c3c, 0)
    bins("<<", none, 7)
    bins(">>", new /datum/b3e3e, 7)
    bins(">>", new /datum/b3e3e, null)
    bins(">>", new /datum/b3e3e, 0)
    bins(">>", none, 7)
    bins("~=", new /datum/b7e3d, 7)
    bins("~=", new /datum/b7e3d, null)
    bins("~=", new /datum/b7e3d, 0)
    bins("~=", none, 7)
    bins("~!", new /datum/b7e21, 7)
    bins("~!", new /datum/b7e21, null)
    bins("~!", new /datum/b7e21, 0)
    bins("~!", none, 7)
    bins("<=>", new /datum/b3c3d3e, 7)
    bins("<=>", new /datum/b3c3d3e, null)
    bins("<=>", new /datum/b3c3d3e, 0)
    bins("<=>", none, 7)
    bins("<", new /datum/b3c, 7)
    bins("<", new /datum/b3c, null)
    bins("<", new /datum/b3c, 0)
    bins("<", none, 7)
    bins(">", new /datum/b3e, 7)
    bins(">", new /datum/b3e, null)
    bins(">", new /datum/b3e, 0)
    bins(">", none, 7)
    bins("<=", new /datum/b3c3d, 7)
    bins("<=", new /datum/b3c3d, null)
    bins("<=", new /datum/b3c3d, 0)
    bins("<=", none, 7)
    bins(">=", new /datum/b3e3d, 7)
    bins(">=", new /datum/b3e3d, null)
    bins(">=", new /datum/b3e3d, 0)
    bins(">=", none, 7)
    bins("all", new /datum/cmp, 7)
    bins("~=", new /datum/cmp, null)
    bins("~!", new /datum/cmp, null)
    bins("<=>", new /datum/cmp, null)
    bins("<", new /datum/cmp, null)
    bins(">", new /datum/cmp, null)
    bins("<=", new /datum/cmp, null)
    bins(">=", new /datum/cmp, null)
    bins("~=", new /datum/cmp, 0)
    bins("~!", new /datum/cmp, 0)
    bins("<=>", new /datum/cmp, 0)
    bins("<", new /datum/cmp, 0)
    bins(">", new /datum/cmp, 0)
    bins("<=", new /datum/cmp, 0)
    bins(">=", new /datum/cmp, 0)
    bins("~=", new /datum/cmp, -1)
    bins("~!", new /datum/cmp, -1)
    bins("<=>", new /datum/cmp, -1)
    bins("<", new /datum/cmp, -1)
    bins(">", new /datum/cmp, -1)
    bins("<=", new /datum/cmp, -1)
    bins(">=", new /datum/cmp, -1)
    bins("~=", new /datum/cmp, none)
    bins("~!", new /datum/cmp, none)
    bins("<=>", new /datum/cmp, none)
    bins("<", new /datum/cmp, none)
    bins(">", new /datum/cmp, none)
    bins("<=", new /datum/cmp, none)
    bins(">=", new /datum/cmp, none)
    bins("~=", new /datum/cmp, L)
    bins("~!", new /datum/cmp, L)
    bins("<=>", new /datum/cmp, L)
    bins("<", new /datum/cmp, L)
    bins(">", new /datum/cmp, L)
    bins("<=", new /datum/cmp, L)
    bins(">=", new /datum/cmp, L)
    bins("~=", new /datum/cmp, "q")
    bins("~!", new /datum/cmp, "q")
    bins("<=>", new /datum/cmp, "q")
    bins("<", new /datum/cmp, "q")
    bins(">", new /datum/cmp, "q")
    bins("<=", new /datum/cmp, "q")
    bins(">=", new /datum/cmp, "q")
    bins("all", new /datum/lt, 7)
    bins("~=", new /datum/lt, null)
    bins("~!", new /datum/lt, null)
    bins("<=>", new /datum/lt, null)
    bins("<", new /datum/lt, null)
    bins(">", new /datum/lt, null)
    bins("<=", new /datum/lt, null)
    bins(">=", new /datum/lt, null)
    bins("~=", new /datum/lt, 0)
    bins("~!", new /datum/lt, 0)
    bins("<=>", new /datum/lt, 0)
    bins("<", new /datum/lt, 0)
    bins(">", new /datum/lt, 0)
    bins("<=", new /datum/lt, 0)
    bins(">=", new /datum/lt, 0)
    bins("~=", new /datum/lt, -1)
    bins("~!", new /datum/lt, -1)
    bins("<=>", new /datum/lt, -1)
    bins("<", new /datum/lt, -1)
    bins(">", new /datum/lt, -1)
    bins("<=", new /datum/lt, -1)
    bins(">=", new /datum/lt, -1)
    bins("~=", new /datum/lt, none)
    bins("~!", new /datum/lt, none)
    bins("<=>", new /datum/lt, none)
    bins("<", new /datum/lt, none)
    bins(">", new /datum/lt, none)
    bins("<=", new /datum/lt, none)
    bins(">=", new /datum/lt, none)
    bins("~=", new /datum/lt, L)
    bins("~!", new /datum/lt, L)
    bins("<=>", new /datum/lt, L)
    bins("<", new /datum/lt, L)
    bins(">", new /datum/lt, L)
    bins("<=", new /datum/lt, L)
    bins(">=", new /datum/lt, L)
    bins("~=", new /datum/lt, "q")
    bins("~!", new /datum/lt, "q")
    bins("<=>", new /datum/lt, "q")
    bins("<", new /datum/lt, "q")
    bins(">", new /datum/lt, "q")
    bins("<=", new /datum/lt, "q")
    bins(">=", new /datum/lt, "q")
    bins("all", new /datum/eqv, 7)
    bins("~=", new /datum/eqv, null)
    bins("~!", new /datum/eqv, null)
    bins("<=>", new /datum/eqv, null)
    bins("<", new /datum/eqv, null)
    bins(">", new /datum/eqv, null)
    bins("<=", new /datum/eqv, null)
    bins(">=", new /datum/eqv, null)
    bins("~=", new /datum/eqv, 0)
    bins("~!", new /datum/eqv, 0)
    bins("<=>", new /datum/eqv, 0)
    bins("<", new /datum/eqv, 0)
    bins(">", new /datum/eqv, 0)
    bins("<=", new /datum/eqv, 0)
    bins(">=", new /datum/eqv, 0)
    bins("~=", new /datum/eqv, -1)
    bins("~!", new /datum/eqv, -1)
    bins("<=>", new /datum/eqv, -1)
    bins("<", new /datum/eqv, -1)
    bins(">", new /datum/eqv, -1)
    bins("<=", new /datum/eqv, -1)
    bins(">=", new /datum/eqv, -1)
    bins("~=", new /datum/eqv, none)
    bins("~!", new /datum/eqv, none)
    bins("<=>", new /datum/eqv, none)
    bins("<", new /datum/eqv, none)
    bins(">", new /datum/eqv, none)
    bins("<=", new /datum/eqv, none)
    bins(">=", new /datum/eqv, none)
    bins("~=", new /datum/eqv, L)
    bins("~!", new /datum/eqv, L)
    bins("<=>", new /datum/eqv, L)
    bins("<", new /datum/eqv, L)
    bins(">", new /datum/eqv, L)
    bins("<=", new /datum/eqv, L)
    bins(">=", new /datum/eqv, L)
    bins("~=", new /datum/eqv, "q")
    bins("~!", new /datum/eqv, "q")
    bins("<=>", new /datum/eqv, "q")
    bins("<", new /datum/eqv, "q")
    bins(">", new /datum/eqv, "q")
    bins("<=", new /datum/eqv, "q")
    bins(">=", new /datum/eqv, "q")
    bins("all", new /datum/neqv, 7)
    bins("~=", new /datum/neqv, null)
    bins("~!", new /datum/neqv, null)
    bins("<=>", new /datum/neqv, null)
    bins("<", new /datum/neqv, null)
    bins(">", new /datum/neqv, null)
    bins("<=", new /datum/neqv, null)
    bins(">=", new /datum/neqv, null)
    bins("~=", new /datum/neqv, 0)
    bins("~!", new /datum/neqv, 0)
    bins("<=>", new /datum/neqv, 0)
    bins("<", new /datum/neqv, 0)
    bins(">", new /datum/neqv, 0)
    bins("<=", new /datum/neqv, 0)
    bins(">=", new /datum/neqv, 0)
    bins("~=", new /datum/neqv, -1)
    bins("~!", new /datum/neqv, -1)
    bins("<=>", new /datum/neqv, -1)
    bins("<", new /datum/neqv, -1)
    bins(">", new /datum/neqv, -1)
    bins("<=", new /datum/neqv, -1)
    bins(">=", new /datum/neqv, -1)
    bins("~=", new /datum/neqv, none)
    bins("~!", new /datum/neqv, none)
    bins("<=>", new /datum/neqv, none)
    bins("<", new /datum/neqv, none)
    bins(">", new /datum/neqv, none)
    bins("<=", new /datum/neqv, none)
    bins(">=", new /datum/neqv, none)
    bins("~=", new /datum/neqv, L)
    bins("~!", new /datum/neqv, L)
    bins("<=>", new /datum/neqv, L)
    bins("<", new /datum/neqv, L)
    bins(">", new /datum/neqv, L)
    bins("<=", new /datum/neqv, L)
    bins(">=", new /datum/neqv, L)
    bins("~=", new /datum/neqv, "q")
    bins("~!", new /datum/neqv, "q")
    bins("<=>", new /datum/neqv, "q")
    bins("<", new /datum/neqv, "q")
    bins(">", new /datum/neqv, "q")
    bins("<=", new /datum/neqv, "q")
    bins(">=", new /datum/neqv, "q")
    bins("all", new /datum/both, 7)
    bins("~=", new /datum/both, null)
    bins("~!", new /datum/both, null)
    bins("<=>", new /datum/both, null)
    bins("<", new /datum/both, null)
    bins(">", new /datum/both, null)
    bins("<=", new /datum/both, null)
    bins(">=", new /datum/both, null)
    bins("~=", new /datum/both, 0)
    bins("~!", new /datum/both, 0)
    bins("<=>", new /datum/both, 0)
    bins("<", new /datum/both, 0)
    bins(">", new /datum/both, 0)
    bins("<=", new /datum/both, 0)
    bins(">=", new /datum/both, 0)
    bins("~=", new /datum/both, -1)
    bins("~!", new /datum/both, -1)
    bins("<=>", new /datum/both, -1)
    bins("<", new /datum/both, -1)
    bins(">", new /datum/both, -1)
    bins("<=", new /datum/both, -1)
    bins(">=", new /datum/both, -1)
    bins("~=", new /datum/both, none)
    bins("~!", new /datum/both, none)
    bins("<=>", new /datum/both, none)
    bins("<", new /datum/both, none)
    bins(">", new /datum/both, none)
    bins("<=", new /datum/both, none)
    bins(">=", new /datum/both, none)
    bins("~=", new /datum/both, L)
    bins("~!", new /datum/both, L)
    bins("<=>", new /datum/both, L)
    bins("<", new /datum/both, L)
    bins(">", new /datum/both, L)
    bins("<=", new /datum/both, L)
    bins(">=", new /datum/both, L)
    bins("~=", new /datum/both, "q")
    bins("~!", new /datum/both, "q")
    bins("<=>", new /datum/both, "q")
    bins("<", new /datum/both, "q")
    bins(">", new /datum/both, "q")
    bins("<=", new /datum/both, "q")
    bins(">=", new /datum/both, "q")
    var/datum/both/z = new
    z.r = 0
    var/datum/eqv/ez = new
    ez.r = 0
    var/datum/neqv/nz = new
    nz.r = 0
    bins("~=", z, 7)
    bins("~!", z, 7)
    bins("~=", z, z)
    bins("~!", z, z)
    bins("~=", ez, 7)
    bins("~!", ez, 7)
    bins("~=", ez, ez)
    bins("~!", ez, ez)
    bins("~=", nz, 7)
    bins("~!", nz, 7)
    bins("~=", nz, nz)
    bins("~!", nz, nz)
    bins("~=", none, none)
    bins("~!", none, none)
    bins("~=", none, new /datum/none)
    asgs(none, 7)
    steps(none)
    asgs(new /datum/asg, 7)
    steps(new /datum/asg)
    asgs(new /datum/asgn, 7)
    steps(new /datum/asgn)
    asgs(new /datum/sub, 7)
    steps(new /datum/sub)
    asgs(new /datum/inc, 7)
    steps(new /datum/inc)
    asgs(new /datum/b2b, 7)
    asgs(new /datum/b2d, 7)
    asgs(new /datum/b2a, 7)
    asgs(new /datum/b2f, 7)
    asgs(new /datum/b25, 7)
    asgs(new /datum/b2525, 7)
    asgs(new /datum/b2a2a, 7)
    asgs(new /datum/b26, 7)
    asgs(new /datum/b7c, 7)
    asgs(new /datum/b5e, 7)
    asgs(new /datum/b3c3c, 7)
    asgs(new /datum/b3e3e, 7)
    uns(none)
    uns(new /datum/uneg)
    uns(new /datum/unot)
    uns(new /datum/sub)
    uns(new /datum/text)
    uns(new /datum/cmp)
    uns(new /datum/lt)
    uns(new /datum/both)
    uns(new /datum/b2b)
    del(src)
