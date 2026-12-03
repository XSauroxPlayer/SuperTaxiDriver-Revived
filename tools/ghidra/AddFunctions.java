// Creates functions at the addresses listed in a file ("addr [name]" per line): callbacks the game passes
// to DirectX, which Ghidra sees only as data.
// @category SuperTaxi
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.symbol.SourceType;
import java.nio.file.*;

public class AddFunctions extends GhidraScript {
    @Override
    protected void run() throws Exception {
        for (String line : Files.readAllLines(Paths.get(getScriptArgs()[0]))) {
            String[] p = line.trim().split("\s+");
            if (p.length == 0 || p[0].isEmpty() || p[0].startsWith("#")) continue;
            Address a = toAddr(Long.parseLong(p[0], 16));
            if (getFunctionAt(a) == null) {
                new DisassembleCommand(a, null, true).applyTo(currentProgram, monitor);
                createFunction(a, null);
            }
            if (p.length > 1 && getFunctionAt(a) != null) getFunctionAt(a).setName(p[1], SourceType.USER_DEFINED);
        }
    }
}
