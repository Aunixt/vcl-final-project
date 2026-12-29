#include "pd/solver.hpp"
#include "contact_step.hpp"

#include <Eigen/LU>
#include <Eigen/Geometry>
#include <Eigen/SparseCholesky>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace pd {
namespace {

using Clock = std::chrono::steady_clock;
using Sparse = Eigen::SparseMatrix<double>;
using Triplet = Eigen::Triplet<double>;

double elapsed_ms(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

void validate_rows(const Positions& values, Eigen::Index rows, const char* name) {
    if (values.rows() != rows || !values.allFinite()) {
        throw std::invalid_argument(std::string("Wrong size or non-finite ") + name);
    }
}

double inertia(const Positions& q, const Positions& y, const Eigen::VectorXd& diagonal) {
    return 0.5 * diagonal.dot((q - y).rowwise().squaredNorm());
}

void measure_volumes(const TetMesh& mesh, const Positions& q, StepReport& report) {
    report.volume_ratios.resize(mesh.elements().size());
    report.nonpositive=0;
    double volume = 0.0;
    int e = 0;
    for (const auto& element : mesh.elements()) {
        const double j = element.rest.deformation_gradient(element.gather(q)).determinant();
        if (!std::isfinite(j)) {
            throw std::runtime_error("Non-finite volume ratio at tetrahedron " + std::to_string(e));
        }
        report.volume_ratios(e++) = j;
        volume += j * element.rest.volume;
        if (j <= 0.0) ++report.nonpositive;
    }
    report.min_j = report.volume_ratios.minCoeff();
    report.volume_ratio = volume / mesh.volume();
    if (!std::isfinite(report.volume_ratio)) throw std::runtime_error("Non-finite total volume");
}

// Optional inequality projection after the last PD iteration. Solve the
// linearized signed-volume condition in a lumped mass metric. Neighbors share
// nodes, so recheck the actual determinant of every element at the end of a sweep.
void guard_orientation(const TetMesh& mesh,Positions& q,const Eigen::VectorXd& mass,
                       const std::vector<int>& free_index,const detail::ContactStep* contact,
                       StepReport& report) {
    constexpr double minimum=0.10;
    for (int pass=0;pass<80 && report.min_j<minimum-1e-8;++pass) {
        for (const auto& e:mesh.elements()) {
            const auto& v=e.vertices;
            const Eigen::Vector3d a=q.row(v[1])-q.row(v[0]);
            const Eigen::Vector3d b=q.row(v[2])-q.row(v[0]);
            const Eigen::Vector3d c=q.row(v[3])-q.row(v[0]);
            const double target=6*e.rest.volume*minimum;
            const double deficit=target-a.dot(b.cross(c));
            if (deficit<=0) continue;
            Eigen::Vector3d grad[4];
            grad[1]=b.cross(c);
            grad[2]=c.cross(a);
            grad[3]=a.cross(b);
            grad[0]=-grad[1]-grad[2]-grad[3];
            double weight=0;
            for (int k=0;k<4;++k) {
                if (free_index[v[k]]>=0) weight+=grad[k].squaredNorm()/mass(v[k]);
            }
            if (!(weight>0)) continue;
            for (int k=0;k<4;++k) {
                const int id=v[k],i=free_index[id];
                if (i<0) continue;
                Eigen::Vector3d delta=(deficit/weight/mass(id))*grad[k];
                if (contact) contact->constrain_delta(i,q.row(id),delta);
                q.row(id)+=delta.transpose();
            }
            ++report.corrections;
        }
        measure_volumes(mesh,q,report);
    }
    if (report.min_j<minimum-1e-8) {
        throw std::runtime_error("Cannot maintain positive volumes under this load");
    }
    if (report.corrections) report.converged=false;
}

}  // namespace

struct Solver::System {
    Parameters params;
    std::vector<int> fixed, free, free_index;
    Eigen::VectorXd mass, diagonal;
    Sparse Hff, Hfc;
    Eigen::SimplicialLLT<Sparse> factor;

    System(const TetMesh& mesh, Parameters p, std::vector<int> ids)
        : params(p), fixed(std::move(ids)), free_index(mesh.vertices().rows(), -1) {
        const int n = static_cast<int>(mesh.vertices().rows());
        const double h2 = p.time_step * p.time_step;

        std::vector<int> fixed_index(n, -1);
        int column = 0;
        for (int id : fixed) {
            if (id < 0 || id >= n || fixed_index[id] != -1) {
                throw std::invalid_argument("Invalid or duplicate fixed vertex");
            }
            fixed_index[id] = column++;
        }
        for (int id = 0; id < n; ++id) {
            if (fixed_index[id] == -1) {
                free_index[id] = static_cast<int>(free.size());
                free.push_back(id);
            }
        }
        mass = p.density * mesh.vertex_volumes();
        diagonal = mass / h2;
        if (!diagonal.allFinite() || !mass.allFinite() || diagonal.minCoeff() <= 0.0) {
            throw std::invalid_argument("Invalid mass or inertia diagonal");
        }
        if (free.empty()) return;

        // 顶点按行存放，单元形变梯度 F = Q_e^T G_e^T。全局矩阵为
        // H = M/h² + Σ_e V_e (k_R + k_V + k_S) G_e^T G_e，单元块按顶点编号累加。
        // 只装配自由行，按列拆为 Hff 和 Hfc。三个坐标方向共用同一个 Hff 分解。
        std::vector<Triplet> ff, fc;
        ff.reserve(free.size() + 16 * mesh.elements().size());
        for (int id : free) ff.emplace_back(free_index[id], free_index[id], diagonal(id));
        for (const auto& [ids, rest] : mesh.elements()) {
            const double w = p.total_stiffness() * rest.volume;
            const Eigen::Matrix4d K = w * rest.gradient.transpose() * rest.gradient;
            if (!K.allFinite()) throw std::invalid_argument("Invalid element stiffness");
            for (int i = 0; i < 4; ++i) {
                const int row = free_index[ids[i]];
                if (row < 0) continue;
                for (int j = 0; j < 4; ++j) {
                    if (K(i,j) == 0.0) continue;
                    const int col = free_index[ids[j]];
                    if (col >= 0) ff.emplace_back(row, col, K(i,j));
                    else fc.emplace_back(row, fixed_index[ids[j]], K(i,j));
                }
            }
        }
        Hff.resize(free.size(), free.size());
        Hfc.resize(free.size(), fixed.size());
        Hff.setFromTriplets(ff.begin(), ff.end());
        Hfc.setFromTriplets(fc.begin(), fc.end());
        if (!Hff.coeffs().allFinite() || !Hfc.coeffs().allFinite()) {
            throw std::invalid_argument("Non-finite assembled matrix");
        }
        factor.compute(Hff);
        if (factor.info() != Eigen::Success) throw std::runtime_error("Sparse Cholesky failed");
    }
};

Solver::Solver(std::shared_ptr<const TetMesh> mesh, Parameters parameters, std::vector<int> fixed)
    : mesh_(std::move(mesh)) {
    if (!mesh_) throw std::invalid_argument("Missing mesh");
    prepare(parameters, std::move(fixed));
    state_ = {mesh_->vertices(), Positions::Zero(mesh_->vertices().rows(), 3)};
}

Solver::~Solver() = default;

const Parameters& Solver::parameters() const { return system_->params; }
const Eigen::VectorXd& Solver::masses() const { return system_->mass; }
const std::vector<int>& Solver::fixed_vertices() const { return system_->fixed; }

void Solver::prepare(Parameters parameters, std::vector<int> fixed) {
    parameters.validate();
    if (system_ && system_->fixed == fixed &&
        system_->params.time_step == parameters.time_step &&
        system_->params.density == parameters.density &&
        system_->params.total_stiffness() == parameters.total_stiffness()) {
        // All three terms have the same gradient operator. Bounds and splitting
        // a fixed total stiffness across terms change only the local targets.
        system_->params = parameters;
        return;
    }
    const auto start = Clock::now();
    // Construct first so a rejected parameter change cannot invalidate the active system.
    system_ = std::make_unique<System>(*mesh_, parameters, std::move(fixed));
    last_prepare_ms_ = elapsed_ms(start);
    if (!system_->free.empty()) ++factorizations_;
}

void Solver::reset(State state) {
    validate_rows(state.positions, mesh_->vertices().rows(), "positions");
    validate_rows(state.velocities, mesh_->vertices().rows(), "velocities");
    state_ = std::move(state);
}

StepReport Solver::step(const StepInput& input) {
    const auto start = Clock::now();
    const auto& s = *system_;
    const auto& elements = mesh_->elements();
    const auto& old = state_.positions;
    const Eigen::Index nf = static_cast<Eigen::Index>(s.free.size());
    const Eigen::Index nc = static_cast<Eigen::Index>(s.fixed.size());
    if (!input.gravity.allFinite() || input.iterations < 1 ||
        !std::isfinite(input.tolerance) || input.tolerance < 0.0) {
        throw std::invalid_argument("Invalid acceleration or iteration controls");
    }
    if (input.forces.rows()) validate_rows(input.forces, old.rows(), "forces");
    if (input.fixed_positions.rows()) validate_rows(input.fixed_positions, nc, "fixed positions");
    if (input.drag) {
        const auto& d = *input.drag;
        if (d.face < 0 || std::size_t(d.face) >= mesh_->boundary().size() ||
            !d.weights.allFinite() || d.weights.minCoeff() < 0.0 ||
            std::abs(d.weights.sum() - 1.0) > 1e-10 || !d.target.allFinite() ||
            !std::isfinite(d.stiffness) || d.stiffness <= 0) {
            throw std::invalid_argument("Invalid surface drag");
        }
    }
    if (state_.step == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("Step counter exhausted");
    }

    StepReport report;
    const double h = s.params.time_step;
    // 隐式欧拉的惯性目标 Y = Q_n + h V_n + h²(g + M⁻¹ f_ext)。
    // 在一次物理步内固定 Y，局部与全局迭代只更新候选位置 q 和投影目标。
    Positions y = old + h * state_.velocities;
    y.rowwise() += (h * h) * input.gravity.transpose();
    if (input.forces.rows()) y += s.diagonal.cwiseInverse().asDiagonal() * input.forces;
    if (!y.allFinite()) throw std::runtime_error("Non-finite prediction");

    Positions q = y;
    Positions targets(nc, 3);
    for (Eigen::Index i = 0; i < nc; ++i) {
        if (input.fixed_positions.rows()) targets.row(i) = input.fixed_positions.row(i);
        else targets.row(i) = old.row(s.fixed[i]);
        q.row(s.fixed[i]) = targets.row(i);
    }

    std::optional<detail::ContactStep> contact;
    if (input.collider) contact.emplace(*input.collider,h,old,q,s.free,s.fixed);
    if (nf > 0) {
        Positions base(nf, 3), rhs(nf, 3), solution(nf, 3);
        for (Eigen::Index i = 0; i < nf; ++i) {
            const int id = s.free[i];
            base.row(i) = s.diagonal(id) * y.row(id);
        }
        // 夹具位置 Q_c 已知。消元后的常量项为 (M Y / h²)_f - Hfc Q_c。
        if (nc > 0) base.noalias() -= s.Hfc * targets;

        // A point spring adds k a a^T to Hff. Use the Sherman-Morrison update
        // with the existing factor, after subtracting the known part of the grab.
        Eigen::VectorXd a, response;
        Eigen::RowVector3d goal;
        double strength = 0;
        if (input.drag) {
            const auto& d = *input.drag;
            const auto& face = mesh_->boundary()[d.face].vertices;
            a = Eigen::VectorXd::Zero(nf);
            goal = d.target.transpose();
            strength = d.stiffness;
            for (int i = 0; i < 3; ++i) {
                const int row = s.free_index[face[i]];
                if (row >= 0) a(row) = d.weights[i];
                else goal -= d.weights[i] * q.row(face[i]);
            }
            response = s.factor.solve(a);
            response /= 1.0 / strength + a.dot(response);
            if (!response.allFinite()) throw std::runtime_error("Invalid drag response");
        }
        // 接触求解需要单位节点力的位移响应。若同时拖动，响应也必须包含点弹簧。
        const auto contact_column = [&](int i) -> Eigen::VectorXd {
            const Eigen::VectorXd basis = Eigen::VectorXd::Unit(nf,i);
            Eigen::VectorXd z = s.factor.solve(basis);
            if (input.drag) z -= response * a.dot(z);
            return z;
        };
        const auto drag_energy = [&]() {
            if (!input.drag) return 0.0;
            const auto& d = *input.drag;
            const auto& face = mesh_->boundary()[d.face].vertices;
            Eigen::RowVector3d delta = -d.target.transpose();
            for (int i = 0; i < 3; ++i) delta += d.weights[i] * q.row(face[i]);
            return 0.5 * strength * delta.squaredNorm();
        };
        std::vector<MaterialTargets> projections(elements.size());
        for (int k = 0; k < input.iterations; ++k) {
            // 局部步：每个四面体只分解一次 F，分别求旋转、体积和主伸长目标 P。
            // 将 V_e G_e^T (Σ_j k_j P_j)^T 累加到右端的自由行，固定行无需参与。
            const auto local_start = Clock::now();
            rhs = base;
            double local_energy = inertia(q, y, s.diagonal) + drag_energy();
            for (std::size_t e = 0; e < elements.size(); ++e) {
                const auto& element = elements[e];
                const auto F = element.rest.deformation_gradient(element.gather(q));
                auto& targets_e = projections[e];
                try {
                    const auto* previous = k == 0 ? nullptr : &targets_e.volume;
                    targets_e = project_material(F, s.params, previous);
                } catch (const std::exception& error) {
                    throw std::runtime_error("Local projection at tetrahedron " + std::to_string(e) +
                                             " - " + error.what());
                }
                report.volume_iterations += targets_e.volume_iterations;
                report.volume_fallbacks += targets_e.volume_fallback;
                report.volume_reuses += targets_e.reused_volume;
                const double volume = element.rest.volume;
                local_energy += volume * targets_e.energy_density(F, s.params);
                const TetPositions b = volume * element.rest.gradient.transpose() *
                                       targets_e.weighted_sum(s.params).transpose();
                for (int i = 0; i < 4; ++i) {
                    const int row = s.free_index[element.vertices[i]];
                    if (row >= 0) rhs.row(row) += b.row(i);
                }
            }
            if (!std::isfinite(local_energy) || !rhs.allFinite()) {
                throw std::runtime_error("Non-finite local energy or right-hand side");
            }
            report.local_ms += elapsed_ms(local_start);

            // 全局步：固定投影，解 Hff Q_f = rhs。随后施加可选的拖动与单边接触。
            const auto global_start = Clock::now();
            solution = s.factor.solve(rhs);
            if (input.drag) {
                const Eigen::RowVector3d gap = goal - a.transpose() * solution;
                solution.noalias() += response * gap;
            }
            if (contact) contact->solve(solution,contact_column,report.contact);
            report.global_ms += elapsed_ms(global_start);
            if (s.factor.info() != Eigen::Success || !solution.allFinite()) {
                throw std::runtime_error("Global solve failed");
            }
            Positions imbalance = s.Hff * solution - rhs;
            if (input.drag) {
                imbalance.noalias() += strength * a * (a.transpose() * solution - goal);
                rhs.noalias() += strength * a * goal;
            }
            if (contact) contact->subtract_reaction(imbalance);
            const double residual = imbalance.norm() / std::max(1.0, rhs.norm());
            double squared_change = 0;
            for (Eigen::Index i = 0; i < nf; ++i) {
                auto row = q.row(s.free[i]);
                squared_change += (row - solution.row(i)).squaredNorm();
                row = solution.row(i);
            }
            const double change = std::sqrt(squared_change / nf) / mesh_->diameter();

            // Keep the previous local targets unchanged when measuring the global step.
            double global_energy = inertia(q, y, s.diagonal) + drag_energy();
            for (std::size_t e = 0; e < elements.size(); ++e) {
                const auto& element = elements[e];
                const auto F = element.rest.deformation_gradient(element.gather(q));
                global_energy += element.rest.volume * projections[e].energy_density(F, s.params);
            }
            if (!std::isfinite(global_energy) || !std::isfinite(residual) || !std::isfinite(change)) {
                throw std::runtime_error("Non-finite global diagnostics");
            }
            report.iterations.push_back({local_energy, global_energy, residual, change});
            if (input.tolerance > 0.0 && change <= input.tolerance) {
                report.converged = true;
                break;
            }
        }
    } else {
        report.converged = true;  // Purely prescribed motion, no linear system.
    }

    // 保护是 PD 迭代后的附加位置修正。保留修正前的最小 J 供对照，
    // 再用修正后的 q 恢复速度。所有检查通过后一次性提交，失败时旧状态仍可用。
    measure_volumes(*mesh_,q,report);
    report.raw_min_j=report.min_j;
    if (input.guard_orientation) {
        guard_orientation(*mesh_,q,s.mass,s.free_index,contact ? &*contact : nullptr,report);
    }
    Positions velocities = (q - old) / h;
    if (contact) contact->finish(q,old,y,s.mass,velocities,report.contact);
    if (!velocities.allFinite()) throw std::runtime_error("Non-finite velocity");
    state_ = {std::move(q), std::move(velocities), state_.step + 1};
    report.total_ms = elapsed_ms(start);
    return report;
}

}  // namespace pd
