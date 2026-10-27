// Dump sc_* parser field sequences, following delegating calls (depth <= 3).
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.FunctionIterator;
import java.util.*;
import java.util.regex.*;

public class ScDump extends GhidraScript {
    private static final Pattern READ =
        Pattern.compile("SerBuffer::(ReadUINT8|ReadUINT16|ReadUINT32|ReadUINT64|ReadUINT128|ReadString|PreReadUINT8|PreReadUINT16|PreReadUINT32|PreReadUINT64|SkipUINT8|SkipUINT16|SkipUINT32|SkipUINT64|Read|PreRead)\\s*\\(");
    private static final Pattern CALL = Pattern.compile("\\b([A-Za-z_][A-Za-z0-9_]*(?:::[A-Za-z_~][A-Za-z0-9_]*)+)\\s*\\(");

    private DecompInterface dec;
    private Map<String, Function> byName = new HashMap<>();
    private Map<String, String> cache = new HashMap<>();
    private Set<String> visiting = new HashSet<>();

    private String readsOf(String text) {
        StringBuilder sb = new StringBuilder();
        Matcher m = READ.matcher(text);
        while (m.find()) {
            if (sb.length() > 0) sb.append(',');
            sb.append(m.group(1));
        }
        return sb.toString();
    }

    private String resolve(Function f, int depth) {
        String name = f.getName(true);
        if (cache.containsKey(name)) return cache.get(name);
        if (depth > 3 || visiting.contains(name)) return "";
        visiting.add(name);
        String out = "";
        try {
            DecompileResults res = dec.decompileFunction(f, 45, monitor);
            if (res != null && res.decompileCompleted()) {
                String c = res.getDecompiledFunction().getC();
                out = readsOf(c);
                if (out.isEmpty()) {
                    StringBuilder sb = new StringBuilder();
                    Matcher m = CALL.matcher(c);
                    Set<String> seen = new HashSet<>();
                    while (m.find()) {
                        String callee = m.group(1);
                        if (callee.equals(name) || seen.contains(callee)) continue;
                        seen.add(callee);
                        Function g = byName.get(callee);
                        if (g == null) continue;
                        String sub = resolve(g, depth + 1);
                        if (sub.isEmpty()) continue;
                        if (sb.length() > 0) sb.append(',');
                        sb.append(sub);
                    }
                    out = sb.toString();
                }
            }
        } catch (Exception e) {
            out = "";
        }
        visiting.remove(name);
        cache.put(name, out);
        return out;
    }

    @Override
    public void run() throws Exception {
        dec = new DecompInterface();
        dec.openProgram(currentProgram);
        FunctionIterator all = currentProgram.getFunctionManager().getFunctions(true);
        while (all.hasNext()) {
            Function f = all.next();
            byName.put(f.getName(true), f);
        }
        println("SCBEGIN");
        int n = 0, withFields = 0;
        FunctionIterator it = currentProgram.getFunctionManager().getFunctions(true);
        while (it.hasNext() && !monitor.isCancelled()) {
            Function f = it.next();
            String name = f.getName(true);
            if (!name.contains("::sc_")) continue;
            String fields = resolve(f, 0);
            if (!fields.isEmpty()) withFields++;
            println("SC\t" + fields + "\t" + name);
            n++;
            if ((n % 200) == 0) println("SCPROGRESS\t" + n + "/" + withFields);
        }
        println("SCEND\t" + n + "\t" + withFields);
        dec.dispose();
    }
}
