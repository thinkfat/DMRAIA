#pragma once

#include "fm_residual.hpp"

namespace dmr {
FmReferenceInput read_fm_reference(const std::filesystem::path& path);
void export_fm_residual(const std::filesystem::path& output,
                        const std::filesystem::path& iq,
                        const std::filesystem::path& reference,
                        const FmReferenceInput& input,
                        const FmResidualResult& result,
                        const ResidualCancel& cancel = {});
}
