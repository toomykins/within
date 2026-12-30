

var/global/gu = null

/proc/leaf(f)
	var/s = "[f]"
	var/at = 0
	var/i = findtext(s, "/")
	while(i)
		at = i
		i = findtext(s, "/", i + 1)
	var/n = copytext(s, at + 1)
	return n == "body" ? "" : n

/proc/dump(r)
	if(isnull(r)) return "null"
	if(!islist(r)) return "[r] [istext(r) ? "text" : (isnum(r) ? "num" : "other")]"
	var/list/L = r
	var/list/ks = list()
	for(var/k in L)
		if(findtext(k, "Date") == 1 || findtext(k, "Server") == 1) continue
		var/at = ks.len + 1
		for(var/j in 1 to ks.len)
			if(sorttext(k, ks[j]) > 0)
				at = j
				break
		ks.Insert(at, k)
	var/s = "len=[L.len]"
	for(var/k in ks)
		if(k == "CONTENT") continue
		s += " {[k]=[L[k]]}"
	var/v = L["CONTENT"]
	if(isnull(v)) return s + " CONTENT=null"
	return s + " CONTENT=[isfile(v) ? "file" : "other"]:[leaf(v)] [length(file2text(v))] '[file2text(v)]'"

/proc/fetch(label, a, b)
	gu = a
	world.log << "[label] -> [dump(world.Export(gu, b))]"

/proc/topic(label, a)
	gu = a
	world.log << "[label] -> [dump(world.Export(gu))]"
	sleep(30)

/world/New()
	..()
	var/h = "http://127.0.0.1:[world.GetConfig("env", "WITHIN_EXPORT_HTTP")]"
	var/t = world.GetConfig("env", "WITHIN_EXPORT_TOPIC")
	for(var/path in list("/hit", "/empty", "/404", "/500", "/204", "/redir", "/redir3", "/dup", "/html", "/json", "/css", "/x.png", "/t.dat", "/file.txt", "/trail/", "/hit?a=b&c=d", "/hit?x=1#frag", "/loop", "/echo"))
		fetch(path, "[h][path]")
	fetch("upper", "HTTP://127.0.0.1:[copytext(h, 18)]/hit")
	fetch("userinfo", "http://user:pw@127.0.0.1:[copytext(h, 18)]/echo")
	fetch("second arg", "[h]/echo", "a=1&b=2")
	fetch("blank in url", "[h]/a b")
	fetch("refused", "http://127.0.0.1:1/x")
	fetch("tls to plain", "https://127.0.0.1:[copytext(h, 18)]/hit")
	fetch("no host", "http://")
	for(var/q in list("str", "num", "float", "list", "null", "with space", "a=1&b=2", "%41%20x", "big", ""))
		topic("topic [q]", "byond://127.0.0.1:[t]?[q]")
	topic("topic no query", "byond://127.0.0.1:[t]")
	topic("topic slash", "byond://127.0.0.1:[t]/?str")
	topic("host:port", "127.0.0.1:[t]")
	topic("refused", "byond://127.0.0.1:1?str")
	topic("bad port", "byond://127.0.0.1:99999?str")
	topic("no port", "byond://127.0.0.1?str")
	topic("localhost", "byond://localhost:[t]?str")
	world.log << "DONE"
	del(src)
