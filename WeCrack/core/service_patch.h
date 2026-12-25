#pragma once
// C++ port of ServicePatch.cs. Neutralizes WandAuxiliaryService.exe's client-integrity gate by
// forcing every `static bool <M>(PipeStream)` method on the gate type (the type carrying the
// string constants "Wand.exe", "WandAuxiliaryService.exe", "version.dll") to `return true`.
//
// Instead of dnlib we use the CLR unmanaged metadata reader (IMetaDataImport2) to LOCATE the
// gate type/methods semantically (by those constants + signature), then byte-patch each method
// body in place (ldc.i4.1; ret = 0x17 0x2A). Same-length in-place edit: no metadata rewrite.
#include <optional>
#include <string>

namespace wc {
// Patches the file at `path` and returns a human description. Throws std::runtime_error on failure.
std::string service_patch_neutralize(const std::wstring& path);
// Read-only: null if the file is missing or the gate can't be located; otherwise true iff EVERY
// gate method is already neutralized.
std::optional<bool> service_patch_is_neutralized(const std::wstring& path);
} // namespace wc
