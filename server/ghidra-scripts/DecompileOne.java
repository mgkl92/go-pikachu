// Decompile a single function by its Ghidra address and print the body to stdout.
//
// Why this exists: tools/decompile_index.py files functions by
// `<Class>/<method>.c`, so two overloads that share a demangled name overwrite
// each other and one body is lost (PM_LayerGerHandBookRank::onServerMsgRecv at
// 0x16a4d48 survived only as its 8-byte thunk in readable/). Addresses here are
// the ones in reverse/code/index.jsonl, imageBase included -- no translation.
//
// Usage:
//   export JAVA_HOME=/opt/homebrew/opt/openjdk@21/libexec/openjdk.jdk/Contents/Home
//   ~/tools/ghidra_12.1.4_PUBLIC/support/analyzeHeadless reverse/ghidra libgame \
//     -process -noanalysis -scriptPath server/ghidra-scripts \
//     -postScript DecompileOne.java 016a4d48
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.Function;

public class DecompileOne extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length < 1) {
            println("usage: DecompileOne.java <ghidra address, e.g. 016a4d48>");
            return;
        }
        long addr = Long.parseLong(args[0].replace("0x", ""), 16);
        Address at = currentProgram.getAddressFactory().getDefaultAddressSpace().getAddress(addr);
        Function f = getFunctionAt(at);
        if (f == null) {
            println("no function at " + at);
            return;
        }
        println("FUNC " + f.getName(true) + " @ " + f.getEntryPoint());
        DecompInterface di = new DecompInterface();
        di.openProgram(currentProgram);
        DecompileResults r = di.decompileFunction(f, 120, monitor);
        if (!r.decompileCompleted()) {
            println("FAIL " + r.getErrorMessage());
            return;
        }
        println(r.getDecompiledFunction().getC());
    }
}
