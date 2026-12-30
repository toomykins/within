// Repeated icon arithmetic on resources: the pixels of each result, and that equal operations still give new resources.
var/list/cols = list("#ff0000", "#00ff0080", "#ff0000", "#123456", "#00ff0080")
var/list/nums = list(2, 0.5, 2, 3)

/proc/px(f)
	var/icon/I = icon(f)
	var/list/st = icon_states(I)
	var/s = st.len ? st[1] : null
	return "[st.len] [I.GetPixel(1, 1, s)] [I.GetPixel(2, 3, s)] [I.GetPixel(4, 4, s)] w=[I.Width()]"

/proc/icons()
	var/f = 'boot_res_b.dmi'
	var/prev
	for(var/c in cols)
		var/a = f + c
		world.log << "add [c] [px(a)] same=[a == prev]"
		prev = a
		world.log << "mul [c] [px(f * c)] sub [px(f - c)] or [px(f | c)] and [px(f & c)]"
		var/b = a * c
		world.log << "chain [px(b)] [px(b + c)]"
	for(var/n in nums)
		world.log << "scale [n] [px(f * n)] div [px(f / n)]"
		var/a = f * n
		world.log << "chain [px(a / n)]"
	var/image/im = new
	im.icon = f
	for(var/c in cols)
		im.icon += c
		world.log << "image [px(im.icon)]"
	var/icon/ic = icon(f)
	ic += "#0000ff"
	var/r = f + ic
	world.log << "icon operand [px(r)] [px(f + ic)]"
	var/r2 = f + 'boot_res_b.dmi'
	world.log << "file operand [px(r2)] [px(f + r2)] [px(f + r2)]"

/world/New()
	icons()
	del(src)
