#pragma once

namespace dmr {
enum class Protocol { dmr, m17 };

constexpr double nominal_inner_hz(Protocol protocol)
{
    return protocol == Protocol::m17 ? 800 : 648;
}
}
