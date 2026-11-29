
//> using scala 2.13.12
//> using jvm 17
//> using dep org.chipsalliance::chisel:6.4.0
//> using plugin org.chipsalliance:::chisel-plugin:6.4.0
//> using dep edu.berkeley.cs::chiseltest:6.0.0
//> using options -unchecked -deprecation -feature -language:reflectiveCalls
// Unused imports in the draft are not compilation errors.

package ROB
import chisel3._
import chiseltest._
import chiseltest.RawTester.test
import chisel3.util._
import _root_.circt.stage.ChiselStage

class ROB extends Bundle{
    val id = UInt(32.W)
    val value = UInt(32.W)
    val dest = SInt(32.W)
    val type_ = SInt(32.W)//if store memory: type=1/2/4; if branch: type<0 ;otherwise type=0
    val control = UInt(2.W) // 0: other, 1: call, 2: return
    val predicted_target = UInt(32.W)
    val control_target = UInt(32.W)
    val link_dest = SInt(32.W)
    val ras = Bool()
    val ready = Bool()
}