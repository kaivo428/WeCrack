using System.IO;
using dnlib.DotNet;
using dnlib.DotNet.Emit;

namespace WeCrack;

// Patches WandAuxiliaryService.exe — the privileged .NET helper (net4.7.1) that WeMod uses to
// inject the trainer runtime (tophat_service_x64.dll) into the game process.
//
// Background: WeMod 12.62.0 rewrote this service to run a "Client integrity check" before
// honoring injection commands. When Wand.exe connects over the named pipe, the service resolves
// the connecting process, confirms it is Wand.exe, and verifies Wand.exe's AUTHENTICODE SIGNATURE
// is valid and signed by WeMod. Because WeCrack has to modify Wand.exe (updating the embedded
// asar-integrity hash so the patched app.asar loads), that signature is no longer valid, so the
// gate rejects every "InjectDll"/"CreateRemoteThread" command with "Client integrity check failed"
// and no trainer ever loads. The UI surfaces this as "problem loading the mods".
//
// The gate lives on the one type that holds the string constants "Wand.exe",
// "WandAuxiliaryService.exe", and "version.dll" (robust to the per-build obfuscated type/method
// names). We locate every `static bool <M>(PipeStream)` method on that type and replace EACH
// body with `return true`.
//
// Why "every" and not "the one": decompiling the real 12.77.0 service (recon, 2026-12) showed
// this type carries TWO such methods, not one — a thin try/catch wrapper (the sole externally
// called entry point) that delegates to a second method doing the actual process-resolution +
// signature check. Patching only the first match found by type.Methods enumeration order
// happens to still work today regardless of which of the two gets hit (the wrapper returns
// whatever the real check returns, so forcing either one to `true` makes the wrapper observe
// `true`), but that's an accident of the current call shape, not something to depend on. A
// future build could add a third pipe-handling method, or stop delegating, and a "grab the
// first match" patch would then silently leave a live check in place. Patching every candidate
// closes that gap at no cost: each candidate's own `IsAlreadyNeutralized` check makes repeat
// INSTALLs idempotent, same as before.
//
// Nothing verifies the service's own signature before it runs (its launcher invokes it by path;
// its Main does no self-check), so a re-written, now-unsigned service still executes normally.
//
// The service is an UNPACKED asar file, so after patching it on disk, AsarArchive.Save recomputes
// its per-file integrity record from the patched bytes — keeping Electron's asar validation happy.
internal static class ServicePatch
{
    // Applies the bypass to the assembly at `path`, writing the patched assembly back to the same
    // path. Returns a short human-readable description of what was patched. Throws on failure
    // (caller treats a throw as a hard install error — better to abort than ship a half-patch).
    public static string NeutralizeClientIntegrityGate(string path)
    {
        // dnlib keeps the file mapped while the module is open; load fully into memory and close
        // the handle before we overwrite the file.
        ModuleDefMD mod;
        using (var fs = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read))
            mod = ModuleDefMD.Load(fs);

        using (mod)
        {
            var gateType = FindGateType(mod)
                ?? throw new InvalidDataException(
                    "WandAuxiliaryService: couldn't find the integrity-gate type (markers Wand.exe / WandAuxiliaryService.exe / version.dll). Service layout may have changed.");

            var gates = FindGateMethods(gateType);
            if (gates.Count == 0)
                throw new InvalidDataException(
                    $"WandAuxiliaryService: gate type '{gateType.Name}' found but no 'static bool (PipeStream)' method in it. Service layout may have changed.");

            var descriptions = new List<string>();
            bool anyChanged = false;
            foreach (var gate in gates)
            {
                if (IsAlreadyNeutralized(gate))
                {
                    descriptions.Add($"{gate.Name} already neutralized");
                    continue;
                }

                var body = new CilBody();
                body.Instructions.Add(OpCodes.Ldc_I4_1.ToInstruction()); // push true
                body.Instructions.Add(OpCodes.Ret.ToInstruction());
                gate.Body = body;
                descriptions.Add($"{gate.Name}(PipeStream) → return true");
                anyChanged = true;
            }

            if (!anyChanged)
                return $"already neutralized ({gateType.Name}: {string.Join(", ", descriptions)})";

            var tmp = path + ".patched";
            mod.Write(tmp);
            // mod still holds the original file open until disposed; defer the swap to after the using.
            File.Move(tmp, path + ".__swap", overwrite: true);
            PendingSwap = (path + ".__swap", path);
            return $"neutralized {gateType.Name}: {string.Join(", ", descriptions)}";
        }
    }

    // dnlib releases the source file handle on Dispose; we write to a sidecar and finalize the swap
    // here so the original is never held open during the rename.
    private static (string From, string To)? PendingSwap;

    public static void FinalizeSwap()
    {
        if (PendingSwap is { } s)
        {
            File.Move(s.From, s.To, overwrite: true);
            PendingSwap = null;
        }
    }

    // Read-only check: is the gate already neutralized in the assembly at `path`?
    // Returns null if the file is missing or the gate can't be located (unknown layout).
    // True only when EVERY candidate gate method is neutralized — a partial patch (e.g. from an
    // older WeCrack build that only knew about one of several candidates) reports false, not
    // true, so VERIFY surfaces it as something to re-INSTALL rather than calling it done.
    public static bool? IsNeutralized(string path)
    {
        if (!File.Exists(path)) return null;
        try
        {
            using var fs = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read);
            using var mod = ModuleDefMD.Load(fs);
            var gateType = FindGateType(mod);
            if (gateType == null) return null;
            var gates = FindGateMethods(gateType);
            if (gates.Count == 0) return null;
            return gates.All(IsAlreadyNeutralized);
        }
        catch { return null; }
    }

    private static TypeDef? FindGateType(ModuleDefMD mod)
    {
        foreach (var t in mod.GetTypes())
        {
            bool wand = false, svc = false, ver = false;
            foreach (var f in t.Fields)
            {
                if (f.Constant?.Value is string s)
                {
                    if (s == "Wand.exe") wand = true;
                    else if (s == "WandAuxiliaryService.exe") svc = true;
                    else if (s == "version.dll") ver = true;
                }
            }
            if (wand && svc && ver) return t;
        }
        return null;
    }

    // Every `static bool <M>(PipeStream)` method on the gate type — see the class-level comment
    // for why we patch all of them rather than stopping at the first match.
    private static List<MethodDef> FindGateMethods(TypeDef gateType)
    {
        var found = new List<MethodDef>();
        foreach (var m in gateType.Methods)
        {
            if (!m.IsStatic || m.ReturnType.FullName != "System.Boolean") continue;
            if (m.Parameters.Count != 1) continue;
            if (m.Parameters[0].Type.FullName.Contains("PipeStream")) found.Add(m);
        }
        return found;
    }

    private static bool IsAlreadyNeutralized(MethodDef gate)
    {
        var instrs = gate.Body?.Instructions;
        return instrs is { Count: 2 }
            && instrs[0].OpCode == OpCodes.Ldc_I4_1
            && instrs[1].OpCode == OpCodes.Ret;
    }
}
