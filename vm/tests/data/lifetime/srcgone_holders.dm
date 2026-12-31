// del() in a proc whose src is gone, of things held in several ways.
/proc/L(t)
	world.log << "  [world.time] [t]"
/proc/S(v)
	return isnull(v) ? "null" : "[v]"
#define W(t) world.log << "  [world.time] [t]"
#define N(v) (isnull(v) ? "null" : "[v]")
/datum/t
	var/n
	New(n)
		src.n = n
	Del()
		W("release [n]")
		..()
/proc/P(t, r)
	L("[t] returned [S(r)]")
/world/Error(exception/e)
	W("ERROR [e.name] line [e.line]")
	for(var/l in splittext(e.desc, "\n")) if(!findtext(l, "source file")) W("| [l]")
var/datum/x/X
var/G
var/list/L
var/datum/h/H = new
/datum/h
	var/v
/datum/p
	var/v
/datum/p/d
	Del()
		..()
/datum/p/kd
	Del()
		if(X) del(X)
		..()
/datum/kd
	Del()
		if(X) del(X)
		..()
/datum/x
	proc/p_none()
		var/datum/p/q = new
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/p_global()
		var/datum/p/q = new
		G = q
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/p_list()
		var/datum/p/q = new
		L = list(q)
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/p_field()
		var/datum/p/q = new
		H.v = q
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/p_self()
		var/datum/p/q = new
		q.v = q
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/p_local2()
		var/datum/p/q = new
		var/q2 = q
		if(!q2) return
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/p_locallist()
		var/datum/p/q = new
		var/list/ql = list(q)
		if(!ql) return
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/p_d_none()
		var/datum/p/d/q = new
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/p_d_global()
		var/datum/p/d/q = new
		G = q
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/p_d_list()
		var/datum/p/d/q = new
		L = list(q)
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/p_d_field()
		var/datum/p/d/q = new
		H.v = q
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/p_d_self()
		var/datum/p/d/q = new
		q.v = q
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/p_d_local2()
		var/datum/p/d/q = new
		var/q2 = q
		if(!q2) return
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/p_d_locallist()
		var/datum/p/d/q = new
		var/list/ql = list(q)
		if(!ql) return
		var/datum/kd/z = new
		z = null
		W("F")
		del(q)
		W("on")
	proc/p_kd_none()
		var/datum/p/kd/q = new
		W("F")
		del(q)
		W("on")
	proc/p_kd_global()
		var/datum/p/kd/q = new
		G = q
		W("F")
		del(q)
		W("on")
	proc/p_kd_list()
		var/datum/p/kd/q = new
		L = list(q)
		W("F")
		del(q)
		W("on")
	proc/p_kd_field()
		var/datum/p/kd/q = new
		H.v = q
		W("F")
		del(q)
		W("on")
	proc/p_kd_self()
		var/datum/p/kd/q = new
		q.v = q
		W("F")
		del(q)
		W("on")
	proc/p_kd_local2()
		var/datum/p/kd/q = new
		var/q2 = q
		if(!q2) return
		W("F")
		del(q)
		W("on")
	proc/p_kd_locallist()
		var/datum/p/kd/q = new
		var/list/ql = list(q)
		if(!ql) return
		W("F")
		del(q)
		W("on")
	proc/z_null()
		var/datum/kd/z = new
		z = null
		W("F")
		del(G)
		W("on")
	proc/z_nulllocal()
		var/datum/kd/z = new
		z = null
		W("F")
		var/q
		del(q)
		W("on")
	proc/z_turf()
		var/datum/kd/z = new
		z = null
		W("F")
		del(locate(1,1,1))
		W("on")
	proc/z_delX()
		var/datum/kd/z = new
		z = null
		W("F")
		del(X)
		W("on")
	proc/z_listdel()
		var/datum/kd/z = new
		z = null
		W("F")
		var/list/q = list(1)
		del(q)
		W("on")
	proc/z_sleepneg()
		var/datum/kd/z = new
		z = null
		W("F")
		sleep(-1)
		W("on")
/world
	maxx=1
	maxy=1
/world/New()
	..()
	for(var/p in list("p_none", "p_global", "p_list", "p_field", "p_self", "p_local2", "p_locallist", "p_d_none", "p_d_global", "p_d_list", "p_d_field", "p_d_self", "p_d_local2", "p_d_locallist", "p_kd_none", "p_kd_global", "p_kd_list", "p_kd_field", "p_kd_self", "p_kd_local2", "p_kd_locallist", "z_null", "z_nulllocal", "z_turf", "z_delX", "z_listdel", "z_sleepneg"))
		G = null
		L = null
		X = new
		world.log << p
		call(X, p)()
		sleep(1)
	world.log << "end"
	shutdown()
