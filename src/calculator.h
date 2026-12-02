// SPDX-FileCopyrightText: 2026 Cutefish Spotlight Contributors
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace spotlight {

struct CalculationResult
{
    double value = 0.0;
    std::string formatted;
};

// Evaluates a mathematical expression if the input looks like a calculation
// (not just a bare number, unless prefixed with '=' or using hex/constants/functions).
std::optional<CalculationResult> evaluateExpression(std::string_view input);

// Formats a floating-point result cleanly for inline Spotlight display.
std::string formatNumber(double value);

} // namespace spotlight
