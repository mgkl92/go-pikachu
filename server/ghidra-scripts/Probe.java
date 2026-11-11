// Measure what a symbol-driven decompile pass actually costs before committing
// to a multi-hour bulk run, and prove the body-rebuild trick works.
//
// The ELF loader turns every STT_FUNC dynamic symbol into a Function, but with
// -noanalysis the body is left at 1 byte, and the decompiler then follows flow
// into whatever code sits after the symbol -- which corrupts control flow (a
// typical symptom is the reply half of an sc_* parser appearing inside the
// stack-canary branch).
//
// The fix is to rebuild each body on demand:
//   removeFunction(entry) -> DisassembleCommand(entry, followFlow) ->
//   CreateFunctionCmd(entry)
// which costs milliseconds per function and only runs for the functions we
// actually decompile, so the expensive whole-program analysis stays unused.
//
// Args: <filter> [limit]
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.cmd.function.CreateFunctionCmd;
import ghidra.app.decompiler.*;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import java.util.*;

public class Probe extends GhidraScript {
    @Override
    protected void run() throws Exception {
        String[] args = getScriptArgs();
        String filter = args.length > 0 ? args[0] : "TK_GerManager";
        int limit = args.length > 1 ? Integer.parseInt(args[1]) : 5;

        FunctionManager fm = currentProgram.getFunctionManager();
        println("PROBE functions=" + fm.getFunctionCount()
                + " imageBase=" + currentProgram.getImageBase());

        List<Function> hits = new ArrayList<>();
        for (Function f : fm.getFunctions(true)) {
            if (f.getName(true).contains(filter)) hits.add(f);
        }
        println("PROBE filter=" + filter + " matches=" + hits.size());

        DecompInterface dec = new DecompInterface();
        dec.setOptions(new DecompileOptions());
        if (!dec.openProgram(currentProgram)) {
            println("PROBE decompiler failed: " + dec.getLastMessage());
            return;
        }

        int n = 0;
        for (Function f : hits) {
            if (n >= limit) break;
            Address entry = f.getEntryPoint();
            long s0 = System.currentTimeMillis();
            long bodySize = f.getBody().getNumAddresses();

            // Rebuild the body so the decompiler knows where the function ends.
            if (bodySize <= 1) {
                fm.removeFunction(entry);
                DisassembleCommand dcmd = new DisassembleCommand(entry, null, true);
                dcmd.applyTo(currentProgram, monitor);
                CreateFunctionCmd ccmd = new CreateFunctionCmd(entry);
                ccmd.applyTo(currentProgram, monitor);
                Function rebuilt = fm.getFunctionAt(entry);
                if (rebuilt != null) { f = rebuilt; bodySize = f.getBody().getNumAddresses(); }
            }
            long msRebuild = System.currentTimeMillis() - s0;

            long s1 = System.currentTimeMillis();
            DecompileResults res = dec.decompileFunction(f, 120, monitor);
            long msDec = System.currentTimeMillis() - s1;
            String body = res.decompileCompleted()
                    ? res.getDecompiledFunction().getC()
                    : "<incomplete: " + res.getErrorMessage() + ">";
            // A corrupted body shows up as the stack-check failure path being
            // merged into the happy path; count it so the bulk run can report it.
            boolean suspicious = body.contains("Globals starting with '_' overlap")
                    || body.contains("stack_chk_guard) {\n");
            println("PROBE " + entry + " " + f.getName(true)
                    + " body=" + bodySize + " rebuildMs=" + msRebuild
                    + " decMs=" + msDec + " chars=" + body.length()
                    + (suspicious ? " SUSPICIOUS_FLOW" : ""));
            if (n == 0) {
                println("PROBE --- first body ---\n" + body);
            }
            n++;
        }
        dec.dispose();
    }
}
