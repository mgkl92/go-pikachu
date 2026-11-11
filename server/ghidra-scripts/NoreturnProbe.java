// Find the PLT/import thunks that must be treated as non-returning.
//
// Without a full analysis the ELF import thunks stay unnamed (`func_0x118e930`),
// so the decompiler assumes `__stack_chk_fail` returns, follows the fall-through
// past the function body, and renders the *next* function's prologue inside the
// canary branch.  This probe reports what the listing actually has, and what
// relocation backs each unnamed thunk, before we commit to a fix.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.util.*;

public class NoreturnProbe extends GhidraScript {
    @Override
    protected void run() throws Exception {
        String[] names = {"__stack_chk_fail", "abort", "exit", "_exit", "__cxa_throw",
                          "__assert", "__assert2", "pthread_exit", "longjmp",
                          "__cxa_rethrow", "terminate"};
        FunctionManager fm = currentProgram.getFunctionManager();
        Set<String> wanted = new HashSet<>(Arrays.asList(names));

        println("PROBE total functions=" + fm.getFunctionCount());
        int hits = 0;
        for (Function f : fm.getFunctions(true)) {
            String n = f.getName();
            if (wanted.contains(n)) {
                println("PROBE named " + f.getEntryPoint() + " " + f.getName(true)
                        + " noreturn=" + f.hasNoReturn());
                hits++;
            }
        }
        println("PROBE named-thunk hits=" + hits);

        // The stub the decompiler kept walking into.
        Address a = currentProgram.getAddressFactory().getDefaultAddressSpace().getAddress(0x118e930L);
        Function stub = fm.getFunctionAt(a);
        println("PROBE stub@0x118e930 = " + (stub == null ? "null" : stub.getName(true)));
        // Walk the stub's instructions and print any reference target, which is
        // the GOT slot the relocation was applied to.
        {
            for (Instruction ins = currentProgram.getListing().getInstructionAt(a);
                 ins != null && ins.getAddress().getOffset() < 0x118e960L;
                 ins = ins.getNext()) {
                StringBuilder sb = new StringBuilder("PROBE   " + ins.getAddress() + " " + ins);
                for (Reference r : ins.getReferencesFrom()) {
                    sb.append(" -> ").append(r.getToAddress());
                    Symbol s = currentProgram.getSymbolTable().getPrimarySymbol(r.getToAddress());
                    if (s != null) sb.append(" [").append(s.getName(true)).append("]");
                }
                println(sb.toString());
            }
        }
        // How many functions even have a canary check?
        int canary = 0, external = 0;
        for (Symbol s : currentProgram.getSymbolTable().getAllSymbols(true)) {
            if (s.getSymbolType() == SymbolType.LABEL && s.isExternal()) external++;
        }
        println("PROBE external labels=" + external);
    }
}
