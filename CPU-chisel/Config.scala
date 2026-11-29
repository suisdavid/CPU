//> using scala 2.13.12
//> using jvm 17
//> using dep org.chipsalliance::chisel:6.4.0
//> using plugin org.chipsalliance:::chisel-plugin:6.4.0
//> using dep edu.berkeley.cs::chiseltest:6.0.0
//> using options -unchecked -deprecation -feature -language:reflectiveCalls
// Unused imports in the draft are not compilation errors.

package Config
import chisel3._
import chiseltest._
import chiseltest.RawTester.test
import chisel3.util._
import _root_.circt.stage.ChiselStage

object CPUConfig {
  // Keep modulo-16 arithmetic on an explicit four-bit net before indexing packed
  // Vec[Bundle] RTL. Otherwise Verilator 5.020 can widen an inlined index sum.
  def ringIndex(ptr: UInt, step: UInt): UInt = {
    val index = Wire(UInt(4.W))
    index := ptr + step
    dontTouch(index)
    index
  }

  val issueWidth: Int = 4
  val loadConcurrency: Int = 4
  require(loadConcurrency >= 1)
  val storeBufferWidth: Int = 4
  require(storeBufferWidth >= 1)
  val ROBWidth: Int = 16
  val RSWidth: Int = 16
  val ALU_NUM: Int = 4
  val issuerBufferWidth: Int = 16

  //for Predictor
  val PBIT: Int = 8
  val PSIZE: Int = (1<<PBIT)
  val HISTORY_MASK: Int = (1<<PBIT)-1
  val KBIT: Int = 4
  val KSIZE: Int = (1<<(PBIT+KBIT))
  val BTB_SETS: Int = 64
  require(BTB_SETS >= 2 && isPow2(BTB_SETS))
  val RAS_DEPTH: Int = 8
  require(RAS_DEPTH >= 1 && isPow2(RAS_DEPTH))

  //for Cache
  val setSIZE: Int = 256
  val setBIT: Int = 8
  val lineNum: Int = 4
}