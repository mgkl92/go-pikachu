// Bulk-decompile libgame.so into readable C, one file per method, plus an
// index that carries the call graph.
//
// This is the "get the code out" step: the binary keeps all 91,993 dynamic
// symbols (mangled) and Ghidra's demangler turns them into real C++ names, so a
// decompile pass yields class/method structure that actually matches the
// original source layout -- not FUN_00f4b180 soup.
//
// Outputs (under --out):
//   src/<Namespace>/<method>.c      one file per function, header carries the
//                                   address, size, decompile time and callers
//   index.jsonl                     one JSON object per function: address,
//                                   namespace, name, size, ms, callers, callees
//   _failures.txt                   functions the decompiler could not finish
//
// The caller/callee graph is read from the reference manager, not from the
// decompiled text, so it stays correct even for functions whose body failed.
//
// Args are positional (analyzeHeadless treats anything starting with '-' as one
// of its own options, so these must not carry a '--' prefix):
//   1 filter <substring>     only functions whose fully-qualified name matches
//   2 limit <n>              stop after n functions (0 = no limit)
//   3 threads <n>            decompiler instances (default 4; each owns its own
//                            DecompInterface, which is how Ghidra parallelises)
//   4 out <dir>              output directory
//   5 sizes <tsv>            addr<TAB>size<TAB>name for every STT_FUNC symbol,
//                            dumped from the ELF .dynsym by
//                            tools/elf_symbol_sizes.py
//
// Why arg 5 matters: without analysis the body Ghidra computes is 1 byte, and
// flow-following it runs straight through the *next* symbol, because the PLT
// stubs are unresolved and therefore not known to be non-returning.  The
// classic symptom is an sc_* parser that appears to build and send a reply
// inside its own stack-canary branch.  The ELF already states each function's
// real length in st_size, so bounding the body with it and restricting
// disassembly to that range removes the whole class of corruption without
// paying for a full program analysis.
//
// Run it against a persisted project so the one-time analysis is not repeated:
//   support/analyzeHeadless <projdir> libgame -process -noanalysis \
//       -scriptPath <scripts> -postScript DecompileAll.java "" 0 4 /path/out
import ghidra.app.decompiler.*;
import ghidra.app.script.GhidraScript;
import ghidra.program.disassemble.Disassembler;
import ghidra.program.model.address.Address;
import ghidra.program.model.address.AddressSet;
import ghidra.program.model.address.AddressSetView;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import java.util.concurrent.*;
import java.util.concurrent.atomic.*;

public class DecompileAll extends GhidraScript {
    private Program program;
    private DecompInterface[] decs;
    private Disassembler[] diss;
    private int threads;
    private Map<Long, Long> sizes = new HashMap<>();

    @Override
    protected void run() throws Exception {
        String[] argv = getScriptArgs();
        String filter = argv.length > 0 ? argv[0] : "";
        int limit       = argv.length > 1 ? Integer.parseInt(argv[1]) : 0;
        threads         = argv.length > 2 ? Integer.parseInt(argv[2]) : 4;
        String outDir   = argv.length > 3 ? argv[3] : "/tmp/pkq-code";
        String sizesTsv = argv.length > 4 ? argv[4] : "";
        if (threads < 1) threads = 1;
        program = currentProgram;
        if (!sizesTsv.isEmpty()) loadSizes(sizesTsv);
        Path out = Paths.get(outDir);
        Files.createDirectories(out.resolve("src"));

        List<Function> work = new ArrayList<>();
        for (Function f : program.getFunctionManager().getFunctions(true)) {
            if (filter.isEmpty() || f.getName(true).contains(filter)) work.add(f);
        }
        if (limit > 0 && work.size() > limit) work = new ArrayList<>(work.subList(0, limit));
        println("DECOMPILE functions=" + work.size() + " filter='" + filter
                + "' threads=" + threads + " sizes=" + sizes.size()
                + " out=" + outDir);
        if (work.isEmpty()) { println("DECOMPILE nothing to do"); return; }

        decs = new DecompInterface[threads];
        diss = new Disassembler[threads];
        for (int i = 0; i < threads; i++) {
            decs[i] = new DecompInterface();
            decs[i].setOptions(new DecompileOptions());
            if (!decs[i].openProgram(program)) {
                println("DECOMPILE decompiler " + i + " failed: " + decs[i].getLastMessage());
                return;
            }
            diss[i] = Disassembler.getDisassembler(program, monitor, null);
        }

        final PrintWriter index = new PrintWriter(new BufferedWriter(
                new OutputStreamWriter(Files.newOutputStream(out.resolve("index.jsonl")),
                        StandardCharsets.UTF_8)));
        final PrintWriter fails = new PrintWriter(new BufferedWriter(
                new OutputStreamWriter(Files.newOutputStream(out.resolve("_failures.txt")),
                        StandardCharsets.UTF_8)));

        AtomicInteger done = new AtomicInteger();
        AtomicLong msTotal = new AtomicLong();
        AtomicLong charsTotal = new AtomicLong();
        long t0 = System.currentTimeMillis();

        ExecutorService pool = Executors.newFixedThreadPool(threads);
        List<Future<?>> futures = new ArrayList<>();
        final List<Function> workList = work;
        for (int i = 0; i < threads; i++) {
            final int slot = i;
            futures.add(pool.submit(() -> {
                for (int k = slot; k < workList.size(); k += threads) {
                    if (monitor.isCancelled()) return null;
                    Function f = workList.get(k);
                    long s0 = System.currentTimeMillis();
                    String body;
                    boolean ok;
                    long bound = boundBody(f);
                    try {
                        AddressSetView range = bound > 0
                                ? new AddressSet(f.getEntryPoint(),
                                        f.getEntryPoint().add(bound - 1))
                                : null;
                        if (range != null) diss[slot].disassemble(f.getEntryPoint(), range);
                        else diss[slot].disassemble(f.getEntryPoint(), null);
                        DecompileResults res = decs[slot].decompileFunction(f, 120, monitor);
                        ok = res.decompileCompleted();
                        body = ok ? res.getDecompiledFunction().getC()
                                  : "// decompile failed: " + res.getErrorMessage() + "\n";
                    } catch (Throwable t) {
                        ok = false;
                        body = "// decompile threw: " + t + "\n";
                    }
                    long ms = System.currentTimeMillis() - s0;
                    msTotal.addAndGet(ms);
                    charsTotal.addAndGet(body.length());

                    String ns = f.getParentNamespace() == null
                            ? "global" : f.getParentNamespace().getName(true);
                    String name = f.getName();
                    List<String> callers = callers(f);
                    List<String> callees = callees(f);
                    try {
                        writeFunction(out, ns, name, f, body, ms, callers);
                    } catch (IOException e) {
                        fails.println("write " + f.getName(true) + ": " + e);
                    }
                    synchronized (index) {
                        index.println(json(f, ns, name, ms, callers, callees, ok));
                    }
                    if (!ok) synchronized (fails) { fails.println(f.getEntryPoint() + " " + f.getName(true)); }
                    int n = done.incrementAndGet();
                    if (n % 250 == 0) {
                        println("DECOMPILE " + n + "/" + workList.size()
                                + " elapsed=" + (System.currentTimeMillis() - t0) / 1000 + "s");
                    }
                }
                return null;
            }));
        }
        for (Future<?> fu : futures) fu.get();
        pool.shutdown();

        index.close();
        fails.close();
        long wall = (System.currentTimeMillis() - t0) / 1000;
        int n = Math.max(1, done.get());
        println("DECOMPILE done n=" + done.get() + " wall=" + wall + "s"
                + " cpuMs=" + msTotal.get()
                + " avgMs=" + msTotal.get() / n
                + " avgChars=" + charsTotal.get() / n
                + " estimatedFullLibraryHours="
                + (program.getFunctionManager().getFunctionCount() * (msTotal.get() / n)) / 3600000.0);
        for (DecompInterface d : decs) d.dispose();
    }

    private void loadSizes(String tsv) throws IOException {
        // The TSV is keyed by file vaddr; Ghidra addresses are imageBase+vaddr.
        // Getting this wrong silently lands on a *different* symbol's size.
        long base = currentProgram.getImageBase().getOffset();
        int n = 0;
        for (String line : Files.readAllLines(Paths.get(tsv))) {
            String[] parts = line.split("\t");
            if (parts.length < 2) continue;
            try {
                long addr = Long.parseLong(parts[0], 16);
                long size = Long.parseLong(parts[1]);
                if (size > 0) { sizes.put(base + addr, size); n++; }
            } catch (NumberFormatException ignored) { }
        }
        println("DECOMPILE loaded " + n + " symbol sizes from " + tsv
                + " imageBase=0x" + Long.toHexString(base));
    }

    /**
     * Force the function body to the ELF st_size and return it, or 0 when the
     * symbol size is unknown.  Image base offset is handled by looking the
     * function up by its own address, so the table can be keyed by file vaddr.
     */
    private long boundBody(Function f) {
        Long size = sizes.get(f.getEntryPoint().getOffset());
        if (size == null) return 0;
        try {
            AddressSet set = new AddressSet(f.getEntryPoint(),
                    f.getEntryPoint().add(size - 1));
            f.setBody(set);
        } catch (Throwable t) {
            println("DECOMPILE setBody failed " + f.getEntryPoint() + " "
                    + f.getName(true) + " size=" + size + ": " + t);
            return 0;
        }
        long actual = f.getBody().getNumAddresses();
        if (actual != size) {
            println("DECOMPILE body mismatch " + f.getEntryPoint() + " want="
                    + size + " got=" + actual);
        }
        return size;
    }

    private void writeFunction(Path out, String ns, String name, Function f, String body,
                               long ms, List<String> callers) throws IOException {
        String safeNs = sanitize(ns);
        Path dir = out.resolve("src").resolve(safeNs);
        Files.createDirectories(dir);
        String file = sanitize(name) + ".c";
        StringBuilder sb = new StringBuilder();
        sb.append("// ").append(f.getName(true)).append('\n');
        sb.append("// addr ").append(f.getEntryPoint())
          .append("  size ").append(f.getBody().getNumAddresses())
          .append(" bytes  decompiled in ").append(ms).append(" ms\n");
        if (!callers.isEmpty()) {
            sb.append("// callers: ");
            for (int i = 0; i < callers.size(); i++) {
                if (i > 0) sb.append(", ");
                sb.append(callers.get(i));
            }
            sb.append('\n');
        }
        sb.append('\n').append(body);
        Files.write(dir.resolve(file), sb.toString().getBytes(StandardCharsets.UTF_8));
    }

    private static String sanitize(String s) {
        String r = s.replace("::", "__").replaceAll("[^A-Za-z0-9_.<>~-]", "_");
        if (r.length() > 120) r = r.substring(0, 120);
        return r.isEmpty() ? "empty" : r;
    }

    private List<String> callers(Function f) {
        List<String> out = new ArrayList<>();
        ReferenceManager rm = program.getReferenceManager();
        for (ReferenceIterator it = rm.getReferencesTo(f.getEntryPoint()); it.hasNext(); ) {
            Reference r = it.next();
            Function cf = program.getFunctionManager().getFunctionContaining(r.getFromAddress());
            if (cf == null || cf.equals(f)) continue;
            String n = cf.getName(true);
            if (!out.contains(n)) out.add(n);
            if (out.size() >= 12) break;
        }
        return out;
    }

    private List<String> callees(Function f) {
        List<String> out = new ArrayList<>();
        for (Instruction ins = program.getListing().getInstructionAt(f.getEntryPoint());
             ins != null && f.getBody().contains(ins.getAddress());
             ins = ins.getNext()) {
            for (Reference r : ins.getReferencesFrom()) {
                Function cf = program.getFunctionManager().getFunctionAt(r.getToAddress());
                if (cf == null || cf.equals(f)) continue;
                String n = cf.getName(true);
                if (!out.contains(n)) out.add(n);
            }
            if (out.size() >= 64) break;
        }
        return out;
    }

    private static String json(Function f, String ns, String name, long ms,
                               List<String> callers, List<String> callees, boolean ok) {
        StringBuilder sb = new StringBuilder(256);
        sb.append("{\"addr\":\"").append(f.getEntryPoint()).append('"');
        sb.append(",\"ns\":").append(q(ns));
        sb.append(",\"name\":").append(q(name));
        sb.append(",\"full\":").append(q(f.getName(true)));
        sb.append(",\"size\":").append(f.getBody().getNumAddresses());
        sb.append(",\"ms\":").append(ms);
        sb.append(",\"ok\":").append(ok);
        sb.append(",\"callers\":").append(arr(callers));
        sb.append(",\"callees\":").append(arr(callees));
        sb.append('}');
        return sb.toString();
    }

    private static String arr(List<String> xs) {
        StringBuilder sb = new StringBuilder("[");
        for (int i = 0; i < xs.size(); i++) {
            if (i > 0) sb.append(',');
            sb.append(q(xs.get(i)));
        }
        return sb.append(']').toString();
    }

    private static String q(String s) {
        StringBuilder sb = new StringBuilder("\"");
        for (char c : s.toCharArray()) {
            switch (c) {
                case '"':  sb.append("\\\""); break;
                case '\\': sb.append("\\\\"); break;
                case '\n': sb.append("\\n"); break;
                case '\r': sb.append("\\r"); break;
                case '\t': sb.append("\\t"); break;
                default:
                    if (c < 0x20) sb.append(String.format("\\u%04x", (int) c));
                    else sb.append(c);
            }
        }
        return sb.append('"').toString();
    }
}
