#include "service_patch.h"
#include "fileio.h"
#include "types.h"

#define INITGUID
#include <windows.h>
#include <cor.h>

// Free function exported by mscoree.dll (declared in the WinRT-only rometadata.h, which is not on
// the default include path). Linking mscoree.lib resolves it.
extern "C" HRESULT WINAPI MetaDataGetDispenser(REFCLSID rclsid, REFIID riid, LPVOID* ppv);

#include <stdexcept>
#include <vector>
#include <string>

namespace wc {
namespace {

// ---- PE helpers (operate on the raw file bytes) ----
uint32_t rd32(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }

// Map an RVA to a file offset using the section table. Returns SIZE_MAX on failure.
size_t rva_to_offset(const std::vector<uint8_t>& b, uint32_t rva) {
    if (b.size() < 0x40)
        return SIZE_MAX;
    uint32_t e_lfanew = rd32(b.data() + 0x3C);
    if (e_lfanew + 24 > b.size() || rd32(b.data() + e_lfanew) != 0x00004550) // "PE\0\0"
        return SIZE_MAX;
    uint32_t coff = e_lfanew + 4;
    uint16_t numSections = rd16(b.data() + coff + 2);
    uint16_t optSize = rd16(b.data() + coff + 16);
    uint32_t sectStart = coff + 20 + optSize;
    for (uint16_t i = 0; i < numSections; ++i) {
        const uint8_t* s = b.data() + sectStart + i * 40;
        if (sectStart + i * 40 + 40 > b.size())
            return SIZE_MAX;
        uint32_t vsize = rd32(s + 8);
        uint32_t vaddr = rd32(s + 12);
        uint32_t rawSize = rd32(s + 16);
        uint32_t rawPtr = rd32(s + 20);
        uint32_t span = vsize > rawSize ? vsize : rawSize;
        if (rva >= vaddr && rva < vaddr + span) {
            size_t off = (size_t)rawPtr + (rva - vaddr);
            return off < b.size() ? off : SIZE_MAX;
        }
    }
    return SIZE_MAX;
}

// True iff the method body at `rva` is already our clean `return true` form:
//   tiny header, CodeSize == 2, bytes { ldc.i4.1, ret }; or
//   fat header, no EH sections, no locals, CodeSize == 2, bytes { ldc.i4.1, ret }.
// This is strict on purpose — a pristine method that merely happens to start 0x17 0x2A
// (e.g. a `ret` trapped inside a try, the old bug) must read as NOT neutralized so VERIFY
// reports ORIGINAL and INSTALL re-patches it properly.
bool method_is_clean_return_true(const std::vector<uint8_t>& b, uint32_t rva) {
    size_t off = rva_to_offset(b, rva);
    if (off == SIZE_MAX || off >= b.size())
        return false;
    uint8_t b0 = b[off];
    if ((b0 & 0x3) == 0x2) { // tiny
        uint32_t codeSize = b0 >> 2;
        size_t cs = off + 1;
        return codeSize == 2 && cs + 2 <= b.size() && b[cs] == 0x17 && b[cs + 1] == 0x2A;
    }
    if ((b0 & 0x3) == 0x3) { // fat
        if (off + 12 > b.size())
            return false;
        uint16_t w = rd16(b.data() + off);
        uint32_t hdrDwords = (w >> 12) & 0xF;
        bool moreSects = (b0 & 0x08) != 0;
        uint32_t codeSize = rd32(b.data() + off + 4);
        size_t cs = off + (size_t)hdrDwords * 4;
        return !moreSects && codeSize == 2 && cs + 2 <= b.size() && b[cs] == 0x17 && b[cs + 1] == 0x2A;
    }
    return false;
}

// Rewrite the method body at `rva` to a clean `ldc.i4.1; ret` IN PLACE. Mirrors what dnlib's
// `mod.Write()` produces for `gate.Body = { ldc.i4.1, ret }`: a 2-byte method with NO exception
// handlers and NO locals. For a FAT method we rewrite the whole 12-byte header — clearing the
// MoreSects (EH) and InitLocals flags, nulling the local-var sig token, and setting CodeSize=2 —
// so the trailing original code + EH table become dead slack the runtime never reads. Without this
// the `ret` lands inside the method's original try block ("Return out of try block" -> the JIT
// throws InvalidProgramException the first time the service calls the gate, killing it). Returns
// false if the body can't be located or the hole is too small to hold 2 code bytes.
bool neutralize_method_body(std::vector<uint8_t>& b, uint32_t rva) {
    size_t off = rva_to_offset(b, rva);
    if (off == SIZE_MAX || off >= b.size())
        return false;
    uint8_t b0 = b[off];
    if ((b0 & 0x3) == 0x2) { // tiny: never has EH or locals
        uint32_t codeSize = b0 >> 2;
        if (codeSize < 2 || off + 3 > b.size()) // need room for the 2 code bytes
            return false;
        b[off] = (uint8_t)((2u << 2) | 0x2); // CodeSize = 2
        b[off + 1] = 0x17;                    // ldc.i4.1
        b[off + 2] = 0x2A;                    // ret
        return true;
    }
    if ((b0 & 0x3) == 0x3) { // fat
        if (off + 12 > b.size())
            return false;
        uint16_t w = rd16(b.data() + off);
        uint32_t hdrDwords = (w >> 12) & 0xF;
        if (hdrDwords < 3)
            return false;
        size_t cs = off + (size_t)hdrDwords * 4;
        if (cs + 2 > b.size())
            return false;
        uint16_t newW = (uint16_t)((hdrDwords << 12) | 0x3); // FatFormat, no MoreSects, no InitLocals
        b[off + 0] = (uint8_t)(newW & 0xFF);
        b[off + 1] = (uint8_t)(newW >> 8);
        b[off + 2] = 0x08; // MaxStack = 8 (lo)
        b[off + 3] = 0x00; // MaxStack (hi)
        b[off + 4] = 0x02; // CodeSize = 2
        b[off + 5] = 0x00;
        b[off + 6] = 0x00;
        b[off + 7] = 0x00;
        b[off + 8] = 0x00; // LocalVarSigTok = 0 (no locals)
        b[off + 9] = 0x00;
        b[off + 10] = 0x00;
        b[off + 11] = 0x00;
        b[cs + 0] = 0x17; // ldc.i4.1
        b[cs + 1] = 0x2A; // ret
        return true;
    }
    return false;
}

// ---- metadata signature reader ----
uint32_t read_compressed(const uint8_t*& p, const uint8_t* end) {
    if (p >= end)
        return 0;
    uint8_t b0 = *p++;
    if ((b0 & 0x80) == 0)
        return b0;
    if ((b0 & 0xC0) == 0x80) {
        if (p >= end)
            return 0;
        uint8_t b1 = *p++;
        return ((b0 & 0x3F) << 8) | b1;
    }
    if (p + 3 > end)
        return 0;
    uint32_t v = (b0 & 0x1F) << 24;
    v |= (uint32_t)p[0] << 16;
    v |= (uint32_t)p[1] << 8;
    v |= p[2];
    p += 3;
    return v;
}

mdToken decode_typedeforref(uint32_t coded) {
    uint32_t tag = coded & 0x3;
    uint32_t index = coded >> 2;
    switch (tag) {
    case 0:
        return (mdToken)(mdtTypeDef | index);
    case 1:
        return (mdToken)(mdtTypeRef | index);
    case 2:
        return (mdToken)(mdtTypeSpec | index);
    default:
        return mdTokenNil;
    }
}

std::string resolve_type_name(IMetaDataImport2* imp, mdToken tk) {
    wchar_t name[1024];
    ULONG n = 0;
    if ((tk & 0xFF000000) == mdtTypeRef) {
        mdToken scope;
        if (SUCCEEDED(imp->GetTypeRefProps(tk, &scope, name, 1024, &n)))
            return to_utf8(std::wstring(name, n ? n - 1 : 0));
    } else if ((tk & 0xFF000000) == mdtTypeDef) {
        DWORD flags;
        mdToken ext;
        if (SUCCEEDED(imp->GetTypeDefProps(tk, name, 1024, &n, &flags, &ext)))
            return to_utf8(std::wstring(name, n ? n - 1 : 0));
    }
    return {};
}

// Skip custom modifiers / byref markers; leaves p at the element type byte.
void skip_mods(const uint8_t*& p, const uint8_t* end, IMetaDataImport2* imp) {
    while (p < end) {
        uint8_t et = *p;
        if (et == ELEMENT_TYPE_CMOD_OPT || et == ELEMENT_TYPE_CMOD_REQD) {
            ++p;
            read_compressed(p, end); // TypeDefOrRef coded token
            (void)imp;
        } else if (et == ELEMENT_TYPE_BYREF) {
            ++p;
        } else {
            break;
        }
    }
}

// True iff the method sig is: static-compatible (no HASTHIS), returns Boolean, exactly one param,
// and that param's type name contains "PipeStream".
bool sig_is_pipe_gate(const uint8_t* sig, ULONG cb, IMetaDataImport2* imp) {
    const uint8_t* p = sig;
    const uint8_t* end = sig + cb;
    if (p >= end)
        return false;
    uint8_t cc = *p++;
    if (cc & 0x20) // HASTHIS -> not static
        return false;
    if (cc & 0x10) // GENERIC
        read_compressed(p, end);
    uint32_t paramCount = read_compressed(p, end);
    if (paramCount != 1)
        return false;
    // return type
    skip_mods(p, end, imp);
    if (p >= end || *p != ELEMENT_TYPE_BOOLEAN)
        return false;
    ++p;
    // single param
    skip_mods(p, end, imp);
    if (p >= end)
        return false;
    uint8_t et = *p++;
    if (et != ELEMENT_TYPE_CLASS && et != ELEMENT_TYPE_VALUETYPE)
        return false;
    uint32_t coded = read_compressed(p, end);
    mdToken tk = decode_typedeforref(coded);
    if (tk == mdTokenNil)
        return false;
    std::string name = resolve_type_name(imp, tk);
    return name.find("PipeStream") != std::string::npos;
}

struct GateMethod {
    std::string name;
    uint32_t rva;
};
struct GateInfo {
    bool found = false;
    std::string typeName;
    std::vector<GateMethod> methods;
};

// Open a metadata scope over the bytes and locate the gate type + its PipeStream methods.
GateInfo analyze(const std::vector<uint8_t>& bytes, std::string& err) {
    GateInfo info;
    IMetaDataDispenser* disp = nullptr;
    HRESULT hr = MetaDataGetDispenser(CLSID_CorMetaDataDispenser, IID_IMetaDataDispenser, (void**)&disp);
    if (FAILED(hr) || !disp) {
        err = "MetaDataGetDispenser failed";
        return info;
    }
    IMetaDataImport2* imp = nullptr;
    hr = disp->OpenScopeOnMemory(bytes.data(), (ULONG)bytes.size(), ofReadOnly, IID_IMetaDataImport2,
                                 (IUnknown**)&imp);
    if (FAILED(hr) || !imp) {
        disp->Release();
        err = "OpenScopeOnMemory failed (not a managed assembly?)";
        return info;
    }

    HCORENUM e = nullptr;
    mdTypeDef types[256];
    ULONG got = 0;
    mdTypeDef gateType = mdTypeDefNil;
    while (SUCCEEDED(imp->EnumTypeDefs(&e, types, 256, &got)) && got > 0) {
        for (ULONG i = 0; i < got && gateType == mdTypeDefNil; ++i) {
            bool wand = false, svc = false, ver = false;
            HCORENUM fe = nullptr;
            mdFieldDef fields[256];
            ULONG fgot = 0;
            while (SUCCEEDED(imp->EnumFields(&fe, types[i], fields, 256, &fgot)) && fgot > 0) {
                for (ULONG k = 0; k < fgot; ++k) {
                    DWORD cplusType = 0;
                    UVCP_CONSTANT val = nullptr;
                    ULONG valLen = 0;
                    DWORD attr = 0;
                    if (FAILED(imp->GetFieldProps(fields[k], nullptr, nullptr, 0, nullptr, &attr, nullptr,
                                                  nullptr, &cplusType, &val, &valLen)))
                        continue;
                    if (val && cplusType == ELEMENT_TYPE_STRING) {
                        std::wstring s((const wchar_t*)val, valLen);
                        std::string u = to_utf8(s);
                        if (u == "Wand.exe")
                            wand = true;
                        else if (u == "WandAuxiliaryService.exe")
                            svc = true;
                        else if (u == "version.dll")
                            ver = true;
                    }
                }
            }
            if (fe)
                imp->CloseEnum(fe);
            if (wand && svc && ver)
                gateType = types[i];
        }
        if (gateType != mdTypeDefNil)
            break;
    }
    if (e)
        imp->CloseEnum(e);

    if (gateType == mdTypeDefNil) {
        imp->Release();
        disp->Release();
        err = "gate type not found (markers Wand.exe / WandAuxiliaryService.exe / version.dll)";
        return info;
    }

    {
        wchar_t tn[1024];
        ULONG n = 0;
        DWORD flags;
        mdToken ext;
        if (SUCCEEDED(imp->GetTypeDefProps(gateType, tn, 1024, &n, &flags, &ext)))
            info.typeName = to_utf8(std::wstring(tn, n ? n - 1 : 0));
    }

    HCORENUM me = nullptr;
    mdMethodDef methods[256];
    ULONG mgot = 0;
    while (SUCCEEDED(imp->EnumMethods(&me, gateType, methods, 256, &mgot)) && mgot > 0) {
        for (ULONG i = 0; i < mgot; ++i) {
            wchar_t mname[512];
            ULONG nlen = 0;
            DWORD attr = 0, implFlags = 0;
            PCCOR_SIGNATURE sig = nullptr;
            ULONG sigLen = 0;
            ULONG rva = 0;
            if (FAILED(imp->GetMethodProps(methods[i], nullptr, mname, 512, &nlen, &attr, &sig, &sigLen,
                                           &rva, &implFlags)))
                continue;
            if (!(attr & mdStatic))
                continue;
            if (rva == 0)
                continue;
            if (!sig_is_pipe_gate(sig, sigLen, imp))
                continue;
            info.methods.push_back({to_utf8(std::wstring(mname, nlen ? nlen - 1 : 0)), rva});
        }
    }
    if (me)
        imp->CloseEnum(me);

    imp->Release();
    disp->Release();
    info.found = true;
    return info;
}

} // namespace

std::string service_patch_neutralize(const std::wstring& path) {
    auto bytes = read_all_bytes(path);
    std::string err;
    GateInfo gate = analyze(bytes, err);
    if (!gate.found)
        throw std::runtime_error("WandAuxiliaryService: " + err + ". Service layout may have changed.");
    if (gate.methods.empty())
        throw std::runtime_error("WandAuxiliaryService: gate type '" + gate.typeName +
                                 "' found but no 'static bool (PipeStream)' method in it.");

    std::vector<std::string> descs;
    bool anyChanged = false;
    for (const auto& m : gate.methods) {
        if (method_is_clean_return_true(bytes, m.rva)) {
            descs.push_back(m.name + " already neutralized");
            continue;
        }
        if (!neutralize_method_body(bytes, m.rva))
            throw std::runtime_error("WandAuxiliaryService: couldn't rewrite method '" + m.name +
                                     "' body (unexpected header/layout)");
        descs.push_back(m.name + "(PipeStream) -> return true");
        anyChanged = true;
    }

    std::string joined;
    for (size_t i = 0; i < descs.size(); ++i)
        joined += (i ? ", " : "") + descs[i];

    if (!anyChanged)
        return "already neutralized (" + gate.typeName + ": " + joined + ")";

    write_all_bytes(path, bytes);
    return "neutralized " + gate.typeName + ": " + joined;
}

std::optional<bool> service_patch_is_neutralized(const std::wstring& path) {
    if (!file_exists(path))
        return std::nullopt;
    std::vector<uint8_t> bytes;
    try {
        bytes = read_all_bytes(path);
    } catch (...) {
        return std::nullopt;
    }
    std::string err;
    GateInfo gate = analyze(bytes, err);
    if (!gate.found || gate.methods.empty())
        return std::nullopt;
    for (const auto& m : gate.methods) {
        if (!method_is_clean_return_true(bytes, m.rva))
            return false;
    }
    return true;
}

} // namespace wc
