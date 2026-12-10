package cpu2026
import java.nio.file.{Files,Paths}
import _root_.circt.stage.ChiselStage
object Generate extends App {
  val areaInput=args.contains("--area")
  val generated=Paths.get(if(areaInput) "build/area-input" else "verilog/generated")
  Files.createDirectories(generated)
  ChiselStage.emitSystemVerilogFile(new StudentTop,
    args=Array("--target-dir",generated.toString),
    firtoolOpts=Array("--disable-all-randomization","--mlir-disable-threading",
      (if(areaInput) "--preserve-aggregate=none" else "--preserve-aggregate=all"),"--strip-debug-info","--lowering-options=disallowLocalVariables"))
  val rtl=generated.resolve("student_top.sv")
  Files.write(rtl,(new String(Files.readAllBytes(rtl),"UTF-8").trim+"\n").getBytes("UTF-8"))
  val filelist=if(areaInput) generated.resolve("filelist.f") else Paths.get("verilog/filelist.f")
  Files.write(filelist,(if(areaInput) "student_top.sv\n" else "generated/student_top.sv\n").getBytes("UTF-8"))
  println(s"Generated $rtl")
}
