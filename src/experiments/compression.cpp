#include "pd/compression.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using pd::CompressionRig;
using pd::Positions;
using Trajectory = std::vector<Positions>;
constexpr double tolerance = 1e-9;
constexpr int reference_limit = 300;

struct Output {
    std::ofstream frames, sections, summary;

    explicit Output(const std::filesystem::path& dir) {
        std::filesystem::create_directories(dir);
        auto open = [&](auto& stream, const char* name) {
            stream.exceptions(std::ios::failbit | std::ios::badbit);
            stream.open(dir / name);
            stream << std::setprecision(15);
        };
        open(frames, "compression.csv");
        open(sections, "sections.csv");
        open(summary, "budgets.csv");
        frames << "sample,step,phase,height,mid_width,top_force,volume_ratio,volume_rms,min_j,max_j,"
                  "min_stretch,max_stretch,nonpositive,iterations,relative_change,max_linear_residual,"
                  "inner_iterations,fallbacks,reuses,step_ms\n";
        sections << "sample,step,rest_x,rest_y,x,y,z\n";
        summary << "sample,k_rotation,k_strain,k_volume,budget,mean_iterations,max_iterations,"
                   "held_volume,held_volume_rms,held_width,held_force,held_min_stretch,held_max_stretch,"
                   "cross_step,peak_step,peak_height,min_j,nonpositive,fallbacks,reuses,"
                   "max_linear_residual,max_position_rms,mean_step_ms,factorizations\n";
    }

    void close() {
        frames.close();
        sections.close();
        summary.close();
    }
};

const char* phase(int step) {
    if (step <= CompressionRig::load_steps) return "compress";
    if (step <= CompressionRig::held_until) return "hold";
    return "release";
}

void run(const CompressionRig& rig, const pd::Sample& sample, int budget,
         Trajectory& reference, Output& out) {
    const bool strict = budget == 0;
    const auto& p = sample.material;
    const auto& X = rig.mesh()->vertices();
    pd::Solver solver(rig.mesh(), p, rig.fixed(1));
    pd::CompressionMetrics held{};
    double held_ratio = 0, peak = 0, minimum_j = 1, max_residual = 0, max_error = 0, ms = 0;
    int crossing = 0, peak_step = 0, max_iterations = 0, iterations = 0, inverted = 0;
    std::size_t fallbacks = 0, reuses = 0;
    for (int n = 1; n <= rig.total_steps; ++n) {
        const auto r = rig.advance(solver, strict ? reference_limit : budget, strict ? tolerance : 0);
        const auto& q = solver.state().positions;
        if (strict && !r.converged) {
            throw std::runtime_error(std::string(sample.name) + " failed to converge at step " +
                                     std::to_string(n) + ", normalized change x 1e9 = " +
                                     std::to_string(r.iterations.back().relative_change * 1e9));
        }
        double residual = 0;
        double last = r.iterations.front().after_local;
        for (const auto& it : r.iterations) {
            const double slack = 1e-11 * std::max(1.0, last);
            if (it.after_local > last + slack || it.after_global > it.after_local + slack ||
                it.relative_residual > 1e-11) {
                throw std::runtime_error("Objective or linear residual check failed");
            }
            last = it.after_global;
            residual = std::max(residual, it.relative_residual);
        }
        const auto m = rig.measure(solver, r);
        if (n <= rig.held_until && std::abs(m.height - rig.platen_height(n)) > 1e-12) {
            throw std::runtime_error("Inconsistent clamp height");
        }
        if (n == rig.held_until) {
            held = m;
            held_ratio = r.volume_ratio;
        } else if (n > rig.held_until) {
            if (crossing == 0 && m.height >= 1.0) crossing = n;
            if (m.height > peak) {
                peak = m.height;
                peak_step = n;
            }
        }
        minimum_j = std::min(minimum_j, r.min_j);
        inverted += r.nonpositive;
        fallbacks += r.volume_fallbacks;
        reuses += r.volume_reuses;
        max_residual = std::max(max_residual, residual);
        iterations += static_cast<int>(r.iterations.size());
        max_iterations = std::max(max_iterations, static_cast<int>(r.iterations.size()));
        ms += r.total_ms;

        if (strict) {
            reference.push_back(q);
            out.frames << sample.name << ',' << n << ',' << phase(n) << ',' << m.height << ','
                       << m.mid_width << ',' << m.top_force << ',' << r.volume_ratio << ',' << m.volume_rms << ','
                       << r.min_j << ',' << r.volume_ratios.maxCoeff() << ',' << m.min_stretch << ','
                       << m.max_stretch << ',' << r.nonpositive << ',' << r.iterations.size() << ','
                       << r.iterations.back().relative_change << ',' << residual << ',' << r.volume_iterations
                       << ',' << r.volume_fallbacks << ',' << r.volume_reuses << ',' << r.total_ms << '\n';
            if (n == rig.held_until || n == rig.held_until + 12) {
                for (int i = 0; i < X.rows(); ++i) {
                    if (X(i,2) == 0) {
                        out.sections << sample.name << ',' << n << ',' << X(i,0) << ',' << X(i,1)
                                     << ',' << q(i,0) << ',' << q(i,1) << ',' << q(i,2) << '\n';
                    }
                }
            }
        } else {
            const double error = (q - reference.at(n - 1)).norm() / std::sqrt(double(q.rows()));
            max_error = std::max(max_error, error);
        }
    }
    if (solver.factorizations() != 2 || inverted > 0) {
        throw std::runtime_error("Unexpected factorization count or inverted element");
    }
    const auto label = strict ? std::string("reference") : std::to_string(budget);
    out.summary << sample.name << ',' << p.stiffness << ',' << p.strain.stiffness << ','
                << p.volume.stiffness << ',' << label << ',' << double(iterations) / rig.total_steps
                << ',' << max_iterations << ',' << held_ratio << ',' << held.volume_rms << ','
                << held.mid_width << ',' << held.top_force << ',' << held.min_stretch << ',' << held.max_stretch << ','
                << crossing << ',' << peak_step << ',' << peak << ',' << minimum_j << ',' << inverted
                << ',' << fallbacks << ',' << reuses << ',' << max_residual << ',' << max_error
                << ',' << ms / rig.total_steps << ',' << solver.factorizations() << '\n';
    std::cout << sample.name << " / " << label << "  V/V0 " << held_ratio << "  width "
              << held.mid_width << "  peak " << peak << "  max RMS " << max_error
              << "  fallbacks " << fallbacks << "  reuses " << reuses
              << "  mean ms " << ms/rig.total_steps << std::endl;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) throw std::invalid_argument("Usage: pd_experiments output-directory");
        const CompressionRig rig;
        Output output(argv[1]);
        for (const auto& sample : pd::compression_samples()) {
            Trajectory reference;
            for (int budget : {0, 5, 20}) run(rig, sample, budget, reference, output);
        }
        output.close();
    } catch (const std::exception& e) {
        std::cerr << "FAIL  " << e.what() << '\n';
        return 1;
    }
}
