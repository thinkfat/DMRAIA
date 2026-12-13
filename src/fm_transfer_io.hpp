#pragma once

#include "fm_transfer.hpp"

namespace dmr {
void export_fm_transfer(const std::filesystem::path& output,
                        const std::filesystem::path& iq,
                        const std::filesystem::path& reference,
                        const FmReferenceInput& input,
                        const FmResidualResult& source,
                        const FmTransferConfig& config,
                        const FmTransferResult& transfer);
}
