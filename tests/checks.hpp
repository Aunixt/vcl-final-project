#pragma once

#include "pd/solver.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace checks {

inline void require(bool condition, const char* what) {
    if (!condition) throw std::runtime_error(what);
}

template<class Error = std::invalid_argument, class Action>
void expect_error(Action action, const char* what) {
    try {
        action();
    } catch (const Error&) {
        return;
    }
    throw std::runtime_error(what);
}

inline void check_iterations(const pd::StepReport& report) {
    double previous = std::numeric_limits<double>::infinity();
    for (const auto& it : report.iterations) {
        const double slack = 1e-12 * std::max(1.0, it.after_local);
        require(it.after_local <= previous + slack, "objective increased during local projection");
        require(it.after_global <= it.after_local + slack, "objective increased during global solve");
        require(it.relative_residual < 1e-12, "large linear residual");
        previous = it.after_global;
    }
}

void check_dynamics(const char* csv_path);

}  // namespace checks
