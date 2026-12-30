// fcopy, text2file, fdel, flist, fexists and file2text on disk, and an icon written with fcopy read back as pixels.
var/global/gdir = "/tmp/within_file_ops/"
var/global/gtxt = "/tmp/within_file_ops/a.txt"
var/global/gcopy = "/tmp/within_file_ops/sub/b.txt"
var/global/gmiss = "/tmp/within_file_ops/nosuch.txt"
var/global/gmissdst = "/tmp/within_file_ops/missdst.txt"
var/global/gico = "/tmp/within_file_ops/out.dmi"
var/global/gico2 = "/tmp/within_file_ops/res.dmi"
var/global/gone = "one"
var/global/gtwo = "two"

/proc/sigx(icon/I)
	var/s = ""
	for(var/i = 1 to 3)
		for(var/j = 1 to 3)
			s += "[I.GetPixel(i * 10, j * 10)];"
	return "[I.Width()]x[I.Height()] [s]"

/world/New()
	fdel(gdir)
	world.log << "T2F1 [text2file(gone, gtxt)]"
	world.log << "T2F2 [text2file(gtwo, gtxt)]"
	world.log << "FEXISTS [fexists(gtxt)] [fexists(gmiss)]"
	world.log << "F2T [json_encode(file2text(gtxt))]"
	world.log << "FCOPY [fcopy(gtxt, gcopy)] [json_encode(file2text(gcopy))]"
	world.log << "FCOPYMISS [fcopy(gmiss, gmissdst)] exists=[fexists(gmissdst)] [json_encode(file2text(gmissdst))]"
	text2file(gone, "/tmp/within_file_ops/Zed.txt")
	text2file(gone, "/tmp/within_file_ops/b.txt")
	text2file(gone, "/tmp/within_file_ops/sub/zz.txt")
	text2file(gone, "/tmp/within_file_ops/sub/aa.txt")
	fcopy(gtxt, "/tmp/within_file_ops/adir/x.txt")
	fcopy(gtxt, "/tmp/within_file_ops/zdir/x.txt")
	var/list/L = flist(gdir)
	world.log << "FLIST [json_encode(L)]"
	world.log << "FLISTSUB [json_encode(flist("/tmp/within_file_ops/sub/"))]"
	world.log << "FLISTNAMED [json_encode(flist(gdir))]"
	world.log << "FLISTPFX [json_encode(flist("/tmp/within_file_ops/a"))]"
	world.log << "FDEL [fdel(gcopy)] [fdel(gcopy)] exists=[fexists(gcopy)]"
	world.log << "FDELNOSLASH [fdel("/tmp/within_file_ops/sub")] [fexists("/tmp/within_file_ops/sub/zz.txt")]"
	world.log << "FDELDIR [fdel("/tmp/within_file_ops/sub/")] [fexists("/tmp/within_file_ops/sub/zz.txt")] [fdel(gdir)] [fexists(gtxt)]"
	var/icon/I = icon('two.dmi', "a")
	I.DrawBox("#3080c0", 10, 10, 20, 20)
	world.log << "FCOPYICON [fcopy(I, gico)] exists=[fexists(gico)]"
	var/icon/R = icon(gico)
	world.log << "READBACK [sigx(R)] states=[json_encode(R.IconStates())]"
	world.log << "ORIG [sigx(I)]"
	world.log << "FCOPYRES [fcopy('two.dmi', gico2)]"
	var/icon/R2 = icon(gico2)
	world.log << "RES [sigx(R2)] states=[json_encode(R2.IconStates())]"
	world.log << "FCOPYRSC null=[isnull(fcopy_rsc(gico2))] missing=[isnull(fcopy_rsc(gmiss))]"
	var/fd = fdel(gico)
	var/icon/R3 = icon(gico2)
	world.log << "AFTERDEL [fd] [sigx(R3)]"
	fdel(gico2)
	fdel("/tmp/within_file_ops/Zed.txt")
	fdel("/tmp/within_file_ops/b.txt")
	fdel("/tmp/within_file_ops/sub/zz.txt")
	fdel("/tmp/within_file_ops/sub/aa.txt")
	fdel("/tmp/within_file_ops/adir/x.txt")
	fdel("/tmp/within_file_ops/zdir/x.txt")
	fdel("/tmp/within_file_ops/adir/")
	fdel("/tmp/within_file_ops/zdir/")
	fdel(gtxt)
	fdel(gmissdst)
	fdel("/tmp/within_file_ops/sub/")
	fdel(gdir)
	world.log << "CLEAN [json_encode(flist(gdir))]"
	fcopy(null, gtxt)
	world.log << "DONE"
	del(src)
